# Top level: puts the ps2dev toolchain on PATH, builds the libraries, exports the assets from the
# Godot project, then builds the samples. The host tests need only the host compiler (and Godot,
# for the exporter's test, which is skipped without it).
#
# Build output lives out of tree, beside the checkout: ../build/endgame/{endgame,assets,samples,tests}.
# Override with BUILD_ROOT=<dir>; the sub-makefiles pick it up from the environment.

PS2DEV ?= /usr/local/ps2dev
PS2SDK ?= $(PS2DEV)/ps2sdk
export PS2DEV
export PS2SDK
export PATH := $(PS2DEV)/bin:$(PS2DEV)/ee/bin:$(PS2DEV)/dvp/bin:$(PS2SDK)/bin:$(PATH)

BUILD_ROOT ?= $(abspath $(CURDIR)/../build/endgame)
export BUILD_ROOT

# The samples start with a JSON configuration, samples/config/app.json: the video standard and the
# layout of the GS's memory. make CONFIG=<file> builds them with another, a path from here.
SAMPLES_CONFIG := $(if $(CONFIG),CONFIG=$(abspath $(CONFIG)))

# The Godot 4 mono binary for the asset export (GODOT); see tools/godot/godot.mk.
include tools/godot/godot.mk

all: endgame assets samples

endgame:
	$(MAKE) -C endgame

# The Godot project's export: builds the C# plugin, imports the assets and writes the .etx, .ems
# and .esc files to $(BUILD_ROOT)/assets.
assets:
	$(MAKE) -C tools/godot

samples: endgame assets
	$(MAKE) -C samples $(SAMPLES_CONFIG)

test:
	$(MAKE) -C tests

# The EE-side checks, for PCSX2 or a console: tests/ee_math.elf, and tests/ee_bunny.elf,
# tests/ee_clipping.elf and tests/ee_chessboard.elf, which run s04_bunny's, s02_clipping's and
# s05_chessboard's microprograms on their meshes, and tests/ee_water.elf, which runs s12_water's,
# and so want the samples built first.
test-ee: samples
	$(MAKE) -C tests ee

clean:
	rm -rf $(BUILD_ROOT)

.PHONY: all endgame assets samples test test-ee clean
