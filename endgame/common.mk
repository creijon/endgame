# The rules every library of endgame is built with. A library's Makefile sets
#   LIBRARY   its folder's name, graphics: the library egGraphics of the table
#   DEPENDS   the libraries whose headers it may include, as tickets/t100_library_split.md lists
#             them: nothing else is on its include path, so the table is the compiler's too
#   INCLUDES  optional: more include flags, for third-party headers
# and includes this file. The result is libeg<LIBRARY>.a, libeggraphics.a, in
# $(BUILD_ROOT)/endgame/lib, with the objects in $(BUILD_ROOT)/endgame/<LIBRARY>. A library with no
# sources yet makes an empty archive, so that everything can link against all of them from the start.

PS2SDK ?= /usr/local/ps2dev/ps2sdk
EE_PREFIX ?= mips64r5900el-ps2-elf-
EE_CXX := $(EE_PREFIX)g++
EE_AR := $(EE_PREFIX)ar

BUILD_ROOT ?= $(abspath $(CURDIR)/../../../build/endgame)
BUILD := $(BUILD_ROOT)/endgame/$(LIBRARY)
LIB := $(BUILD_ROOT)/endgame/lib/libeg$(LIBRARY).a
SRCS := $(wildcard src/*.cpp)
OBJS := $(patsubst src/%.cpp,$(BUILD)/%.o,$(SRCS))
DEPS := $(OBJS:.o=.d)

EE_CXXFLAGS := -D_EE -G0 -O2 -Wall -Wextra -gdwarf-2 -gz -std=c++20 -fno-exceptions -fno-rtti \
	-Iinclude $(foreach d,$(DEPENDS),-I../$(d)/include) $(INCLUDES) \
	-I$(PS2SDK)/ee/include -I$(PS2SDK)/common/include $(EE_CXXFLAGS)

all: $(LIB)

$(LIB): $(OBJS) Makefile ../common.mk
	@mkdir -p $(dir $@)
	rm -f $@
	$(EE_AR) crs $@ $(OBJS)

$(BUILD)/%.o: src/%.cpp
	@mkdir -p $(dir $@)
	$(EE_CXX) $(EE_CXXFLAGS) -MMD -MP -c $< -o $@

clean:
	rm -rf $(BUILD) $(LIB)

-include $(DEPS)

.PHONY: all clean
