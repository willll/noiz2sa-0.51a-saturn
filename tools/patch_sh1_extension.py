#!/usr/bin/env python3
"""Points a Saturn ISO's header at its SH-1 disc extension, as Sega-Saturn-CDblock-SH1-Demo's
craft.py does: +0xf8 the file's FAD (its LBA + 150), +0xfc its length, both big-endian. The stock
CD-block firmware runs that extension after each disc check it accepts (src/sh1_smoke.h).

usage: patch_sh1_extension.py ISO [NAME]   (NAME defaults to SH1EXT.BIN, in the root directory)
"""

import struct
import sys

SECTOR = 2048
LEAD = 150


def root_extent(image, name):
    """LBA and size of a file in the image's root directory."""
    pvd = image[16 * SECTOR:17 * SECTOR]
    if pvd[1:6] != b'CD001':
        sys.exit('patch_sh1_extension: no ISO 9660 volume descriptor')
    lba, size = struct.unpack_from('<I', pvd, 158)[0], struct.unpack_from('<I', pvd, 166)[0]
    data = image[lba * SECTOR:lba * SECTOR + size]
    pos = 0
    while pos < len(data):
        length = data[pos]
        if length == 0:
            pos = (pos // SECTOR + 1) * SECTOR
            continue
        record = data[pos:pos + length]
        if record[33:33 + record[32]].decode('ascii', 'replace').split(';')[0] == name:
            return struct.unpack_from('<I', record, 2)[0], struct.unpack_from('<I', record, 10)[0]
        pos += length
    return None


def main():
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    path = sys.argv[1]
    name = sys.argv[2] if len(sys.argv) == 3 else 'SH1EXT.BIN'
    with open(path, 'rb') as f:
        image = bytearray(f.read())
    if not image.startswith(b'SEGA SEGASATURN '):
        sys.exit('patch_sh1_extension: no Saturn header at the image start')
    extent = root_extent(image, name)
    if extent is None:
        print(f'patch_sh1_extension: no {name} in the image, header left alone')
        return
    lba, size = extent
    field = struct.pack('>II', lba + LEAD, size)
    if image[0xF8:0x100] not in (bytes(8), field):
        sys.exit('patch_sh1_extension: header +0xf8..+0xff already used')
    image[0xF8:0x100] = field
    with open(path, 'wb') as f:
        f.write(image)
    print(f'{path}: {name} at LBA {lba}, FAD {lba + LEAD}, {size} bytes')


if __name__ == '__main__':
    main()
