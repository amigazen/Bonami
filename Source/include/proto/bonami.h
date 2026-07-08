#ifndef PROTO_BONAMI_H
#define PROTO_BONAMI_H

#ifndef EXEC_LIBRARIES_H
#include <exec/libraries.h>
#endif

#ifndef BONAMI_MDNS_H
#include <bonami/mdns.h>
#endif

#ifndef BONAMIBASE
#define BONAMIBASE BonamiBase
#endif

#ifndef __NOLIBBASE__
extern struct BonamiBase *BonamiBase;
#endif

#ifndef CLIB_BONAMI_PROTOS_H
#include <clib/bonami_protos.h>
#endif

#ifdef __SASC
#ifndef PRAGMAS_BONAMI_PRAGMAS_H
#include <pragmas/bonami_pragmas.h>
#endif
#endif

#ifdef __GNUC__
 #ifdef __PPC__
  #ifndef __CLIB_PRAGMA_LIBCALL
   #define __CLIB_PRAGMA_LIBCALL
  #endif
 #endif
#endif

#ifdef __CLIB_PRAGMA_LIBCALL
 #ifndef PRAGMAS_BONAMI_PRAGMAS_H
  #include <pragmas/bonami_pragmas.h>
 #endif
#endif

#endif /* PROTO_BONAMI_H */
