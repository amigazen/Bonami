#ifndef CLIB_BONAMI_PROTOS_H
#define CLIB_BONAMI_PROTOS_H

#ifndef BONAMI_MDNS_H
#include <bonami/mdns.h>
#endif

#ifndef BONAMI_NIPC_H
#include <bonami/nipc.h>
#endif

LONG OpenMDNSEngine(void);
void CloseMDNSEngine(void);
LONG RegisterServiceA(struct TagItem *tags);
LONG UpdateServiceA(MDNSRegisterRef ref, struct TagItem *tags);
void DeregisterService(MDNSRegisterRef ref);
LONG BrowseServiceTypeA(STRPTR type, struct Hook *hook, struct TagItem *tags);
void StopBrowse(MDNSBrowseRef ref);
LONG ResolveServiceA(STRPTR name, STRPTR type, struct Hook *hook,
    struct TagItem *tags);
void StopResolve(MDNSResolveRef ref);
LONG MakeTXTRecordA(struct TagItem *tags, APTR *record, ULONG *recordLen);
void FreeTXTRecord(APTR record);
LONG GetMDNSStatusA(struct TagItem *tags);
LONG RegisterService(STRPTR name, STRPTR type, UWORD port, STRPTR txt);
LONG BrowseServiceType(STRPTR type, struct Hook *hook);
LONG ResolveService(STRPTR name, STRPTR type, struct Hook *hook);
LONG InquiryFromNIPCTagsA(struct Hook *hook, ULONG maxTime,
    ULONG maxResponses, struct TagItem *tags);
LONG PublishNIPCEntitiesA(struct TagItem *tags);
void UnpublishNIPCEntitiesA(void);

#endif /* CLIB_BONAMI_PROTOS_H */
