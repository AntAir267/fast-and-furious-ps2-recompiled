BIN = faf
ELF ?= $(HOME)/.local/share/fastfurious-native/disc/SLUS_214.49
# AntStation pinned by release (git submodule third_party/antstation). SDL3 and the translator's
# Python (rabbitizer) come from the AntStation copy that builds the game, set up as its README says;
# local.mk (optional, not published) can point them elsewhere.
PS2BOX ?= third_party/antstation
-include local.mk
TOOLKIT ?= $(PS2BOX)
SDL3   ?= $(TOOLKIT)/third_party/sdl3
PY     ?= $(TOOLKIT)/.venv/bin/python -I
include $(PS2BOX)/ps2box.mk
