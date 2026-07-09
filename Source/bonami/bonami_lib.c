/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright 2026 amigazen project
 *
 * bonami_lib.c - bonami.library public API
 */

#include <exec/types.h>
#include <exec/memory.h>
#include <utility/tagitem.h>
#include <proto/exec.h>
#include <proto/utility.h>
#include <string.h>

#include <bonami/mdns.h>
#include <bonami/nipc.h>
#include <libraries/bonamibase.h>
#include "private/bonami_bases.h"
#include "private/bonami_internal.h"
#include "private/bonami_ipc.h"
#include "private/bonami_debug.h"

/*
 * Write an engine-assigned handle back into the caller's output-ref tag (e.g.
 * MDNS_BrowseRef ti_Data points at the caller's MDNSBrowseRef variable).  This
 * is what lets StopBrowse()/StopResolve()/DeregisterService() later name the
 * session; without it those calls received a zero/garbage ref and silently did
 * nothing, leaving the session to be torn down only at engine shutdown.
 */
static void
MDNSStoreRef(struct TagItem *tags, ULONG which, APTR value)
{
    struct TagItem *rt;

    if (tags == NULL) {
        return;
    }
    rt = FindTagItem(which, tags);
    if (rt != NULL && rt->ti_Data != 0) {
        *((APTR *)rt->ti_Data) = value;
    }
}

static LONG
MDNSCopyTags(struct TagItem *src, struct TagItem **dst, ULONG *count)
{
    struct TagItem *tag;
    struct TagItem *cur;
    struct TagItem *buf;
    ULONG n;
    ULONG i;

    n = 0;
    cur = src;
    while ((tag = (struct TagItem *)NextTagItem(&cur)) != NULL) {
        n++;
    }
    if (n == 0) {
        return MDNSERR_BADPARAM;
    }

    buf = (struct TagItem *)AllocMem((n + 1) * sizeof(struct TagItem),
        MEMF_CLEAR);
    if (buf == NULL) {
        return MDNSERR_NOMEM;
    }

    cur = src;
    i = 0;
    while ((tag = (struct TagItem *)NextTagItem(&cur)) != NULL && i < n) {
        buf[i].ti_Tag = tag->ti_Tag;
        buf[i].ti_Data = tag->ti_Data;
        i++;
    }
    buf[i].ti_Tag = TAG_DONE;
    buf[i].ti_Data = 0;

    *dst = buf;
    *count = n;
    return MDNS_OK;
}

LONG
__ASM__ __SAVE_DS__ OpenMDNSEngine(__REG__(a6, struct BonamiBase *base))
{
    struct BonamiPrivate *pb;
    LONG rc;

    baDbgPut("bonami: OpenMDNSEngine enter\n");
    baDbgPutPtr("bonami: OpenMDNSEngine base=%lx\n", base);
    pb = BonamiGetPrivate(base);
    baDbgPutPtr("bonami: OpenMDNSEngine pb=%lx\n", pb);
    rc = MDNSEnsureEngine(pb);
    baDbgPutLong("bonami: OpenMDNSEngine rc=%ld\n", rc);
    return rc;
}

void
__ASM__ __SAVE_DS__ CloseMDNSEngine(__REG__(a6, struct BonamiBase *base))
{
    struct BonamiPrivate *pb;

    baDbgPut("bonami: CloseMDNSEngine enter\n");
    pb = BonamiGetPrivate(base);
    if (pb == NULL || !pb->EngineOpen || pb->EngineToken == NULL) {
        baDbgPut("bonami: CloseMDNSEngine not open\n");
        return;
    }
    MDNSTokenDetach(pb);
    baDbgPut("bonami: CloseMDNSEngine done\n");
}

LONG
__ASM__ __SAVE_DS__ RegisterServiceA(
    __REG__(a0, struct TagItem *tags),
    __REG__(a6, struct BonamiBase *base))
{
    struct BonamiPrivate *pb;
    struct MDNSIPCMsg msg;
    LONG rc;

    pb = BonamiGetPrivate(base);
    memset(&msg, 0, sizeof(msg));
    msg.bim_Command = BONAMI_MSG_REGISTER;

    rc = MDNSTagsToRegisterMsg(tags, &msg);
    if (rc != MDNS_OK) {
        return rc;
    }

    rc = MDNSSendIPC(pb, &msg);
    if (rc == MDNS_OK) {
        MDNSStoreRef(tags, MDNS_RegisterRef, msg.bim_Handle);
    }
    return rc;
}

LONG
__ASM__ __SAVE_DS__ UpdateServiceA(
    __REG__(a0, MDNSRegisterRef ref),
    __REG__(a1, struct TagItem *tags),
    __REG__(a6, struct BonamiBase *base))
{
    struct BonamiPrivate *pb;
    struct MDNSIPCMsg msg;
    LONG rc;

    (void)ref;

    pb = BonamiGetPrivate(base);
    memset(&msg, 0, sizeof(msg));
    msg.bim_Command = BONAMI_MSG_UPDATE;
    msg.bim_Handle = ref;

    rc = MDNSTagsToRegisterMsg(tags, &msg);
    if (rc != MDNS_OK) {
        return rc;
    }

    return MDNSSendIPC(pb, &msg);
}

void
__ASM__ __SAVE_DS__ DeregisterService(
    __REG__(a0, MDNSRegisterRef ref),
    __REG__(a6, struct BonamiBase *base))
{
    struct BonamiPrivate *pb;
    struct MDNSIPCMsg msg;

    pb = BonamiGetPrivate(base);
    memset(&msg, 0, sizeof(msg));
    msg.bim_Command = BONAMI_MSG_UNREGISTER;
    msg.bim_Handle = ref;
    MDNSSendIPC(pb, &msg);
}

LONG
__ASM__ __SAVE_DS__ BrowseServiceTypeA(
    __REG__(a0, STRPTR type),
    __REG__(a1, struct Hook *hook),
    __REG__(a2, struct TagItem *tags),
    __REG__(a6, struct BonamiBase *base))
{
    struct BonamiPrivate *pb;
    struct MDNSIPCMsg msg;
    LONG rc;

    pb = BonamiGetPrivate(base);
    memset(&msg, 0, sizeof(msg));
    msg.bim_Command = BONAMI_MSG_BROWSE;
    msg.bim_Hook = hook;
    msg.bim_Task = (struct Task *)FindTask(NULL);
    if (type != NULL) {
        strncpy(msg.bim_ServiceType, type, MDNS_MAX_TYPE);
        msg.bim_ServiceType[MDNS_MAX_TYPE] = '\0';
    }

    rc = MDNSSendIPC(pb, &msg);
    if (rc == MDNS_OK) {
        MDNSStoreRef(tags, MDNS_BrowseRef, msg.bim_Handle);
    }
    return rc;
}

void
__ASM__ __SAVE_DS__ StopBrowse(
    __REG__(a0, MDNSBrowseRef ref),
    __REG__(a6, struct BonamiBase *base))
{
    struct BonamiPrivate *pb;
    struct MDNSIPCMsg msg;

    pb = BonamiGetPrivate(base);
    memset(&msg, 0, sizeof(msg));
    msg.bim_Command = BONAMI_MSG_STOPBROWSE;
    msg.bim_Handle = ref;
    MDNSSendIPC(pb, &msg);
}

LONG
__ASM__ __SAVE_DS__ ResolveServiceA(
    __REG__(a0, STRPTR name),
    __REG__(a1, STRPTR type),
    __REG__(a2, struct Hook *hook),
    __REG__(a3, struct TagItem *tags),
    __REG__(a6, struct BonamiBase *base))
{
    struct BonamiPrivate *pb;
    struct MDNSIPCMsg msg;
    LONG rc;

    pb = BonamiGetPrivate(base);
    memset(&msg, 0, sizeof(msg));
    msg.bim_Command = BONAMI_MSG_RESOLVE;
    msg.bim_Hook = hook;
    msg.bim_Task = (struct Task *)FindTask(NULL);
    if (name != NULL) {
        strncpy(msg.bim_Name, name, MDNS_MAX_NAME);
        msg.bim_Name[MDNS_MAX_NAME] = '\0';
    }
    if (type != NULL) {
        strncpy(msg.bim_ServiceType, type, MDNS_MAX_TYPE);
        msg.bim_ServiceType[MDNS_MAX_TYPE] = '\0';
    }

    rc = MDNSSendIPC(pb, &msg);
    if (rc == MDNS_OK) {
        MDNSStoreRef(tags, MDNS_ResolveRef, msg.bim_Handle);
    }
    return rc;
}

void
__ASM__ __SAVE_DS__ StopResolve(
    __REG__(a0, MDNSResolveRef ref),
    __REG__(a6, struct BonamiBase *base))
{
    (void)ref;
    (void)base;
}

LONG
__ASM__ __SAVE_DS__ MakeTXTRecordA(
    __REG__(a0, struct TagItem *tags),
    __REG__(a1, APTR *record),
    __REG__(a2, ULONG *recordLen),
    __REG__(a6, struct BonamiBase *base))
{
    struct TagItem *tag;
    struct TagItem *cur;
    STRPTR txt;
    UBYTE *buf;
    ULONG len;

    (void)base;

    if (tags == NULL || record == NULL || recordLen == NULL) {
        return MDNSERR_BADPARAM;
    }

    txt = NULL;
    cur = tags;
    while ((tag = (struct TagItem *)NextTagItem(&cur)) != NULL) {
        if (tag->ti_Tag == MDNS_TXTRecord) {
            txt = (STRPTR)tag->ti_Data;
            break;
        }
    }

    if (txt == NULL) {
        return MDNSERR_BADPARAM;
    }

    len = (ULONG)strlen(txt);
    if (len > MDNS_MAX_TXT) {
        return MDNSERR_BADPARAM;
    }

    /*
     * Allocate a fixed MDNS_MAX_TXT + 1 block (never just len + 1) so that
     * FreeTXTRecord(), which is handed only the record pointer and not its
     * length, can FreeMem() the exact same size.  A size-mismatched FreeMem
     * corrupts the allocator free-list ("corrupt memory list").
     */
    buf = (UBYTE *)AllocMem((ULONG)(MDNS_MAX_TXT + 1), MEMF_CLEAR);
    if (buf == NULL) {
        return MDNSERR_NOMEM;
    }

    strcpy((char *)buf, txt);
    *record = buf;
    *recordLen = len;
    return MDNS_OK;
}

void
__ASM__ __SAVE_DS__ FreeTXTRecord(
    __REG__(a0, APTR record),
    __REG__(a6, struct BonamiBase *base))
{
    (void)base;
    if (record != NULL) {
        /* Must match MakeTXTRecordA's fixed allocation size exactly. */
        FreeMem(record, (ULONG)(MDNS_MAX_TXT + 1));
    }
}

LONG
__ASM__ __SAVE_DS__ GetMDNSStatusA(
    __REG__(a0, struct TagItem *tags),
    __REG__(a6, struct BonamiBase *base))
{
    struct BonamiPrivate *pb;
    struct MDNSIPCMsg msg;
    struct TagItem *tag;
    struct TagItem *cur;
    ULONG *out;
    LONG rc;

    baDbgPut("bonami: GetMDNSStatusA enter\n");
    pb = BonamiGetPrivate(base);
    baDbgPutPtr("bonami: GetMDNSStatusA pb=%lx\n", pb);
    memset(&msg, 0, sizeof(msg));
    msg.bim_Command = BONAMI_MSG_STATUS;
    rc = MDNSSendIPC(pb, &msg);
    baDbgPutLong("bonami: GetMDNSStatusA rc=%ld\n", rc);

    if (rc == MDNS_OK && tags != NULL) {
        cur = tags;
        while ((tag = (struct TagItem *)NextTagItem(&cur)) != NULL) {
            out = (ULONG *)tag->ti_Data;
            if (out == NULL) {
                continue;
            }
            switch (tag->ti_Tag) {
            case MDNS_StatusRxPackets:
                *out = msg.bim_HostAddr;
                break;
            case MDNS_StatusTxPackets:
                *out = msg.bim_Flags;
                break;
            case MDNS_StatusRxAnswers:
                *out = (ULONG)msg.bim_Port;
                break;
            case MDNS_StatusDbgRecs:
                *out = msg.bim_Dbg0;
                break;
            case MDNS_StatusDbgPtr:
                *out = msg.bim_Dbg1;
                break;
            case MDNS_StatusDbgNotify:
                *out = msg.bim_Dbg2;
                break;
            default:
                break;
            }
        }
    }
    return rc;
}

LONG
__ASM__ __SAVE_DS__ InquiryFromNIPCTagsA(
    __REG__(a0, struct Hook *hook),
    __REG__(d0, ULONG maxTime),
    __REG__(d1, ULONG maxResponses),
    __REG__(a1, struct TagItem *tags),
    __REG__(a6, struct BonamiBase *base))
{
    struct BonamiPrivate *pb;
    struct MDNSIPCMsg msg;
    struct TagItem *copy;
    ULONG count;
    LONG rc;

    pb = BonamiGetPrivate(base);
    if (hook == NULL || tags == NULL || maxTime == 0) {
        return MDNSERR_BADPARAM;
    }

    rc = MDNSCopyTags(tags, &copy, &count);
    if (rc != MDNS_OK) {
        return rc;
    }

    memset(&msg, 0, sizeof(msg));
    msg.bim_Command = BONAMI_MSG_INQUIRY;
    msg.bim_Hook = hook;
    msg.bim_Task = (struct Task *)FindTask(NULL);
    msg.bim_Flags = maxTime;
    msg.bim_Port = (UWORD)maxResponses;
    msg.bim_Handle = (APTR)copy;

    return MDNSSendIPC(pb, &msg);
}

LONG
__ASM__ __SAVE_DS__ PublishNIPCEntitiesA(
    __REG__(a0, struct TagItem *tags),
    __REG__(a6, struct BonamiBase *base))
{
    struct BonamiPrivate *pb;
    struct MDNSIPCMsg msg;
    LONG rc;

    (void)tags;

    pb = BonamiGetPrivate(base);
    memset(&msg, 0, sizeof(msg));
    msg.bim_Command = BONAMI_MSG_REGISTER;
    msg.bim_Name[0] = '\0';
    strcpy(msg.bim_ServiceType, MDNS_TYPE_ENVOY_NIPC);
    msg.bim_Port = 376;
    strcpy(msg.bim_TXT, MDNS_TXTKEY_ENTITY "=NIPC");

    rc = MDNSEnsureEngine(pb);
    if (rc != MDNS_OK) {
        return rc;
    }

    return MDNS_OK;
}

void
__ASM__ __SAVE_DS__ UnpublishNIPCEntitiesA(
    __REG__(a6, struct BonamiBase *base))
{
    (void)base;
}
