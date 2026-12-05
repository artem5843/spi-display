# sysdisp

A small C project for driving an **ST7789 SPI display** from a **Raspberry Pi B+**,
with an **LVGL v9** UI on top.

The current application initializes the display, starts the LVGL port, and shows
the Raspberry Pi CPU temperature on the screen (read from
`/sys/class/thermal/thermal_zone0/temp`).

## Features

- ST7789 initialization over SPI with configurable reset/data-command pins
- Board wiring isolated in `include/sysdisp/board.h`
- Display facade (`display_present`) used as the LVGL flush target
- LVGL v9 integration (`src/lvgl_port.c`)
- `LV_COLOR_FORMAT_RGB565_SWAPPED` (RGB565 bytes already in panel order)
- `LV_DISPLAY_RENDER_MODE_DIRECT` with 2 full-screen draw buffers
- CPU temperature screen (LVGL label, periodic refresh)
- Cross-compilation from Arch Linux to Pi B+ / piCore with `zig cc`
- Warning-clean C11 build with dependency tracking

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
| BLK       | 3.3 V or a GPIO     | Pin 1       |

`DC` and `RST` are configured by `BOARD_PIN_DC` and `BOARD_PIN_RST`. The SPI
device is selected by `BOARD_SPI_DEVICE`.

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

The program needs access to both `/dev/spidev0.0` and `/dev/gpiomem`. Either
run it with `sudo` or grant your user access:

```sh
sudo usermod -aG spi,gpio "$USER"
```

Log out and back in after changing group membership.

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

The executable is written to `./sysdisp`. Object files and dependencies go to
`build/`.

Notes for Raspberry Pi B+:
- A clean build compiles LVGL too, so it can take a long time on a Pi B+.
- Prefer plain `make` (single job), not `make -j4`.

Other useful targets:

```sh
make debug    # -O0 -g3 with SD_DEBUG logging
make check    # rebuild with -Werror
make run      # build and run (on the target Pi)
make clean    # remove build artifacts
make help     # list targets
```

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
sudo ./sysdisp
```

Or if you cross-compiled:

```sh
sudo ./build/zig/sysdisp
```

The app shows a CPU temperature screen and updates the value every 5 seconds.

## Configuration

Board defaults live in [`include/sysdisp/board.h`](include/sysdisp/board.h).
Override them at build time without editing files:

```sh
make EXTRA_CPPFLAGS="-DBOARD_PIN_DC=22 -DBOARD_PIN_RST=27"
make EXTRA_CPPFLAGS="-DBOARD_SPI_SPEED_HZ=20000000u"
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

LVGL configuration is in [`lv_conf.h`](lv_conf.h) (project root).

## Project layout

```text
.
├── include/
│   ├── lvglport/
│   │   └── lvglport.h      LVGL display port interface
│   └── sysdisp/
│       ├── board.h         board wiring and panel defaults
│       ├── display.h       application-facing display facade
│       ├── gpio.h          GPIO register access
│       ├── log.h           logging helpers
│       ├── spi.h           spidev wrapper
│       └── st7789.h        panel driver interface
├── src/
│   ├── display.c           board facade
│   ├── gpio.c              BCM283x/BCM271x GPIO implementation
│   ├── lvgl_port.c         LVGL flush/tick/display registration
│   ├── main.c              LVGL app (CPU temperature screen)
│   ├── spi.c               spidev implementation
│   └── st7789.c            ST7789 protocol implementation
├── docs/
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
main -> LVGL
display -> board.h (compile-time wiring)
```

- `gpio.c` maps `/dev/gpiomem` and manipulates GPIO registers.
- `spi.c` owns the spidev descriptor and performs synchronous transfers.
- `st7789.c` implements the ST7789 protocol (reset, init, window, pixel writes).
- `display.c` binds the generic driver to the wiring described in `board.h`.
- `lvgl_port.c` registers the LVGL display and flushes rendered areas to `display_present()`.
- `main.c` contains UI/application logic (CPU temperature screen).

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

Because LVGL provides RGB565 bytes already in panel order (`RGB565_SWAPPED`),
the ST7789 bitmap path streams bytes without an extra per-pixel swap.

More details are in [docs/lvgl.md](docs/lvgl.md).

## Troubleshooting

**`cannot open /dev/gpiomem`**

Run with `sudo` or add your user to the `gpio` group.

**`cannot open /dev/spidev0.0`**

SPI is disabled or the device name is different. Enable `dtparam=spi=on`,
reboot and check `ls /dev/spidev*`.

**The screen stays black**

- Check the backlight (`BLK`) is tied to 3.3 V.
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

**Temperature shows `N/A`**

The app reads `/sys/class/thermal/thermal_zone0/temp`. If that path is not
available on your system/kernel, adjust `CPU_TEMP_PATH` in `src/main.c`.

## License

MIT. See [LICENSE](LICENSE).
