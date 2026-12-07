# sysdisp

A small C project for driving an **ST7789 SPI display** from a **Raspberry Pi B+**,
with an **LVGL v9** UI on top.

The application is a display server: one long-running process owns the panel and
LVGL, and shows "apps" (native screens) that can be switched at runtime. The
default app is **sysmon**, a system monitor that shows CPU temperature, CPU
load, memory usage, and disk usage on the screen.

## Features

- ST7789 initialization over SPI with configurable reset/data-command pins
- Board wiring isolated in `include/sysdisp/board.h`
- Display facade (`display_present`) used as the LVGL flush target
- LVGL v9 integration (`src/lvgl_port.c`)
- `LV_COLOR_FORMAT_RGB565_SWAPPED` (RGB565 bytes already in panel order)
- `LV_DISPLAY_RENDER_MODE_DIRECT` with 2 full-screen draw buffers
- App manager: registry of native apps, create-on-switch screen lifecycle
- Built-in `sysmon` app: CPU temperature, CPU load, memory, disk usage
- Built-in `space` app: image slideshow (all space icons) cycling every
  5 seconds on a dark background
- Backlight control via hardware PWM (GPIO 13 / board pin 33), zero CPU load
- Display sleep/wake (SLPIN/SLPOUT) and blanking (DISPOFF/DISPON)
- Cross-compilation from Arch Linux to Pi B+ / piCore with `zig cc`
- Warning-clean C11 build with dependency tracking
- TCP network control server (default port 7310): HELLO/SHOW/PING/RELEASE
  protocol for remote screen switching from another device on the LAN

## Hardware

The defaults target a Raspberry Pi B+ with an ST7789 240x240 panel connected to
SPI0.

| Panel pin | Raspberry Pi signal | Default pin |
| --------- | ------------------- | ----------- |
| VCC       | 3.3 V               | Pin 1       |
| GND       | Ground              | Pin 6       |
| SCL/SCLK  | SPI0 SCLK (GPIO11)  | Pin 23      |
| SDA/MOSI  | SPI0 MOSI (GPIO10)  | Pin 19      |
| CS        | SPI0 CE0 (GPIO8)    | Pin 24      |
| DC        | GPIO25              | Pin 22      |
| RST       | GPIO24              | Pin 18      |
| BLK       | GPIO13 (PWM1)       | Pin 33      |

`DC` and `RST` are configured by `BOARD_PIN_DC` and `BOARD_PIN_RST`. The SPI
device is selected by `BOARD_SPI_DEVICE`.

The backlight (`BLK`) is driven by hardware PWM on GPIO 13 (board pin 33) by
default, so it can be turned on/off and dimmed from software. Wire BLK to pin
33 instead of 3.3 V if you want software backlight control. Set
`BOARD_PIN_BACKLIGHT` to `0` to disable backlight control and leave BLK on 3.3 V.

### Enable SPI

```sh
sudo raspi-config
# Interface Options -> SPI -> Yes
sudo reboot
```

On Raspberry Pi OS Bookworm and newer, the config file is
`/boot/firmware/config.txt`; on older releases it is `/boot/config.txt`. The
required setting is:

```ini
dtparam=spi=on
```

After rebooting, the device nodes should exist:

```sh
ls -l /dev/spidev0.0 /dev/gpiomem
```

### Permissions

The program needs access to `/dev/spidev0.0`, `/dev/gpiomem`, and `/dev/mem`
(the last one for backlight hardware PWM). Either run it with `sudo` or grant
your user access:

```sh
sudo usermod -aG spi,gpio "$USER"
```

Log out and back in after changing group membership. `/dev/mem` access
typically requires root, so running with `sudo` is the simplest option.

## Build

This project builds LVGL from the `lvgl/` submodule and uses `lv_conf.h` from
the project root.

Get LVGL sources first (once):

```sh
git submodule update --init --recursive
```

### Native build (on the Pi)

```sh
make
```

The executable is written to `./build/cc/sysdisp`. Object files and
dependencies go to `build/cc/`.

Notes for Raspberry Pi B+:
- A clean build compiles LVGL too, so it can take a long time on a Pi B+.
- Prefer plain `make` (single job), not `make -j4`.

Other useful targets:

```sh
make debug    # -O0 -g3 with SD_DEBUG logging
make check    # rebuild with -Werror
make run      # build and run (on the target Pi)
make install  # install to /usr/local/bin
make format   # format sources with clang-format
make clean    # remove project build artifacts (keeps LVGL cache)
make distclean  # remove all build artifacts including LVGL cache
make help     # list targets
```

Do not run `make distclean` unless you really want to rebuild LVGL from scratch.

### Cross-compile (Arch Linux -> Pi B+ / piCore)

The recommended path is `zig cc` (produces a static ARMv6 hard-float binary):

```sh
make zig
```

Output:

```text
build/zig/sysdisp
```

Equivalent manual command:

```sh
make CROSS_CC="zig cc -target arm-linux-musleabihf -mcpu=arm1176jzf_s" CROSS_LDFLAGS="-static"
```

Notes:
- Target CPU is ARMv6 (`arm1176jzf_s`), which matches Raspberry Pi B+.
- The binary is linked statically, so it is convenient for piCore.
- Verify on the build machine with `file build/zig/sysdisp`.

## Run

On the Pi:

```sh
sudo ./build/cc/sysdisp
```

Or if you cross-compiled:

```sh
sudo ./build/zig/sysdisp
```

The app shows the **System Monitor** screen (`sysmon` app) with CPU
temperature, CPU load, memory usage, and disk usage (plus a calendar date
page), refreshed every 10 seconds and cycled through the 5 pages.

## Configuration

Board defaults live in [`include/sysdisp/board.h`](include/sysdisp/board.h).
Override them at build time without editing files:

```sh
make EXTRA_CPPFLAGS="-DBOARD_PIN_DC=22 -DBOARD_PIN_RST=27"
make EXTRA_CPPFLAGS="-DBOARD_SPI_SPEED_HZ=20000000u"
make EXTRA_CPPFLAGS="-DBOARD_PIN_BACKLIGHT=0"
```

| Macro                    | Default            | Meaning                              |
| ------------------------ | ------------------ | ------------------------------------ |
| `BOARD_SPI_DEVICE`       | `"/dev/spidev0.0"` | SPI device node                      |
| `BOARD_SPI_SPEED_HZ`     | `40000000u`        | SPI clock in hertz                   |
| `BOARD_SPI_MODE`         | `3u`               | SPI mode                             |
| `BOARD_PIN_DC`           | `25u`              | Data/command GPIO                    |
| `BOARD_PIN_RST`          | `24u`              | Reset GPIO                           |
| `BOARD_DISPLAY_WIDTH`    | `240u`             | Visible width in pixels              |
| `BOARD_DISPLAY_HEIGHT`   | `240u`             | Visible height in pixels             |
| `BOARD_DISPLAY_X_OFFSET` | `0u`               | Horizontal RAM offset                |
| `BOARD_DISPLAY_Y_OFFSET` | `0u`               | Vertical RAM offset                  |
| `BOARD_DISPLAY_ROTATION` | `0u`               | Rotation, 0 to 3                     |
| `BOARD_DISPLAY_INVERT`   | `true`             | Send INVON during initialization     |
| `BOARD_PIN_BACKLIGHT`    | `13u`              | Backlight GPIO (0 = disabled)        |
| `BOARD_BACKLIGHT_ACTIVE_HIGH` | `true`       | Backlight on when GPIO is high       |

LVGL configuration is in [`lv_conf.h`](lv_conf.h) (project root). Notable
settings: `LV_MEM_SIZE` is 128 KB, the color format is
`LV_COLOR_FORMAT_RGB565_SWAPPED`, and the render mode is
`LV_DISPLAY_RENDER_MODE_DIRECT` with a 33 ms refresh period.

## Project layout

```text
.
├── include/
│   ├── lvglport/
│   │   └── lvglport.h      LVGL display port interface
│   └── sysdisp/
│       ├── app/
│       │   ├── app.h        Native app module interface (sd_app_t)
│       │   └── app_mgr.h    App manager: registry + screen switching
│       ├── board.h         board wiring and panel defaults
│       ├── display.h       application-facing display facade
│       ├── gpio.h          GPIO register access + hardware PWM
│       ├── log.h           logging helpers
│       ├── spi.h           spidev wrapper
│       └── st7789.h        panel driver interface
├── src/
│   ├── app_mgr.c           app registry and screen lifecycle
│   ├── apps/
│   │   ├── app_sysmon.c    system monitor app (CPU temp/load/mem/disk)
│   │   ├── app_calendar.c  full-screen LVGL calendar app
│   │   └── app_space.c     image slideshow app (space icons)
│   ├── display.c           board facade (init, sleep, backlight, present)
│   ├── gpio.c              BCM283x/BCM271x GPIO + hardware PWM
│   ├── lvgl_port.c         LVGL flush/tick/display registration
│   ├── main.c              thin entry point: display + LVGL + app manager
│   ├── spi.c               spidev implementation
│   └── st7789.c            ST7789 protocol implementation
├── docs/
│   ├── plan.md             display server plan (network, multi-app, phases)
│   ├── readiness.md        what is done, tested, and current progress
│   └── lvgl.md             LVGL integration notes
├── lvgl/                   LVGL submodule
├── lv_conf.h               LVGL configuration
├── Makefile
├── LICENSE
└── README.md
```

## Architecture

Dependencies point in one direction:

```text
main -> lvgl_port -> display -> st7789 -> spi
                                      \-> gpio
main -> app_mgr -> apps (sysmon, ...)
main -> LVGL
display -> board.h (compile-time wiring)
```

- `gpio.c` maps `/dev/gpiomem` and manipulates GPIO registers; also drives
  hardware PWM on GPIO 13 for backlight dimming via `/dev/mem`.
- `spi.c` owns the spidev descriptor and performs synchronous transfers.
- `st7789.c` implements the ST7789 protocol (reset, init, window, pixel writes,
  sleep/wake, blanking).
- `display.c` binds the generic driver to the wiring described in `board.h` and
  exposes `display_present()`, `display_sleep()/wake()`, `display_set_power()`,
  and backlight brightness control.
- `app_mgr.c` owns the static registry of native apps and the active-screen
  lifecycle: switching destroys the active app's UI and creates the new app's UI
  (create-on-switch), keeping RAM low on the Pi B+.
- `src/apps/app_sysmon.c` is the built-in "sysmon" app: a system monitor with
  CPU temperature, CPU load, memory, and disk usage.
- `lvgl_port.c` registers the LVGL display and flushes rendered areas to
  `display_present()`.
- `main.c` is a thin entry point: `display_init()`, `lvgl_port_init()`,
  `app_mgr_init()`, show the default app (`sysmon`), then run the LVGL timer
  loop (paced at 33 ms, `LV_DEF_REFR_PERIOD`).

## LVGL

The display facade exposes the primitive used by the LVGL port:

```c
int display_present(uint16_t x, uint16_t y,
                    uint16_t width, uint16_t height,
                    const uint16_t *rgb565);
```

Current LVGL setup:
- LVGL v9
- `LV_COLOR_FORMAT_RGB565_SWAPPED` (matches ST7789 byte order)
- `LV_DISPLAY_RENDER_MODE_DIRECT`
- 2 full-screen RGB565 draw buffers
- `LV_MEM_SIZE` 128 KB

Because LVGL provides RGB565 bytes already in panel order (`RGB565_SWAPPED`),
the ST7789 bitmap path streams bytes without an extra per-pixel swap.

### Images

To convert a PNG into a C array with an `lv_image_dsc_t` for LVGL, use the
`lvgl/scripts/LVGLImage.py` script from the LVGL submodule:

```sh
python3 LVGLImage.py --ofmt C --cf RGB565_SWAPPED --name calendar calendar.png
```

This produces `*.c` containing the image pixel array
and a struct `lv_image_dsc_t`, matching the project's
`LV_COLOR_FORMAT_RGB565_SWAPPED` color format.

More details are in [docs/lvgl.md](docs/lvgl.md).

## Roadmap

The longer-term plan (multiple screens, remote control over TCP, power
management, piCore packaging) is tracked in
[docs/plan.md](docs/plan.md). It is implemented in phases; the current codebase
is past Phase 0, Phase 1 (display server core refactor) and Phase 2 (network
control).

See [docs/readiness.md](docs/readiness.md) for a short history of what is done,
what is tested, and the current progress against the plan.

## Network control (Phase 2)

`sysdisp` runs a TCP control server on port `7310` (configurable at runtime).
An external device on the same LAN can connect and select which native app is
shown on the panel. The protocol is binary, little-endian, request/response:

```
+---------+---------+---------+-------------------+
| len u32 | type u16| seq u16 | payload (len - 8) |
+---------+---------+---------+-------------------+
```

Message types:

| Type   | Value | Direction | Purpose                        |
|--------|-------|-----------|--------------------------------|
| HELLO  | 0x0001| C -> S    | Handshake (protocol version)   |
| HELLO_OK| 0x0002| S -> C    | Accepted + display dimensions  |
| SHOW   | 0x0010| C -> S    | Switch to native app id        |
| ACK    | 0x0011| S -> C    | Request applied                |
| ERR    | 0x0012| S -> C    | Request rejected               |
| PING   | 0x0030| C -> S    | Keepalive                      |
| PONG   | 0x0031| S -> C    | Keepalive reply                |
| RELEASE| 0x0040| C -> S    | Give up control, show default  |

`len` counts the whole frame including the `len` field itself, so the minimum
valid frame has `len == 8`. `seq` is a client-chosen request id echoed in every
reply. One active controller at a time; a second connection is answered with
`ERR BUSY` and closed.

### Manual test

From another machine on the LAN (e.g. Arch Linux -> Raspberry Pi B+):

```sh
python3 tests/test_net_client.py <pi-ip> 7310
```

The test performs HELLO, SHOW to the `calendar` app, PING/PONG, SHOW to an
unknown app (expects ERR), invalid-frame handling, and RELEASE.

## Troubleshooting

**`cannot open /dev/gpiomem`**

Run with `sudo` or add your user to the `gpio` group.

**`cannot open /dev/spidev0.0`**

SPI is disabled or the device name is different. Enable `dtparam=spi=on`,
reboot and check `ls /dev/spidev*`.

**`cannot initialize backlight PWM on GPIO 13`**

Backlight PWM accesses `/dev/mem`, which requires root. Run with `sudo`. If you
do not want software backlight control, set `BOARD_PIN_BACKLIGHT` to `0` and
wire BLK to 3.3 V.

**The screen stays black**

- Check the backlight (`BLK`) is tied to 3.3 V (or to GPIO 13 if you enabled
  backlight control).
- Verify `DC` and `RST` match `BOARD_PIN_DC` and `BOARD_PIN_RST`.
- Lower the SPI speed, for example
  `make EXTRA_CPPFLAGS="-DBOARD_SPI_SPEED_HZ=20000000u"`.
- Check ground and 3.3 V connections; long jumper wires degrade signal
  quality at 40 MHz.

**Colors are wrong**

If colors are wrong on a specific panel/clone, check panel color format/inversion
settings. This project is configured for LVGL `RGB565_SWAPPED` and panel
initialization uses RGB565 (`0x55`) plus optional inversion (`BOARD_DISPLAY_INVERT`).

**The image is shifted or clipped**

Set `BOARD_DISPLAY_X_OFFSET` and `BOARD_DISPLAY_Y_OFFSET` for your module.
Many 240x240 panels built on a 240x320 controller need a vertical offset.

**Stats show `N/A`**

The sysmon app reads `/sys/class/thermal/thermal_zone0/temp`, `/proc/stat`,
`/proc/meminfo`, and `/mnt/mmcblk0p2` (disk). Adjust paths in
`src/apps/app_sysmon.c` if they are not available on your system/kernel.

## License

MIT. See [LICENSE](LICENSE).
