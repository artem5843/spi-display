# sysdisp - ST7789 SPI display + LVGL application for Raspberry Pi
#
# Common targets:
#   make            build the release binary
#   make debug      build with -O0, -g3 and SD_DEBUG logging
#   make check      rebuild with -Werror
#   make run        build and run the binary
#   make install    install to $(DESTDIR)$(PREFIX)/bin
#   make uninstall  remove the installed binary
#   make format     format sources with clang-format
#   make clean      remove all build artifacts
#   make help       show available targets

CC      ?= cc
INSTALL ?= install
PREFIX  ?= /usr/local
BINDIR  ?= $(PREFIX)/bin

TARGET_NAME := sysdisp
BUILD_DIR ?= build/cc
SRC_DIR   := src
INC_DIR   := include
LVGL_DIR  ?= lvgl
TARGET := $(BUILD_DIR)/$(TARGET_NAME)

# Cross-compilation helpers (keep defaults for native builds).
# Example (Arch -> Pi B+ / piCore, static):
#   make CROSS_CC="zig cc -target arm-linux-musleabihf -mcpu=arm1176jzf_s" \
#        CROSS_LDFLAGS="-static"
CROSS_CC      ?=
CROSS_CFLAGS  ?=
CROSS_LDFLAGS ?=

# Zig cross-compile shortcut for Raspberry Pi B+ / piCore.
ZIG        ?= zig
ZIG_TARGET ?= arm-linux-musleabihf
ZIG_CPU    ?= arm1176jzf_s

ifneq ($(strip $(CROSS_CC)),)
CC := $(CROSS_CC)
endif

# Project sources (including the LVGL display port and app modules).
SOURCES := $(wildcard $(SRC_DIR)/*.c) \
           $(wildcard $(SRC_DIR)/apps/*.c) \
           $(wildcard $(SRC_DIR)/icons/*.c)

# Project-only object files (kept separate from LVGL so `make clean` doesn't
# force a full LVGL rebuild).
PROJECT_OBJECTS := $(patsubst %.c,$(BUILD_DIR)/%.o,$(SOURCES))
PROJECT_DEPS    := $(PROJECT_OBJECTS:.o=.d)

# LVGL sources.
# Requires lv_conf.h at the project root and the lvgl submodule in $(LVGL_DIR).
LVGL_SOURCES := $(shell find $(LVGL_DIR)/src -type f -name '*.c' 2>/dev/null)
SOURCES      += $(LVGL_SOURCES)

OBJECTS := $(patsubst %.c,$(BUILD_DIR)/%.o,$(SOURCES))
DEPS    := $(OBJECTS:.o=.d)

CPPFLAGS += -I. -I$(INC_DIR) -I$(LVGL_DIR) -D_POSIX_C_SOURCE=200809L $(EXTRA_CPPFLAGS)
CFLAGS   ?= -O2 -g
CFLAGS   += -std=c11 -Wall -Wextra -Wpedantic -Wshadow -Wstrict-prototypes -Wformat=2 \
            -Wcast-align $(CROSS_CFLAGS) $(EXTRA_CFLAGS)
LDFLAGS  += $(CROSS_LDFLAGS) $(EXTRA_LDFLAGS)
LDLIBS   ?=
LDLIBS   += -lpthread

ifeq ($(DEBUG),1)
CFLAGS := $(filter-out -O2 -O3 -Os,$(CFLAGS)) -O0 -g3 -DSD_DEBUG
endif

ifeq ($(WERROR),1)
CFLAGS += -Werror
endif

.DEFAULT_GOAL := all
.PHONY: all debug check run install uninstall format clean help zig

all: $(TARGET)

$(TARGET): $(OBJECTS)
	$(CC) $(LDFLAGS) $(OBJECTS) $(LDLIBS) -o $@

$(BUILD_DIR)/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

debug:
	$(MAKE) BUILD_DIR=$(BUILD_DIR)/debug DEBUG=1 \
		TARGET=$(BUILD_DIR)/debug/$(TARGET_NAME) all

check:
	$(MAKE) BUILD_DIR=$(BUILD_DIR)/check WERROR=1 \
		TARGET=$(BUILD_DIR)/check/$(TARGET_NAME) all

run: $(TARGET)
	./$(TARGET)

zig:
	$(MAKE) CROSS_CC="$(ZIG) cc -target $(ZIG_TARGET) -mcpu=$(ZIG_CPU)" \
		CROSS_LDFLAGS="-static $(CROSS_LDFLAGS)" \
		CROSS_CFLAGS="$(CROSS_CFLAGS)" \
		BUILD_DIR=build/zig \
		TARGET=build/zig/$(TARGET_NAME) all

install: $(TARGET)
	$(INSTALL) -d "$(DESTDIR)$(BINDIR)"
	$(INSTALL) -m 0755 $(TARGET) "$(DESTDIR)$(BINDIR)/$(TARGET)"

uninstall:
	rm -f "$(DESTDIR)$(BINDIR)/$(TARGET)"

FORMAT_SOURCES := $(wildcard $(SRC_DIR)/*.c)                   $(wildcard $(SRC_DIR)/apps/*.c)                   $(wildcard $(INC_DIR)/sysdisp/*.h)                   $(wildcard $(INC_DIR)/sysdisp/app/*.h)                   $(wildcard $(INC_DIR)/lvglport/*.h)

format:
	clang-format -i $(FORMAT_SOURCES)

clean:
	rm -f $(PROJECT_OBJECTS) $(PROJECT_DEPS) $(TARGET)

# Full clean: removes LVGL object cache too. Use only when you really want
# to rebuild LVGL from scratch.
distclean:
	rm -rf $(BUILD_DIR) $(TARGET)

help:
	@printf '%s\n' \
		'sysdisp build targets:' \
		'  all        Build $(TARGET) (default)' \
		'  debug      Build with -O0 -g3 and SD_DEBUG' \
		'  check      Rebuild with -Werror' \
		'  run        Build and run $(TARGET)' \
		'  install    Install to $(DESTDIR)$(PREFIX)/bin' \
		'  uninstall  Remove the installed binary' \
		'  format     Format sources with clang-format' \
		'  clean      Remove project build artifacts (keeps LVGL cache)' \
		'  distclean  Remove all build artifacts including LVGL cache' \
		'  zig        Cross-build for Pi B+ with zig (static)' \
		'  help       Show this help' \
		'' \
		'Cross-compile (manual example):' \
		'  make CROSS_CC="zig cc -target arm-linux-musleabihf -mcpu=arm1176jzf_s" CROSS_LDFLAGS="-static"'

-include $(DEPS)
