# The Godot project's export: builds the C# plugin with dotnet, then runs Godot headlessly to
# write every texture resource under assets/ as a .gst file into $(BUILD_ROOT)/assets. Run from
# the top-level Makefile (make assets) or here. Needs the Godot 4.6 mono editor binary (GODOT, see
# godot.mk) and the .NET SDK.

include godot.mk
DOTNET ?= dotnet

BUILD_ROOT ?= $(abspath $(CURDIR)/../../../build/endgame)
OUT := $(BUILD_ROOT)/assets
DLL := .godot/mono/temp/bin/Debug/endgame_tools.dll
SOURCES := $(shell find addons -name '*.cs') endgame_tools.csproj
ASSETS := $(shell find assets -name '*.tres' -o -name '*.png')
STAMP := $(OUT)/.exported

all: $(STAMP)

dll: $(DLL)

$(DLL): $(SOURCES)
	$(DOTNET) build endgame_tools.csproj -nologo -v q

$(STAMP): $(DLL) $(ASSETS)
	@test -n "$(GODOT)" -a -x "$(GODOT)" || { echo "tools/godot: no Godot 4 mono binary found; pass GODOT=/path/to/Godot_v4.6.2-stable_mono_linux.x86_64 (see README)"; exit 1; }
	$(GODOT) --headless --path . --script res://addons/endgame/ExportCli.cs -- export --out $(OUT)
	@touch $@

clean:
	rm -rf $(OUT) .godot/mono/temp/bin .godot/mono/temp/obj

.PHONY: all dll clean
