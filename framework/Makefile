# Builds libps2fw.a, the framework, for the EE. Run from the top-level Makefile, which puts the
# toolchain on PATH, or with PS2SDK and PATH set in the environment.

PS2SDK ?= /usr/local/ps2dev/ps2sdk
EE_PREFIX ?= mips64r5900el-ps2-elf-
EE_CXX := $(EE_PREFIX)g++
EE_AR := $(EE_PREFIX)ar

# Out-of-tree output: ../build/endgame/framework beside the checkout, or under BUILD_ROOT if set.
BUILD_ROOT ?= $(abspath $(CURDIR)/../../build/endgame)
BUILD := $(BUILD_ROOT)/framework
LIB := $(BUILD)/libps2fw.a
SRCS := $(wildcard src/*.cpp)
OBJS := $(patsubst src/%.cpp,$(BUILD)/%.o,$(SRCS))
DEPS := $(OBJS:.o=.d)

EE_CXXFLAGS := -D_EE -G0 -O2 -Wall -Wextra -gdwarf-2 -gz -std=c++20 -fno-exceptions -fno-rtti \
	-Iinclude -isystem ../deps/json/single_include -I$(PS2SDK)/ee/include -I$(PS2SDK)/common/include $(EE_CXXFLAGS)

all: $(LIB)

$(LIB): $(OBJS)
	@mkdir -p $(dir $@)
	$(EE_AR) cru $@ $^

$(BUILD)/%.o: src/%.cpp
	@mkdir -p $(dir $@)
	$(EE_CXX) $(EE_CXXFLAGS) -MMD -MP -c $< -o $@

clean:
	rm -rf $(BUILD)

-include $(DEPS)

.PHONY: all clean
