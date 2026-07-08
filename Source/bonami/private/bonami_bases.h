/*
 * bonami_bases.h - global bases for #pragma libcall
 */

#ifndef BONAMI_PRIVATE_BONAMI_BASES_H
#define BONAMI_PRIVATE_BONAMI_BASES_H

#include <exec/types.h>
#include <exec/libraries.h>
#include <exec/execbase.h>
#include <dos/dosextens.h>

extern struct BonamiBase *BonamiBase;
extern struct ExecBase *SysBase;
extern struct DosLibrary *DOSBase;
extern struct Library *UtilityBase;
extern struct Library *SocketBase;

#endif /* BONAMI_PRIVATE_BONAMI_BASES_H */
