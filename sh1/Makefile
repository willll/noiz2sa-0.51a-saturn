# The smoke module for the CD block's SH-1, built with the module kit of
# Sega-Saturn-CDblock-SH1-Demo. tools/build_sh1_smoke.sh runs this in that demo's SH-1 GCC image
# with KIT_DIR naming its src/module-kit/, then packages the result into cd/data/SMOKE.BIN.

KIT_DIR ?= ../../Sega-Saturn-CDblock-SH1-Demo/src/module-kit/
MODULE = smoke
MODULE_SOURCES = smoke-module.c
include $(KIT_DIR)module.mk
