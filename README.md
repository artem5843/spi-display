# sysdisp

A small, layered C project for driving an **ST7789 SPI display** from a
Raspberry Pi. It grew out of a single-file hardware test and is now organized
around clear module boundaries, documented interfaces and a build that can
grow with the project.

The next planned step is adding **LVGL** on top of the existing display
facade. See [docs/lvgl.md](docs/lvgl.md).

## Features

- ST7789 initialization over SPI with a configurable reset/data-command pinout
- RGB565 solid fills and windowed bitmap drawing
- Chunked pixel streaming, suitable for partial LVGL draw buffers
- Board wiring isolated in `include/sysdisp/board.h`
- Clean module boundaries: GPIO, SPI, panel driver, board facade, application
- Warning-clean C11 build with dependency tracking
- No external dependencies

## Hardware

The defaults target a Raspberry Pi with an ST7789 240x240 panel connected to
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

```sh
sudo apt install build-essential
make
```

Other useful targets:

```sh
make debug    # -O0 -g3 with SD_DEBUG logging
make check    # rebuild with -Werror
make run      # build and run, requires hardware access
make install  # sudo make install to /usr/local/bin
make format   # clang-format the project sources
make help     # list targets
```

The release executable is written to `./sysdisp`; object files and
dependencies go to `build/`. The `debug` and `check` targets keep their own
binaries in `build/debug/sysdisp` and `build/check/sysdisp`, so they never
overwrite the release binary.

### Cross-compilation

Any compiler that targets the Pi can be selected on the command line:

```sh
make CC=aarch64-linux-gnu-gcc
```

Use a sysroot or toolchain that matches the Pi's architecture and kernel
headers.

## Run

```sh
sudo ./sysdisp
```

The program initializes the panel, clears the screen and draws three vertical
color bars (red, green, blue). The panel keeps the image after the program
exits.

## Configuration

All board defaults live in [`include/sysdisp/board.h`](include/sysdisp/board.h).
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

## Project layout

```text
.
├── include/sysdisp/
│   ├── board.h         board wiring and panel defaults
│   ├── display.h       application-facing display facade
│   ├── gpio.h          GPIO register access
│   ├── log.h           logging helpers
│   ├── spi.h           spidev wrapper
│   └── st7789.h        panel driver interface
├── src/
│   ├── display.c       board facade
│   ├── gpio.c          BCM283x/BCM271x GPIO implementation
│   ├── main.c          smoke test
│   ├── spi.c           spidev implementation
│   └── st7789.c        ST7789 protocol implementation
├── docs/
│   └── lvgl.md         LVGL integration guide
├── Makefile
├── LICENSE
└── README.md
```

## Architecture

Dependencies point in one direction:

```text
main -> display -> st7789 -> spi
                        \-> gpio

display -> board.h (compile-time wiring)
```

- `gpio.c` maps `/dev/gpiomem` and manipulates the function-select, set and
  clear registers directly.
- `spi.c` owns the spidev descriptor and performs synchronous transfers.
- `st7789.c` implements the controller protocol: reset, init sequence,
  address windows, fills and bitmap writes.
- `display.c` binds the generic driver to the wiring described in `board.h`.
- `main.c` contains application logic only; it never touches hardware
  registers or spidev directly.

Functions return `0` on success and `-1` on failure. System-call failures set
`errno`, and hardware failures are logged at the point where they happen.

## LVGL

The display facade already exposes the one primitive an LVGL port needs:

```c
int display_present(uint16_t x, uint16_t y,
                    uint16_t width, uint16_t height,
                    const uint16_t *rgb565);
```

`st7789_draw_bitmap()` converts native-endian RGB565 pixels to the big-endian
byte order used by the panel and streams them in bounded chunks, so a partial
LVGL render buffer works without a full-screen framebuffer.

The Makefile includes an opt-in LVGL hook:

```sh
make LVGL=1
```

It expects LVGL at `third_party/lvgl` and an LVGL port at `src/lvgl_port.c`.
The full setup, an example port and a v8/v9 API note are in
[docs/lvgl.md](docs/lvgl.md).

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

Some panels or clones expect color mode `0x05` instead of `0x55`. Change
`ST7789_COLMOD_RGB565` in `src/st7789.c`. If the image is inverted, set
`BOARD_DISPLAY_INVERT` to `false`.

**The image is shifted or clipped**

Set `BOARD_DISPLAY_X_OFFSET` and `BOARD_DISPLAY_Y_OFFSET` for your module.
Many 240x240 panels built on a 240x320 controller need a vertical offset.

## License

MIT. See [LICENSE](LICENSE).
