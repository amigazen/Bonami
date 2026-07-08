#ifndef PRAGMAS_BONAMI_PRAGMAS_H
#define PRAGMAS_BONAMI_PRAGMAS_H

/*
 * LVO offsets for bonami.library (bias 30).
 *
 * The four standard vectors occupy FuncTab[0..3] (LibOpen/LibClose/
 * LibExpunge/LibReserved at -6/-12/-18/-24). The first public function is
 * therefore FuncTab[4] at -30 (0x1E), exactly like dos.library Open().
 *
 * Physical offset = 6 * (FuncTabIndex + 1)
 *   OpenMDNSEngine   FuncTab[4]  -> 0x1E
 *   GetMDNSStatusA   FuncTab[15] -> 0x60
 *
 * Must match SDK/SFD/bonami_lib.sfd, StartUp.c FuncTab[] and the generated
 * SDK/Include_h/pragmas/bonami_pragmas.h.
 */

#define BONAMI_LVO_TAG "bonami-lvo-1e-v4"

#pragma libcall BonamiBase OpenMDNSEngine 1e 00
#pragma libcall BonamiBase CloseMDNSEngine 24 00
#pragma libcall BonamiBase RegisterServiceA 2a 801
#pragma libcall BonamiBase UpdateServiceA 30 9802
#pragma libcall BonamiBase DeregisterService 36 801
#pragma libcall BonamiBase BrowseServiceTypeA 3c a9803
#pragma libcall BonamiBase StopBrowse 42 801
#pragma libcall BonamiBase ResolveServiceA 48 ba9804
#pragma libcall BonamiBase StopResolve 4e 801
#pragma libcall BonamiBase MakeTXTRecordA 54 a9803
#pragma libcall BonamiBase FreeTXTRecord 5a 801
#pragma libcall BonamiBase GetMDNSStatusA 60 801
#pragma libcall BonamiBase InquiryFromNIPCTagsA 66 910804
#pragma libcall BonamiBase PublishNIPCEntitiesA 6c 801
#pragma libcall BonamiBase UnpublishNIPCEntitiesA 72 00

#endif /* PRAGMAS_BONAMI_PRAGMAS_H */
