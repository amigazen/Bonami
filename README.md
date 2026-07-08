# Bonami

Bonami multicast DNS and DNS Service Discovery (mDNS/DNS-SD) for classic Amiga, bringing Apple Bonjour-style service advertisement and browsing to the platform for the first time.

## [amigazen project](http://www.amigazen.com)

*A web, suddenly*

*Forty years meditation*

*Minds awaken, free*

**amigazen project** is using modern software development tools and methods to update and rerelease classic Amiga open source software. Projects include a new AWeb, a new Amiga Python 2, and the ToolKit project - a universal SDK for Amiga.

Key to the amigazen project approach is ensuring every project can be built with the same common set of development tools and configurations, so the ToolKit project was created to provide a standard configuration for Amiga development. All *amigazen project* releases will be guaranteed to build against the ToolKit standard so that anyone can download and begin contributing straightaway without having to tailor the toolchain for their own setup.

This software is redistributed on terms described in the documentation, particularly the file [LICENSE.md](LICENSE.md).

The amigazen project philosophy is based on openness:

*Open* to anyone and everyone - *Open* source and free for all - *Open* your mind and create!

PRs for all projects are gratefully received at [GitHub](https://github.com/amigazen/). While the focus now is on classic 68k software, it is intended that all amigazen project releases can be ported to other Amiga-like systems including AROS and MorphOS where feasible.

## About Bonami

Bonami implements **RFC 6762 (mDNS)** and **RFC 6763 (DNS-SD)** on classic Amiga using **bsdsocket.library**. The public API lives in **`<bonami/mdns.h>`** and follows Bonjour / Avahi semantics (`RegisterServiceA`, `BrowseServiceTypeA`, `ResolveServiceA`, …) with Amiga conventions: **TagItem** lists, **Hook** callbacks, and a shared resident library.

The library file is **`bonami.library`**; the library base is **`BonamiBase`**. API vocabulary uses **mDNS** / **DNS-SD** names in headers however, for familiarity for developers used to mDNS on other platforms

A single background engine task, **`mdns.task`**, handles UDP multicast, record caching, and hook delivery. All clients attach to a shared **NamedObject** token (named `Envoy.mdns`) so only one engine runs system-wide. The engine opens its own bsdsocket base and socket in its own task context — sockets belong to the task that created them.

**Bonami is discovery only.** It advertises and resolves services on the `.local` domain. Your application still owns the data plane: after resolve, connect with ordinary **bsdsocket** `connect()` to the host and port from the SRV record. 

## DNS-SD API

| Function | Purpose |
|----------|---------|
| `OpenMDNSEngine` / `CloseMDNSEngine` | Attach to or detach from the shared `mdns.task` engine |
| `RegisterServiceA` | Advertise a service (PTR + SRV + TXT + A on `.local`) |
| `DeregisterService` | Withdraw an advertisement |
| `UpdateServiceA` | Change an existing registration *(stub — use deregister + register)* |
| `BrowseServiceTypeA` | Browse a service type; hook receives `MEVENT_ADD` / `MEVENT_REMOVE` |
| `StopBrowse` | End a browse session |
| `ResolveServiceA` | Look up one instance to host, port, TXT, and IPv4 |
| `StopResolve` | Reserved *(currently a no-op)* |
| `MakeTXTRecordA` / `FreeTXTRecord` | TXT record helpers |
| `GetMDNSStatusA` | Engine packet and browse diagnostics |
| `InquiryFromNIPCTagsA` | Envoy / nipc.library inquiry bridge |
| `PublishNIPCEntitiesA` / `UnpublishNIPCEntitiesA` | Envoy entity publish *(partial stubs)* |

## Standards and interoperability

Bonami speaks the same multicast protocol as **macOS Bonjour**, **Avahi**, and **Windows mDNS**:

| Standard | Support | Notes |
|----------|---------|-------|
| **RFC 6762** (mDNS) | ✅ | Multicast UDP, `.local` names, legacy unicast queries (QU bit) |
| **DNS-SD browse** (PTR) | ✅ | Per-type instance enumeration |
| **DNS-SD resolve** (SRV/TXT/A) | ✅ | Host, port, TXT; cache-first resolve with client polling |
| **Meta browse** (`_services._dns-sd._udp`) | ✅ | Discover which service types exist on the LAN |
| **Service registration** | ✅ | PTR + SRV + TXT + A announcements |
| **Wide-area / unicast DNS** | ❌ | `.local` multicast only |
| **IPv6 (AAAA)** | ❌ | IPv4 A records only |
| **DNS-SD proxy register (`-P`)** | ❌ | Planned; needs explicit host/IP API |
| **Arbitrary record query (`-q`)** | ❌ | Not exposed yet |

## Command-line tools

Build from `SDK/Examples` after installing the library. Friendly tools use **ReadArgs** and plain-English type aliases (`web` instead of `_http._tcp`).

| Tool | What it does |
|------|----------------|
| **Nearby** | Browse the LAN — list service kinds or instances |
| **Handshake** | Resolve one named service to host, IP, port, and TXT |
| **Share** | Advertise a service from this Amiga |
| **dnssd** | Developer-oriented `dns-sd(1)` work-alike (`-B`, `-L`, `-R`, `-E`, `-Z`, `-V`) |
| **service_browser** | Continuous LAN scan (`_services._dns-sd._udp` + per-type browse) |
| **mdns_status** | Engine diagnostics via `GetMDNSStatusA` |
| **register_envoy_nipc** / **browse_envoy_nipc** | Envoy NIPC register and browse examples |

**Nearby** — see what's on the network:

```text
Nearby                 ; list service kinds present
Nearby web PORTS       ; web servers with host and port
Nearby ALL RAW         ; kinds with underlying DNS-SD type strings
```

**Handshake** — connect to one service:

```text
Handshake AmigaTest web
Handshake "mac_bonjour_1" companion TIME 45
```

**Share** — advertise from this Amiga:

```text
Share AmigaShare web 9876 path=/test version=1
```

**dnssd** — developer diagnostics:

```text
dnssd -B _http._tcp
dnssd -B _services._dns-sd._udp
dnssd -L AmigaTest _http._tcp local
dnssd -R AmigaShare _http._tcp . 80 path=/ vers=1
```

Typical application flow:

1. `OpenLibrary("bonami.library", 40)`
2. `OpenMDNSEngine()`
3. `RegisterServiceA` / `BrowseServiceTypeA` / `ResolveServiceA`
4. `CloseMDNSEngine()`, `CloseLibrary()`

Example: advertise in one shell, browse in another:

```text
Share AmigaTest web 9876
Nearby web PORTS
Handshake AmigaTest web
```

## Frequently Asked Questions

### What is Bonami for?

Bonami lets Amiga programs **find** and **advertise** network services the same way Macs and Linux boxes use Bonjour — printers, file shares, web servers, SSH hosts, Envoy NIPC entities, and any other DNS-SD service type. It does not replace TCP/IP or implement those protocols; it only handles discovery.

### Can I use Bonami from C without the SDK examples?

Yes. Include `<proto/bonami.h>` and `<bonami/mdns.h>`, open the library, call `OpenMDNSEngine()`, and use the TagItem API. Follow the hook rules above. The examples are reference implementations, not a required framework.

### Can I contribute?

Yes. Code, testing, documentation, and example programs are welcome. Open a PR at [GitHub](https://github.com/amigazen/).

## Contact

- At GitHub [https://github.com/amigazen/](https://github.com/amigazen/bonami)
- On the web at [http://www.amigazen.com/](http://www.amigazen.com/toolkit/)
- Or email at toolkit@amigazen.com

## Acknowledgements

*Amiga* is a trademark of **Amiga Inc**.