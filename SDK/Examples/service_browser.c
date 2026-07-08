/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright 2026 amigazen project
 *
 * service_browser - discover DNS-SD service types and instances on the LAN
 *
 * Usage: service_browser [seconds]   (Ctrl-C stops early; 0 = until Ctrl-C)
 *
 * 1. Browses _services._dns-sd._udp (DNS-SD meta) to learn which service types
 *    are advertised on the local link.
 * 2. Browses each discovered type plus a small built-in seed list for instances.
 * 3. Prints instance name, type, host, port, and TXT for every MEVENT_ADD.
 *
 * Demonstrates: BrowseServiceTypeA, StopBrowse, Hook callbacks, multi-browse,
 * and the correct engine-task Hook -> BARing -> main-loop pattern (see
 * ba_common.h).  The meta Hook must NOT call BrowseServiceTypeA directly: that
 * call is issued from the main loop when a new type is drained, because calling
 * a bonami function from inside a Hook (which runs in the engine task) would
 * deadlock the engine on itself.
 */

#include <exec/types.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <utility/tagitem.h>
#include <utility/hooks.h>
#include <clib/compiler-specific.h>

#include <bonami/mdns.h>
#include <proto/bonami.h>

#include "ba_common.h"

#define SB_MAX_TYPES    32
#define SB_MAX_NAME     72

struct SBTypeSlot
{
    char            st_Type[SB_MAX_NAME];
    MDNSBrowseRef   st_Ref;
    UBYTE           st_Active;
};

static struct SBTypeSlot g_types[SB_MAX_TYPES];
static ULONG g_typeCount;
static ULONG g_instanceCount;
static MDNSBrowseRef g_metaRef;
static struct Hook g_metaHook;
static struct Hook g_instHook;

static const char *g_seedTypes[] = {
    MDNS_TYPE_ENVOY_NIPC,
    "_http._tcp",
    "_smb._tcp",
    "_afpovertcp._tcp",
    "_ssh._tcp",
    "_ipp._tcp",
    NULL
};

/*------------------------------------------------------------------------*/
/* Hooks - engine-task context: only push to the ring, no I/O, no LVO calls. */

static ULONG __ASM__ __SAVE_DS__
SBInstanceHook(__REG__(a0, struct Hook *hook),
    __REG__(a2, APTR object),
    __REG__(a1, APTR message))
{
    struct MDNSBrowseMsg *msg;

    (void)object;
    msg = (struct MDNSBrowseMsg *)message;
    if (msg == NULL) {
        return 0;
    }
    if (msg->bm_Code == MEVENT_ADD) {
        BARingPush((struct BARing *)hook->h_Data, BA_EV_ADD, &msg->bm_Instance);
    } else if (msg->bm_Code == MEVENT_REMOVE) {
        BARingPush((struct BARing *)hook->h_Data, BA_EV_REMOVE,
            &msg->bm_Instance);
    }
    return 0;
}

static ULONG __ASM__ __SAVE_DS__
SBMetaHook(__REG__(a0, struct Hook *hook),
    __REG__(a2, APTR object),
    __REG__(a1, APTR message))
{
    struct MDNSBrowseMsg *msg;

    (void)object;
    msg = (struct MDNSBrowseMsg *)message;
    if (msg == NULL || msg->bm_Code != MEVENT_ADD) {
        return 0;
    }
    BARingPush((struct BARing *)hook->h_Data, BA_EV_TYPE, &msg->bm_Instance);
    return 0;
}

/*------------------------------------------------------------------------*/
/* Browse management - all called from the client main loop (safe for LVOs). */

static int
SBTypeKnown(const char *type)
{
    ULONG i;

    for (i = 0; i < g_typeCount; i++) {
        if (g_types[i].st_Active && BAStrEqual(g_types[i].st_Type, type)) {
            return 1;
        }
    }
    return 0;
}

static LONG
SBStartBrowseType(const char *type, struct Hook *hook)
{
    struct TagItem tags[4];
    struct SBTypeSlot *slot;
    LONG rc;
    ULONG i;

    if (type == NULL || type[0] == '\0') {
        return MDNSERR_BADPARAM;
    }
    if (SBTypeKnown(type)) {
        return MDNS_OK;
    }

    slot = NULL;
    for (i = 0; i < SB_MAX_TYPES; i++) {
        if (!g_types[i].st_Active) {
            slot = &g_types[i];
            break;
        }
    }
    if (slot == NULL) {
        return MDNSERR_NOMEM;
    }

    BAStrCopy(slot->st_Type, type, (LONG)sizeof(slot->st_Type));
    slot->st_Ref = NULL;

    tags[0].ti_Tag = MDNS_BrowseRef;
    tags[0].ti_Data = (ULONG)&slot->st_Ref;
    tags[1].ti_Tag = TAG_END;
    tags[1].ti_Data = 0;

    rc = BrowseServiceTypeA((STRPTR)slot->st_Type, hook, tags);
    if (rc != MDNS_OK) {
        slot->st_Type[0] = '\0';
        slot->st_Ref = NULL;
        return rc;
    }

    slot->st_Active = 1;
    if (g_typeCount < SB_MAX_TYPES) {
        g_typeCount++;
    }
    BAPrintf("Browse type: %s\n", slot->st_Type);
    return MDNS_OK;
}

static void
SBStopAllBrowses(void)
{
    ULONG i;

    if (g_metaRef != NULL) {
        StopBrowse(g_metaRef);
        g_metaRef = NULL;
    }
    for (i = 0; i < SB_MAX_TYPES; i++) {
        if (g_types[i].st_Active && g_types[i].st_Ref != NULL) {
            StopBrowse(g_types[i].st_Ref);
        }
        g_types[i].st_Active = 0;
        g_types[i].st_Ref = NULL;
        g_types[i].st_Type[0] = '\0';
    }
    g_typeCount = 0;
}

static void
SBSeedDefaultTypes(void)
{
    const char **p;
    LONG rc;

    p = g_seedTypes;
    while (*p != NULL) {
        rc = SBStartBrowseType(*p, &g_instHook);
        if (rc != MDNS_OK) {
            BAAppPrintMDNSError(*p, rc);
        }
        p++;
    }
}

/*
 * Drain the capture ring: start a browse for each newly discovered type and
 * print each discovered instance.  Runs in the client task, so BrowseServiceTypeA
 * and output are both legal here.
 */
static void
SBDrain(struct BARing *ring)
{
    struct BAEvent ev;
    char typeName[SB_MAX_NAME];
    LONG rc;

    while (BARingPop(ring, &ev)) {
        switch (ev.ev_Kind) {
        case BA_EV_TYPE:
            if (ev.ev_Inst.si_Type[0] == '\0') {
                break;
            }
            BAStrCopy(typeName, ev.ev_Inst.si_Name, (LONG)sizeof(typeName));
            BAStrAppend(typeName, ".", (LONG)sizeof(typeName));
            BAStrAppend(typeName, ev.ev_Inst.si_Type, (LONG)sizeof(typeName));
            if (!SBTypeKnown(typeName)) {
                BAPrintf("Discovered type: %s\n", typeName);
                rc = SBStartBrowseType(typeName, &g_instHook);
                if (rc != MDNS_OK) {
                    BAAppPrintMDNSError("BrowseServiceTypeA", rc);
                }
            }
            break;
        case BA_EV_ADD:
            g_instanceCount++;
            BAPrintInstance("ADD", &ev.ev_Inst);
            break;
        case BA_EV_REMOVE:
            BAPrintInstance("REMOVE", &ev.ev_Inst);
            break;
        default:
            break;
        }
    }
}

int
main(int argc, char **argv)
{
    struct TagItem tags[4];
    struct BARing *ring;
    LONG rc;
    ULONG secs;
    ULONG elapsed;
    int forever;

    secs = 20;
    if (argc >= 2) {
        secs = (ULONG)BAParseNum(argv[1]);
    }
    forever = (secs == 0);

    g_typeCount = 0;
    g_instanceCount = 0;
    g_metaRef = NULL;

    ring = BARingAlloc();
    if (ring == NULL) {
        BAPrintf("out of memory\n");
        return 20;
    }

    g_instHook.h_Entry = (ULONG (*)())SBInstanceHook;
    g_instHook.h_SubEntry = NULL;
    g_instHook.h_Data = (APTR)ring;

    g_metaHook.h_Entry = (ULONG (*)())SBMetaHook;
    g_metaHook.h_SubEntry = NULL;
    g_metaHook.h_Data = (APTR)ring;

    if (!BAAppOpen()) {
        BAPrintf("OpenLibrary(\"%s\") failed\n", BONAMINAME);
        BARingFree(ring);
        return 20;
    }

    rc = BAAppOpenEngine();
    if (rc != MDNS_OK) {
        BAAppPrintMDNSError("OpenMDNSEngine", rc);
        BAAppClose();
        BARingFree(ring);
        return 20;
    }

    if (forever) {
        BAPrintf("LAN service browser (Ctrl-C to stop)\n\n");
    } else {
        BAPrintf("LAN service browser (%lu s, Ctrl-C to stop)\n\n", (LONG)secs);
    }
    BAPrintf("%-7s %-28s %-22s %-18s %5s  TXT\n",
        "Event", "Instance", "Type", "Host", "Port");
    BAPrintf("%-7s %-28s %-22s %-18s %5s  ---\n",
        "-----", "--------", "----", "----", "----");

    SBSeedDefaultTypes();

    tags[0].ti_Tag = MDNS_BrowseRef;
    tags[0].ti_Data = (ULONG)&g_metaRef;
    tags[1].ti_Tag = TAG_END;
    tags[1].ti_Data = 0;

    rc = BrowseServiceTypeA((STRPTR)MDNS_TYPE_SERVICES_DNS_SD, &g_metaHook, tags);
    if (rc != MDNS_OK) {
        BAPrintf("(meta browse unavailable: %ld; using seed types only)\n", rc);
    } else {
        BAPrintf("Meta browse: %s\n", MDNS_TYPE_SERVICES_DNS_SD);
    }

    (void)SetSignal(0L, SIGBREAKF_CTRL_C);
    for (elapsed = 0; forever || elapsed < secs; elapsed++) {
        if (SetSignal(0L, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C) {
            BAPrintf("\n(Ctrl-C)\n");
            break;
        }
        SBDrain(ring);
        Delay(50);
    }
    SBDrain(ring);

    SBStopAllBrowses();
    BAPrintf("\nDone. %lu instance(s) on %lu type browse(s).\n",
        (LONG)g_instanceCount, (LONG)g_typeCount);

    BAAppClose();
    BARingFree(ring);
    return 0;
}
