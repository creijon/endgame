# Host tests: the encoders against ps2sdk's macros, the Packet alignment rules, the cube
# projection, the .etx and .ems headers and s04_bunny's constants, frame chain and model of its
# microprogram, and the GS's memory (surfaces, texture pages and the chain that uploads a
# texture), then nlohmann/json with exceptions off as the EE build
# has it, then egScene's Scene and egApp's Config built the same way, then the texture tool (tools/png2gs.py, needs python3 with Pillow), then the
# Godot exporters: textures against that tool, meshes read back with vum.py, and scenes loaded by
# esc_dump, which is Scene's loader as a command (these need the Godot 4 mono binary, see
# tools/godot/godot.mk, and are skipped without it). Needs only the host compiler and the ps2sdk
# headers otherwise. The ee target builds the EE-side checks, ee_math.elf,
# ee_json.elf, ee_scene.elf, ee_bunny.elf, ee_clipping.elf, ee_chessboard.elf and ee_water.elf, which need the
# toolchain on PATH and, for the last five, the libraries built, and for the last four the samples
# as well (the top-level Makefile's test-ee target does both) and run on PCSX2 or a console.

include ../tools/godot/godot.mk
PS2SDK ?= /usr/local/ps2dev/ps2sdk
CXX ?= g++
PYTHON ?= python3
EE_PREFIX ?= mips64r5900el-ps2-elf-
EE_CXX := $(EE_PREFIX)g++

# Out-of-tree output: ../build/endgame/tests beside the checkout, or under BUILD_ROOT if set.
BUILD_ROOT ?= $(abspath $(CURDIR)/../../build/endgame)
BUILD := $(BUILD_ROOT)/tests
include ../endgame/libs.mk
SAMPLES_BUILD := $(BUILD_ROOT)/samples

CXXFLAGS := -std=c++20 -O1 -g -Wall -Wextra $(EG_INCLUDES) -I../samples/src -isystem ../deps/json/single_include
REF_CXXFLAGS := -std=c++20 -O1 -g -w -D_EE -I$(PS2SDK)/ee/include -I$(PS2SDK)/common/include
EE_CXXFLAGS := -D_EE -G0 -O2 -Wall -Wextra -gdwarf-2 -gz -std=c++20 -fno-exceptions -fno-rtti \
	$(EG_INCLUDES) -isystem ../deps/json/single_include -I$(PS2SDK)/ee/include -I$(PS2SDK)/common/include $(EE_CXXFLAGS)
EE_LDFLAGS := -T$(PS2SDK)/ee/startup/linkfile -L$(PS2SDK)/ee/lib -Wl,-zmax-page-size=128 $(EE_LDFLAGS)

all: run

run: $(BUILD)/test_encoders $(BUILD)/test_json $(BUILD)/test_scene $(BUILD)/test_config
	$(BUILD)/test_encoders
	$(BUILD)/test_json
	$(BUILD)/test_scene
	$(BUILD)/test_config ../samples/config/app.json
	$(PYTHON) test_png2gs.py
	$(MAKE) test-godot

# The Godot exporters through the same CLI the build uses: the textures against png2gs.py's, the
# meshes against what vum.py reads back, the scenes against what Scene's loader makes of them. The
# project has to be built and imported first.
test-godot: $(BUILD)/esc_dump
ifneq ($(wildcard $(GODOT)),)
	$(MAKE) -C ../tools/godot dll import
	$(PYTHON) test_godot_export.py
	$(PYTHON) test_godot_mesh.py
	ESC_DUMP=$(BUILD)/esc_dump $(PYTHON) test_godot_scene.py
else
	@echo "tests: no Godot 4 mono binary found (GODOT), skipping test_godot_export.py, test_godot_mesh.py and test_godot_scene.py"
endif

# The egGraphics sources the host test links as they are, to check the chain a frame builds, the
# pages the MemoryManager hands out, the GS packets that follow from surfaces and the chain that
# uploads a texture: hw.h's register accessors do nothing off the EE, and the test has a
# PacketBuffer of its own.
HOST_GRAPHICS_OBJS := $(BUILD)/host_frame_state.o $(BUILD)/host_dma.o $(BUILD)/host_surface.o \
	$(BUILD)/host_memory_manager.o $(BUILD)/host_display.o $(BUILD)/host_texture.o \
	$(BUILD)/host_shader.o $(BUILD)/host_dispatch_list.o
# and the camera controllers, which are plain arithmetic
HOST_DYNAMICS_OBJS := $(BUILD)/host_camera_controller.o
# and egGeo's Sphere
HOST_GEO_OBJS := $(BUILD)/host_geo.o
# and egIO's file table
HOST_IO_OBJS := $(BUILD)/host_files.o

$(BUILD)/test_encoders: $(BUILD)/test_encoders.o $(BUILD)/ps2sdk_reference.o $(HOST_GRAPHICS_OBJS) $(HOST_DYNAMICS_OBJS) $(HOST_GEO_OBJS) $(HOST_IO_OBJS)
	$(CXX) -o $@ $^

$(BUILD)/test_encoders.o: test_encoders.cpp ps2sdk_reference.h
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

# Exceptions off, as on the EE: that is the mode of the library the test is about.
$(BUILD)/test_json: test_json.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -fno-exceptions -fno-rtti -MMD -MP -o $@ $<

# egScene's Scene, which reads its files with that library: exceptions off for both halves.
$(BUILD)/test_scene: $(BUILD)/test_scene.o $(BUILD)/host_scene.o $(HOST_GEO_OBJS)
	$(CXX) -o $@ $^

$(BUILD)/test_scene.o: test_scene.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -fno-exceptions -fno-rtti -MMD -MP -c $< -o $@

$(BUILD)/host_scene.o: ../endgame/scene/src/scene.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -fno-exceptions -fno-rtti -MMD -MP -c $< -o $@

# egApp's Config, which reads its file with the same library ([t102]).
$(BUILD)/test_config: $(BUILD)/test_config.o $(BUILD)/host_config.o
	$(CXX) -o $@ $^

$(BUILD)/test_config.o: test_config.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -fno-exceptions -fno-rtti -MMD -MP -c $< -o $@

$(BUILD)/host_config.o: ../endgame/app/src/config.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -fno-exceptions -fno-rtti -MMD -MP -c $< -o $@

# Scene's loader as a command, which prints what a .esc file loads as: the Godot scene test's reader.
$(BUILD)/esc_dump: $(BUILD)/esc_dump.o $(BUILD)/host_scene.o $(HOST_GEO_OBJS)
	$(CXX) -o $@ $^

$(BUILD)/esc_dump.o: esc_dump.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -fno-exceptions -fno-rtti -MMD -MP -c $< -o $@

$(BUILD)/host_%.o: ../endgame/graphics/src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(BUILD)/host_%.o: ../endgame/dynamics/src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(BUILD)/host_%.o: ../endgame/geo/src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(BUILD)/host_%.o: ../endgame/io/src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(BUILD)/ps2sdk_reference.o: ps2sdk_reference.cpp ps2sdk_reference.h
	@mkdir -p $(dir $@)
	$(CXX) $(REF_CXXFLAGS) -c $< -o $@

ee: $(BUILD)/ee_math.elf $(BUILD)/ee_json.elf $(BUILD)/ee_scene.elf $(BUILD)/ee_bunny.elf $(BUILD)/ee_clipping.elf \
	$(BUILD)/ee_chessboard.elf $(BUILD)/ee_water.elf

$(BUILD)/ee_math.elf: ee_math.cpp ../endgame/core/include/core/math.h
	@mkdir -p $(dir $@)
	$(EE_CXX) $(EE_CXXFLAGS) $(EE_LDFLAGS) -o $@ $<

$(BUILD)/ee_json.elf: test_json.cpp
	@mkdir -p $(dir $@)
	$(EE_CXX) $(EE_CXXFLAGS) $(EE_LDFLAGS) -MMD -MP -o $@ $<

# The scene test again, against the libraries as the EE has them.
$(BUILD)/ee_scene.o: test_scene.cpp
	@mkdir -p $(dir $@)
	$(EE_CXX) $(EE_CXXFLAGS) -MMD -MP -c $< -o $@

$(BUILD)/ee_scene.elf: $(BUILD)/ee_scene.o $(EG_LIB_FILES)
	$(EE_CXX) $(EE_LDFLAGS) -O2 -o $@ $(BUILD)/ee_scene.o $(EG_LIBS)

# The bunny check runs s04_bunny's microprogram on s04_bunny's mesh, both as the samples' build
# left them, through the libraries.
BUNNY_OBJS := $(SAMPLES_BUILD)/s04_bunny_vu1_prog.o $(SAMPLES_BUILD)/s04_assets.o

$(BUILD)/ee_bunny.o: ee_bunny.cpp
	@mkdir -p $(dir $@)
	$(EE_CXX) $(EE_CXXFLAGS) -I../samples/src -MMD -MP -c $< -o $@

$(BUILD)/ee_bunny.elf: $(BUILD)/ee_bunny.o $(BUNNY_OBJS) $(EG_LIB_FILES)
	$(EE_CXX) $(EE_LDFLAGS) -O2 -o $@ $(BUILD)/ee_bunny.o $(BUNNY_OBJS) $(EG_LIBS)

# The clipping check runs s02_clipping's microprogram on s02_clipping's mesh in the same way.
CLIPPING_OBJS := $(SAMPLES_BUILD)/s02_clipping_vu1_prog.o $(SAMPLES_BUILD)/s02_assets.o

$(BUILD)/ee_clipping.o: ee_clipping.cpp
	@mkdir -p $(dir $@)
	$(EE_CXX) $(EE_CXXFLAGS) -I../samples/src -MMD -MP -c $< -o $@

$(BUILD)/ee_clipping.elf: $(BUILD)/ee_clipping.o $(CLIPPING_OBJS) $(EG_LIB_FILES)
	$(EE_CXX) $(EE_LDFLAGS) -O2 -o $@ $(BUILD)/ee_clipping.o $(CLIPPING_OBJS) $(EG_LIBS)

# The chessboard check runs s05_chessboard's own microprogram on the chess pieces in the same way.
CHESSBOARD_OBJS := $(SAMPLES_BUILD)/s05_chessboard_vu1_prog.o $(SAMPLES_BUILD)/s05_assets.o

$(BUILD)/ee_chessboard.o: ee_chessboard.cpp
	@mkdir -p $(dir $@)
	$(EE_CXX) $(EE_CXXFLAGS) -I../samples/src -MMD -MP -c $< -o $@

$(BUILD)/ee_chessboard.elf: $(BUILD)/ee_chessboard.o $(CHESSBOARD_OBJS) $(EG_LIB_FILES)
	$(EE_CXX) $(EE_LDFLAGS) -O2 -o $@ $(BUILD)/ee_chessboard.o $(CHESSBOARD_OBJS) $(EG_LIBS)

# The water check runs s12_water's microprogram, which needs no mesh.
WATER_OBJS := $(SAMPLES_BUILD)/s12_water_vu1_prog.o

$(BUILD)/ee_water.o: ee_water.cpp
	@mkdir -p $(dir $@)
	$(EE_CXX) $(EE_CXXFLAGS) -I../samples/src -MMD -MP -c $< -o $@

$(BUILD)/ee_water.elf: $(BUILD)/ee_water.o $(WATER_OBJS) $(EG_LIB_FILES)
	$(EE_CXX) $(EE_LDFLAGS) -O2 -o $@ $(BUILD)/ee_water.o $(WATER_OBJS) $(EG_LIBS)

clean:
	rm -rf $(BUILD)

-include $(BUILD)/test_encoders.d $(BUILD)/host_frame_state.d $(BUILD)/host_dma.d $(BUILD)/host_surface.d $(BUILD)/host_memory_manager.d $(BUILD)/host_display.d $(BUILD)/host_texture.d $(BUILD)/host_shader.d $(BUILD)/host_dispatch_list.d $(BUILD)/host_camera_controller.d $(BUILD)/host_geo.d $(BUILD)/host_files.d $(BUILD)/ee_bunny.d $(BUILD)/ee_clipping.d $(BUILD)/ee_chessboard.d $(BUILD)/ee_water.d $(BUILD)/test_json.d $(BUILD)/ee_json.d $(BUILD)/test_scene.d $(BUILD)/host_scene.d $(BUILD)/ee_scene.d $(BUILD)/esc_dump.d $(BUILD)/test_config.d $(BUILD)/host_config.d

.PHONY: all run test-godot ee clean
