# Readiness — What Is Done and What Is Next

Short status of the project, modeled on release notes plus a progress
checklist against [`docs/plan.md`](docs/plan.md).

## Current status

**Phase 0, Phase 1 and Phase 2 are complete.** The project is a working display
server: one long-running `sysdisp` process owns the ST7789 panel and LVGL,
shows the built-in `sysmon` app by default, and exposes a TCP control server
(default port 7310) for remote screen switching from another device on the LAN.

**Not yet implemented:** Phase 3 (data channel), Phase 4 (keepalive/reliability),
Phase 5 (protocol-driven UI engine), Phase 6 (piCore packaging).

## Release notes — short history

### ✅ Phase 0 — Baseline / guardrails

- ST7789 SPI display initialization over `spidev` with configurable reset/DC
  pins (`include/sysdisp/board.h`, `src/st7789.c`).
- LVGL v9 integration ported to the panel (`src/lvgl_port.c`,
  `include/lvglport/lvglport.h`, root `lv_conf.h`).
- `LV_COLOR_FORMAT_RGB565_SWAPPED` with `LV_DISPLAY_RENDER_MODE_DIRECT` and
  two full-screen draw buffers.
- CPU temperature screen reading `/sys/class/thermal/thermal_zone0/temp`.
- Cross-compilation from Arch Linux to Pi B+/piCore via `zig cc`
  (`make zig`, static ARMv6 `arm1176jzf_s` binary).
- Warning-clean C11 build (`-Wall -Wextra -Wpedantic -Wshadow
  -Wstrict-prototypes -Wformat=2`), dependency tracking (`-MMD -MP`).
- Makefile targets: `make`, `debug`, `check`, `run`, `install`,
  `uninstall`, `format`, `clean`, `distclean`, `zig`, `help`.
- `make clean` keeps the LVGL object cache so only project sources rebuild;
  `make distclean` removes everything (use sparingly — LVGL rebuild is slow on
  a Pi B+).

### ✅ Phase 1 — Refactor into display server core

- **App manager** (`src/app_mgr.c`, `include/sysdisp/app/app_mgr.h`,
  `include/sysdisp/app/app.h`): static registry of native apps,
  create-on-switch screen lifecycle. Before each app's `create()`, the active
  LVGL screen is cleaned (`lv_obj_clean`) so the previous app's display data
  is not left on screen; each app renders its full UI fresh on switch.
  `init`/`show`/`get_active`/`dispatch_data`/`shutdown`.
- **`sysmon` app** (`src/apps/app_sysmon.c`, renamed from `app_temp`): system
  monitor screen showing CPU temperature, CPU load, memory usage, and disk
  usage, each on its own colored line, plus a calendar date page; stats
  refresh every 10 seconds and cycle through the 5 pages.
- **`calendar` app** (`src/apps/app_calendar.c`): full-screen LVGL calendar
  showing the current month. No time display; purely a calendar view.
- **`space` app** (`src/apps/app_space.c`): image slideshow on a dark
  background. Shows a centered image and cycles through all 15 planet/space
  images (mercury, sun, mars, earth, asteroid, jupiter, venus, supernova,
  neptune, blackhole, thanatos, pluto, saturn, uranus, moon) every
  5 seconds using the `lv_image_dsc_t` descriptors from `src/icons/`.
  Registered as `space` for remote `SHOW` switching.
- **Backlight hardware PWM** (`src/gpio.c`, `include/sysdisp/gpio.h`,
  `src/display.c`): PWM1 channel on GPIO 13 (board pin 33) driven via `/dev/mem`
  — no device-tree overlay or kernel module; zero CPU load for dimming.
  Initialized on `display_init()`, turned off on `display_shutdown()`.
- **Display power management** (`src/st7789.c`, `src/display.c`):
  `display_sleep()`/`display_wake()` (SLPIN/SLPOUT) and
  `display_set_power()` (DISPOFF/DISPON) for blanking without sleeping.
- `main.c` reduced to a thin entry point: `display_init()` →
  `lvgl_port_init()` → `app_mgr_init()` → show default app (`sysmon`) → LVGL
  timer loop paced at 33 ms (`LV_DEF_REFR_PERIOD`).

### ✅ Post-Phase-1 polish

- Removed unneeded log spam (`140a3f9`).
- Show all digits for temperature (`d10b8c5`); styled CPU label (`7e76c13`).
- Fixed PWM clock-manager control and mark:space mode (`67585d1`, `bbcb915`).
- Use `/dev/mem` for PWM I/O (`d98f9e1`); fixed PWM init ordering (`16738a2`).
- Backlight dimming test (`2285ced`).
- AGENTS.md coding guidelines added (`d9e3411`).
- Plan renamed `docs/implementation-plan.md` → `docs/plan.md` and updated
  (`10a370a`, `d1f30e7`).
- README updated to match the current codebase (`3916193`).

### ✅ Phase 2 — Network control

- **Network service** (`src/net_server.c`, `include/sysdisp/net.h`,
  `src/msg_queue.c`, `include/sysdisp/msg_queue.h`): TCP control server running
  on a separate pthread; one active controller at a time; additional
  connections are answered `ERR BUSY` and closed. Binary, little-endian,
  request/response framing over one TCP connection:
  `HELLO/HELLO_OK`, `SHOW/ACK|ERR`, `PING/PONG`, `RELEASE/ACK`. Socket options
  `SO_REUSEADDR`, `TCP_NODELAY`, `SIGPIPE` ignored via `MSG_NOSIGNAL`;
  per-connection read timeout so a stalled client cannot block the accept loop.
- **Message queue** (`src/msg_queue.c`): bounded ring buffer for net→LVGL
  control messages; non-dropping control queue (blocks when full so control
  messages are never silently lost); `lv_async_call()` wakes the LVGL thread
  so all LVGL calls happen on the LVGL thread, never the network thread.
- **`main.c`**: starts the network server, drains net→LVGL control messages in
  the LVGL loop, and handles `SIGINT`/`SIGTERM` for orderly shutdown.
- **Manual test** (`tests/test_net_client.py`): Python request/response test
  client that performs HELLO handshake, SHOW to a registered app, PING/PONG,
  SHOW to an unknown app (expects `ERR`), invalid-frame handling, RELEASE, and
  the single-active-controller (BUSY) policy.

## Progress against `docs/plan.md`

| Phase | Block | Status | Notes |
|-------|-------|--------|-------|
| 0 | Baseline / guardrails | **done, tested** | Clean `make`/`make zig` builds; sysmon screen runs. |
| 1 | App manager + sysmon app | **done, tested** | `sd_app_t` interface, create-on-switch lifecycle, no dangling callbacks. |
| 1 | Image slideshow app (`space`) | **done** | `app_space.c`, cycles 15 space images every 5 s on dark background. |
| 1 | Backlight hardware PWM | **done, tested** | GPIO 13 / pin 33 via `/dev/mem`; on/off and brightness. |
| 1 | Display sleep/wake + blanking | **done, tested** | SLPIN/SLPOUT, DISPOFF/DISPON implemented in facade. |
| 2 | Network/TCP control (`net_server.c`, `msg_queue.c`) | **done, tested** | TCP server on pthread; HELLO/SHOW/PING/RELEASE protocol; single active controller; Python test client in tests/. |
| 3 | DATA channel (`on_data`, rate limiting) | **planned** | `on_data` exists on `sd_app_t` but is unused/reserved. |
| 4 | Keepalive timeout, default-screen fallback, graceful shutdown | **planned** | |
| 5 | Protocol-driven UI engine (`app_ui_engine.c`) | **planned** | |
| 6 | piCore packaging (`.tcz`, init script, `/opt/sysdisp/sysdisp.cfg`) | **planned** | |

## What "done" means here

- Code compiles cleanly with `make` and `make check` (`-Werror`).
- The default `sysmon` app runs and refreshes stats every 10 s, cycling
  through 5 pages (CPU temp, CPU load, MEM, DISK, calendar date).
- Backlight PWM and display sleep/wake/blanking compile and link (they are
  exercised at runtime on the target Pi; no host CI runs them).
- App switch destroy/create releases LVGL timers and objects so no dangling
  callbacks remain.

## What is NOT ready (do not claim as implemented)

- No keepalive timeout, no graceful `SIGINT`/`SIGTERM` shutdown beyond the
  basic signal handler added in Phase 2.
- By design, a client disconnect does **not** return the panel to the default
  app; the last activated app keeps running. An explicit `RELEASE` from a
  client still returns to the default screen. Default-screen fallback on
  keepalive timeout is part of Phase 4 (planned).
- `on_data()` is declared but not used — no DATA routing yet (Phase 3).
- No `.tcz` package, no init script, no runtime config file.
