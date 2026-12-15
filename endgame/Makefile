# Builds endgame's libraries for the EE, one folder each: libegcore.a and the rest, in
# $(BUILD_ROOT)/endgame/lib. Run from the top-level Makefile, which puts the toolchain on PATH, or
# with PS2SDK and PATH set in the environment. common.mk has the rules, libs.mk what a program
# needs to link against them, and tickets/t100_library_split.md what goes where.

include libs.mk

all: $(EG_LIBRARIES)

$(EG_LIBRARIES):
	$(MAKE) -C $@

clean:
	rm -rf $(BUILD_ROOT)/endgame

.PHONY: all clean $(EG_LIBRARIES)
