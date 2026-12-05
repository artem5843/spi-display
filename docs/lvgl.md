# Adding LVGL

This project intentionally stops at a small display facade so a graphics
library can sit on top without touching the ST7789 driver. The integration is
straightforward because `display_present()` already accepts partial RGB565
bitmaps in native byte order.

The examples below target **LVGL v9**. Notes for v8 are at the end.

## 1. Add LVGL as a submodule

```sh
git init                       # only if this directory is not a repository yet
git submodule add https://github.com/lvgl/lvgl.git lvgl
git -C lvgl checkout <release-tag>
```

Pin a release tag rather than tracking `master`.

## 2. Configure LVGL

Copy the template and enable it:

```sh
cp lvgl/lv_conf_template.h lv_conf.h
```

In `lv_conf.h`:

```c
#if 1
#define LV_COLOR_DEPTH 16
#define LV_COLOR_FORMAT_DEFAULT LV_COLOR_FORMAT_RGB565_SWAPPED
```

This project uses `LV_COLOR_FORMAT_RGB565_SWAPPED` so LVGL stores RGB565 bytes
in the same big-endian order expected by the ST7789 panel. That avoids an extra
byte swap in the flush path.

`LV_OS_NONE` and a small static memory pool are also fine for this board.

## 3. Add the port

Create `src/lvgl_port.c` and `include/lvglport/lvglport.h`. The port
initializes LVGL, creates the display, registers a flush callback and supplies
monotonic ticks.

```c
#include "lvglport/lvglport.h"

#include <stdint.h>
#include <time.h>

#include "lvgl.h"

#include "sysdisp/board.h"
#include "sysdisp/display.h"

/* Two full-screen buffers for LV_DISPLAY_RENDER_MODE_DIRECT. */
static uint16_t draw_buffer_1[BOARD_DISPLAY_WIDTH * BOARD_DISPLAY_HEIGHT];
static uint16_t draw_buffer_2[BOARD_DISPLAY_WIDTH * BOARD_DISPLAY_HEIGHT];

static uint32_t lvgl_tick_ms(void)
{
    struct timespec now;

    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint32_t)((uint64_t)now.tv_sec * 1000u +
                      (uint64_t)now.tv_nsec / 1000000u);
}

static void lvgl_flush_cb(lv_display_t *display, const lv_area_t *area,
                          uint8_t *pixels)
{
    uint16_t x = (uint16_t)area->x1;
    uint16_t y = (uint16_t)area->y1;
    uint16_t width = (uint16_t)(area->x2 - area->x1 + 1);
    uint16_t height = (uint16_t)(area->y2 - area->y1 + 1);

    (void)display_present(x, y, width, height, (const uint16_t *)pixels);
    lv_display_flush_ready(display);
}

int lvgl_port_init(void)
{
    lv_display_t *display;

    lv_init();
    lv_tick_set_cb(lvgl_tick_ms);

    display = lv_display_create((int32_t)display_width(),
                                (int32_t)display_height());
    if (display == NULL) {
        return -1;
    }

    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565_SWAPPED);
    lv_display_set_buffers(display, draw_buffer_1, draw_buffer_2,
                           sizeof(draw_buffer_1),
                           LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(display, lvgl_flush_cb);
    return 0;
}
```

Then run the LVGL loop from `main` after `display_init()`:

```c
if (lvgl_port_init() != 0) {
    /* handle error */
}

create_test_screen();

while (1) {
    lv_timer_handler();
    sleep_ms(5);
}
```

`LV_DISPLAY_RENDER_MODE_DIRECT` redraws only changed areas, but those areas may
be written anywhere in the screen-sized buffer. Two full buffers fit a 240x240
RGB565 panel (225 KiB total).

## 4. Build

This project is LVGL-only. Build it with:

```sh
make
```

The Makefile compiles:

- project sources from `src/` (including `src/lvgl_port.c`)
- LVGL sources from `lvgl/src/**/*.c`
- include paths `-I. -Iinclude -Ilvgl` so `lv_conf.h` is found at the project root

## Byte order

The ST7789 panel expects RGB565 pixels as bytes in big-endian order
(high byte first). In this project the swap is handled by LVGL, not by the
driver:

- `lv_conf.h` sets `LV_COLOR_FORMAT_DEFAULT` / display color format to
  `LV_COLOR_FORMAT_RGB565_SWAPPED`.
- `display_present()` / `st7789_draw_bitmap()` send the pixel buffer bytes as-is.

This means there is exactly one byte-order decision, and no extra per-pixel
swap loop in the flush path. If you change the LVGL color format back to native
`RGB565`, you must also restore byte swapping in the ST7789 driver.

## LVGL v8

The same architecture works, but the API differs:

- `lv_disp_draw_buf_t` and `lv_disp_drv_t` replaced `lv_display_t`
- `lv_disp_draw_buf_init()` declares the buffer
- `lv_disp_drv_register()` registers the display
- the flush callback ends with `lv_disp_flush_ready(drv)`
- LV_COLOR_16_SWAP must stay `0` because the driver handles byte order

## Where to put application screens

Keep screen construction outside the port file. A common layout is:

```text
src/
├── lvgl_port.c      LVGL lifecycle and flush bridge
├── ui.c             screens and widgets
└── main.c           starts display_init(), lvgl_port_init() and the loop
```

That keeps the hardware port reusable and the UI code testable in isolation.
