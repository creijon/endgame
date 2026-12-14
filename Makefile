# Top level: puts the ps2dev toolchain on PATH, builds the framework, exports the assets from the
# Godot project, then builds the samples. The host tests need only the host compiler (and Godot,
# for the exporter's test, which is skipped without it).
#
# Build output lives out of tree, beside the checkout: ../build/endgame/{framework,assets,samples,tests}.
# Override with BUILD_ROOT=<dir>; the sub-makefiles pick it up from the environment.

PS2DEV ?= /usr/local/ps2dev
PS2SDK ?= $(PS2DEV)/ps2sdk
export PS2DEV
export PS2SDK
export PATH := $(PS2DEV)/bin:$(PS2DEV)/ee/bin:$(PS2DEV)/dvp/bin:$(PS2SDK)/bin:$(PATH)

BUILD_ROOT ?= $(abspath $(CURDIR)/../build/endgame)
export BUILD_ROOT

# The Godot 4 mono binary for the asset export (GODOT); see tools/godot/godot.mk.
include tools/godot/godot.mk

all: framework assets samples

framework:
	$(MAKE) -C framework

# The Godot project's export: builds the C# plugin, imports the assets and writes the .gst and .vum
# files to $(BUILD_ROOT)/assets.
assets:
	$(MAKE) -C tools/godot

samples: framework assets
	$(MAKE) -C samples

test:
	$(MAKE) -C tests

# The EE-side checks, for PCSX2 or a console: tests/ee_math.elf, and tests/ee_bunny.elf and
# tests/ee_clipping.elf, which run s04_bunny's and s02_clipping's microprograms on their meshes and
# so want the samples built first.
test-ee: samples
	$(MAKE) -C tests ee

clean:
	rm -rf $(BUILD_ROOT)

.PHONY: all framework assets samples test test-ee clean
