# LVGL integration

This project uses **LVGL v9** for UI rendering and keeps the hardware-specific
code in the existing display stack.

The integration point is intentionally small:

```text
main.c (UI / app logic)
  -> lvgl_port.c (LVGL display + tick + flush)
    -> display_present() (board display facade)
      -> st7789_draw_bitmap() (SPI panel driver)
```

`src/main.c` builds the screen and runs the LVGL loop. `src/lvgl_port.c` is the
only LVGL-to-hardware bridge.

## What is integrated

- `lvgl/` is added as a git submodule.
- `lv_conf.h` lives in the project root (enabled with `#if 1`).
- `include/lvglport/lvglport.h` exposes `lvgl_port_init()`.
- `src/lvgl_port.c`:
  - calls `lv_init()`
  - registers a monotonic tick source (`CLOCK_MONOTONIC` via `lv_tick_set_cb`)
  - creates an LVGL display sized from `display_width()/display_height()`
  - sets `LV_COLOR_FORMAT_RGB565_SWAPPED`
  - registers 2 full-screen draw buffers in `LV_DISPLAY_RENDER_MODE_DIRECT`
  - flushes areas to `display_present()`
- `src/main.c`:
  - calls `display_init()`
  - calls `lvgl_port_init()`
  - creates a CPU temperature screen
  - runs `lv_timer_handler()` + short `nanosleep()` loop

## Build setup (this project)

The project is LVGL-only. Build with:

```sh
git submodule update --init --recursive   # once
make
```

The Makefile compiles:
- `src/*.c` (project code, including `src/lvgl_port.c`)
- `lvgl/src/**/*.c` (LVGL sources)

And uses include paths:
- `-I. -Iinclude -Ilvgl`

This allows LVGL to find the project-root `lv_conf.h`.

For Raspberry Pi B+ cross-compilation from Arch Linux (static ARMv6 binary):

```sh
make zig
```

## LVGL configuration choices

Relevant settings (see `lv_conf.h`):

- `LV_COLOR_DEPTH 16`
- `LV_COLOR_FORMAT_DEFAULT LV_COLOR_FORMAT_RGB565_SWAPPED`
- `LV_USE_STDLIB_MALLOC LV_STDLIB_BUILTIN` (with `LV_MEM_SIZE (128 * 1024U)`)
- `LV_USE_OS LV_OS_NONE`
- `LV_DEF_REFR_PERIOD 33` ms
- Montserrat fonts enabled as needed by UI (`montserrat_14` default; `montserrat_32` and `montserrat_48` enabled for the sysmon app labels and values)

No OS integration is used; the app runs a simple polling loop.

## Render mode and buffers

The port uses:

- `LV_DISPLAY_RENDER_MODE_DIRECT`
- 2 full-screen buffers (`uint16_t[BOARD_DISPLAY_WIDTH * BOARD_DISPLAY_HEIGHT]`)

For a 240x240 RGB565 panel:
- 1 buffer = 240 * 240 * 2 = 115,200 bytes
- 2 buffers = 230,400 bytes (static BSS)

Why this mode:
- LVGL redraws changed areas (not always the whole screen).
- In direct mode the draw buffer is full-screen sized, but LVGL can still flush
  partial areas.
- Two buffers let LVGL prepare one buffer while the other was last flushed.

### Important direct-mode flush detail

In direct mode, `flush_cb(..., area, pixels)` receives:
- `area`: the region to flush
- `pixels`: pointer to the start of the **full-screen draw buffer**

So the flush code must offset into that buffer using the screen stride:

- start pixel = `y * stride + x`
- for non-full-width areas, send row-by-row (because rows are not contiguous in
  the full-screen buffer)

This is implemented in `src/lvgl_port.c`. If you mistakenly send `pixels` as if
it points to `area`'s top-left pixel, updated areas will show the wrong content
(e.g. top-left screen content appearing where the temperature value should be).

## Byte order (RGB565_SWAPPED)

The ST7789 panel expects RGB565 bytes in **big-endian** wire order.

This project avoids a per-pixel swap in the driver by making LVGL produce the
panel byte order:

- `lv_conf.h`: default/display format uses `LV_COLOR_FORMAT_RGB565_SWAPPED`
- `lvgl_port.c`: `lv_display_set_color_format(..., LV_COLOR_FORMAT_RGB565_SWAPPED)`
- `st7789_draw_bitmap()` / `display_present()`: stream bitmap bytes as-is

Result: one byte-order decision, no extra swap loop in the flush path.

If you change back to native `LV_COLOR_FORMAT_RGB565`, you must also restore a
byte-swap step in the ST7789 bitmap write path.

## Tick and main loop

LVGL needs millisecond ticks for timers/animations.

- `lvgl_port.c` provides `lv_tick_set_cb(lvgl_tick_ms)` using `clock_gettime(CLOCK_MONOTONIC)`.
- `main.c` runs:

```c
while (1) {
  lv_timer_handler();
  sleep_ms(5);
}
```

`main.c` also uses an LVGL timer (`lv_timer_create`) to refresh the CPU
temperature label periodically.

## Application screens (current UI)

Screen logic lives in app modules under `src/apps/`, not in `main.c`. The
default app is `sysmon` (`src/apps/app_sysmon.c`):

- dark background (`COLOR_BG`)
- cycles through 5 pages every 10 s: CPU temperature, CPU load, memory
  usage, disk usage, and current calendar date
- each stat on its own line with a label, icon symbol, and value
- calendar date shows day + month + weekday (weekend day highlighted in red)
- reads `/sys/class/thermal/thermal_zone0/temp`, `/proc/stat`, `/proc/meminfo`,
  and `statvfs(DISK_PATH)`
- shows `-----` if a value cannot be read
- backlight set to `DEFAULT_BACKLIGHT_BRIGHTNESS` (30%) on create

A second app, `syscalendar` (`src/apps/app_calendar.c`), shows a full-screen
LVGL calendar widget for the current month.

Fonts used: `lv_font_montserrat_32` for labels/month/weekday,
`lv_font_montserrat_48` for icon/day values. Both are enabled in `lv_conf.h`.

The value labels are updated by an LVGL timer (`update_stats`) created in
`create_sysmon_screen()` and deleted in `destroy_sysmon()` on app switch.

## Files to look at

- `src/lvgl_port.c` — LVGL port (flush, buffers, tick, display setup)
- `include/lvglport/lvglport.h` — port API
- `src/main.c` — app/UI and LVGL main loop
- `src/display.c` / `include/sysdisp/display.h` — board display facade
- `src/st7789.c` / `include/sysdisp/st7789.h` — ST7789 SPI driver
- `lv_conf.h` — LVGL configuration
- `Makefile` — builds project + LVGL (and `make zig` cross-build)

## Notes / pitfalls

- `LV_COLOR_FORMAT_RGB565_SWAPPED` must match the driver’s “send bytes as-is” behavior.
- In direct mode, always offset/stride when flushing partial areas.
- LVGL font symbols must be enabled in `lv_conf.h` before use (e.g. `LV_FONT_MONTSERRAT_48`).
- Keep UI code in `main.c` (or a separate UI module), not in `lvgl_port.c`.
