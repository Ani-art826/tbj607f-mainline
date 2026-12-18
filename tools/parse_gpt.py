#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Parse GPT header+entries from dumped head/tail bin (4K/512B sectors auto). Usage: parse_gpt.py dev_head.bin [dev_tail.bin]"""
import struct, sys, zlib

def parse(path):
    b = open(path, "rb").read()
    off = b.find(b"EFI PART")
    if off < 0:
        print(path, "no EFI PART"); return
    hdr = bytearray(b[off:off+92])
    cur, back, first, last = struct.unpack("<QQQQ", hdr[24:56])
    pe_lba, npe, pe_sz, pe_crc = struct.unpack("<QIII", hdr[72:92])
    crc = struct.unpack("<I", hdr[16:20])[0]
    h2 = bytearray(hdr); h2[16:20] = b"\0\0\0\0"
    sectors = [512, 4096]
    sec = None
    for s in sectors:
        if off == s and (pe_lba - cur) * s + off + npe * pe_sz <= len(b):
            sec = s; break
    print(f"{path}: cur={cur} back={back} first={first} last={last} npe={npe} pe_lba={pe_lba} sec={sec} hdrcrc_ok={crc==(zlib.crc32(h2)&0xffffffff)}")
    if sec is None:
        return
    ent_off = (pe_lba - cur) * sec + off
    ents = b[ent_off:ent_off + npe * pe_sz]
    print("  entries_crc_ok=", pe_crc == (zlib.crc32(ents) & 0xffffffff))
    for i in range(npe):
        e = ents[i*pe_sz:(i+1)*pe_sz]
        if e[:16] == b"\0"*16:
            continue
        tg, ug, fs, ls, attr = struct.unpack("<16s16sQQQ", e[:56])
        name = e[56:128].decode("utf-16le").split("\0")[0]
        print(f"  {i+1:2d} {name:<20s} start={fs} end={ls} sizeKiB={(ls-fs+1)*sec//1024}")

for p in sys.argv[1:]:
    parse(p)
