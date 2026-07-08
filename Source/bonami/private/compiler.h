/*
 * compiler.h - SAS/C and NDK compatibility (not installed)
 */

#ifndef BONAMI_PRIVATE_COMPILER_H
#define BONAMI_PRIVATE_COMPILER_H

#include <exec/types.h>
#include <clib/compiler-specific.h>

#ifndef BONAMI_INITTABLE_DEFINED
#define BONAMI_INITTABLE_DEFINED 1
struct InitTable
{
    ULONG it_LibSize;
    APTR *it_FuncTable;
    APTR  it_DataTable;
    APTR  it_InitFunc;
};
#endif

struct MyDataInit
{
    ULONG md_Init[19];
};

#endif /* BONAMI_PRIVATE_COMPILER_H */
