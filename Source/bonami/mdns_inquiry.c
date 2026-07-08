/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright 2026 amigazen project
 *
 * mdns_inquiry.c - NIPCInquiryA tag bridge via mDNS browse
 */

#include <exec/types.h>
#include <exec/memory.h>
#include <exec/lists.h>
#include <utility/tagitem.h>
#include <string.h>

#include <proto/exec.h>
#include <proto/utility.h>

#include <envoy/nipc.h>
#include <bonami/mdns.h>
#include "private/mdns_engine.h"
#include "private/bonami_ipc.h"

static BOOL
mdnsInquiryMatchEntity(struct MDNSInquirySession *is, const char *entity)
{
    struct TagItem *tag;
    struct TagItem *cur;
    STRPTR match;

    cur = is->is_QueryTags;
    while ((tag = (struct TagItem *)NextTagItem(&cur)) != NULL) {
        if (tag->ti_Tag == MATCH_ENTITY) {
            match = (STRPTR)tag->ti_Data;
            if (match != NULL && Stricmp(match, entity) != 0) {
                return FALSE;
            }
        }
    }
    return TRUE;
}

static BOOL
mdnsInquiryWantsTag(struct MDNSInquirySession *is, ULONG t)
{
    struct TagItem *tag;
    struct TagItem *cur;

    cur = is->is_QueryTags;
    while ((tag = (struct TagItem *)NextTagItem(&cur)) != NULL) {
        if (tag->ti_Tag == t) {
            return TRUE;
        }
    }
    return FALSE;
}

static char *
mdnsTxtEntity(const char *txt, char *buf, LONG buflen)
{
    const char *key;
    const char *val;
    LONG klen;

    if (txt == NULL || buf == NULL || buflen < 2) {
        return NULL;
    }

    key = MDNS_TXTKEY_ENTITY;
    klen = (LONG)strlen(key);
    if (strncmp(txt, key, (size_t)klen) == 0 && txt[klen] == '=') {
        val = txt + klen + 1;
        strncpy(buf, val, (size_t)(buflen - 1));
        buf[buflen - 1] = '\0';
        return buf;
    }
    return NULL;
}

void
mdnsInquiryFireNIPC(struct MDNSEngineToken *tok, struct MDNSInquirySession *is,
    struct MDNSCacheEntry *ce)
{
    struct TagItem tags[8];
    struct TagItem *out;
    char entitybuf[64];
    char *entity;
    char hostbuf[MDNS_MAX_HOST + 1];
    ULONG count;
    ULONG result;

    (void)tok;

    if (is == NULL || ce == NULL || is->is_Hook == NULL) {
        return;
    }

    entity = mdnsTxtEntity(ce->ce_TXT, entitybuf, (LONG)sizeof(entitybuf));
    if (entity == NULL) {
        entity = ce->ce_Instance;
    }

    if (!mdnsInquiryMatchEntity(is, entity)) {
        return;
    }

    count = 0;
    out = tags;

    if (mdnsInquiryWantsTag(is, QUERY_ENTITY)) {
        out->ti_Tag = QUERY_ENTITY;
        out->ti_Data = (LONG)entity;
        out++;
        count++;
    }

    strncpy(hostbuf, ce->ce_Host, MDNS_MAX_HOST);
    if (hostbuf[0] == '\0') {
        strncpy(hostbuf, ce->ce_Instance, MDNS_MAX_HOST);
    }

    if (mdnsInquiryWantsTag(is, QUERY_HOSTNAME)) {
        out->ti_Tag = QUERY_HOSTNAME;
        out->ti_Data = (LONG)hostbuf;
        out++;
        count++;
    }

    if (mdnsInquiryWantsTag(is, QUERY_IPADDR)) {
        out->ti_Tag = QUERY_IPADDR;
        out->ti_Data = (LONG)ce->ce_HostAddr;
        out++;
        count++;
    }

    if (count == 0) {
        return;
    }

    out->ti_Tag = TAG_DONE;
    out->ti_Data = 0;

    result = CallHookPkt(is->is_Hook, is->is_Task, tags);
    is->is_Responses++;
    if (result == 0 || is->is_Responses >= is->is_MaxResponses) {
        CallHookPkt(is->is_Hook, is->is_Task, NULL);
        Remove((struct Node *)is);
        FreeMem(is, sizeof(*is));
    }
}

LONG
MDNSEngineInquiryNIPC(struct MDNSEngineToken *tok, struct MDNSIPCMsg *msg)
{
    struct MDNSInquirySession *is;
    struct TagItem *src;
    struct TagItem *dst;
    struct TagItem *t;
    ULONG i;

    if (tok == NULL || msg == NULL || msg->bim_Hook == NULL) {
        return MDNSERR_BADPARAM;
    }

    is = (struct MDNSInquirySession *)AllocMem(sizeof(*is), MEMF_CLEAR);
    if (is == NULL) {
        return MDNSERR_NOMEM;
    }

    is->is_Hook = msg->bim_Hook;
    is->is_Task = msg->bim_Task;
    is->is_Expire = mdnsEngineNow() + msg->bim_Flags;
    if (is->is_Expire <= mdnsEngineNow()) {
        is->is_Expire = mdnsEngineNow() + 30;
    }
    is->is_MaxResponses = msg->bim_Port;
    if (is->is_MaxResponses == 0) {
        is->is_MaxResponses = 32;
    }

    src = (struct TagItem *)msg->bim_Handle;
    dst = is->is_QueryTags;
    i = 0;
    if (src != NULL) {
        struct TagItem *cur;
        ULONG n;

        cur = src;
        n = 0;
        while ((t = (struct TagItem *)NextTagItem(&cur)) != NULL) {
            n++;
        }
        cur = src;
        while ((t = (struct TagItem *)NextTagItem(&cur)) != NULL && i < 15) {
            dst->ti_Tag = t->ti_Tag;
            dst->ti_Data = t->ti_Data;
            dst++;
            i++;
        }
        FreeMem((APTR)src, (n + 1) * sizeof(struct TagItem));
        msg->bim_Handle = NULL;
    }
    is->is_QueryCount = i;

    ObtainSemaphore(&tok->et_SessionLock);
    AddTail(&tok->et_InquirySessions, &is->is_Node);
    ReleaseSemaphore(&tok->et_SessionLock);

    mdnsBrowseSendQuery(tok, MDNS_TYPE_ENVOY_NIPC);
    return MDNS_OK;
}

void
MDNSEngineInquiryTick(struct MDNSEngineToken *tok)
{
    struct MDNSInquirySession *is;
    struct Node *n;
    struct Node *next;
    ULONG now;

    if (tok == NULL) {
        return;
    }

    now = mdnsEngineNow();
    ObtainSemaphore(&tok->et_SessionLock);
    for (n = tok->et_InquirySessions.lh_Head; n != NULL && n->ln_Succ != NULL;
        n = next) {
        next = n->ln_Succ;
        is = (struct MDNSInquirySession *)n;
        if (now >= is->is_Expire) {
            CallHookPkt(is->is_Hook, is->is_Task, NULL);
            Remove(n);
            FreeMem(is, sizeof(*is));
        }
    }
    ReleaseSemaphore(&tok->et_SessionLock);
}
