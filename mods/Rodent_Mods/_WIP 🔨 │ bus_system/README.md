# bus_system (HamsterBus v1)

Shared notepad every mod can see: named LEVEL floats (sticky notes) and
PULSE counters (doorbells). One named file-mapping, first caller creates
it. Works for bass proxies and HB+ DLLs in the same process.

## API (hambus.h, static, no logging, no stdio)
- hbus_init() -> block or NULL
- hbus_set(bus, name, float) / hbus_get(bus, name, *out)
- hbus_ring(bus, name) / hbus_poll(bus, name, &cursor) -> 1 once per ring
- hbus_count(bus, name, *out) for broker edge-forwarding

## Rules
- Broadcast = convention: ring sys.* and anyone may poll it, no route needed.
- Routes (different names) live in wiring.txt, forwarded by a broker.
- No %f in wsprintfA anywhere near this (USER32 can't print floats).
