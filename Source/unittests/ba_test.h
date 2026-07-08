/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright 2026 amigazen project
 *
 * ba_test.h - bonami.library console test harness helpers
 */

#ifndef BONAMI_BA_TEST_H
#define BONAMI_BA_TEST_H

#include <exec/types.h>
#include <utility/hooks.h>
#include <libraries/bonamibase.h>
#include <bonami/mdns.h>

#define BATEST_SERVICE_NAME  "BonAmiTest"
#define BATEST_SERVICE_TYPE  "_bonami-test._tcp"
#define BATEST_SERVICE_PORT  9876
#define BATEST_HTTP_TYPE     "_http._tcp"

#define BATEST_MAX_FOUND     64

#define BATEST_KIND_INSTANCE 0
#define BATEST_KIND_TYPE     1
#define BATEST_KIND_REMOVE   2

/*
 * A single captured browse event.  Browse/meta Hooks are invoked in the
 * mdns.task (a bare Exec task with no Process), so they MUST NOT perform DOS
 * or stdio calls; they only copy the event here.  The client task's main loop
 * drains and prints these (via native dos.library output) where it is legal.
 */
struct BATestFound
{
    ULONG                      bf_Kind;     /* BATEST_KIND_* */
    struct MDNSServiceInstance bf_Inst;
};

struct BATestCtx
{
    struct BonamiBase *base;
    MDNSRegisterRef    regRef;
    MDNSBrowseRef      browseRef;
    MDNSBrowseRef      metaRef;
    struct Hook        browseHook;
    struct Hook        metaHook;
    CONST_STRPTR       browseType;      /* -t type, NULL => BATEST_HTTP_TYPE */
    ULONG              browseSeconds;
    int                continuousBrowse;
    int                keepRegistration;
    int                skipRegister;
    int                pass;
    int                fail;
    int                hookAdds;
    int                hookRemoves;
    int                metaTypes;
    struct BATestFound found[BATEST_MAX_FOUND];
    volatile int       foundCount;      /* written by hook (engine task) */
    int                printedCount;    /* read/advanced by client task */
};

void BATestBanner(void);
void BATestInfo(CONST_STRPTR msg);
void BATestStep(CONST_STRPTR msg);
void BATestPass(struct BATestCtx *ctx, CONST_STRPTR name);
void BATestFail(struct BATestCtx *ctx, CONST_STRPTR name, LONG got, LONG want);
void BATestCheck(struct BATestCtx *ctx, CONST_STRPTR name, LONG got, LONG want);
void BATestCheckMDNS(struct BATestCtx *ctx, CONST_STRPTR name, LONG rc);
void BATestSummary(struct BATestCtx *ctx);
void BATestPrintInstance(CONST_STRPTR label, struct MDNSServiceInstance *si);

int  BATestOpen(struct BATestCtx *ctx);
void BATestClose(struct BATestCtx *ctx);
int  BATestRunAll(struct BATestCtx *ctx);

#endif /* BONAMI_BA_TEST_H */
