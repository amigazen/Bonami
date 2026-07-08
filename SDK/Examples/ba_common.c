/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright 2026 amigazen project
 *
 * ba_common.c - open bonami.library, shared engine, and native helpers for the
 * SDK examples.  Uses AmigaOS calls only (no C library): dos.library PutStr for
 * output, exec.library RawDoFmt for formatting, CopyMem/Forbid for the event
 * ring, and AllocMem/FreeMem for storage.
 */

#include <exec/types.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <clib/compiler-specific.h>

#include <libraries/bonamibase.h>
#include <proto/bonami.h>

#include "ba_common.h"

struct BonamiBase *BonamiBase = NULL;

/*------------------------------------------------------------------------*/
/* Library / engine lifecycle */

int
BAAppOpen(void)
{
    BonamiBase = (struct BonamiBase *)OpenLibrary(BONAMINAME, BONAMI_LIB_VERSION);
    if (BonamiBase == NULL) {
        return 0;
    }
    return 1;
}

void
BAAppClose(void)
{
    if (BonamiBase != NULL) {
        CloseMDNSEngine();
        CloseLibrary((struct Library *)BonamiBase);
        BonamiBase = NULL;
    }
}

LONG
BAAppOpenEngine(void)
{
    if (BonamiBase == NULL) {
        return MDNSERR_BADPARAM;
    }
    return OpenMDNSEngine();
}

/*------------------------------------------------------------------------*/
/* Native formatted output: RawDoFmt() into a buffer, then PutStr(). */

/*
 * RawDoFmt PutChProc: the character arrives in D0 and the running buffer
 * pointer (a UBYTE **) in A3.  RawDoFmt emits the format's terminating NUL as
 * its last character, so the buffer ends up NUL-terminated.
 */
static void __ASM__
baPutCh(__REG__(d0, UBYTE ch), __REG__(a3, UBYTE **pp))
{
    *(*pp)++ = ch;
}

/*
 * Stack-argument formatter.  With __STDARGS__ the arguments are pushed
 * contiguously on the stack, so (&fmt) + 1 is a valid RawDoFmt data stream.
 * Uses RawDoFmt format codes: %ld/%lu/%lx (32-bit), %s.
 */
void __STDARGS__
BAPrintf(CONST_STRPTR fmt, ...)
{
    UBYTE buf[512];
    UBYTE *p;

    p = buf;
    RawDoFmt((STRPTR)fmt, (APTR)((&fmt) + 1), (void (*)())baPutCh, (APTR)&p);
    PutStr((CONST_STRPTR)buf);
}

void
BAAppPrintMDNSError(CONST_STRPTR where, LONG code)
{
    BAPrintf("%s: MDNS error %ld\n", where, code);
}

void
BAPrintInstance(CONST_STRPTR action, struct MDNSServiceInstance *si)
{
    char txt[MDNS_MAX_TXT + 1];
    const char *host;
    LONG tlen;

    if (si == NULL) {
        return;
    }

    host = (si->si_HostName[0] != '\0') ? si->si_HostName : (const char *)"?";

    BAPrintf("%-7s %-28s %-22s %-18s %5ld  ",
        action, si->si_Name, si->si_Type, host, (LONG)si->si_Port);

    if (si->si_HostAddr != 0) {
        BAPrintf("[%ld.%ld.%ld.%ld] ",
            (LONG)((si->si_HostAddr >> 24) & 0xff),
            (LONG)((si->si_HostAddr >> 16) & 0xff),
            (LONG)((si->si_HostAddr >> 8) & 0xff),
            (LONG)(si->si_HostAddr & 0xff));
    }

    if (si->si_TXTLength > 0) {
        tlen = (LONG)si->si_TXTLength;
        if (tlen > MDNS_MAX_TXT) {
            tlen = MDNS_MAX_TXT;
        }
        CopyMem((APTR)si->si_TXT, (APTR)txt, (ULONG)tlen);
        txt[tlen] = '\0';
        BAPrintf("%s", txt);
    }
    BAPrintf("\n");
}

/*------------------------------------------------------------------------*/
/* Native string helpers (no string.h) */

LONG
BAStrLen(const char *s)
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

void
BAStrCopy(char *d, const char *s, LONG max)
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

void
BAStrAppend(char *d, const char *s, LONG max)
{
    LONG len;

    len = BAStrLen(d);
    if (len < max) {
        BAStrCopy(d + len, s, max - len);
    }
}

BOOL
BAStrEqual(const char *a, const char *b)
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

LONG
BAParseNum(const char *s)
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
/* Event capture ring */

struct BARing *
BARingAlloc(void)
{
    return (struct BARing *)AllocMem((ULONG)sizeof(struct BARing), MEMF_CLEAR);
}

void
BARingFree(struct BARing *ring)
{
    if (ring != NULL) {
        FreeMem(ring, (ULONG)sizeof(struct BARing));
    }
}

/*
 * Producer side, called from the engine-task Hook.  Forbid() serialises the
 * single-slot advance against the client's BARingPop().  A full ring drops the
 * newest event rather than block the engine.
 */
void
BARingPush(struct BARing *ring, ULONG kind, struct MDNSServiceInstance *si)
{
    LONG next;

    if (ring == NULL || si == NULL) {
        return;
    }
    Forbid();
    next = ring->r_Head + 1;
    if (next >= BA_RING_SIZE) {
        next = 0;
    }
    if (next != ring->r_Tail) {
        ring->r_Events[ring->r_Head].ev_Kind = kind;
        CopyMem((APTR)si, (APTR)&ring->r_Events[ring->r_Head].ev_Inst,
            (ULONG)sizeof(*si));
        ring->r_Head = next;
    }
    Permit();
}

/*
 * Consumer side, called from the client main loop.  Returns 1 and fills *out
 * when an event was available, else 0.
 */
int
BARingPop(struct BARing *ring, struct BAEvent *out)
{
    int got;

    got = 0;
    if (ring == NULL || out == NULL) {
        return 0;
    }
    Forbid();
    if (ring->r_Tail != ring->r_Head) {
        CopyMem((APTR)&ring->r_Events[ring->r_Tail], (APTR)out,
            (ULONG)sizeof(*out));
        ring->r_Tail = ring->r_Tail + 1;
        if (ring->r_Tail >= BA_RING_SIZE) {
            ring->r_Tail = 0;
        }
        got = 1;
    }
    Permit();
    return got;
}
