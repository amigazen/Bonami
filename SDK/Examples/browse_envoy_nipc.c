/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright 2026 amigazen project
 *
 * browse_envoy_nipc - BrowseServiceTypeA for _envoy-nipc._tcp
 *
 * Usage: browse_envoy_nipc [seconds]   (Ctrl-C stops early; 0 = until Ctrl-C)
 * Demonstrates: BrowseServiceTypeA, Hook callback, StopBrowse, and the
 * engine-task Hook -> BARing -> main-loop drain pattern (see ba_common.h).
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

static MDNSBrowseRef g_browseRef;
static ULONG g_hits;

/*
 * Runs in the engine (mdns.task) context: only copy the event into the ring.
 * bonami calls it via CallHookPkt() (A0=hook, A2=object, A1=message).
 */
static ULONG __ASM__ __SAVE_DS__
BrowseHookFunc(__REG__(a0, struct Hook *hook),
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

static struct Hook g_browseHook;

int
main(int argc, char **argv)
{
    struct TagItem tags[4];
    struct BARing *ring;
    struct BAEvent ev;
    LONG rc;
    ULONG secs;
    ULONG elapsed;
    int forever;

    secs = 15;
    if (argc >= 2) {
        secs = (ULONG)BAParseNum(argv[1]);
    }
    forever = (secs == 0);

    g_browseRef = NULL;
    g_hits = 0;

    ring = BARingAlloc();
    if (ring == NULL) {
        BAPrintf("out of memory\n");
        return 20;
    }

    g_browseHook.h_Entry = (ULONG (*)())BrowseHookFunc;
    g_browseHook.h_SubEntry = NULL;
    g_browseHook.h_Data = (APTR)ring;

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

    tags[0].ti_Tag = MDNS_BrowseRef;
    tags[0].ti_Data = (ULONG)&g_browseRef;
    tags[1].ti_Tag = TAG_END;
    tags[1].ti_Data = 0;

    rc = BrowseServiceTypeA((STRPTR)MDNS_TYPE_ENVOY_NIPC, &g_browseHook, tags);
    if (rc != MDNS_OK) {
        BAAppPrintMDNSError("BrowseServiceTypeA", rc);
        BAAppClose();
        BARingFree(ring);
        return 20;
    }

    if (forever) {
        BAPrintf("Browsing %s (Ctrl-C to stop)...\n", MDNS_TYPE_ENVOY_NIPC);
    } else {
        BAPrintf("Browsing %s for %lu seconds...\n",
            MDNS_TYPE_ENVOY_NIPC, (LONG)secs);
    }

    (void)SetSignal(0L, SIGBREAKF_CTRL_C);
    for (elapsed = 0; forever || elapsed < secs; elapsed++) {
        if (SetSignal(0L, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C) {
            BAPrintf("\n(Ctrl-C)\n");
            break;
        }
        while (BARingPop(ring, &ev)) {
            if (ev.ev_Kind == BA_EV_ADD) {
                g_hits++;
                BAPrintInstance("ADD", &ev.ev_Inst);
            } else if (ev.ev_Kind == BA_EV_REMOVE) {
                BAPrintInstance("REMOVE", &ev.ev_Inst);
            }
        }
        Delay(50);
    }
    while (BARingPop(ring, &ev)) {
        if (ev.ev_Kind == BA_EV_ADD) {
            g_hits++;
            BAPrintInstance("ADD", &ev.ev_Inst);
        } else if (ev.ev_Kind == BA_EV_REMOVE) {
            BAPrintInstance("REMOVE", &ev.ev_Inst);
        }
    }

    if (g_browseRef != NULL) {
        StopBrowse(g_browseRef);
    }

    BAPrintf("Done. %lu service(s) seen.\n", (LONG)g_hits);
    BAAppClose();
    BARingFree(ring);
    return 0;
}
