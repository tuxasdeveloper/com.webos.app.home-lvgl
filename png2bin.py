#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Unpacks an 8-bit RGB PNG into LVGL's binary format.

LVGL reads such a file line by line while it draws, where a PNG has to be in
memory as a whole. Usage: png2bin.py in.png out.bin
"""
import struct
import sys
import zlib


def main(source, target):
    data = open(source, 'rb').read()
    assert data[:8] == b'\x89PNG\r\n\x1a\n', 'not a PNG'
    position, packed = 8, b''
    while position < len(data):
        length, kind = struct.unpack('>I4s', data[position:position + 8])
        body = data[position + 8:position + 8 + length]
        position += length + 12
        if kind == b'IHDR':
            width, height, depth, colour, _, _, interlace = struct.unpack('>IIBBBBB', body)
            assert (depth, colour, interlace) == (8, 2, 0), 'not a plain 8-bit RGB PNG'
        elif kind == b'IDAT':
            packed += body
    raw = zlib.decompress(packed)

    stride = width * 3
    line = bytearray(stride)
    with open(target, 'wb') as out:
        # lv_image_header_t: magic, RGB888, flags, w, h, stride, reserved
        out.write(struct.pack('<BBHHHHH', 0x19, 0x0f, 0, width, height, stride, 0))
        for y in range(height):
            start = y * (stride + 1)
            method = raw[start]
            above, line = line, bytearray(raw[start + 1:start + 1 + stride])
            if method == 1:
                for i in range(3, stride):
                    line[i] = (line[i] + line[i - 3]) & 255
            elif method == 2:
                for i in range(stride):
                    line[i] = (line[i] + above[i]) & 255
            elif method == 3:
                for i in range(stride):
                    left = line[i - 3] if i >= 3 else 0
                    line[i] = (line[i] + (left + above[i]) // 2) & 255
            elif method == 4:
                for i in range(stride):
                    a = line[i - 3] if i >= 3 else 0
                    c = above[i - 3] if i >= 3 else 0
                    b = above[i]
                    pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                    nearest = a if pa <= pb and pa <= pc else b if pb <= pc else c
                    line[i] = (line[i] + nearest) & 255
            bgr = bytearray(stride)
            bgr[0::3], bgr[1::3], bgr[2::3] = line[2::3], line[1::3], line[0::3]
            out.write(bgr)


main(*sys.argv[1:])
