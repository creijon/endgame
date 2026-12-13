# Builds the sample ELFs against the framework's libps2fw.a. Run from the top-level Makefile,
# which builds the framework first and puts the toolchain on PATH.

PS2SDK ?= /usr/local/ps2dev/ps2sdk
EE_PREFIX ?= mips64r5900el-ps2-elf-
EE_CXX := $(EE_PREFIX)g++
EE_DVP ?= dvp-as
EE_VCL ?= openvcl
PYTHON ?= python3
PNG2GS := ../tools/png2gs.py

# Out-of-tree output: ../build/endgame/samples beside the checkout, or under BUILD_ROOT if set. The
# framework's library is found under the same root.
BUILD_ROOT ?= $(abspath $(CURDIR)/../../build/endgame)
BUILD := $(BUILD_ROOT)/samples
FRAMEWORK := ../framework
FRAMEWORK_BUILD := $(BUILD_ROOT)/framework
LIB := $(FRAMEWORK_BUILD)/libps2fw.a
LINKFILE := $(PS2SDK)/ee/startup/linkfile

EE_CXXFLAGS := -D_EE -G0 -O2 -Wall -Wextra -gdwarf-2 -gz -std=c++20 -fno-exceptions -fno-rtti \
	-I$(FRAMEWORK)/include -I$(PS2SDK)/ee/include -I$(PS2SDK)/common/include $(EE_CXXFLAGS)
EE_LDFLAGS := -T$(LINKFILE) -L$(PS2SDK)/ee/lib -Wl,-zmax-page-size=128 $(EE_LDFLAGS)
EE_LIBS := -L$(FRAMEWORK_BUILD) -lps2fw $(EE_LIBS)

# Pass a frame limit for emulator runs: make CUBE_MAX_FRAMES=600
CUBE_MAX_FRAMES ?= 0

ELFS := $(BUILD)/s01_cube.elf $(BUILD)/s01_cube_vu1.elf $(BUILD)/s01_cube_vu1_hand.elf

# Textures are pre-processed by tools/png2gs.py into .gst files: a header and a GS packet that
# uploads the texture to the pages given here. The presenter's two 640x512 PSMCT32 frame buffers
# and the PSMZ32 Z buffer end at page 480, which leaves 32 pages (256 KB).
UVMAPPING_FLAGS ?= --psm t4 --quantize popular --page 480
TEXTURES := $(BUILD)/assets/uvmapping.gst

all: $(ELFS) $(TEXTURES)

$(BUILD)/assets/uvmapping.gst: assets/textures/uvmapping.png $(PNG2GS)
	@mkdir -p $(dir $@)
	$(PYTHON) $(PNG2GS) encode $< -o $@ $(UVMAPPING_FLAGS)

$(BUILD)/s01_cube.o: src/s01_cube.cpp
	@mkdir -p $(dir $@)
	$(EE_CXX) $(EE_CXXFLAGS) -DCUBE_VU1=0 -DCUBE_MAX_FRAMES=$(CUBE_MAX_FRAMES) -MMD -MP -c $< -o $@

$(BUILD)/s01_cube_vu1.o: src/s01_cube.cpp
	@mkdir -p $(dir $@)
	$(EE_CXX) $(EE_CXXFLAGS) -DCUBE_VU1=1 -DCUBE_MAX_FRAMES=$(CUBE_MAX_FRAMES) -MMD -MP -c $< -o $@

$(BUILD)/s01_cube_vu1_hand.o: src/s01_cube.cpp
	@mkdir -p $(dir $@)
	$(EE_CXX) $(EE_CXXFLAGS) -DCUBE_VU1=2 -DCUBE_MAX_FRAMES=$(CUBE_MAX_FRAMES) -MMD -MP -c $< -o $@

# VU1 programs are VCL source: openvcl schedules them into a .vsm in the build directory, which
# dvp-as assembles.
$(BUILD)/%_prog.vsm: src/%.vcl
	@mkdir -p $(dir $@)
	$(EE_VCL) -o $@ $<

$(BUILD)/%_prog.o: $(BUILD)/%_prog.vsm
	$(EE_DVP) $< -o $@

# The hand-scheduled program is dvp-as source as it stands.
$(BUILD)/s01_cube_vu1_hand_prog.o: src/s01_cube_vu1_hand.vsm
	@mkdir -p $(dir $@)
	$(EE_DVP) $< -o $@

$(BUILD)/s01_cube.elf: $(BUILD)/s01_cube.o $(LIB)
	$(EE_CXX) $(EE_LDFLAGS) -O2 -o $@ $< $(EE_LIBS)

$(BUILD)/s01_cube_vu1.elf: $(BUILD)/s01_cube_vu1.o $(BUILD)/s01_cube_vu1_prog.o $(LIB)
	$(EE_CXX) $(EE_LDFLAGS) -O2 -o $@ $(BUILD)/s01_cube_vu1.o $(BUILD)/s01_cube_vu1_prog.o $(EE_LIBS)

$(BUILD)/s01_cube_vu1_hand.elf: $(BUILD)/s01_cube_vu1_hand.o $(BUILD)/s01_cube_vu1_hand_prog.o $(LIB)
	$(EE_CXX) $(EE_LDFLAGS) -O2 -o $@ $(BUILD)/s01_cube_vu1_hand.o $(BUILD)/s01_cube_vu1_hand_prog.o $(EE_LIBS)

clean:
	rm -rf $(BUILD)

-include $(BUILD)/s01_cube.d $(BUILD)/s01_cube_vu1.d $(BUILD)/s01_cube_vu1_hand.d

.SECONDARY: $(BUILD)/s01_cube_vu1_prog.vsm

.PHONY: all clean
