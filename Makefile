# Top level: puts the ps2dev toolchain on PATH, builds the framework, then the samples. The host
# tests need only the host compiler.
#
# Build output lives out of tree, beside the checkout: ../build/endgame/{framework,samples,tests}.
# Override with BUILD_ROOT=<dir>; the sub-makefiles pick it up from the environment.

PS2DEV ?= /usr/local/ps2dev
PS2SDK ?= $(PS2DEV)/ps2sdk
export PS2DEV
export PS2SDK
export PATH := $(PS2DEV)/bin:$(PS2DEV)/ee/bin:$(PS2DEV)/dvp/bin:$(PS2SDK)/bin:$(PATH)

BUILD_ROOT ?= $(abspath $(CURDIR)/../build/endgame)
export BUILD_ROOT

all: framework samples

framework:
	$(MAKE) -C framework

samples: framework
	$(MAKE) -C samples

test:
	$(MAKE) -C tests

# The EE-side math check: builds tests/ee_math.elf for PCSX2 or a console.
test-ee:
	$(MAKE) -C tests ee

clean:
	rm -rf $(BUILD_ROOT)

.PHONY: all framework samples test test-ee clean
