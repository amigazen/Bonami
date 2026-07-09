/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright 2026 amigazen project
 *
 * LibInit.c - ROMTag, DataTab, L_OpenLibs for bonami.library
 */

#define __USE_SYSBASE

#include <exec/types.h>
#include <exec/libraries.h>
#include <exec/execbase.h>
#include <exec/resident.h>
#include <exec/initializers.h>

#include "private/bonami_build.h"
#include "private/bonami_debug.h"
#include "private/compiler.h"
#include "private/bonami_bases.h"
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/utility.h>
#include <proto/bsdsocket.h>
#include <libraries/bsdsocket.h>

#define EXLIBNAME "bonami"
#define EXLIBVER  " 40.1 (8.7.2026)"

const char BONAMI_LibName[] = EXLIBNAME ".library";
const char BONAMI_LibID[]   = EXLIBNAME EXLIBVER;

extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;
extern struct Library *UtilityBase;
extern struct Library *SocketBase;

/*
 * Only task-independent library bases may be opened here and shared for the
 * whole resident lifetime.  dos.library and utility.library are re-entrant and
 * safe to use from any task (including the engine's mdns.task), so opening them
 * once at InitLib time is correct.
 *
 * bsdsocket.library is DELIBERATELY NOT opened here.  A bsdsocket base is bound
 * to the task that opened it (each task keeps its own socket/errno context), so
 * a base opened in InitLib would belong to whichever arbitrary process first
 * loaded the library.  Because the library is resident, that base outlives the
 * loading process; when that process exits, bsdsocket runs its per-task cleanup
 * and tears the context down beneath us, leaving a dangling SocketBase that
 * bsdsocket's own bookkeeping then double-frees -> the allocator free-list is
 * corrupted and the machine panics with "corrupt memory list" a run or two
 * later.  The engine task instead opens (and closes) its OWN bsdsocket base in
 * its own context (see MDNSEngineMain / mdns_net.c); no other code in the
 * library performs socket calls, so the global SocketBase stays unused (NULL).
 */
ULONG __SAVE_DS__
L_OpenLibs(VOID)
{
    DOSBase = (struct DosLibrary *)OpenLibrary("dos.library", 37);
    if (DOSBase == NULL) {
        return 1;
    }

    UtilityBase = OpenLibrary("utility.library", 37);
    if (UtilityBase == NULL) {
        CloseLibrary((struct Library *)DOSBase);
        DOSBase = NULL;
        return 1;
    }

    baDbgPut("bonami: L_OpenLibs success\n");
    return 0;
}

VOID __SAVE_DS__
L_CloseLibs(VOID)
{
    if (UtilityBase != NULL) {
        CloseLibrary(UtilityBase);
        UtilityBase = NULL;
    }
    if (DOSBase != NULL) {
        CloseLibrary((struct Library *)DOSBase);
        DOSBase = NULL;
    }
}

extern struct InitTable InitTab;
extern APTR EndResident;

struct Resident ROMTag = {
    RTC_MATCHWORD,
    &ROMTag,
    &EndResident,
    RTF_AUTOINIT,
    BONAMI_LIB_VERSION,
    NT_LIBRARY,
    0,
    (APTR)BONAMI_LibName,
    (APTR)BONAMI_LibID,
    (APTR)&InitTab
};

APTR EndResident;

struct MyDataInit DataTab = {
    0xE000, 8,  NT_LIBRARY,
    0x80,   10, (ULONG)BONAMI_LibName,
    0xE000, 14, LIBF_SUMUSED | LIBF_CHANGED,
    0xE000, 20, BONAMI_LIB_VERSION,
    0xE000, 22, BONAMI_LIB_REVISION,
    0x80,   24, (ULONG)BONAMI_LibID,
    (ULONG)0
};

#ifdef __SASC
void __regargs __chkabort(void) { }
void __regargs _CXBRK(void)     { }
#endif
