# SPI Display Server — Implementation Plan

## Status

This document tracks the display server plan. Phases 0 and 1 are implemented;
Phases 2 through 6 are planned and not yet built.

It is intentionally grounded in the current codebase:

- `src/main.c` owns init (`display_init`, `lvgl_port_init`, `app_mgr_init`),
  shows the default app via the app manager, and runs the LVGL loop.
- `src/lvgl_port.c` wires LVGL to `display_present()` (direct mode, 2 full-screen
  RGB565 buffers, `LV_COLOR_FORMAT_RGB565_SWAPPED`).
- `src/display.c` / `include/sysdisp/*` provide the board/display facade,
  including backlight hardware PWM and display sleep/wake/blanking.
- `src/app_mgr.c` + `include/sysdisp/app/` implement the app registry and
  create-on-switch screen lifecycle.
- `src/apps/app_sysmon.c` is the built-in default app (system monitor).
- Target is Raspberry Pi B+ (ARMv6, 512 MB RAM) running piCore; cross-build is
  done with `zig cc` (`make zig`).

## Goals

- One long-running process (`sysdisp`) that owns the panel and LVGL.
- Support multiple screens ("apps") that can be added without rewriting the core.
- Support remote control from an external device over the network.
- Support two screen ownership modes:
  1. **Native** — layout is built in C as part of this project; network selects a screen and
     pushes data.
  2. **Protocol-driven (dynamic UI)** — network describes what to draw; the Pi
     acts as a thin screen engine/renderer.
- Be reliable on constrained hardware: no per-message redraw storms, no LVGL
  calls from the network thread, safe reconnect/default-screen behavior.

## Non-goals (for the first milestones)

- Multiple processes per app / separate LVGL instances.
- Full JSON UI protocol in the hot path.
- Touch/input handling (can be added later; protocol reserves room for it).

## Core decisions

### 1. Single process, modular internals

Run one display-server process. Layers 1 and 2 are implemented; layer 3 is
planned (Phase 2):

1. **Display/LVGL core** — existing `display_*` + `lvgl_port_*` responsibilities.
   [done]
2. **App manager** — registry of screens, active-screen lifecycle, switching.
   [done]
3. **Network service** — TCP server on a separate pthread; passes validated
   messages to the LVGL thread through a queue. [planned: Phase 2]

Rationale: on a 512 MB Pi B+ this avoids duplicate LVGL heaps/frame buffers and
framebuffer arbitration. It also keeps "add a screen" as a compile-time module
registration, which is simple to package on piCore.

All native screens are compiled into one `sysdisp` binary and registered in a
static table. No dynamic loading (`dlopen`/plugins) is planned.

### 2. App = C module, not a process

An app is a small module implementing a common interface and registered in a
static table.

Proposed interface (draft):

```c
typedef struct {
    const char *id;          /* stable id, e.g. "clock" */
    const char *name;        /* human-readable name */
    void (*create)(lv_obj_t *parent);
    void (*destroy)(void);
    void (*on_data)(const uint8_t *payload, size_t len);
} sd_app_t;
```

Notes:
- `create()` builds LVGL objects under `parent` (a screen/container owned by the
  app manager). It must not touch global screen state outside that parent.
- `destroy()` must release app-owned resources/timers and leave no dangling LVGL
  callbacks.
- `on_data()` is invoked from the LVGL thread (after queue dispatch), never from
  the network thread.
- Registry is a static `sd_app_t apps[]` + count. Build selection is link-time
  (each app compiled as its own `.c`/object and linked into the final binary).

### 3. Separate "screen" from "data"

Two screen kinds share the same manager:

- **Native screen**: C layout on the Pi. Network sends `SHOW <id>` and `DATA
  <id> <blob>`. The blob format is owned by that app module.
- **Protocol-driven screen**: a built-in `ui`/`remote` engine app. Network sends
  widget-tree/value commands; the engine renders them with LVGL.

The server core treats `DATA` payload as opaque bytes for the target app. This
keeps protocol parsing for app-specific payloads inside app modules.

### 4. Threading and synchronization

LVGL is not thread-safe. All LVGL calls happen on the LVGL/main thread.

Rules:
- Network thread: `accept/read`, frame validation, enqueue messages. No LVGL.
- Main loop: run `lv_timer_handler()`, then drain the message queue (bounded
  number per tick), then sleep until the next LVGL timer expiry (never faster
  than `LV_DEF_REFR_PERIOD`, default 33 ms). On the single-core Pi B+ a 5 ms
  poll wastes CPU and starves the network thread.
- Use **two** channels between the network thread and the LVGL thread:
  1. **Control queue** — small, high-priority, non-dropping. Carries `SHOW`,
     `RELEASE`, disconnect/keepalive events. Must never be silently lost.
  2. **Data queue** — bounded ring buffer with latest-wins / drop-oldest policy.
     Carries `DATA` telemetry. May drop under flood; UI stays responsive.
- `lv_async_call()` is the baseline wakeup mechanism from the network thread to
  the LVGL thread (not a later optimization). Queue-drain per tick remains the
  dispatch path so all LVGL calls happen on the LVGL thread.
- Batch data: do not redraw per network packet. App `on_data()` should update
  state/widgets; LVGL renders on the normal tick.

## Memory budget (Raspberry Pi B+)

Measured on a loaded Pi B+ running piCore: **427 MB usable RAM** (512 MB total
minus GPU/reserved), **55 MB used by the system**, **~372 MB free**, with a 97
MB swap file present. No other applications are planned; a small reserve is
kept for helper scripts.

Approximate steady-state budget for `sysdisp`:

| Component | Size | Notes |
|-----------|------|-------|
| LV_MEM_SIZE pool | 128 KB | LVGL built-in allocator; tunable via `lv_conf.h` |
| 2× full-screen draw buffers | ~225 KB | 240×240×2 bytes ×2, RGB565 |
| LVGL objects + fonts | ~50–150 KB | Montserrat 48 glyphs load on demand |
| Network + queues | ~16–64 KB | Bounded data queue + small control queue |
| Binary + code | ~0.5–2 MB | Static musl binary |
| **Total estimate** | **~0.7–2.5 MB** | < 1% of free RAM; ample headroom for helper scripts |

Memory is not the binding constraint on this target — SPI throughput and
single-core CPU are. Still, keep `LV_MEM_SIZE` and the queue capacities
build-tunable, avoid unbounded allocations (use `SD_FRAME_MAX_PAYLOAD`), and
monitor RSS in the soak test (Phase 4). Do not rely on swap for UI smoothness:
it lives on the SD card and is orders of magnitude slower than RAM.

## Power management (Pi B+, no extra components required)

The ST7789 controller supports software sleep and blanking entirely over SPI,
so **Phase 1 needs no hardware changes**:

- `DISPOFF` / `DISPON` — blank or un-blank the display; panel RAM is retained.
  Fast, suitable for short idle blanking.
- `SLPIN` / `SLPOUT` — enter/exit deep sleep mode; oscillator off, minimal
  panel power. Requires a ~120 ms wake-up delay after `SLPOUT`. Suitable for
  longer idle periods (for example, after the keepalive timeout returns to the
  default screen).

The backlight is controlled from software by default. Wire the panel `BLK` pin
to GPIO 13 (board pin 33, PWM1-capable) to enable backlight on/off and dimming.
Leave `BLK` tied to 3.3 V if you do not want software backlight control — in
that case set `BOARD_PIN_BACKLIGHT` to `0`.

Recommended wiring:

| Panel pin | Pi signal | GPIO | Board pin | Purpose |
|-----------|-----------|------|-----------|---------|
| BLK | GPIO 13 (PWM1) | 13 | Pin 33 | Backlight on/off + hardware PWM dimming |

`BOARD_PIN_BACKLIGHT` defaults to `13u` in `board.h`. Set it to `0` to disable
backlight control (leave BLK on 3.3 V). `BOARD_BACKLIGHT_ACTIVE_HIGH` selects
the polarity (default: high = on).

### Backlight via hardware PWM (userland, no kernel overlay)

The BCM2835 PWM peripheral is accessed directly from userspace via `/dev/mem`
— no device tree overlay, no kernel modules, no rebuild required. The code:

1. Opens `/dev/mem` and mmaps the PWM register block (`0x2020C000`)
2. Sets GPIO 13 to ALT0 (PWM1 function) via the GPIO function-select register
3. Enables the PWM clock via the clock manager (`CM_PWMCTL` / `CM_PWMDIV`),
   waiting for the busy flag to clear between writes
4. Writes `PWM_CTL`, `PWM_RNG2`, `PWM_DAT2` directly to generate the duty cycle

This requires root privileges (same as `/dev/spidev` and `/dev/gpiomem`) but
works out of the box on the Pi B+ without any boot config changes.

### Facade functions (in `include/sysdisp/display.h`)

- `display_sleep()` / `display_wake()` — SLPIN / SLPOUT + DISPON
- `display_set_power(bool on)` — DISPOFF / DISPON
- `display_backlight_set(bool on)` — hardware PWM on/off
- `display_backlight_set_brightness(uint8_t percent)` — hardware PWM duty
  cycle (0 = off, 100 = full). Zero CPU load after setup.

The backlight hardware PWM is initialized and turned on by default during
`display_init()`, and turned off during `display_shutdown()`. `gpio_pwm_init()`
fails if `/dev/mem` cannot be opened or mmapped (e.g. not running as root), in
which case `display_init()` returns -1.

Usage in the server: after the keepalive timeout or `RELEASE`, the app manager
switches to the default screen, blanks it with `display_set_power(false)` (or
`sleep()` for longer absences), and wakes/un-blanks when a new screen is shown.

Add a `display_flush` byte counter if SPI throughput needs tuning later.

## Protocol (draft)

### Transport

- TCP server (default port TBD, e.g. `7310`; configurable build/runtime option).
- Binary framing, little-endian.
- No JSON in the hot path. (A text debug command may be added later, but not
  required.)
- `signal(SIGPIPE, SIG_IGN)` so a write to a closed client socket cannot kill
  the process.

### Frame format

```
+---------+---------+---------+-------------------+
| len u32 | type u16| seq u16 | payload (len-4)  |
+---------+---------+---------+-------------------+
```

- `len` counts **whole frame including `len` itself** (4-byte minimum frame).
  Pick one convention and document it; do not leave it ambiguous.
- Maximum payload: `SD_FRAME_MAX_PAYLOAD` (default 4 KB; DATA may use a larger
  separate limit, e.g. 64 KB, defined in `net.h`). Frames above the limit are
  rejected before any allocation.
- `seq` is a client-chosen request id; server copies it into the response so the
  client can correlate replies (HTTP-like request/response over one TCP
  connection).
- Unknown/invalid `type` => server replies with `ERR` (and may close the
  connection on framing/protocol violation; decision TBD).

### Minimum message set (phase 1)

Request/response: the client sends a request, and the server replies on the same
connection. The server does not send unsolicited messages.

| Type | Direction | Purpose |
|---|---|---|
| `HELLO` | C -> S | protocol version, client name/caps |
| `HELLO_OK` / `HELLO_ERR` | S -> C | accepted version, display size, server caps / rejection |
| `LIST_APPS` | C -> S | request available native/engine screens |
| `APP_LIST` | S -> C | ids + names + capabilities |
| `SHOW` | C -> S | switch active screen (`app_id`) |
| `ACK` / `ERR` | S -> C | result for `SHOW`/`DATA`/`RELEASE` requests |
| `DATA` | C -> S | payload for target app (`app_id` + blob) |
| `PING` | C -> S | keepalive request |
| `PONG` | S -> C | keepalive reply |
| `RELEASE` | C -> S | client gives up control; show default screen |

Notes:
- `LIST_APPS` is optional for v1 because the client can be configured with known
  app ids, but the protocol allows it.
- `DATA` may use `ACK`/`ERR` per frame; for high-rate telemetry, consider a
  fire-and-forget variant or batched ack later (decision TBD).
- All server messages are replies to a client request on the same connection.

### DATA payload

`DATA` is:

```
app_id_len u8 | app_id bytes | data_len u32 | data bytes
```

(Exact encoding TBD; fixed-size id field is also acceptable.)

The server validates framing and target id, then routes bytes to the app.
Meaning of `data bytes` is app-private for native screens.

### Protocol-driven UI messages (phase 2)

Add a built-in engine app (`id="ui"` or similar) with its own payload schema:

- `UI_CLEAR`
- `UI_CREATE_WIDGET {widget_id, type, parent, props...}`
- `UI_SET_PROPS {widget_id, props...}`
- `UI_SET_TEXT / UI_SET_VALUE`
- `UI_REMOVE_WIDGET`
- `UI_COMMIT` (optional transaction boundary)

Widget types start small: `label`, `bar`, `arc`, `img` placeholder, `container`.
Values use compact binary TLV/struct encoding. This gives "external device takes
over display" without reflashing.

### Connection/liveness rules

- Accept one active controller at a time initially. A second connection while one
  is active is accepted, replied with `ERR BUSY`, and closed immediately (no
  queueing of controllers).
- Request/response model (HTTP-like over one TCP connection): server sends data
  only as a reply to a client request; it never initiates unsolicited messages.
- Socket hardening: `SO_REUSEADDR` (clean restart after TIME_WAIT),
  `TCP_NODELAY` (low latency for PING/PONG), and a per-connection read timeout
  so a stalled client cannot block the accept loop.
- Liveness is client-driven: client must send `PING` periodically and expects
  `PONG`. If no valid request is received for `N` seconds (e.g. 10 s), server
  considers the client offline, closes the connection, and falls back to the
  default screen.
- On TCP disconnect/error: stop routing DATA, release active remote-owned screen,
  show default local screen.
- `RELEASE` receives a reply, then server returns to default screen.
- Signal handler for `SIGINT`/`SIGTERM` sets a `volatile sig_atomic_t`
  termination flag only; the main loop performs the orderly shutdown
  (stop net thread, destroy app, `display_shutdown()`). LVGL and queue functions
  are never called from a signal handler.

## Code layout

Items marked **[done]** exist in the tree; items marked **[planned]** are part
of Phase 2+ and not yet implemented.

```
include/
  sysdisp/
    net.h           # server start/stop, config [planned: Phase 2]
  app/
    app.h           # sd_app_t, registry API [done]
    app_mgr.h       # init/switch/dispatch [done]
src/
  main.c            # thin entry point: init, services, run loop [done]
  lvgl_port.c       # LVGL init/flush/tick [done]
  display.c         # panel facade incl. backlight/sleep [done]
  app_mgr.c         # app registry + screen lifecycle [done]
  net_server.c      # TCP accept/read/write, framing [planned: Phase 2]
  msg_queue.c       # ring buffer for net->ui messages [planned: Phase 2]
  apps/
    app_sysmon.c    # system metrics screen (cpu, memory, disk space) [done]
    app_sysclock.c  # system date and time (hours:minutes) [done]
    app_ui_engine.c # protocol-driven renderer [planned: Phase 5]
docs/
  plan.md           # this document [done]
```

The exact filenames can change; the boundary matters more than names.

## Step-by-step plan

### Phase 0 — Baseline / guardrails (done)

Deliverables:
- Record current behavior as baseline (`build/zig/sysdisp`, sysmon screen works).
- Add/confirm a clean build target for host-side checks where possible.
- Document runtime assumptions (SPI device, thermal zone path, root access).
- Record backlight wiring state (BLK to GPIO 13 or to 3.3 V) as a deployment note.
- Add backlight software PWM and dimming test logic (100% → 10% over ~23 s).

Acceptance:
- No functional change; existing sysmon screen still works.
- Backlight defaults to on; `display_backlight_set(false)` compiles and links.
- Dimming test timer starts after 5 s, steps down by 10% every 1 s,
  reaches 10% and stops.

### Phase 1 — Refactor into display server core (done)

Deliverables:
- Extract screen creation from `main.c` into `apps/app_sysmon.c`
  (renamed from `app_temp`; it shows more than CPU temperature).
- Introduce `sd_app_t` (`include/sysdisp/app/app.h`) and `app_mgr`
  (`include/sysdisp/app/app_mgr.h`, `src/app_mgr.c`) with `init`, `show`,
  `get_active`, `dispatch_data`, and `shutdown`.
- `main.c` owns only: `display_init()`, `lvgl_port_init()`, `app_mgr_init()`,
  show default app (`sysmon`), run LVGL loop.
- Define app lifecycle rules: create-on-switch (destroy the active app's UI
  and timers before creating the new app's UI). This is the low-memory
  default for the Pi B+ and keeps no dangling LVGL callbacks across switches.
- Automatic app switching (`app_mgr_autoswitch_set`): opt-in mode that cycles
  through all registered apps in a loop with a build-tunable interval
  (`SYSDISP_AUTOSWITCH_INTERVAL_MS`, default 0 = off). Timer runs on the LVGL
  thread and wraps around to the first app after the last.

Acceptance:
- Behavior identical to today (same sysmon screen, same dimming test).
- `make` / `make check` build cleanly for all project sources.
- Switching API exists internally (even if only one app registered).
- App destroy releases timers/LVGL objects; no dangling callbacks.
- Automatic switching is off by default; enabling it cycles through all
  registered apps at the configured interval.

### Phase 2 — Network control (native mode)

Deliverables:
- `net_server` pthread: bind/listen/accept, read frames, write replies, handle
  disconnect.
- `msg_queue` for net->UI requests and UI->net replies (or a small per-request
  response path).
- Implement `HELLO/HELLO_OK`, `SHOW/ACK|ERR`, `PING/PONG`, `RELEASE/ACK`.
- Main loop drains queue and applies control messages.
- Manual test via small Python script (request/response).

Acceptance (planned: Phase 2):
- Can switch from the default sysmon screen to another registered native screen
  over TCP and receive a reply.
- Invalid frame does not crash server; server returns `ERR` or closes cleanly.
- Client disconnect/timeout (no `PING`) returns to default screen.
- Second concurrent connection is rejected with `ERR BUSY` (single active
  controller).
- Socket options verified: `SO_REUSEADDR`, `TCP_NODELAY`, `SIGPIPE` ignored.

### Phase 3 — Data channel for native screens

Deliverables:
- Implement `DATA` routing to active/target app.
- Add `on_data()` to app interface.
- Extend temp/demo app or add `clock`/`sensor` app that consumes pushed values.
- Add simple rate-limiting/batching policy (latest-wins for telemetry).

Acceptance:
- External client can update displayed values at runtime.
- Flood of DATA does not lock UI; queue has bounded memory.

### Phase 4 — Reliability and operations

Deliverables:
- Keepalive timeout (no requests/`PING` within N seconds), reconnect handling,
  single active controller policy.
- Default-screen fallback on timeout/disconnect/release: blank the panel with
  `display_set_power(false)` (or `display_sleep()` for longer absences) and
  turn the backlight off with `display_backlight_set(false)`; wake/un-blank
  when a new screen is shown.
- Structured logs (connection id, message type, drops, response status).
- Graceful shutdown path (`SIGINT`/`SIGTERM`): stop net thread, destroy app,
  `display_shutdown()`.
- Optional status app/screen for "waiting for controller" state.

Acceptance:
- Killing the client or stopping `PING`s does not wedge the display.
- Server recovers from repeated connect/disconnect cycles.
- After timeout/release, panel is blanked and backlight is off; showing a new
  screen restores both.

### Phase 5 — Protocol-driven UI engine

Deliverables:
- Add `app_ui_engine` (native module, registered like others).
- Define binary UI command schema and versioning.
- Implement minimal widget set (`container`, `label`, `bar`).
- Implement transaction/commit semantics to avoid partial redraw flicker.
- Add demo client script that builds a screen remotely.

Acceptance:
- External device can construct/update a screen without recompiling Pi app.
- Engine enforces bounds/limits (max widgets, max text len, valid ids).

### Phase 6 — piCore packaging / deployment

Deliverables:
- Makefile targets for release build (`make zig`) and packaging layout.
- `.tcz` packaging script/layout: binary, init script, optional runtime config.
- `/usr/local/etc/init.d/sysdisp` start/stop script (SysV init; piCore has no
  systemd).
- Runtime config file under `/opt/sysdisp/sysdisp.cfg` (port, SPI speed, pins)
  so overrides survive rebuilds without editing `-D` flags.
- Document `tce-load`, `onboot.lst` autostart, and `filetool.sh -b` backup:
  piCore's root filesystem is tmpfs, so anything outside `/opt` and `/home`
  is lost on reboot unless backed up.
- Document ARMv6 constraint and dependency list.

Acceptance:
- Package installs and autostarts on piCore after reboot (via `onboot.lst` +
  `filetool.sh -b`).
- Service restarts cleanly; config changes persist across reboot.

## Testing plan

### Unit/host checks (where practical)

- Frame parser/serializer tests (valid/invalid length, unknown type, truncated).
- Queue push/pop/drop behavior.
- App registry lookup/switch logic (can be tested with stub apps).

### Integration/manual tests (on Pi)

- Boot to default sysmon screen.
- `HELLO`/`LIST_APPS`/`SHOW`/`PING`/`RELEASE` request/response via Python script
  [planned: Phase 2].
- DATA update rate test (e.g. 10, 30, 100 msg/s) — confirm UI remains responsive;
  measure ACK overhead if per-frame ACK is enabled. [planned: Phase 3]
- Stop sending `PING`s / kill client / disconnect cable — default screen returns
  within timeout. [planned: Phase 4]
- Long-run soak test (hours) for memory leaks/fd leaks. [planned: Phase 4]

### Performance notes to verify

- SPI flush path is the bottleneck; avoid unnecessary full-screen redraws.
- `LV_DISPLAY_RENDER_MODE_DIRECT` is already used; keep flush contiguous when
  possible.
- Do not flush from network thread.
- If switching tears, consider draining pending flush work before `destroy()`.

## Risks and mitigations

| Risk | Impact | Mitigation |
|---|---|---|
| LVGL called from wrong thread | crashes/corruption | single LVGL thread rule; queue-only cross-thread path; `lv_async_call()` wakeup |
| DATA flood causes backlog | latency/OOM | separate bounded data queue (latest-wins) + non-dropping control queue; drop counters |
| LVGL loop polls too fast (5 ms) | CPU starvation on single-core Pi B+ | sleep until next LVGL timer expiry (≥ `LV_DEF_REFR_PERIOD`, 33 ms) |
| Client dies mid-session | stuck display | keepalive timeout + default-screen fallback |
| Write to closed socket (`SIGPIPE`) | process killed | `signal(SIGPIPE, SIG_IGN)`; check `errno == EPIPE` on write |
| Stalled client blocks `accept()` | server wedges | per-connection read timeout; non-blocking accept loop |
| Second client while active | undefined behavior | accept → `ERR BUSY` → close |
| Oversized/malicious `len` | allocation failure / crash | `SD_FRAME_MAX_PAYLOAD`; reject before allocation |
| SPI transaction overhead | low refresh rate / high CPU | coalesce flush rows into fewer larger `spi_write`; increase `ST7789_CHUNK_PIXELS` |
| App destroy leaves LVGL timer/callback | use-after-free | app lifecycle contract; destroy checklist |
| Protocol grows ad hoc | incompatibility | versioned `HELLO`, explicit caps, reserved message range |
| piCore persistence confusion | lost deploy changes | package as tcz + `/opt` config + filetool backup/onboot |
| ARMv6/toolchain mismatch | binary won't run | keep `make zig` target pinned to `arm1176jzf_s` |
| Backlight always on (BLK to 3.3 V) | wasted power when idle | `BOARD_PIN_BACKLIGHT=13` + `display_backlight_set()`; optional rewire to GPIO 13 (pin 33) |
| Panel sleep not used | panel power always on | `display_sleep()`/`display_wake()` (SLPIN/SLPOUT) and `display_set_power()` (DISPOFF/DISPON) implemented; wired into keepalive timeout fallback |

## Open questions

- Auth/TLS: likely unnecessary on trusted LAN, but should be a conscious decision.
- DATA semantics: target active app only, or allow addressing inactive apps.
- Protocol-driven UI scope: minimal widget set first, or include images/charts early?

Resolved (documented above):

- TCP port: configurable at runtime via `/opt/sysdisp/sysdisp.cfg`; default `7310`.
- Single active controller vs. multiple clients: one active controller; a second
  connection is answered `ERR BUSY` and closed.
- App lifecycle: create-on-switch (lower RAM) is the default; revisit if switch
  latency is unacceptable.
- `RELEASE`: returns to the default native screen; add a dedicated idle screen
  later if desired.
- Persistent config on piCore: `/opt/sysdisp/sysdisp.cfg`, backed up with
  `filetool.sh -b` and listed in `onboot.lst`.

## Suggested first implementation slice

The smallest useful vertical slice is:

1. Refactor `main.c` into app manager + `sysmon` app (no behavior change); pace
   the LVGL loop to ≥ 33 ms (`LV_DEF_REFR_PERIOD`). [done]
2. Add TCP server with `SO_REUSEADDR`, `TCP_NODELAY`, `SIGPIPE` ignored, and
   per-connection read timeout. [planned: Phase 2]
3. Add two queues: non-dropping control queue + bounded latest-wins data queue;
   use `lv_async_call()` as the network→LVGL wakeup. [planned: Phase 2]
4. Implement `HELLO/HELLO_OK`, `SHOW/ACK|ERR`, `RELEASE/ACK`, `PING/PONG`.
   [planned: Phase 2]
5. Add one more native app (`clock`) to prove switching. [planned]

This delivers remote screen ownership/control early, then `DATA` and the dynamic
UI engine can be layered on without changing the core.
