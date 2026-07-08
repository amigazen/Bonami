/*
 * ba_debug.c - console trace for bonami.library
 *
 * PutStr via library DOSBase (no Write/Flush on Output() from libcalls).
 *
 * RawDoFmt() invokes its PutChProc once per output character, passing the
 * character in D0 and the PutChData pointer in A3.  PutStr() expects a whole
 * NUL-terminated string, so it can NOT be used directly as the PutChProc
 * (doing so makes RawDoFmt hand each character byte to PutStr as if it were a
 * string pointer, which prints garbage and eventually faults on a bad
 * address).  Instead we format into a local buffer with a real per-character
 * stuffer and PutStr() the finished string once.
 */

#include <exec/types.h>
#include <exec/nodes.h>
#include <exec/tasks.h>
#include <dos/dosextens.h>
#include <proto/exec.h>
#include <proto/dos.h>

#include "private/bonami_bases.h"

/*
 * baDbg output goes through PutStr(), which uses the caller's Output() DOS
 * stream.  Only a Process has that stream (pr_COS); a bare Exec task created
 * with CreateTask() (e.g. mdns.task) does not, and calling Output() from it
 * dereferences memory beyond the Task structure and hangs/crashes on a bogus
 * file handle.  So we only trace when running in a real Process.
 */
static BOOL
baDbgCanOutput(void)
{
    struct Task *self;

    if (DOSBase == NULL) {
        return FALSE;
    }
    self = FindTask(NULL);
    if (self == NULL ||
        self->tc_Node.ln_Type != NT_PROCESS) {
        return FALSE;
    }
    return TRUE;
}

/*
 * RawDoFmt PutChProc: character arrives in D0, the running buffer pointer
 * (a UBYTE **) arrives in A3.  RawDoFmt emits the format string's terminating
 * NUL as its final character, so the buffer ends up NUL-terminated.
 */
static void __ASM__
baDbgStuff(__REG__(d0, UBYTE ch), __REG__(a3, UBYTE **pp))
{
    *(*pp)++ = ch;
}

void
baDbgOut(CONST_STRPTR s)
{
    if (s == NULL || !baDbgCanOutput()) {
        return;
    }
    PutStr(s);
}

void
baDbgOutLong(CONST_STRPTR fmt, LONG v)
{
    UBYTE buf[128];
    UBYTE *p;
    LONG val;

    if (fmt == NULL || !baDbgCanOutput()) {
        return;
    }
    val = v;
    p = buf;
    RawDoFmt((STRPTR)fmt, (APTR)&val, (VOID (*)())baDbgStuff, (APTR)&p);
    PutStr((CONST_STRPTR)buf);
}

void
baDbgOutPtr(CONST_STRPTR fmt, APTR p)
{
    UBYTE buf[128];
    UBYTE *out;
    APTR val;

    if (fmt == NULL || !baDbgCanOutput()) {
        return;
    }
    val = p;
    out = buf;
    RawDoFmt((STRPTR)fmt, (APTR)&val, (VOID (*)())baDbgStuff, (APTR)&out);
    PutStr((CONST_STRPTR)buf);
}
