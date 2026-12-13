# Finds the Godot 4 mono editor binary for the asset export. GODOT given on the command line or
# in the environment wins, then a Godot_v4*mono* install under ~/Applications, then godot on PATH.
GODOT ?= $(firstword $(wildcard $(HOME)/Applications/Godot_v4*mono*/Godot_v4*mono*.x86_64) $(shell command -v godot 2>/dev/null))
export GODOT
