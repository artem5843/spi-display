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
cp lvgl/lv_conf_template.h lvgl/lv_conf.h
```

In `lvgl/lv_conf.h`:

```c
#if 1                       /* enable the configuration file */
#define LV_COLOR_DEPTH 16   /* RGB565, matches the driver */
#define LV_USE_OS LV_OS_NONE
#define LV_MEM_SIZE (128 * 1024U)
```

The defaults are fine for a first test. Increase `LV_MEM_SIZE` if you add
larger widgets or fonts.

## 3. Add the port

Create `src/lvgl_port.c`. It initializes LVGL, creates the display, registers a
flush callback and supplies a monotonic tick.

```c
#include "lvgl.h"

#include <stdint.h>
#include <time.h>

#include "sysdisp/board.h"
#include "sysdisp/display.h"

#define LVGL_BUFFER_LINES 40

static uint16_t draw_buffer[BOARD_DISPLAY_WIDTH * LVGL_BUFFER_LINES];

static uint32_t lvgl_tick_ms(void)
{
    struct timespec now;

    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint32_t)((uint64_t)now.tv_sec * 1000u + (uint64_t)now.tv_nsec / 1000000u);
}

static void lvgl_flush(lv_display_t *display, const lv_area_t *area, uint8_t *pixels)
{
    uint16_t width = (uint16_t)(area->x2 - area->x1 + 1);
    uint16_t height = (uint16_t)(area->y2 - area->y1 + 1);

    if (display_present((uint16_t)area->x1, (uint16_t)area->y1, width, height,
                        (const uint16_t *)pixels) == 0) {
        lv_display_flush_ready(display);
    }
}

int lvgl_port_init(void)
{
    lv_display_t *display;

    lv_init();
    lv_tick_set_cb(lvgl_tick_ms);

    display = lv_display_create(display_width(), display_height());
    if (display == NULL) {
        return -1;
    }

    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(display, draw_buffer, NULL, sizeof(draw_buffer),
                           LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display, lvgl_flush);

    return 0;
}
```

Then run the LVGL loop from `main` after `display_init()`:

```c
if (lvgl_port_init() != 0) {
    /* handle error */
}

while (1) {
    lv_timer_handler();
    struct timespec pause = {.tv_nsec = 5000000L};
    nanosleep(&pause, NULL);
}
```

## 4. Build

The Makefile has an opt-in hook:

```sh
make LVGL=1
```

It adds:

- `lvgl/src/**/*.c` to the build
- `-Ilvgl -Ilvgl/src` to the include path
- `src/lvgl_port.c` to the build

No other build changes are needed as long as `lv_conf.h` is inside
`lvgl`.

## Byte order

`display_present()` expects **native-endian** RGB565 pixels and performs the
swap to the panel's big-endian wire format. Keep LVGL's RGB565 buffers in
native order; do not enable an additional byte-swap option.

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
