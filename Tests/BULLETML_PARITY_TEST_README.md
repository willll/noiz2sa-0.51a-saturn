# BulletML Parity and Collision Tests

What two of the CTest suites check, and how they run. The full list of tests and the
commands to run them are in the project [README](../README.md#testing).

Both run Saturn code on the emulated SH-2 in Mednafen. (The parity test was first
written, in April 2026, as a PC program built with g++; that version no longer exists.)

| CTest name | Script | Test CD | Log |
|------------|--------|---------|-----|
| `sh2_collision_campaign` | `Tests/test_campaign.sh` | `noiz2sa_collision_ut` | `Tests/logs/uts.log` |
| `bulletml_parity_test` | `Tests/test_native_sh2_campaign.sh --cd-name noiz2sa_bulletml_parity_ut` | `noiz2sa_bulletml_parity_ut` | `Tests/uts_bulletml_parity.log` |

```bash
cd build
ctest -R sh2_collision_campaign -V
ctest -R bulletml_parity_test -V

# Other backends for the collision campaign
bash Tests/test_campaign.sh --emulator kronos
bash Tests/test_campaign.sh --emulator USBGamers --skip-build --strict   # real Saturn, see doc/HW_DEBUG_GUIDE.md
```

Each script builds a small test CD, boots it, and reads the pass/fail markers the tests
print to the log.

## BulletML Parity (`Tests/bulletml/bulletml_parity_tests.cpp`)

Checks that the binary BulletML format (`.blb`, see [doc/BINARY_FORMAT.md](../doc/BINARY_FORMAT.md))
and the Saturn parser agree with the GP32 parser it was ported from:

- `test_blb_magic_and_version`: magic `"BLB\0"`, version 1
- `test_blb_header_structure`: the 24-byte header layout (orientation, flags, the three offsets, file size)
- `test_blb_endianness_validation`: multi-byte values are little-endian
- `test_bulletml_node_type_encoding`: the 20 node types, 0x00 to 0x13
- `test_bulletml_value_type_encoding`: none, aim, absolute, relative, sequence
- `test_bulletml_none_u32_sentinel`: 0xFFFFFFFF means "no reference / no value"
- `test_bulletml_parser_parity_constraints`: parser limits (32 children, 32-character file names, 128 strings, 4096-byte string table, 512 nodes, 500 references)

## Collision (`sh2_collision_campaign`)

Checks the vector and collision maths the game uses, on the SH-2:

- Vector operations: add, subtract, multiply, divide, inner product, projection
  (`vctGetElement`), distance (`vctDist`), size (`vctSize`), side of a line (`vctCheckSide`),
  including large values that could overflow
- Shot against enemy, including a fast shot that would pass through an enemy between
  two frames (swept test)
- A moving bullet against the ship, over its whole path, with boundary cases
