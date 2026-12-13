# Host tests: the encoders against ps2sdk's macros, the Packet alignment rules, the cube
# projection and the .gst and .vum headers, then the texture tool (tools/png2gs.py, needs python3
# with Pillow), then the Godot exporters: textures against that tool, and meshes read back with
# vum.py (these need the Godot 4 mono binary, see tools/godot/godot.mk, and are skipped without
# it). Needs only the host compiler and the ps2sdk headers otherwise. The ee target builds the
# EE-side math check, ee_math.elf, which needs the toolchain on PATH (the top-level Makefile's
# test-ee target does that) and runs on PCSX2 or a console.

include ../tools/godot/godot.mk
PS2SDK ?= /usr/local/ps2dev/ps2sdk
CXX ?= g++
PYTHON ?= python3
EE_PREFIX ?= mips64r5900el-ps2-elf-
EE_CXX := $(EE_PREFIX)g++

# Out-of-tree output: ../build/endgame/tests beside the checkout, or under BUILD_ROOT if set.
BUILD_ROOT ?= $(abspath $(CURDIR)/../../build/endgame)
BUILD := $(BUILD_ROOT)/tests

CXXFLAGS := -std=c++20 -O1 -g -Wall -Wextra -I../framework/include
REF_CXXFLAGS := -std=c++20 -O1 -g -w -D_EE -I$(PS2SDK)/ee/include -I$(PS2SDK)/common/include
EE_CXXFLAGS := -D_EE -G0 -O2 -Wall -Wextra -gdwarf-2 -gz -std=c++20 -fno-exceptions -fno-rtti \
	-I../framework/include -I$(PS2SDK)/ee/include -I$(PS2SDK)/common/include $(EE_CXXFLAGS)
EE_LDFLAGS := -T$(PS2SDK)/ee/startup/linkfile -L$(PS2SDK)/ee/lib -Wl,-zmax-page-size=128 $(EE_LDFLAGS)

all: run

run: $(BUILD)/test_encoders
	$(BUILD)/test_encoders
	$(PYTHON) test_png2gs.py
	$(MAKE) test-godot

# The Godot exporters through the same CLI the build uses: the textures against png2gs.py's, the
# meshes against what vum.py reads back. The project has to be built and imported first.
test-godot:
ifneq ($(wildcard $(GODOT)),)
	$(MAKE) -C ../tools/godot dll import
	$(PYTHON) test_godot_export.py
	$(PYTHON) test_godot_mesh.py
else
	@echo "tests: no Godot 4 mono binary found (GODOT), skipping test_godot_export.py and test_godot_mesh.py"
endif

$(BUILD)/test_encoders: $(BUILD)/test_encoders.o $(BUILD)/ps2sdk_reference.o
	$(CXX) -o $@ $^

$(BUILD)/test_encoders.o: test_encoders.cpp ps2sdk_reference.h
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(BUILD)/ps2sdk_reference.o: ps2sdk_reference.cpp ps2sdk_reference.h
	@mkdir -p $(dir $@)
	$(CXX) $(REF_CXXFLAGS) -c $< -o $@

ee: $(BUILD)/ee_math.elf

$(BUILD)/ee_math.elf: ee_math.cpp ../framework/include/ps2/math.h
	@mkdir -p $(dir $@)
	$(EE_CXX) $(EE_CXXFLAGS) $(EE_LDFLAGS) -o $@ $<

clean:
	rm -rf $(BUILD)

-include $(BUILD)/test_encoders.d

.PHONY: all run test-godot ee clean
