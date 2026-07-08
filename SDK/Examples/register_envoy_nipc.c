/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright 2026 amigazen project
 *
 * register_envoy_nipc - RegisterServiceA for _envoy-nipc._tcp
 *
 * Usage: register_envoy_nipc <entityName> [port]
 * Demonstrates: OpenMDNSEngine, RegisterServiceA, DeregisterService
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
    struct TagItem tags[8];
    char txt[128];
    STRPTR entity;
    MDNSRegisterRef ref;
    LONG rc;
    UWORD port;

    if (argc < 2) {
        BAPrintf("Usage: %s <entityName> [port]\n", argv[0]);
        return 20;
    }

    entity = (STRPTR)argv[1];
    port = 376;
    if (argc >= 3) {
        port = (UWORD)BAParseNum(argv[2]);
    }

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

    /* Build the "entity=<name>" DNS-SD TXT key/value natively. */
    BAStrCopy(txt, MDNS_TXTKEY_ENTITY, (LONG)sizeof(txt));
    BAStrAppend(txt, "=", (LONG)sizeof(txt));
    BAStrAppend(txt, (const char *)entity, (LONG)sizeof(txt));

    tags[0].ti_Tag = MDNS_ServiceName;
    tags[0].ti_Data = (ULONG)entity;
    tags[1].ti_Tag = MDNS_ServiceType;
    tags[1].ti_Data = (ULONG)MDNS_TYPE_ENVOY_NIPC;
    tags[2].ti_Tag = MDNS_Port;
    tags[2].ti_Data = (ULONG)port;
    tags[3].ti_Tag = MDNS_TXTRecord;
    tags[3].ti_Data = (ULONG)txt;
    tags[4].ti_Tag = MDNS_RegisterRef;
    tags[4].ti_Data = (ULONG)&ref;
    tags[5].ti_Tag = TAG_END;
    tags[5].ti_Data = 0;

    rc = RegisterServiceA(tags);
    if (rc != MDNS_OK) {
        BAAppPrintMDNSError("RegisterServiceA", rc);
        BAAppClose();
        return 20;
    }

    BAPrintf("Registered %s on %s port %lu (ref %lx)\n",
        entity, MDNS_TYPE_ENVOY_NIPC, (LONG)port, (LONG)ref);
    BAPrintf("Press Ctrl-C to deregister...\n");
    Wait(SIGBREAKF_CTRL_C);

    DeregisterService(ref);
    BAPrintf("Deregistered.\n");
    BAAppClose();
    return 0;
}
