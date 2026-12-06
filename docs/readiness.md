# Readiness — What Is Done and What Is Next

Short status of the project, modeled on release notes plus a progress
checklist against [`docs/plan.md`](docs/plan.md).

## Current status

**Phase 0 and Phase 1 are complete.** The project is a working display server:
one long-running `sysdisp` process owns the ST7789 panel and LVGL, and shows
the built-in `sysmon` app (system monitor) by default.

**Not yet implemented:** Phase 2 (network/TCP control), Phase 3 (data channel),
Phase 4 (keepalive/reliability), Phase 5 (protocol-driven UI engine), Phase 6
(piCore packaging).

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
  usage, each on its own colored line; stats refresh every 5 seconds.
- **`sysclock` app** (`src/apps/app_sysclock.c`): system clock showing local
  time in HH:MM format on a dark background, updated every second via
  `localtime()`/`strftime()`.
- **Automatic app switching** (`src/app_mgr.c`, `include/sysdisp/app/app_mgr.h`):
  opt-in mode that cycles through all registered apps in a loop with a
  configurable interval (default 60 s). Disabled by default; enable at build
  time with
  `make EXTRA_CPPFLAGS="-DSYSDISP_AUTOSWITCH_INTERVAL_MS=60000"`. The timer
  runs on the LVGL thread and wraps around to the first app after the last.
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

## Progress against `docs/plan.md`

| Phase | Block | Status | Notes |
|-------|-------|--------|-------|
| 0 | Baseline / guardrails | **done, tested** | Clean `make`/`make zig` builds; sysmon screen runs. |
| 1 | App manager + sysmon app | **done, tested** | `sd_app_t` interface, create-on-switch lifecycle, no dangling callbacks. |
| 1 | Backlight hardware PWM | **done, tested** | GPIO 13 / pin 33 via `/dev/mem`; on/off and brightness. |
| 1 | Display sleep/wake + blanking | **done, tested** | SLPIN/SLPOUT, DISPOFF/DISPON implemented in facade. |
| 2 | Network/TCP control (`net_server.c`, `msg_queue.c`) | **planned** | Not implemented yet — no TCP server in tree. |
| 3 | DATA channel (`on_data`, rate limiting) | **planned** | `on_data` exists on `sd_app_t` but is unused/reserved. |
| 4 | Keepalive timeout, default-screen fallback, graceful shutdown | **planned** | |
| 5 | Protocol-driven UI engine (`app_ui_engine.c`) | **planned** | |
| 6 | piCore packaging (`.tcz`, init script, `/opt/sysdisp/sysdisp.cfg`) | **planned** | |

## What "done" means here

- Code compiles cleanly with `make` and `make check` (`-Werror`).
- The default `sysmon` app runs and refreshes stats every 5 s.
- Backlight PWM and display sleep/wake/blanking compile and link (they are
  exercised at runtime on the target Pi; no host CI runs them).
- App switch destroy/create releases LVGL timers and objects so no dangling
  callbacks remain.

## What is NOT ready (do not claim as implemented)

- No TCP server, no `HELLO`/`SHOW`/`PING` protocol, no remote screen switching.
- `on_data()` is declared but not used — no DATA routing yet.
- No keepalive timeout, no default-screen fallback on disconnect, no graceful
  `SIGINT`/`SIGTERM` shutdown beyond the infinite `lv_timer_handler()` loop.
- No `.tcz` package, no init script, no runtime config file.
