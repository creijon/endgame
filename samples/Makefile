# Builds the sample ELFs against endgame's libraries (../endgame/libs.mk). Run from the top-level Makefile,
# which builds the libraries and exports the assets first and puts the toolchain on PATH.

PS2SDK ?= /usr/local/ps2dev/ps2sdk
EE_PREFIX ?= mips64r5900el-ps2-elf-
EE_CXX := $(EE_PREFIX)g++
EE_DVP ?= dvp-as
EE_VCL ?= openvcl

# Out-of-tree output: ../build/endgame/samples beside the checkout, or under BUILD_ROOT if set. The
# libraries and the exported assets are found under the same root.
BUILD_ROOT ?= $(abspath $(CURDIR)/../../build/endgame)
BUILD := $(BUILD_ROOT)/samples
ASSETS := $(BUILD_ROOT)/assets
include ../endgame/libs.mk
LIB := $(EG_LIB_FILES)
LINKFILE := $(PS2SDK)/ee/startup/linkfile

EE_CXXFLAGS := -D_EE -G0 -O2 -Wall -Wextra -gdwarf-2 -gz -std=c++20 -fno-exceptions -fno-rtti \
	$(EG_INCLUDES) -isystem ../deps/json/single_include -I$(PS2SDK)/ee/include -I$(PS2SDK)/common/include $(EE_CXXFLAGS)
EE_LDFLAGS := -T$(LINKFILE) -L$(PS2SDK)/ee/lib -Wl,-zmax-page-size=128 $(EE_LDFLAGS)
EE_LIBS := $(EG_LIBS) $(EE_LIBS)

# Pass a frame limit for emulator runs: make MAX_FRAMES=600. CUBE_MAX_FRAMES limits the cubes alone.
MAX_FRAMES ?= 0
CUBE_MAX_FRAMES ?= $(MAX_FRAMES)

ELFS := $(BUILD)/s01_cube.elf $(BUILD)/s01_cube_vu1.elf $(BUILD)/s01_cube_vu1_hand.elf \
	$(BUILD)/s02_clipping.elf \
	$(BUILD)/s03_textured_cube.elf $(BUILD)/s03_textured_cube_vu1.elf \
	$(BUILD)/s04_bunny.elf \
	$(BUILD)/s05_chessboard.elf \
	$(BUILD)/s12_water.elf

# The configuration the samples start with is a JSON file (../endgame/app/include/app/config.h):
# the video standard and the layout of the GS's memory. src/config.S embeds it in every ELF, and
# make CONFIG=<file> picks another. config.path holds the path last built with, so that a change of
# file is a change the build sees.
CONFIG ?= config/app.json
CONFIG_JSON := $(abspath $(CONFIG))
CONFIG_OBJ := $(BUILD)/config.o

# Textures are .etx files from the Godot project's export (make assets at the top level, or make
# -C ../tools/godot): a header and the texels as GS IMAGE packets. Where a texture goes in GS
# memory is decided when it is loaded. s03_assets.S and s12_assets.S embed them in the ELFs as
# they are.
UVMAPPING_ETX := $(ASSETS)/uvmapping.etx
SKY_ETX := $(ASSETS)/sky.etx

# Meshes are .ems files from the same export: a header and a DMA chain for VIF1 that unpacks the
# mesh a packet at a time and runs a microprogram on each. Scenes are .esc files: JSON text that
# names its meshes. The App loads a scene and its meshes by name from files (io/files.h), which
# s02_assets.S, s04_assets.S and s05_assets.S link into the ELFs with io/embed.inc.
CLIPPING_ASSETS := $(ASSETS)/clipping.esc $(ASSETS)/checkerboard.ems
BUNNY_ASSETS := $(ASSETS)/bunny.esc $(ASSETS)/stanford-bunny.ems
CHESS_ASSETS := $(ASSETS)/chess.esc \
	$(foreach mesh,chessboard pawn rook knight bishop queen king,$(ASSETS)/$(mesh).ems)

all: $(ELFS)

$(ASSETS)/%.etx $(ASSETS)/%.ems $(ASSETS)/%.esc:
	$(MAKE) -C ../tools/godot

$(BUILD)/config.path: FORCE
	@mkdir -p $(dir $@)
	@echo '$(CONFIG_JSON)' | cmp -s - $@ || echo '$(CONFIG_JSON)' > $@

$(CONFIG_OBJ): src/config.S $(CONFIG_JSON) $(BUILD)/config.path
	@mkdir -p $(dir $@)
	$(EE_CXX) -DCONFIG_JSON=$(CONFIG_JSON) -c $< -o $@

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

$(BUILD)/s01_cube.elf: $(BUILD)/s01_cube.o $(CONFIG_OBJ) $(LIB)
	$(EE_CXX) $(EE_LDFLAGS) -O2 -o $@ $< $(CONFIG_OBJ) $(EE_LIBS)

$(BUILD)/s01_cube_vu1.elf: $(BUILD)/s01_cube_vu1.o $(BUILD)/s01_cube_vu1_prog.o $(CONFIG_OBJ) $(LIB)
	$(EE_CXX) $(EE_LDFLAGS) -O2 -o $@ $(BUILD)/s01_cube_vu1.o $(BUILD)/s01_cube_vu1_prog.o $(CONFIG_OBJ) $(EE_LIBS)

$(BUILD)/s01_cube_vu1_hand.elf: $(BUILD)/s01_cube_vu1_hand.o $(BUILD)/s01_cube_vu1_hand_prog.o $(CONFIG_OBJ) $(LIB)
	$(EE_CXX) $(EE_LDFLAGS) -O2 -o $@ $(BUILD)/s01_cube_vu1_hand.o $(BUILD)/s01_cube_vu1_hand_prog.o $(CONFIG_OBJ) $(EE_LIBS)

# s02: the checkerboard, VU1 (PATH1) only, with its scene and mesh embedded. The controller is read
# through the ps2sdk's libpad, which egInput's Controller wraps.
$(BUILD)/s02_clipping.o: src/s02_clipping.cpp
	@mkdir -p $(dir $@)
	$(EE_CXX) $(EE_CXXFLAGS) -DCLIPPING_MAX_FRAMES=$(MAX_FRAMES) -MMD -MP -c $< -o $@

$(BUILD)/s02_assets.o: src/s02_assets.S $(CLIPPING_ASSETS)
	@mkdir -p $(dir $@)
	$(EE_CXX) $(EG_INCLUDES) -DASSETS=$(ASSETS) -c $< -o $@

$(BUILD)/s02_clipping.elf: $(BUILD)/s02_clipping.o $(BUILD)/s02_clipping_vu1_prog.o $(BUILD)/s02_assets.o $(CONFIG_OBJ) $(LIB)
	$(EE_CXX) $(EE_LDFLAGS) -O2 -o $@ $(BUILD)/s02_clipping.o $(BUILD)/s02_clipping_vu1_prog.o $(BUILD)/s02_assets.o $(CONFIG_OBJ) $(EE_LIBS)

# s03: the textured cube, EE (PATH3) and VU1 (PATH1) builds, with the texture embedded.
$(BUILD)/s03_textured_cube.o: src/s03_textured_cube.cpp
	@mkdir -p $(dir $@)
	$(EE_CXX) $(EE_CXXFLAGS) -DCUBE_VU1=0 -DCUBE_MAX_FRAMES=$(CUBE_MAX_FRAMES) -MMD -MP -c $< -o $@

$(BUILD)/s03_textured_cube_vu1.o: src/s03_textured_cube.cpp
	@mkdir -p $(dir $@)
	$(EE_CXX) $(EE_CXXFLAGS) -DCUBE_VU1=1 -DCUBE_MAX_FRAMES=$(CUBE_MAX_FRAMES) -MMD -MP -c $< -o $@

$(BUILD)/s03_assets.o: src/s03_assets.S $(UVMAPPING_ETX)
	@mkdir -p $(dir $@)
	$(EE_CXX) -DUVMAPPING_ETX=$(UVMAPPING_ETX) -c $< -o $@

$(BUILD)/s03_textured_cube.elf: $(BUILD)/s03_textured_cube.o $(BUILD)/s03_assets.o $(CONFIG_OBJ) $(LIB)
	$(EE_CXX) $(EE_LDFLAGS) -O2 -o $@ $(BUILD)/s03_textured_cube.o $(BUILD)/s03_assets.o $(CONFIG_OBJ) $(EE_LIBS)

$(BUILD)/s03_textured_cube_vu1.elf: $(BUILD)/s03_textured_cube_vu1.o $(BUILD)/s03_textured_cube_vu1_prog.o $(BUILD)/s03_assets.o $(CONFIG_OBJ) $(LIB)
	$(EE_CXX) $(EE_LDFLAGS) -O2 -o $@ $(BUILD)/s03_textured_cube_vu1.o $(BUILD)/s03_textured_cube_vu1_prog.o $(BUILD)/s03_assets.o $(CONFIG_OBJ) $(EE_LIBS)

# s04: the bunny, VU1 (PATH1) only, with its scene and mesh embedded.
$(BUILD)/s04_bunny.o: src/s04_bunny.cpp
	@mkdir -p $(dir $@)
	$(EE_CXX) $(EE_CXXFLAGS) -DBUNNY_MAX_FRAMES=$(MAX_FRAMES) -MMD -MP -c $< -o $@

$(BUILD)/s04_assets.o: src/s04_assets.S $(BUNNY_ASSETS)
	@mkdir -p $(dir $@)
	$(EE_CXX) $(EG_INCLUDES) -DASSETS=$(ASSETS) -c $< -o $@

$(BUILD)/s04_bunny.elf: $(BUILD)/s04_bunny.o $(BUILD)/s04_bunny_vu1_prog.o $(BUILD)/s04_assets.o $(CONFIG_OBJ) $(LIB)
	$(EE_CXX) $(EE_LDFLAGS) -O2 -o $@ $(BUILD)/s04_bunny.o $(BUILD)/s04_bunny_vu1_prog.o $(BUILD)/s04_assets.o $(CONFIG_OBJ) $(EE_LIBS)

# s05: the chess scene, VU1 (PATH1) only, with the scene and its meshes embedded. Two
# microprograms: s02's draws the board, s05's own the pieces.
$(BUILD)/s05_chessboard.o: src/s05_chessboard.cpp
	@mkdir -p $(dir $@)
	$(EE_CXX) $(EE_CXXFLAGS) -DCHESSBOARD_MAX_FRAMES=$(MAX_FRAMES) -MMD -MP -c $< -o $@

$(BUILD)/s05_assets.o: src/s05_assets.S $(CHESS_ASSETS)
	@mkdir -p $(dir $@)
	$(EE_CXX) $(EG_INCLUDES) -DASSETS=$(ASSETS) -c $< -o $@

$(BUILD)/s05_chessboard.elf: $(BUILD)/s05_chessboard.o $(BUILD)/s02_clipping_vu1_prog.o $(BUILD)/s05_chessboard_vu1_prog.o $(BUILD)/s05_assets.o $(CONFIG_OBJ) $(LIB)
	$(EE_CXX) $(EE_LDFLAGS) -O2 -o $@ $(BUILD)/s05_chessboard.o $(BUILD)/s02_clipping_vu1_prog.o $(BUILD)/s05_chessboard_vu1_prog.o $(BUILD)/s05_assets.o $(CONFIG_OBJ) $(EE_LIBS)

# s12: the water, VU1 (PATH1) only, with the sky map embedded. The microprogram makes the vertices.
$(BUILD)/s12_water.o: src/s12_water.cpp
	@mkdir -p $(dir $@)
	$(EE_CXX) $(EE_CXXFLAGS) -DWATER_MAX_FRAMES=$(MAX_FRAMES) -MMD -MP -c $< -o $@

$(BUILD)/s12_assets.o: src/s12_assets.S $(SKY_ETX)
	@mkdir -p $(dir $@)
	$(EE_CXX) -DSKY_ETX=$(SKY_ETX) -c $< -o $@

$(BUILD)/s12_water.elf: $(BUILD)/s12_water.o $(BUILD)/s12_water_vu1_prog.o $(BUILD)/s12_assets.o $(CONFIG_OBJ) $(LIB)
	$(EE_CXX) $(EE_LDFLAGS) -O2 -o $@ $(BUILD)/s12_water.o $(BUILD)/s12_water_vu1_prog.o $(BUILD)/s12_assets.o $(CONFIG_OBJ) $(EE_LIBS)

clean:
	rm -rf $(BUILD)

-include $(BUILD)/s01_cube.d $(BUILD)/s01_cube_vu1.d $(BUILD)/s01_cube_vu1_hand.d $(BUILD)/s02_clipping.d \
	$(BUILD)/s03_textured_cube.d $(BUILD)/s03_textured_cube_vu1.d $(BUILD)/s04_bunny.d \
	$(BUILD)/s05_chessboard.d $(BUILD)/s12_water.d

.SECONDARY: $(BUILD)/s01_cube_vu1_prog.vsm $(BUILD)/s02_clipping_vu1_prog.vsm \
	$(BUILD)/s03_textured_cube_vu1_prog.vsm \
	$(BUILD)/s04_bunny_vu1_prog.vsm $(BUILD)/s05_chessboard_vu1_prog.vsm \
	$(BUILD)/s12_water_vu1_prog.vsm

FORCE:

.PHONY: all clean FORCE
