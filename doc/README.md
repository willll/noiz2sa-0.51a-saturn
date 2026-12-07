# Documentation Index

This folder is a navigation page for the Saturn port docs. The main project overview lives in [../README.md](../README.md), and the detailed guides below cover the rest.

## Build and Packaging

- [BUILD_GUIDE.md](BUILD_GUIDE.md) - Toolchain, `build_and_deploy.sh`, build options, CD image and music tracks
- [AGENTS.md](AGENTS.md) - Short orientation for coding agents

## Hardware and Testing

- [HW_DEBUG_GUIDE.md](HW_DEBUG_GUIDE.md) - HW_DEBUG cartridge build and hardware upload flow
- [REAL_HARDWARE_TESTING.md](REAL_HARDWARE_TESTING.md) - PSU REST API and end-to-end hardware testing
- [../Tests/BULLETML_PARITY_TEST_README.md](../Tests/BULLETML_PARITY_TEST_README.md) - BulletML parity and campaign test notes

## Runtime and Data Formats

- [DRAWING_SYSTEM.md](DRAWING_SYSTEM.md) - How a frame reaches the screen, and rules learned on hardware
- [BINARY_FORMAT.md](BINARY_FORMAT.md) - BulletML binary format specification
- [../src/bulletml_binary/BINARY_PARSER_README.md](../src/bulletml_binary/BINARY_PARSER_README.md) - Header-only parser integration guide

## Tooling and Support Libraries

- [../tools/README.md](../tools/README.md) - Emulator wrappers, converter usage, and performance tools
- [../src/ponesound/Readme.md](../src/ponesound/Readme.md) - Ponesound-SRL wrapper notes
- [../src/smpc/Readme.md](../src/smpc/Readme.md) - SMPC helper module notes
- [../src/backup/Readme.md](../src/backup/Readme.md) - Backup module notes

The Ponesound, SMPC and Backup readmes are the upstream projects' own. Their setup steps
(copying the module into SaturnRingLib, `MODULES_EXTRA` in a Makefile) don't apply here:
this repository keeps the modules in `src/` and `CMakeLists.txt` builds them with the game.

## Historical Context

The original upstream README is preserved in the top-level [../README.md](../README.md) as the historical section.