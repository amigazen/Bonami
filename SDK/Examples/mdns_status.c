/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright 2026 amigazen project
 *
 * mdns_status - GetMDNSStatusA after OpenMDNSEngine
 *
 * Usage: mdns_status
 */

#include <exec/types.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <utility/tagitem.h>

#include <bonami/mdns.h>
#include <proto/bonami.h>

#include "ba_common.h"

int
main(int argc, char **argv)
{
    struct TagItem tags[5];
    ULONG rx;
    ULONG tx;
    ULONG answers;
    LONG rc;

    (void)argc;
    (void)argv;

    if (!BAAppOpen()) {
        BAPrintf("OpenLibrary(\"%s\") failed\n", BONAMINAME);
        return 20;
    }

    rc = BAAppOpenEngine();
    if (rc != MDNS_OK) {
        BAAppPrintMDNSError("OpenMDNSEngine", rc);
        BAAppClose();
        return 20;
    }

    rx = 0;
    tx = 0;
    answers = 0;
    tags[0].ti_Tag = MDNS_StatusRxPackets;
    tags[0].ti_Data = (ULONG)&rx;
    tags[1].ti_Tag = MDNS_StatusTxPackets;
    tags[1].ti_Data = (ULONG)&tx;
    tags[2].ti_Tag = MDNS_StatusRxAnswers;
    tags[2].ti_Data = (ULONG)&answers;
    tags[3].ti_Tag = TAG_END;
    tags[3].ti_Data = 0;

    rc = GetMDNSStatusA(tags);
    if (rc != MDNS_OK) {
        BAAppPrintMDNSError("GetMDNSStatusA", rc);
    } else {
        BAPrintf("mDNS engine ready.  rx=%lu tx=%lu answers=%lu\n",
            (LONG)rx, (LONG)tx, (LONG)answers);
    }

    BAAppClose();
    return (rc == MDNS_OK) ? 0 : 20;
}
