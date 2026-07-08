/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright 2026 amigazen project
 *
 * ba_test.c - console test harness for bonami.library
 *
 * Exercises engine open, status, register, browse, and hooks with verbose
 * logging.  Run from CLI:
 *
 *   ba_test              full automated suite
 *   ba_test -t _ssh._tcp browse a specific service type
 *   ba_test -b 30        browse for 30 seconds
 *   ba_test -c           browse until Ctrl-C (continuous re-query)
 *   ba_test -n           skip local RegisterServiceA
 *   ba_test -k           leave test registration running
 *   ba_test -h           usage
 *
 * All output and string handling uses native AmigaOS calls only (dos.library
 * PutStr, exec.library RawDoFmt/CopyMem) -- no C library (printf/stdio/string)
 * is linked.  Requires LIBS:bonami.library and Source/include headers.
 * Build bonami first:  cd /bonami  && smake install && smake headers
 */

#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <utility/tagitem.h>
#include <clib/compiler-specific.h>

#include <libraries/bonamibase.h>
#include <bonami/mdns.h>
#include <proto/bonami.h>
#include <pragmas/bonami_pragmas.h>

#include "ba_test.h"

static char VERSTAG[] = "\0$VER: ba-test 1.0 (8.7.2026)";

struct BonamiBase *BonamiBase = NULL;

/*------------------------------------------------------------------------*/
/* Native formatted output: RawDoFmt() into a buffer, then PutStr().       */

/*
 * RawDoFmt PutChProc: character arrives in D0, the running buffer pointer
 * (a UBYTE **) arrives in A3.  RawDoFmt emits the format's terminating NUL as
 * its last character, so the buffer ends up NUL-terminated.
 */
static void __ASM__
baPutch(__REG__(d0, UBYTE ch), __REG__(a3, UBYTE **pp))
{
    *(*pp)++ = ch;
}

/*
 * Stack-argument (varargs) formatter.  With __STDARGS__ the arguments are
 * pushed contiguously on the stack, so the address just past the format
 * pointer, (&fmt) + 1, is a valid RawDoFmt data stream.  Uses AmigaDOS/
 * RawDoFmt format codes: %ld/%lu/%lx (32-bit), %08lx (padded), %s.
 */
static void __STDARGS__
baPrintf(CONST_STRPTR fmt, ...)
{
    UBYTE buf[512];
    UBYTE *p;

    p = buf;
    RawDoFmt((STRPTR)fmt, (APTR)((&fmt) + 1), (void (*)())baPutch, (APTR)&p);
    PutStr((CONST_STRPTR)buf);
}

/*------------------------------------------------------------------------*/
/* Native string helpers (no string.h).                                    */

static LONG
baStrLen(const char *s)
{
    LONG n;

    n = 0;
    if (s != NULL) {
        while (s[n] != '\0') {
            n++;
        }
    }
    return n;
}

static void
baStrCopy(char *d, const char *s, LONG max)
{
    LONG i;

    if (d == NULL || max <= 0) {
        return;
    }
    i = 0;
    if (s != NULL) {
        while (s[i] != '\0' && i < max - 1) {
            d[i] = s[i];
            i++;
        }
    }
    d[i] = '\0';
}

static void
baStrAppend(char *d, const char *s, LONG max)
{
    LONG len;

    len = baStrLen(d);
    if (len < max) {
        baStrCopy(d + len, s, max - len);
    }
}

static BOOL
baStrEqual(const char *a, const char *b)
{
    LONG i;

    if (a == NULL || b == NULL) {
        return FALSE;
    }
    i = 0;
    while (a[i] != '\0' && b[i] != '\0') {
        if (a[i] != b[i]) {
            return FALSE;
        }
        i++;
    }
    return (BOOL)(a[i] == b[i]);
}

static LONG
baParseNum(const char *s)
{
    LONG v;
    LONG i;

    v = 0;
    if (s != NULL) {
        for (i = 0; s[i] >= '0' && s[i] <= '9'; i++) {
            v = v * 10 + (s[i] - '0');
        }
    }
    return v;
}

/*------------------------------------------------------------------------*/

void
BATestBanner(void)
{
    PutStr("\n");
    PutStr("========================================\n");
    PutStr(" bonami.library test harness\n");
    PutStr("========================================\n");
}

void
BATestInfo(CONST_STRPTR msg)
{
    baPrintf("[INFO] %s\n", msg);
}

void
BATestStep(CONST_STRPTR msg)
{
    baPrintf("\n--- %s ---\n", msg);
}

void
BATestPass(struct BATestCtx *ctx, CONST_STRPTR name)
{
    baPrintf("[PASS] %s\n", name);
    ctx->pass++;
}

void
BATestFail(struct BATestCtx *ctx, CONST_STRPTR name, LONG got, LONG want)
{
    baPrintf("[FAIL] %s (got %ld, expected %ld)\n", name, got, want);
    ctx->fail++;
}

void
BATestCheck(struct BATestCtx *ctx, CONST_STRPTR name, LONG got, LONG want)
{
    if (got == want) {
        BATestPass(ctx, name);
    } else {
        BATestFail(ctx, name, got, want);
    }
}

void
BATestCheckMDNS(struct BATestCtx *ctx, CONST_STRPTR name, LONG rc)
{
    if (rc == MDNS_OK) {
        BATestPass(ctx, name);
    } else {
        baPrintf("[FAIL] %s -> MDNS error %ld\n", name, rc);
        ctx->fail++;
    }
}

void
BATestSummary(struct BATestCtx *ctx)
{
    PutStr("\n========================================\n");
    baPrintf(" Results: %ld passed, %ld failed\n",
        (LONG)ctx->pass, (LONG)ctx->fail);
    baPrintf(" Hook stats: add=%ld remove=%ld metaTypes=%ld\n",
        (LONG)ctx->hookAdds, (LONG)ctx->hookRemoves, (LONG)ctx->metaTypes);
    PutStr("========================================\n\n");
}

void
BATestPrintInstance(CONST_STRPTR label, struct MDNSServiceInstance *si)
{
    char txt[MDNS_MAX_TXT + 1];
    LONG tlen;

    if (si == NULL) {
        return;
    }

    baPrintf("[INFO] %s: name=\"%s\" type=\"%s\" domain=\"%s\"\n",
        label, si->si_Name, si->si_Type, si->si_Domain);
    baPrintf("[INFO]   host=\"%s\" addr=%ld.%ld.%ld.%ld port=%ld txtLen=%ld\n",
        si->si_HostName,
        (LONG)((si->si_HostAddr >> 24) & 0xff),
        (LONG)((si->si_HostAddr >> 16) & 0xff),
        (LONG)((si->si_HostAddr >> 8) & 0xff),
        (LONG)(si->si_HostAddr & 0xff),
        (LONG)si->si_Port, (LONG)si->si_TXTLength);
    if (si->si_TXTLength > 0) {
        tlen = (LONG)si->si_TXTLength;
        if (tlen > MDNS_MAX_TXT) {
            tlen = MDNS_MAX_TXT;
        }
        CopyMem((APTR)si->si_TXT, (APTR)txt, (ULONG)tlen);
        txt[tlen] = '\0';
        baPrintf("[INFO]   txt=\"%s\"\n", txt);
    }
}

/*
 * Append one captured event to the ctx ring.  Called from the mdns.task
 * (engine) context, so it does no I/O.  Forbid() serialises the append against
 * the client task's drain in BATestDrain().
 */
static void
BATestCapture(struct BATestCtx *ctx, ULONG kind,
    struct MDNSServiceInstance *si)
{
    Forbid();
    if (ctx->foundCount < BATEST_MAX_FOUND) {
        ctx->found[ctx->foundCount].bf_Kind = kind;
        CopyMem((APTR)si, (APTR)&ctx->found[ctx->foundCount].bf_Inst,
            (ULONG)sizeof(*si));
        ctx->foundCount++;
    }
    Permit();
}

/*
 * Browse instance Hook.
 *
 * Invoked by bonami via CallHookPkt() with the standard utility.library Hook
 * register convention (A0=hook, A2=object, A1=message), so it MUST take
 * register arguments.  It also runs in the mdns.task context (a bare Exec
 * task, no Process), so it only records the event -- no DOS/output here.
 */
static ULONG __ASM__ __SAVE_DS__
BATestBrowseHook(__REG__(a0, struct Hook *hook),
    __REG__(a2, APTR object),
    __REG__(a1, APTR message))
{
    struct BATestCtx *ctx;
    struct MDNSBrowseMsg *msg;

    (void)object;
    ctx = (struct BATestCtx *)hook->h_Data;
    msg = (struct MDNSBrowseMsg *)message;
    if (ctx == NULL || msg == NULL) {
        return 0;
    }

    if (msg->bm_Code == MEVENT_ADD) {
        ctx->hookAdds++;
        BATestCapture(ctx, BATEST_KIND_INSTANCE, &msg->bm_Instance);
    } else if (msg->bm_Code == MEVENT_REMOVE) {
        ctx->hookRemoves++;
        BATestCapture(ctx, BATEST_KIND_REMOVE, &msg->bm_Instance);
    }
    return 0;
}

/*
 * Meta browse Hook (_services._dns-sd._udp): records discovered service types.
 * Same register convention and engine-task constraints as BATestBrowseHook.
 */
static ULONG __ASM__ __SAVE_DS__
BATestMetaHook(__REG__(a0, struct Hook *hook),
    __REG__(a2, APTR object),
    __REG__(a1, APTR message))
{
    struct BATestCtx *ctx;
    struct MDNSBrowseMsg *msg;

    (void)object;
    ctx = (struct BATestCtx *)hook->h_Data;
    msg = (struct MDNSBrowseMsg *)message;
    if (ctx == NULL || msg == NULL || msg->bm_Code != MEVENT_ADD) {
        return 0;
    }

    ctx->metaTypes++;
    BATestCapture(ctx, BATEST_KIND_TYPE, &msg->bm_Instance);
    return 0;
}

/*
 * Drain captured events and print them from the client task, where DOS output
 * is valid.  Advances printedCount so each event prints once.
 */
static void
BATestDrain(struct BATestCtx *ctx)
{
    struct BATestFound f;
    char typeName[80];
    int n;

    for (;;) {
        Forbid();
        n = ctx->foundCount;
        if (ctx->printedCount >= n) {
            Permit();
            break;
        }
        CopyMem((APTR)&ctx->found[ctx->printedCount], (APTR)&f, (ULONG)sizeof(f));
        ctx->printedCount++;
        Permit();

        if (f.bf_Kind == BATEST_KIND_TYPE) {
            baStrCopy(typeName, f.bf_Inst.si_Name, (LONG)sizeof(typeName));
            baStrAppend(typeName, ".", (LONG)sizeof(typeName));
            baStrAppend(typeName, f.bf_Inst.si_Type, (LONG)sizeof(typeName));
            baPrintf("[TYPE] %s\n", typeName);
        } else if (f.bf_Kind == BATEST_KIND_REMOVE) {
            BATestPrintInstance("REMOVE", &f.bf_Inst);
        } else {
            BATestPrintInstance("FOUND", &f.bf_Inst);
        }
    }
}

int
BATestOpen(struct BATestCtx *ctx)
{
    ctx->base = (struct BonamiBase *)OpenLibrary(BONAMINAME, BONAMI_LIB_VERSION);
    BonamiBase = ctx->base;
    if (ctx->base == NULL) {
        baPrintf("[INFO] OpenLibrary(\"%s\", %ld) failed IoErr=%ld\n",
            BONAMINAME, (LONG)BONAMI_LIB_VERSION, (LONG)IoErr());
        return 0;
    }
    baPrintf("[INFO] OpenLibrary(\"%s\", %ld) -> base=%lx\n",
        BONAMINAME, (LONG)BONAMI_LIB_VERSION, (LONG)ctx->base);
    if (ctx->base->LibNode.lib_IdString != NULL) {
        baPrintf("[INFO] lib id: %s rev=%ld NegSize=%ld PosSize=%ld\n",
            ctx->base->LibNode.lib_IdString,
            (LONG)ctx->base->LibNode.lib_Revision,
            (LONG)ctx->base->LibNode.lib_NegSize,
            (LONG)ctx->base->LibNode.lib_PosSize);
    }
    return 1;
}

static void
BATestDumpLVO(struct Library *lib, CONST_STRPTR label, LONG lvo)
{
    UBYTE *slot;
    ULONG w0;
    ULONG w1;

    if (lib == NULL) {
        return;
    }

    slot = (UBYTE *)lib - lvo;
    w0 = *(ULONG *)slot;
    w1 = *(ULONG *)(slot + 4);
    baPrintf("[INFO] LVO %s -%lx slot=%lx words=%08lx %08lx\n",
        label, lvo, (LONG)slot, (LONG)w0, (LONG)w1);
}

void
BATestClose(struct BATestCtx *ctx)
{
    if (ctx->metaRef != NULL) {
        baPrintf("[INFO] StopBrowse(meta) ref=%lx\n", (LONG)ctx->metaRef);
        StopBrowse(ctx->metaRef);
        ctx->metaRef = NULL;
    }
    if (ctx->browseRef != NULL) {
        baPrintf("[INFO] StopBrowse(instance) ref=%lx\n", (LONG)ctx->browseRef);
        StopBrowse(ctx->browseRef);
        ctx->browseRef = NULL;
    }
    if (!ctx->keepRegistration && ctx->regRef != NULL) {
        baPrintf("[INFO] DeregisterService ref=%lx\n", (LONG)ctx->regRef);
        DeregisterService(ctx->regRef);
        ctx->regRef = NULL;
    } else if (ctx->keepRegistration && ctx->regRef != NULL) {
        BATestInfo("keeping test registration (-k)");
    }

    if (ctx->base != NULL) {
        CloseMDNSEngine();
        CloseLibrary((struct Library *)ctx->base);
        PutStr("[INFO] CloseLibrary OK\n");
        ctx->base = NULL;
        BonamiBase = NULL;
    }
}

static void
BATestEngine(struct BATestCtx *ctx)
{
    struct TagItem tags[2];
    LONG rc;

    baPrintf("[INFO] client pragma tag: %s\n", BONAMI_LVO_TAG);
    baPrintf("[INFO] expect OpenMDNSEngine client LVO -%lx (FuncTab[4])\n",
        (LONG)0x1e);
    BATestDumpLVO((struct Library *)ctx->base, "OpenMDNSEngine", 0x1e);
    BATestDumpLVO((struct Library *)ctx->base, "CloseMDNSEngine", 0x24);

    BATestStep("OpenMDNSEngine");
    PutStr("[INFO] calling OpenMDNSEngine...\n");
    Flush(Output());
    rc = OpenMDNSEngine();
    PutStr("[INFO] OpenMDNSEngine returned\n");
    baPrintf("[INFO] OpenMDNSEngine -> %ld\n", rc);
    BATestCheckMDNS(ctx, "OpenMDNSEngine", rc);
    if (rc != MDNS_OK) {
        BATestInfo("aborting: engine not open");
        return;
    }

    BATestStep("GetMDNSStatusA");
    tags[0].ti_Tag = TAG_END;
    tags[0].ti_Data = 0;
    rc = GetMDNSStatusA(tags);
    baPrintf("[INFO] GetMDNSStatusA -> %ld\n", rc);
    BATestCheckMDNS(ctx, "GetMDNSStatusA", rc);
}

static void
BATestRegisterLocal(struct BATestCtx *ctx)
{
    struct TagItem tags[8];
    LONG rc;

    if (ctx->skipRegister) {
        BATestInfo("skipping RegisterServiceA (-n)");
        return;
    }

    BATestStep("RegisterServiceA (local test service)");

    tags[0].ti_Tag = MDNS_ServiceName;
    tags[0].ti_Data = (ULONG)BATEST_SERVICE_NAME;
    tags[1].ti_Tag = MDNS_ServiceType;
    tags[1].ti_Data = (ULONG)BATEST_SERVICE_TYPE;
    tags[2].ti_Tag = MDNS_Port;
    tags[2].ti_Data = (ULONG)BATEST_SERVICE_PORT;
    tags[3].ti_Tag = MDNS_TXTRecord;
    tags[3].ti_Data = (ULONG)"vers=1 harness=ba_test";
    tags[4].ti_Tag = MDNS_RegisterRef;
    tags[4].ti_Data = (ULONG)&ctx->regRef;
    tags[5].ti_Tag = TAG_END;
    tags[5].ti_Data = 0;

    rc = RegisterServiceA(tags);
    baPrintf("[INFO] RegisterServiceA \"%s\" %s port %ld -> %ld ref=%lx\n",
        BATEST_SERVICE_NAME, BATEST_SERVICE_TYPE,
        (LONG)BATEST_SERVICE_PORT, rc, (LONG)ctx->regRef);
    BATestCheckMDNS(ctx, "RegisterServiceA", rc);
}

static void
BATestPrintStats(struct BATestCtx *ctx, ULONG elapsed)
{
    struct TagItem tags[7];
    ULONG rx;
    ULONG tx;
    ULONG answers;
    ULONG dbgRecs;
    ULONG dbgPtr;
    ULONG dbgNotify;

    rx = 0;
    tx = 0;
    answers = 0;
    dbgRecs = 0;
    dbgPtr = 0;
    dbgNotify = 0;
    tags[0].ti_Tag = MDNS_StatusRxPackets;
    tags[0].ti_Data = (ULONG)&rx;
    tags[1].ti_Tag = MDNS_StatusTxPackets;
    tags[1].ti_Data = (ULONG)&tx;
    tags[2].ti_Tag = MDNS_StatusRxAnswers;
    tags[2].ti_Data = (ULONG)&answers;
    tags[3].ti_Tag = MDNS_StatusDbgRecs;
    tags[3].ti_Data = (ULONG)&dbgRecs;
    tags[4].ti_Tag = MDNS_StatusDbgPtr;
    tags[4].ti_Data = (ULONG)&dbgPtr;
    tags[5].ti_Tag = MDNS_StatusDbgNotify;
    tags[5].ti_Data = (ULONG)&dbgNotify;
    tags[6].ti_Tag = TAG_END;
    tags[6].ti_Data = 0;
    GetMDNSStatusA(tags);

    baPrintf("[INFO] ... %ld s (add=%ld remove=%ld meta=%ld | rx=%ld tx=%ld"
        " ans=%ld | recs=%ld ptr=%ld fire=%ld)\n",
        (LONG)elapsed, (LONG)ctx->hookAdds, (LONG)ctx->hookRemoves,
        (LONG)ctx->metaTypes, (LONG)rx, (LONG)tx, (LONG)answers,
        (LONG)dbgRecs, (LONG)dbgPtr, (LONG)dbgNotify);
}

static void
BATestListen(struct BATestCtx *ctx)
{
    ULONG elapsed;

    BATestStep("waiting for mDNS traffic");

    (void)SetSignal(0L, SIGBREAKF_CTRL_C);

    if (ctx->continuousBrowse) {
        BATestInfo("continuous browse (Ctrl-C to stop, re-queries every 3s)");
        elapsed = 0;
        while (1) {
            /*
             * Test-and-clear CTRL_C: newSignals=0 clears the bit and returns
             * its prior state.  Passing SIGBREAKF_CTRL_C as newSignals would
             * SET the bit every pass and self-trigger on the next iteration.
             */
            if (SetSignal(0L, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C) {
                PutStr("[INFO] Ctrl-C, stopping browse\n");
                break;
            }
            BATestDrain(ctx);
            if ((elapsed % 5) == 0) {
                BATestPrintStats(ctx, elapsed);
            }
            Delay(50);
            elapsed++;
        }
        BATestDrain(ctx);
        return;
    }

    baPrintf("[INFO] listening %ld seconds (Delay 50 ticks/s)\n",
        (LONG)ctx->browseSeconds);
    for (elapsed = 0; elapsed < ctx->browseSeconds; elapsed++) {
        BATestDrain(ctx);
        if ((elapsed % 5) == 0) {
            BATestPrintStats(ctx, elapsed);
        }
        Delay(50);
    }
    BATestDrain(ctx);
}

static void
BATestBrowse(struct BATestCtx *ctx)
{
    struct TagItem tags[4];
    CONST_STRPTR type;
    char stepmsg[80];
    LONG rc;

    type = (ctx->browseType != NULL) ? ctx->browseType
                                     : (CONST_STRPTR)BATEST_HTTP_TYPE;

    baStrCopy(stepmsg, "BrowseServiceTypeA (", (LONG)sizeof(stepmsg));
    baStrAppend(stepmsg, (const char *)type, (LONG)sizeof(stepmsg));
    baStrAppend(stepmsg, ")", (LONG)sizeof(stepmsg));
    BATestStep(stepmsg);

    ctx->browseHook.h_Entry = (ULONG (*)())BATestBrowseHook;
    ctx->browseHook.h_SubEntry = NULL;
    ctx->browseHook.h_Data = (APTR)ctx;

    tags[0].ti_Tag = MDNS_BrowseRef;
    tags[0].ti_Data = (ULONG)&ctx->browseRef;
    tags[1].ti_Tag = TAG_END;
    tags[1].ti_Data = 0;

    rc = BrowseServiceTypeA((STRPTR)type, &ctx->browseHook, tags);
    baPrintf("[INFO] BrowseServiceTypeA(%s) -> %ld ref=%lx\n",
        type, rc, (LONG)ctx->browseRef);
    BATestCheckMDNS(ctx, "BrowseServiceTypeA", rc);

    BATestStep("BrowseServiceTypeA (meta _services._dns-sd._udp)");
    ctx->metaHook.h_Entry = (ULONG (*)())BATestMetaHook;
    ctx->metaHook.h_SubEntry = NULL;
    ctx->metaHook.h_Data = (APTR)ctx;

    tags[0].ti_Tag = MDNS_BrowseRef;
    tags[0].ti_Data = (ULONG)&ctx->metaRef;
    tags[1].ti_Tag = TAG_END;
    tags[1].ti_Data = 0;

    rc = BrowseServiceTypeA((STRPTR)MDNS_TYPE_SERVICES_DNS_SD,
        &ctx->metaHook, tags);
    baPrintf("[INFO] BrowseServiceTypeA(%s) -> %ld ref=%lx\n",
        MDNS_TYPE_SERVICES_DNS_SD, rc, (LONG)ctx->metaRef);
    if (rc == MDNS_OK) {
        BATestPass(ctx, "BrowseServiceTypeA meta");
    } else {
        baPrintf("[WARN] meta browse failed (%ld); continuing\n", rc);
    }

    BATestListen(ctx);
}

int
BATestRunAll(struct BATestCtx *ctx)
{
    BATestStep("open library");
    if (!BATestOpen(ctx)) {
        BATestFail(ctx, "OpenLibrary", 0, 1);
        return 20;
    }
    BATestPass(ctx, "OpenLibrary");

    BATestEngine(ctx);
    BATestRegisterLocal(ctx);
    BATestBrowse(ctx);

    BATestStep("shutdown");
    BATestClose(ctx);
    return (ctx->fail > 0) ? 20 : 0;
}

static void
BATestUsage(void)
{
    PutStr("Usage: ba_test [-t type] [-b seconds] [-c] [-k] [-n] [-h]\n");
    PutStr("  -t T  service type to browse (default _http._tcp)\n");
    PutStr("        e.g. -t _googlecast._tcp  -t _companion-link._tcp\n");
    PutStr("  -b N  browse listen time in seconds (default 15)\n");
    PutStr("  -c    browse until Ctrl-C (engine re-queries every 3s)\n");
    PutStr("  -k    keep test RegisterServiceA after run\n");
    PutStr("  -n    skip local RegisterServiceA\n");
    PutStr("  -h    this help\n");
}

int
main(int argc, char **argv)
{
    struct BATestCtx *ctx;
    int i;
    int rc;

    /*
     * ctx carries the captured-event ring (found[]), which is far too large
     * for the CLI stack, so it lives in AllocMem'd (cleared) memory.
     */
    ctx = (struct BATestCtx *)AllocMem((ULONG)sizeof(*ctx), MEMF_CLEAR);
    if (ctx == NULL) {
        PutStr("ba_test: out of memory\n");
        return 20;
    }
    ctx->browseSeconds = 15;

    for (i = 1; i < argc; i++) {
        if (baStrEqual(argv[i], "-k")) {
            ctx->keepRegistration = 1;
        } else if (baStrEqual(argv[i], "-c")) {
            ctx->continuousBrowse = 1;
        } else if (baStrEqual(argv[i], "-n")) {
            ctx->skipRegister = 1;
        } else if (baStrEqual(argv[i], "-b") && (i + 1) < argc) {
            i++;
            ctx->browseSeconds = (ULONG)baParseNum(argv[i]);
        } else if (baStrEqual(argv[i], "-t") && (i + 1) < argc) {
            i++;
            ctx->browseType = (CONST_STRPTR)argv[i];
        } else if (baStrEqual(argv[i], "-h") || baStrEqual(argv[i], "-?")) {
            BATestUsage();
            FreeMem(ctx, (ULONG)sizeof(*ctx));
            return 0;
        } else {
            baPrintf("Unknown option: %s\n", argv[i]);
            BATestUsage();
            FreeMem(ctx, (ULONG)sizeof(*ctx));
            return 10;
        }
    }

    BATestBanner();
    baPrintf("[INFO] browseType=%s browseSeconds=%ld continuous=%ld"
        " keepReg=%ld skipReg=%ld\n",
        (ctx->browseType != NULL) ? (char *)ctx->browseType
                                  : (char *)BATEST_HTTP_TYPE,
        (LONG)ctx->browseSeconds, (LONG)ctx->continuousBrowse,
        (LONG)ctx->keepRegistration, (LONG)ctx->skipRegister);

    rc = BATestRunAll(ctx);
    BATestSummary(ctx);
    FreeMem(ctx, (ULONG)sizeof(*ctx));
    return rc;
}
