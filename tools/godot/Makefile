# The Godot project's export: builds the C# plugin with dotnet, has Godot import the assets, then
# runs Godot headlessly to write every texture resource under assets/ as a .etx file, every mesh
# resource as a .ems file and every scene resource as a .esc file into $(BUILD_ROOT)/assets. Run
# from the top-level Makefile (make assets) or here. Needs the Godot 4.6 mono editor binary
# (GODOT, see godot.mk) and the .NET SDK.
#
# The import is what the editor does when it opens the project: models go through Godot's
# importers into .godot/imported, which is not in the repository, and a mesh resource cannot be
# loaded until its model is there. It is redone when an asset changes; the plugin is built before
# it only so that the editor finds its scripts.

include godot.mk
DOTNET ?= dotnet

BUILD_ROOT ?= $(abspath $(CURDIR)/../../../build/endgame)
OUT := $(BUILD_ROOT)/assets
DLL := .godot/mono/temp/bin/Debug/endgame_tools.dll
SOURCES := $(shell find addons labs -name '*.cs') endgame_tools.csproj
ASSETS := $(shell find assets -type f)
IMPORTED := .godot/imported/.endgame-imported
STAMP := $(OUT)/.exported
NEED_GODOT = @test -n "$(GODOT)" -a -x "$(GODOT)" || { echo "tools/godot: no Godot 4 mono binary found; pass GODOT=/path/to/Godot_v4.6.2-stable_mono_linux.x86_64 (see README)"; exit 1; }

all: $(STAMP)

dll: $(DLL)

import: $(IMPORTED)

$(DLL): $(SOURCES)
	$(DOTNET) build endgame_tools.csproj -nologo -v q

$(IMPORTED): $(ASSETS) | $(DLL)
	$(NEED_GODOT)
	$(GODOT) --headless --path . --import
	@mkdir -p $(dir $@) && touch $@

$(STAMP): $(DLL) $(IMPORTED) $(ASSETS)
	$(NEED_GODOT)
	$(GODOT) --headless --path . --script res://addons/endgame/ExportCli.cs -- export --out $(OUT)
	@touch $@

clean:
	rm -rf $(OUT) $(IMPORTED) .godot/mono/temp/bin .godot/mono/temp/obj

.PHONY: all dll import clean
