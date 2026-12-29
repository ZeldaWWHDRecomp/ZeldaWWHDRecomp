# SPDX-License-Identifier: MPL-2.0 AND MIT
# SPDX-FileCopyrightText: 2026 Federico Trimboli (the parts that follow ww-gc2hd)
"""GameCube Picto Box pictures -> the HD album files of one Quest Log (#1151).

The album layout follows ww-gc2hd by Federico Trimboli (https://github.com/fedetrim/ww-gc2hd, MIT:
LICENSE.ww-gc2hd), checked against an HD album the game wrote.

GameCube (.gci blocks 3..11, three per file, card_pictdata in tww m_Do_MemCardRWmng.h): a 152x104
CMPR texture, u32 subject at 0x1EE0, u8 detail, u8 capture format, u16 byte sum at 0x1FFE.
HD: cking_pic<S>_<0..11>.sav is a baseline JPEG (800x450, 4:2:0) zero padded to 0x50000 bytes;
cking_pic_order<S>.sav is 12 records (u32 CRC-32 of size + those bytes, u8 0, detail, used, colour,
u32 subject, u32 JPEG size), 12 bytes of album order (0xFF unused) and the count.
"""
import math
import struct
import zlib

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # the release Python leaves this folder out (#280)
import wwsave as W

DATA_SIZE = 0x50000


def gc_pictures(raw, slot, data):
    """the pictures the GameCube game would load for Quest Log `slot` (d_s_name.cpp): the first
    picture_num card slots not marked erased (event register 0x89FF) with a good checksum"""
    count = W.get(data, W.GC_FIELDS, "item_record.picture_num")[0]
    erased = data[W.GC_FIELDS["event.flags"][0] + 0x89]
    out, seen = [], 0
    for i in range(3):
        if seen >= count:
            break
        if erased >> i & 1:
            continue
        o = W.GCI_HEADER + (3 + 3 * slot + i) * W.CARD_BLOCK
        block = raw[o:o + W.CARD_BLOCK]
        seen += 1
        if len(block) == W.CARD_BLOCK and sum(block[:0x1FFE]) & 0xFFFF == struct.unpack(">H", block[0x1FFE:])[0]:
            out.append(block)
    return out


def _cmpr(data, width=152, height=104):
    """GameCube CMPR (DXT1 in 8x8 tiles of four 4x4 blocks) -> rows of (r, g, b)"""
    img = [[(0, 0, 0)] * width for _ in range(height)]
    p = 0
    for by in range(0, height, 8):
        for bx in range(0, width, 8):
            for sy, sx in ((0, 0), (0, 4), (4, 0), (4, 4)):
                c0, c1, bits = struct.unpack_from(">HHI", data, p)
                p += 8
                a, b = [(((v >> 11) * 255) // 31, ((v >> 5 & 63) * 255) // 63, ((v & 31) * 255) // 31)
                        for v in (c0, c1)]
                if c0 > c1:
                    pal = [a, b, tuple((2 * x + y) // 3 for x, y in zip(a, b)),
                           tuple((x + 2 * y) // 3 for x, y in zip(a, b))]
                else:
                    pal = [a, b, tuple((x + y) // 2 for x, y in zip(a, b)), (0, 0, 0)]
                for j in range(16):
                    x, y = bx + sx + j % 4, by + sy + j // 4
                    if x < width and y < height:
                        img[y][x] = pal[bits >> (30 - 2 * j) & 3]
    return img


def _frame(img, width=800, height=450):
    """scaled to the frame height (bilinear), black bars left and right"""
    h, w = len(img), len(img[0])
    scale = height / h
    inner = int(w * scale)
    left = (width - inner) // 2
    steps = []
    for x in range(inner):
        fx = min(w - 1.0, max(0.0, (x + 0.5) / scale - 0.5))
        steps.append((int(fx), min(w - 1, int(fx) + 1), fx - int(fx)))
    out = []
    for y in range(height):
        fy = min(h - 1.0, max(0.0, (y + 0.5) / scale - 0.5))
        r0, r1, wy = img[int(fy)], img[min(h - 1, int(fy) + 1)], fy - int(fy)
        row = [(0, 0, 0)] * width
        for x, (x0, x1, wx) in enumerate(steps):
            row[left + x] = tuple((a * (1 - wx) + b * wx) * (1 - wy) + (c * (1 - wx) + d * wx) * wy
                                  for a, b, c, d in zip(r0[x0], r0[x1], r1[x0], r1[x1]))
        out.append(row)
    return out


# A small baseline JPEG writer. Its Huffman tables give every symbol the same length (valid, and any
# decoder reads them from the file), so no standard tables are needed.
_ZIGZAG = sorted(range(64), key=lambda i: ((i // 8 + i % 8), (i // 8 if (i // 8 + i % 8) & 1 else i % 8)))
_COS = [[math.cos((2 * x + 1) * u * math.pi / 16) * (math.sqrt(0.125) if u == 0 else 0.5) for x in range(8)]
        for u in range(8)]
_AC = [0x00, 0xF0] + [run << 4 | size for run in range(16) for size in range(1, 11)]
_AC_CODE = {s: i for i, s in enumerate(_AC)}


def jpeg(img, quant=6):
    """rows of (r, g, b) -> baseline JFIF, 4:2:0"""
    h, w = len(img), len(img[0])
    ph, pw = (h + 15) // 16 * 16, (w + 15) // 16 * 16
    luma = [[0.0] * pw for _ in range(ph)]
    cb = [[0.0] * (pw // 2) for _ in range(ph // 2)]
    cr = [[0.0] * (pw // 2) for _ in range(ph // 2)]
    for y in range(ph):
        row = img[min(y, h - 1)]
        for x in range(pw):
            r, g, b = row[min(x, w - 1)]
            luma[y][x] = 0.299 * r + 0.587 * g + 0.114 * b - 128
            cb[y // 2][x // 2] += (-0.168736 * r - 0.331264 * g + 0.5 * b) / 4
            cr[y // 2][x // 2] += (0.5 * r - 0.418688 * g - 0.081312 * b) / 4
    out, acc, nbits = bytearray(), 0, 0

    def put(code, length):
        nonlocal acc, nbits
        acc = acc << length | code
        nbits += length
        while nbits >= 8:
            nbits -= 8
            out.append(acc >> nbits & 0xFF)
            if out[-1] == 0xFF:
                out.append(0)
        acc &= (1 << nbits) - 1

    def value(v, size):
        if size:
            put(v if v > 0 else v + (1 << size) - 1, size)

    def block(plane, bx, by, dc):
        rows = [plane[by + i][bx:bx + 8] for i in range(8)]
        tmp = [[sum(a * b for a, b in zip(rows[i], _COS[u])) for u in range(8)] for i in range(8)]
        col = list(zip(*tmp))
        coef = [int(round(sum(a * b for a, b in zip(col[i % 8], _COS[i // 8])) / quant)) for i in _ZIGZAG]
        diff = coef[0] - dc
        size = abs(diff).bit_length()
        put(size, 4)
        value(diff, size)
        run = 0
        for v in coef[1:]:
            if not v:
                run += 1
                continue
            while run > 15:
                put(_AC_CODE[0xF0], 8)
                run -= 16
            size = abs(v).bit_length()
            put(_AC_CODE[run << 4 | size], 8)
            value(v, size)
            run = 0
        if run:
            put(_AC_CODE[0x00], 8)
        return coef[0]

    dy = db = dr = 0
    for my in range(0, ph, 16):
        for mx in range(0, pw, 16):
            for oy, ox in ((0, 0), (0, 8), (8, 0), (8, 8)):
                dy = block(luma, mx + ox, my + oy, dy)
            db = block(cb, mx // 2, my // 2, db)
            dr = block(cr, mx // 2, my // 2, dr)
    if nbits:
        put((1 << (8 - nbits)) - 1, 8 - nbits)

    def seg(marker, body):
        return struct.pack(">BBH", 0xFF, marker, len(body) + 2) + body

    def table(ident, length, symbols):
        counts = bytearray(16)
        counts[length - 1] = len(symbols)
        return seg(0xC4, bytes([ident]) + bytes(counts) + bytes(symbols))

    return (b"\xFF\xD8" + seg(0xE0, b"JFIF\0\x01\x01\x00\x00\x01\x00\x01\x00\x00") +
            seg(0xDB, bytes([0]) + bytes([quant]) * 64) +
            seg(0xC0, struct.pack(">BHHB", 8, h, w, 3) + bytes([1, 0x22, 0, 2, 0x11, 0, 3, 0x11, 0])) +
            table(0x00, 4, range(12)) + table(0x10, 8, _AC) +
            seg(0xDA, bytes([3, 1, 0, 2, 0, 3, 0, 0, 63, 0])) + bytes(out) + b"\xFF\xD9")


def album(slot, blocks):
    """{file name: bytes}: the 12 picture files and the order file of HD Quest Log `slot`"""
    files, records = {}, b""
    for i in range(12):
        size, meta = 0, bytes(12)
        data = bytes(DATA_SIZE)
        if i < len(blocks):
            subject, detail, capture = struct.unpack_from(">IBB", blocks[i], 0x1EE0)
            image = _frame(_cmpr(blocks[i]))
            quant = 6
            encoded = jpeg(image, quant)
            while len(encoded) > DATA_SIZE:
                quant *= 2
                encoded = jpeg(image, quant)
            size = len(encoded)
            data = encoded.ljust(DATA_SIZE, b"\0")
            meta = struct.pack(">BBBBII", 0, detail, 1, int(capture not in (0, 1)), subject, size)
        records += struct.pack(">I", zlib.crc32(struct.pack(">I", size) + data) & 0xFFFFFFFF) + meta
        files["cking_pic%d_%d.sav" % (slot, i)] = data
    order = bytes(range(len(blocks))).ljust(12, b"\xFF") + bytes([len(blocks)])
    files["cking_pic_order%d.sav" % slot] = records + order
    return files
