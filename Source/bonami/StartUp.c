/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright 2026 amigazen project
 *
 * StartUp.c - LVO trap and lifecycle for bonami.library
 */

#include <exec/types.h>
#include <exec/libraries.h>
#include <exec/execbase.h>
#include <exec/resident.h>
#include <exec/initializers.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/alib.h>

#include "private/bonami_bases.h"
#include <proto/utility.h>
#include <libraries/bonamibase.h>
#include "private/bonami_build.h"
#include "private/bonami_internal.h"
#include "private/bonami_debug.h"

extern ULONG L_OpenLibs(void);
extern void L_CloseLibs(void);

extern struct Resident ROMTag;
extern const char BONAMI_LibName[];
extern const char BONAMI_LibID[];
extern struct MyDataInit DataTab;

struct BonamiBase *BonamiBase = NULL;

struct ExecBase   *SysBase = NULL;
struct DosLibrary *DOSBase = NULL;
struct Library    *UtilityBase = NULL;
struct Library    *SocketBase = NULL;

LONG  __ASM__ __SAVE_DS__ OpenMDNSEngine(__REG__(a6, struct BonamiBase *));
void  __ASM__ __SAVE_DS__ CloseMDNSEngine(__REG__(a6, struct BonamiBase *));
LONG  __ASM__ __SAVE_DS__ RegisterServiceA(__REG__(a0, struct TagItem *),
    __REG__(a6, struct BonamiBase *));
LONG  __ASM__ __SAVE_DS__ UpdateServiceA(__REG__(a0, MDNSRegisterRef),
    __REG__(a1, struct TagItem *), __REG__(a6, struct BonamiBase *));
void  __ASM__ __SAVE_DS__ DeregisterService(__REG__(a0, MDNSRegisterRef),
    __REG__(a6, struct BonamiBase *));
LONG  __ASM__ __SAVE_DS__ BrowseServiceTypeA(__REG__(a0, STRPTR),
    __REG__(a1, struct Hook *), __REG__(a2, struct TagItem *),
    __REG__(a6, struct BonamiBase *));
void  __ASM__ __SAVE_DS__ StopBrowse(__REG__(a0, MDNSBrowseRef),
    __REG__(a6, struct BonamiBase *));
LONG  __ASM__ __SAVE_DS__ ResolveServiceA(__REG__(a0, STRPTR),
    __REG__(a1, STRPTR), __REG__(a2, struct Hook *),
    __REG__(a3, struct TagItem *), __REG__(a6, struct BonamiBase *));
void  __ASM__ __SAVE_DS__ StopResolve(__REG__(a0, MDNSResolveRef),
    __REG__(a6, struct BonamiBase *));
LONG  __ASM__ __SAVE_DS__ MakeTXTRecordA(__REG__(a0, struct TagItem *),
    __REG__(a1, APTR *), __REG__(a2, ULONG *), __REG__(a6, struct BonamiBase *));
void  __ASM__ __SAVE_DS__ FreeTXTRecord(__REG__(a0, APTR),
    __REG__(a6, struct BonamiBase *));
LONG  __ASM__ __SAVE_DS__ GetMDNSStatusA(__REG__(a0, struct TagItem *),
    __REG__(a6, struct BonamiBase *));
LONG  __ASM__ __SAVE_DS__ InquiryFromNIPCTagsA(__REG__(a0, struct Hook *),
    __REG__(d0, ULONG), __REG__(d1, ULONG), __REG__(a1, struct TagItem *),
    __REG__(a6, struct BonamiBase *));
LONG  __ASM__ __SAVE_DS__ PublishNIPCEntitiesA(__REG__(a0, struct TagItem *),
    __REG__(a6, struct BonamiBase *));
void  __ASM__ __SAVE_DS__ UnpublishNIPCEntitiesA(__REG__(a6, struct BonamiBase *));

LONG __ASM__ LibStart(void);
struct BonamiBase * __ASM__ __SAVE_DS__ InitLib(
    __REG__(a6, struct ExecBase *sysbase),
    __REG__(a0, BPTR seglist),
    __REG__(d0, struct BonamiBase *base));
struct BonamiBase * __ASM__ __SAVE_DS__ OpenLib(__REG__(a6, struct BonamiBase *));
BPTR __ASM__ __SAVE_DS__ CloseLib(__REG__(a6, struct BonamiBase *));
BPTR __ASM__ __SAVE_DS__ ExpungeLib(__REG__(a6, struct BonamiBase *));
ULONG __ASM__ ExtFuncLib(void);

APTR FuncTab[];

struct InitTable InitTab = {
    (ULONG)sizeof(struct BonamiPrivate),
    (APTR *)FuncTab,
    (APTR)&DataTab,
    (APTR)InitLib
};

APTR FuncTab[] = {
    (APTR)OpenLib,
    (APTR)CloseLib,
    (APTR)ExpungeLib,
    (APTR)ExtFuncLib,
    (APTR)OpenMDNSEngine,
    (APTR)CloseMDNSEngine,
    (APTR)RegisterServiceA,
    (APTR)UpdateServiceA,
    (APTR)DeregisterService,
    (APTR)BrowseServiceTypeA,
    (APTR)StopBrowse,
    (APTR)ResolveServiceA,
    (APTR)StopResolve,
    (APTR)MakeTXTRecordA,
    (APTR)FreeTXTRecord,
    (APTR)GetMDNSStatusA,
    (APTR)InquiryFromNIPCTagsA,
    (APTR)PublishNIPCEntitiesA,
    (APTR)UnpublishNIPCEntitiesA,
    (APTR)((LONG)-1)
};

LONG
__ASM__ LibStart(void)
{
    return -1;
}

struct BonamiBase *
__ASM__ __SAVE_DS__ InitLib(
    __REG__(a6, struct ExecBase *sysbase),
    __REG__(a0, BPTR seglist),
    __REG__(d0, struct BonamiBase *base))
{
    struct BonamiPrivate *pb;

    BonamiBase = base;
    pb = BonamiGetPrivate(base);

    pb->ba.LibNode.lib_Node.ln_Type = NT_LIBRARY;
    pb->ba.LibNode.lib_Flags = LIBF_SUMUSED | LIBF_CHANGED;
    pb->ba.LibNode.lib_Version = BONAMI_LIB_VERSION;
    pb->ba.LibNode.lib_Revision = BONAMI_LIB_REVISION;
    pb->ba.LibNode.lib_IdString = (STRPTR)BONAMI_LibID;

    SysBase = sysbase;
    pb->SegList = (ULONG)seglist;
    pb->EngineToken = NULL;
    pb->EngineOpen = FALSE;
    InitSemaphore(&pb->Lock);

    if (L_OpenLibs() != 0) {
        return (struct BonamiBase *)NULL;
    }

    baDbgPut("bonami: InitLib success\n");
    baDbgPutPtr("bonami: InitLib base=%lx\n", base);
    baDbgPutLong("bonami: InitLib negSize=%ld\n", (LONG)base->LibNode.lib_NegSize);
    return base;
}

struct BonamiBase *
__ASM__ __SAVE_DS__ OpenLib(__REG__(a6, struct BonamiBase *base))
{
    base->LibNode.lib_OpenCnt++;
    base->LibNode.lib_Flags &= ~LIBF_DELEXP;
    return base;
}

BPTR
__ASM__ __SAVE_DS__ CloseLib(__REG__(a6, struct BonamiBase *base))
{
    BPTR seg;
    struct BonamiPrivate *pb;

    base->LibNode.lib_OpenCnt--;
    if (base->LibNode.lib_OpenCnt == 0) {
        pb = BonamiGetPrivate(base);
        MDNSTokenDetach(pb);
        if (base->LibNode.lib_Flags & LIBF_DELEXP) {
            seg = ExpungeLib(base);
            return seg;
        }
    }
    return 0;
}

BPTR
__ASM__ __SAVE_DS__ ExpungeLib(__REG__(a6, struct BonamiBase *base))
{
    struct BonamiPrivate *pb;
    BPTR seg;

    pb = BonamiGetPrivate(base);

    if (base->LibNode.lib_OpenCnt != 0) {
        base->LibNode.lib_Flags |= LIBF_DELEXP;
        return 0;
    }

    MDNSTokenDetach(pb);
    L_CloseLibs();

    seg = (BPTR)pb->SegList;
    Remove(&base->LibNode);
    FreeMem((APTR)((BYTE *)base - base->LibNode.lib_NegSize),
        base->LibNode.lib_NegSize + base->LibNode.lib_PosSize);
    BonamiBase = NULL;
    return seg;
}

ULONG
__ASM__ ExtFuncLib(void)
{
    return 0;
}
