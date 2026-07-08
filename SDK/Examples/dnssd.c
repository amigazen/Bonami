/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright 2026 amigazen project
 *
 * dnssd - an AmigaOS DNS-SD command-line tool in the spirit of Apple's
 *         `dns-sd` / Avahi's `avahi-browse`, built on bonami.library.
 *
 * The command surface mirrors Apple's dns-sd(1) as closely as bonami.library
 * allows:
 *
 *   dnssd -E                              list domains for registering services
 *   dnssd -F                              list domains for browsing services
 *   dnssd -R name type domain port [k=v ...]   register (advertise) a service
 *   dnssd -B type [domain]               browse for instances of a service type
 *   dnssd -L name type [domain]          look up (resolve) one instance
 *   dnssd -Z type [domain]               browse, output in zone-file format
 *   dnssd -V                             show the bonami.library version
 *   dnssd -h                             this help
 *
 * The domain argument (where dns-sd accepts one) may be omitted or given as "."
 * to mean "pick a sensible default", which on bonami is always the multicast
 * ".local" domain - the only domain the engine implements.
 *
 * -R / -B / -Z run until Ctrl-C; -L retries until the instance resolves or
 * Ctrl-C.  Examples:
 *   dnssd -B _http._tcp
 *   dnssd -B _services._dns-sd._udp        (enumerate the service types present)
 *   dnssd -L "My Mac" _companion-link._tcp
 *   dnssd -R "AmigaShare" _http._tcp . 80 path=/ vers=1
 *
 * The following dns-sd modes need capabilities bonami.library does not yet
 * expose (proxy records, arbitrary record queries, and raw address lookups),
 * so they report that rather than pretend to work:
 *   -P (proxy register), -q (raw record query), -G (address lookup).
 *
 * Native AmigaOS only (see ba_common.h).  Browse/resolve Hooks run in the
 * bonami engine task and merely push events into a BARing; the main loop drains
 * and prints them, and issues all further library calls, where that is safe.
 */

#include <exec/types.h>
#include <exec/libraries.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <utility/tagitem.h>
#include <utility/hooks.h>
#include <clib/compiler-specific.h>

#include <libraries/bonamibase.h>
#include <bonami/mdns.h>
#include <proto/bonami.h>

#include "ba_common.h"

/*------------------------------------------------------------------------*/
/* Hooks - engine-task context: only push into the ring. */

static ULONG __ASM__ __SAVE_DS__
DSBrowseHook(__REG__(a0, struct Hook *hook),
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
DSMetaHook(__REG__(a0, struct Hook *hook),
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

static ULONG __ASM__ __SAVE_DS__
DSResolveHook(__REG__(a0, struct Hook *hook),
    __REG__(a2, APTR object),
    __REG__(a1, APTR message))
{
    struct MDNSResolveMsg *msg;

    (void)object;
    msg = (struct MDNSResolveMsg *)message;
    if (msg == NULL) {
        return 0;
    }
    if (msg->rm_Code == MEVENT_RESOLVED) {
        BARingPush((struct BARing *)hook->h_Data, BA_EV_RESOLVED,
            &msg->rm_Instance);
    } else {
        BARingPush((struct BARing *)hook->h_Data, BA_EV_FAILED,
            &msg->rm_Instance);
    }
    return 0;
}

/*------------------------------------------------------------------------*/
/* Helpers */

static int
DSStop(void)
{
    return (SetSignal(0L, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C) ? 1 : 0;
}

/*
 * bonami implements only the multicast ".local" domain.  Treat dns-sd's "pick a
 * default" spellings ("", ".") and the explicit "local"/"local." as valid; warn
 * (but proceed against .local) for anything else so scripts are not silently
 * misled.
 */
static int
DSDomainLocal(CONST_STRPTR domain)
{
    if (domain == NULL) {
        return 1;
    }
    if (BAStrEqual((const char *)domain, "") ||
        BAStrEqual((const char *)domain, ".") ||
        BAStrEqual((const char *)domain, "local") ||
        BAStrEqual((const char *)domain, "local.")) {
        return 1;
    }
    return 0;
}

static int
DSIsMetaType(CONST_STRPTR type)
{
    return BAStrEqual((const char *)type,
        (const char *)MDNS_TYPE_SERVICES_DNS_SD) ? 1 : 0;
}

/*------------------------------------------------------------------------*/
/* -E / -F : domain enumeration.  bonami only serves the link-local mDNS
 * domain, so both lists contain exactly "local". */

static int
DSEnumDomains(CONST_STRPTR which)
{
    BAPrintf("Browse domains for %s:\n", which);
    BAPrintf("  Added     local\n");
    BAPrintf("\n(bonami.library serves only the multicast .local domain)\n");
    return 0;
}

/*------------------------------------------------------------------------*/
/* -V : library version. */

static int
DSVersion(void)
{
    struct Library *lib;

    lib = (struct Library *)BonamiBase;
    if (lib == NULL) {
        BAPrintf("bonami.library not open\n");
        return 20;
    }
    BAPrintf("%s %ld.%ld\n", BONAMINAME,
        (LONG)lib->lib_Version, (LONG)lib->lib_Revision);
    return 0;
}

/*------------------------------------------------------------------------*/
/* -B / -Z : browse.  meta==1 selects service-type enumeration; zone==1 selects
 * zone-file style output instead of the columnar browse listing. */

static void
DSPrintZoneAdd(struct MDNSServiceInstance *si)
{
    /* Approximate dns-sd -Z output: a PTR line plus SRV/TXT when known. */
    BAPrintf("%s.local.\tPTR\t%s.%s.local.\n",
        si->si_Type, si->si_Name, si->si_Type);
    if (si->si_Port != 0 || si->si_HostName[0] != '\0') {
        BAPrintf("%s.%s.local.\tSRV\t0 0 %ld %s.local.\n",
            si->si_Name, si->si_Type, (LONG)si->si_Port,
            (si->si_HostName[0] != '\0') ? si->si_HostName : (STRPTR)"?");
    }
    if (si->si_TXTLength > 0) {
        char txt[MDNS_MAX_TXT + 1];
        LONG tlen;

        tlen = (LONG)si->si_TXTLength;
        if (tlen > MDNS_MAX_TXT) {
            tlen = MDNS_MAX_TXT;
        }
        CopyMem((APTR)si->si_TXT, (APTR)txt, (ULONG)tlen);
        txt[tlen] = '\0';
        BAPrintf("%s.%s.local.\tTXT\t\"%s\"\n", si->si_Name, si->si_Type, txt);
    }
}

static int
DSBrowse(struct BARing *ring, CONST_STRPTR type, CONST_STRPTR domain, int zone)
{
    struct Hook hook;
    struct TagItem tags[2];
    struct BAEvent ev;
    char typeName[80];
    MDNSBrowseRef ref;
    LONG rc;
    int meta;

    if (!DSDomainLocal(domain)) {
        BAPrintf("(note: domain \"%s\" not served; using local)\n", domain);
    }

    meta = DSIsMetaType(type);
    ref = NULL;
    hook.h_Entry = (ULONG (*)())(meta ? DSMetaHook : DSBrowseHook);
    hook.h_SubEntry = NULL;
    hook.h_Data = (APTR)ring;

    tags[0].ti_Tag = MDNS_BrowseRef;
    tags[0].ti_Data = (ULONG)&ref;
    tags[1].ti_Tag = TAG_END;
    tags[1].ti_Data = 0;

    rc = BrowseServiceTypeA((STRPTR)type, &hook, tags);
    if (rc != MDNS_OK) {
        BAAppPrintMDNSError("BrowseServiceTypeA", rc);
        return 20;
    }

    if (meta) {
        BAPrintf("Enumerating service types (Ctrl-C to stop)...\n\n");
    } else if (zone) {
        BAPrintf("; browsing %s (Ctrl-C to stop)\n\n", type);
    } else {
        BAPrintf("Browsing %s (Ctrl-C to stop)...\n\n", type);
        BAPrintf("%-7s %-28s %-22s %-18s %5s  TXT\n",
            "Event", "Instance", "Type", "Host", "Port");
    }

    (void)SetSignal(0L, SIGBREAKF_CTRL_C);
    while (!DSStop()) {
        while (BARingPop(ring, &ev)) {
            if (ev.ev_Kind == BA_EV_TYPE) {
                BAStrCopy(typeName, ev.ev_Inst.si_Name, (LONG)sizeof(typeName));
                BAStrAppend(typeName, ".", (LONG)sizeof(typeName));
                BAStrAppend(typeName, ev.ev_Inst.si_Type,
                    (LONG)sizeof(typeName));
                BAPrintf("TYPE    %s\n", typeName);
            } else if (ev.ev_Kind == BA_EV_ADD) {
                if (zone) {
                    DSPrintZoneAdd(&ev.ev_Inst);
                } else {
                    BAPrintInstance("ADD", &ev.ev_Inst);
                }
            } else if (ev.ev_Kind == BA_EV_REMOVE) {
                if (zone) {
                    BAPrintf("; remove %s.%s.local.\n",
                        ev.ev_Inst.si_Name, ev.ev_Inst.si_Type);
                } else {
                    BAPrintInstance("REMOVE", &ev.ev_Inst);
                }
            }
        }
        Delay(25);
    }
    BAPrintf("\n(Ctrl-C)\n");

    if (ref != NULL) {
        StopBrowse(ref);
    }
    return 0;
}

/*------------------------------------------------------------------------*/
/* -L : resolve one instance. */

static int
DSResolve(struct BARing *ring, CONST_STRPTR name, CONST_STRPTR type,
    CONST_STRPTR domain)
{
    struct Hook hook;
    struct BAEvent ev;
    LONG rc;
    LONG tries;

    if (!DSDomainLocal(domain)) {
        BAPrintf("(note: domain \"%s\" not served; using local)\n", domain);
    }

    hook.h_Entry = (ULONG (*)())DSResolveHook;
    hook.h_SubEntry = NULL;
    hook.h_Data = (APTR)ring;

    BAPrintf("Resolving \"%s\" %s (Ctrl-C to stop)...\n", name, type);

    (void)SetSignal(0L, SIGBREAKF_CTRL_C);
    for (tries = 0; tries < 60 && !DSStop(); tries++) {
        /*
         * ResolveServiceA answers from cache and, on a miss, primes a query and
         * returns NOTFOUND (no later async callback), so we poll: each call
         * both checks the cache and re-issues the query until the instance's
         * SRV/A/TXT records have arrived and populated the cache.
         */
        rc = ResolveServiceA((STRPTR)name, (STRPTR)type, &hook, NULL);
        if (rc == MDNS_OK) {
            while (BARingPop(ring, &ev)) {
                if (ev.ev_Kind == BA_EV_RESOLVED) {
                    BAPrintInstance("RESOLVED", &ev.ev_Inst);
                    return 0;
                }
            }
        }
        Delay(50);
    }

    BAPrintf("Not resolved.\n");
    return 20;
}

/*------------------------------------------------------------------------*/
/* -R : register a service. */

static int
DSRegister(CONST_STRPTR name, CONST_STRPTR type, CONST_STRPTR domain,
    UWORD port, int txtArgc, char **txtArgv)
{
    struct TagItem tags[8];
    char txt[MDNS_MAX_TXT + 1];
    MDNSRegisterRef ref;
    LONG rc;
    int i;
    int nt;

    if (!DSDomainLocal(domain)) {
        BAPrintf("(note: domain \"%s\" not served; registering in local)\n",
            domain);
    }

    txt[0] = '\0';
    for (i = 0; i < txtArgc; i++) {
        if (i > 0) {
            BAStrAppend(txt, " ", (LONG)sizeof(txt));
        }
        BAStrAppend(txt, txtArgv[i], (LONG)sizeof(txt));
    }

    ref = NULL;
    nt = 0;
    tags[nt].ti_Tag = MDNS_ServiceName;
    tags[nt].ti_Data = (ULONG)name;
    nt++;
    tags[nt].ti_Tag = MDNS_ServiceType;
    tags[nt].ti_Data = (ULONG)type;
    nt++;
    tags[nt].ti_Tag = MDNS_Port;
    tags[nt].ti_Data = (ULONG)port;
    nt++;
    if (txt[0] != '\0') {
        tags[nt].ti_Tag = MDNS_TXTRecord;
        tags[nt].ti_Data = (ULONG)txt;
        nt++;
    }
    tags[nt].ti_Tag = MDNS_RegisterRef;
    tags[nt].ti_Data = (ULONG)&ref;
    nt++;
    tags[nt].ti_Tag = TAG_END;
    tags[nt].ti_Data = 0;

    rc = RegisterServiceA(tags);
    if (rc != MDNS_OK) {
        BAAppPrintMDNSError("RegisterServiceA", rc);
        return 20;
    }

    BAPrintf("Registered \"%s\" %s port %lu", name, type, (LONG)port);
    if (txt[0] != '\0') {
        BAPrintf(" txt=\"%s\"", txt);
    }
    BAPrintf("\nPress Ctrl-C to deregister...\n");
    Wait(SIGBREAKF_CTRL_C);

    if (ref != NULL) {
        DeregisterService(ref);
    }
    BAPrintf("Deregistered.\n");
    return 0;
}

/*------------------------------------------------------------------------*/

static int
DSUnsupported(CONST_STRPTR mode, CONST_STRPTR why)
{
    BAPrintf("dnssd %s: %s\n", mode, why);
    BAPrintf("This dns-sd mode is not implemented by bonami.library.\n");
    return 20;
}

static void
DSUsage(void)
{
    BAPrintf("dnssd - AmigaOS DNS-SD tool (bonami.library)\n\n");
    BAPrintf("  dnssd -E                      list registration domains\n");
    BAPrintf("  dnssd -F                      list browsing domains\n");
    BAPrintf("  dnssd -R name type dom port [k=v ...]  register a service\n");
    BAPrintf("  dnssd -B type [domain]        browse a service type\n");
    BAPrintf("  dnssd -L name type [domain]   look up (resolve) an instance\n");
    BAPrintf("  dnssd -Z type [domain]        browse, zone-file output\n");
    BAPrintf("  dnssd -V                      show library version\n");
    BAPrintf("  dnssd -h                      this help\n\n");
    BAPrintf("Examples:\n");
    BAPrintf("  dnssd -B _http._tcp\n");
    BAPrintf("  dnssd -B _services._dns-sd._udp     (list service types)\n");
    BAPrintf("  dnssd -L \"My Mac\" _companion-link._tcp\n");
    BAPrintf("  dnssd -R AmigaShare _http._tcp . 80 path=/ vers=1\n");
}

/*
 * dns-sd modes that need no engine (-E/-F/-V/-h) are handled before opening the
 * library; the rest open the shared engine and run until Ctrl-C.
 */
int
main(int argc, char **argv)
{
    struct BARing *ring;
    CONST_STRPTR mode;
    LONG rc;
    int result;

    if (argc < 2) {
        DSUsage();
        return 5;
    }
    mode = (CONST_STRPTR)argv[1];

    if (BAStrEqual(argv[1], "-h") || BAStrEqual(argv[1], "-?")) {
        DSUsage();
        return 0;
    }

    /* Validate argument counts up front. */
    if (BAStrEqual(argv[1], "-B") && argc < 3) {
        BAPrintf("dnssd -B needs a <type>\n");
        return 5;
    }
    if (BAStrEqual(argv[1], "-Z") && argc < 3) {
        BAPrintf("dnssd -Z needs a <type>\n");
        return 5;
    }
    if (BAStrEqual(argv[1], "-L") && argc < 4) {
        BAPrintf("dnssd -L needs <name> <type> [domain]\n");
        return 5;
    }
    if (BAStrEqual(argv[1], "-R") && argc < 6) {
        BAPrintf("dnssd -R needs <name> <type> <domain> <port>\n");
        return 5;
    }

    if (!BAAppOpen()) {
        BAPrintf("OpenLibrary(\"%s\") failed\n", BONAMINAME);
        return 20;
    }

    /* Modes that need neither the engine nor an event ring. */
    if (BAStrEqual(argv[1], "-V")) {
        result = DSVersion();
        BAAppClose();
        return result;
    }
    if (BAStrEqual(argv[1], "-E")) {
        result = DSEnumDomains("registration");
        BAAppClose();
        return result;
    }
    if (BAStrEqual(argv[1], "-F")) {
        result = DSEnumDomains("browsing");
        BAAppClose();
        return result;
    }
    if (BAStrEqual(argv[1], "-P")) {
        result = DSUnsupported(mode, "proxy registration needs an explicit "
            "host/IP record API");
        BAAppClose();
        return result;
    }
    if (BAStrEqual(argv[1], "-q")) {
        result = DSUnsupported(mode, "arbitrary record queries are not exposed");
        BAAppClose();
        return result;
    }
    if (BAStrEqual(argv[1], "-G")) {
        result = DSUnsupported(mode, "raw address lookup is not exposed");
        BAAppClose();
        return result;
    }
    if (!BAStrEqual(argv[1], "-B") && !BAStrEqual(argv[1], "-Z") &&
        !BAStrEqual(argv[1], "-L") && !BAStrEqual(argv[1], "-R")) {
        BAPrintf("Unknown mode: %s\n", mode);
        DSUsage();
        BAAppClose();
        return 5;
    }

    /* Engine-backed modes. */
    ring = BARingAlloc();
    if (ring == NULL) {
        BAPrintf("out of memory\n");
        BAAppClose();
        return 20;
    }

    rc = BAAppOpenEngine();
    if (rc != MDNS_OK) {
        BAAppPrintMDNSError("OpenMDNSEngine", rc);
        BAAppClose();
        BARingFree(ring);
        return 20;
    }

    if (BAStrEqual(argv[1], "-B")) {
        result = DSBrowse(ring, (CONST_STRPTR)argv[2],
            (argc > 3) ? (CONST_STRPTR)argv[3] : NULL, 0);
    } else if (BAStrEqual(argv[1], "-Z")) {
        result = DSBrowse(ring, (CONST_STRPTR)argv[2],
            (argc > 3) ? (CONST_STRPTR)argv[3] : NULL, 1);
    } else if (BAStrEqual(argv[1], "-L")) {
        result = DSResolve(ring, (CONST_STRPTR)argv[2], (CONST_STRPTR)argv[3],
            (argc > 4) ? (CONST_STRPTR)argv[4] : NULL);
    } else {
        result = DSRegister((CONST_STRPTR)argv[2], (CONST_STRPTR)argv[3],
            (CONST_STRPTR)argv[4], (UWORD)BAParseNum(argv[5]),
            argc - 6, &argv[6]);
    }

    BAAppClose();
    BARingFree(ring);
    return result;
}
