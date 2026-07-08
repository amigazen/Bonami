# bonami.library - TODO

## Robustness

- **Bounded engine-shutdown wait.**  `MDNSEngineStopTask()` now blocks in an
  unbounded `WaitPort()` for the engine's SHUTDOWN reply (which is deliberately
  the engine's last token access, so the reply proves the token is safe to
  free).  This is correct for a healthy engine, but if the engine task ever dies
  *without* replying (e.g. an Enforcer hit), the caller would block in
  `CloseMDNSEngine`/`CloseLib` forever.  Add a `timer.device`-based safety
  timeout: `Wait()` on the reply-port signal **or** a timer signal, and if the
  timer fires first, log it and fall back to the old best-effort teardown.  Do
  NOT reintroduce the earlier `et_Running` poll loop - that timeout-based free
  is exactly what caused the intermittent "wild free".

## Front-end tools

- DONE: Amiga-flavoured mDNS front end - Nearby (browse), Handshake (resolve),
  Share (advertise) - ReadArgs templates + plain-English service-type aliases
  (SDK/Examples/nearby.c, handshake.c, share.c, ba_types.c).
- Future: localisation of the alias/description table via catalogs.

## Bonami (GUI Commodity)

Continuous network monitor — services appearing, disappearing, and changing on
the LAN — as a **GUI Commodity**, not a CLI tool.  Command name: **Bonami**.

- Commodity-style resident program (Workbench screen-bar / Exchange integration,
  hotkey or AppIcon, survives in the background).
- Live browse view: show services as they come and go; optional resolve-on-select
  for host, IP, port, and TXT (the “watch” behaviour sketched for a CLI monitor).
- Friendly presentation using the same plain-English service-type aliases as
  Nearby/Handshake/Share (`ba_types`), not raw `_proto._transport` strings.
- Optional filters (by kind, name); timestamps or subtle add/remove indicators
  when the network changes.
- Uses bonami.library + the engine-task Hook → main-loop drain pattern (no DOS
  output or library callbacks from Hooks).

CLI covers one-shot tasks (Nearby, Handshake, Share); Bonami covers ongoing
awareness of what is on the network.

## dns-sd feature gaps

The `dnssd` work-alike reports these as unsupported; each needs new library API:

- **`-P` proxy register** - register a service with an explicit host name and IP
  address instead of the engine's own host (needs a Register variant that takes
  `MDNS_HostName` / `MDNS_HostAddr`).
- **`-q` arbitrary record query** - query any name/rrtype/rrclass and stream raw
  answers (needs a generic query API + record callback).
- **`-G` address lookup** - resolve a host name to its A record (needs a
  gethostbyname-style entry point over mDNS).

## Known limitations (to refine later)

- Single interface / `INADDR_ANY` multicast join
- Simplified probe/conflict handling (announce on register)
- `PublishNIPCEntitiesA` stub — nipc registers entities via `RegisterServiceA`
- No wide-area / DNS-SD domains beyond `local`
