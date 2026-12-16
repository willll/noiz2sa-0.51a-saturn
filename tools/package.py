#!/usr/bin/env python3
"""Build module packages for the card firmware's module slot.

usage:
  package.py INPUT OUTPUT [--moved MOVED]

INPUT is a module's image, linked to run in the module slot, header first. OUTPUT is its package:
the image with its last longword the CRC-32 of the bytes before it, as zlib computes it. The image
is checked for the header's magic, "DOSM", and for the size the header gives at +8, a multiple of 4
from 36 bytes up to the slot's 16 KB.

MOVED is the same module linked 256 bytes higher. Each longword of the two images that differs by
256 holds an address, and the package gets their list after the image, so that the host can move
it: "DOSR", the count, then each longword's offset in the image. The load copies only the image,
so the list costs the SH-1 nothing. Any other difference, but the link address at +28, fails.

examples:
  package.py decompress-module.bin decompress-package.bin
  package.py compute-module.bin compute-package.bin --moved compute-moved.bin
"""

import argparse
import struct
import sys
import zlib

SLOT_BYTES = 0x4000
MAGIC = 0x444F534D  # "DOSM"
RELOCATIONS = 0x444F5352  # "DOSR"
MOVED_BY = 0x100


class PackageError(Exception):
    pass


def package(image):
    """The package of a module image."""
    if len(image) < 36 or len(image) % 4:
        raise PackageError(f'a module image is a multiple of 4 bytes from 36, this is {len(image)}')
    if len(image) > SLOT_BYTES:
        raise PackageError(f'{len(image)} bytes, the slot holds {SLOT_BYTES}')
    magic, _, _, size = struct.unpack_from('>IHHI', image)
    if magic != MAGIC:
        raise PackageError(f'no module header: {magic:#010x} at +0, not {MAGIC:#010x}')
    if size != len(image):
        raise PackageError(f'the header gives {size} image bytes, the image is {len(image)}')
    return image[:-4] + struct.pack('>I', zlib.crc32(image[:-4]))


def relocations(image, moved):
    """The list of the image's longwords that hold addresses, from the image linked MOVED_BY higher."""
    if len(moved) != len(image):
        raise PackageError(f'the moved image has {len(moved)} bytes, the image {len(image)}')
    offsets = []
    for offset in range(0, len(image) - 4, 4):
        if offset == 28:
            continue
        a = struct.unpack_from('>I', image, offset)[0]
        b = struct.unpack_from('>I', moved, offset)[0]
        if b == a:
            continue
        if (b - a) & 0xFFFFFFFF != MOVED_BY:
            raise PackageError(f'+{offset:#x} differs by {(b - a) & 0xFFFFFFFF:#x}, not by the move')
        offsets.append(offset)
    return struct.pack(f'>II{len(offsets)}I', RELOCATIONS, len(offsets), *offsets)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('input')
    parser.add_argument('output')
    parser.add_argument('--moved')
    args = parser.parse_args()
    with open(args.input, 'rb') as f:
        image = f.read()
    try:
        result = package(image)
        if args.moved:
            with open(args.moved, 'rb') as f:
                result += relocations(image, f.read())
    except PackageError as error:
        sys.exit(f'package.py: {error}')
    with open(args.output, 'wb') as f:
        f.write(result)
    print(f'{args.output}: {len(result)} bytes')


if __name__ == '__main__':
    main()
