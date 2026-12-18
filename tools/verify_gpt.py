#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Verify new sde GPT blobs + optional full head/tail dumps read back from device."""
import struct, zlib, uuid, sys, os

HERE = os.path.dirname(os.path.abspath(__file__))
S = 4096

def check(head_path, tail_path, label):
    head = open(head_path, "rb").read()
    tail = open(tail_path, "rb").read()
    # head: LBA0..63 (66..); tail: LBA 1048512..1048575
    h = head[4096:4096+92]
    assert h[:8] == b"EFI PART"
    cur, back, first, last = struct.unpack("<QQQQ", h[24:56])
    pe_lba, npe, pesz, pecrc = struct.unpack("<QIII", h[72:92])
    crc = struct.unpack("<I", h[16:20])[0]
    h2 = bytearray(h); h2[16:20] = b"\0"*4
    ents = head[2*S:2*S + npe*pesz]
    e = ents[61*128:62*128]
    tg, ug, fs, ls, at = struct.unpack("<16s16sQQQ", e[:56])
    nm = e[56:128].decode("utf-16le").split("\0")[0]
    ok = dict(
        prim_hdr=(cur, back, first, last, pe_lba),
        prim_crc=(crc == zlib.crc32(h2) & 0xffffffff),
        ent_crc=(pecrc == zlib.crc32(ents) & 0xffffffff),
        e62=(str(uuid.UUID(bytes_le=tg)), nm, fs, ls, (ls-fs+1)*4),
        e62_uid=str(uuid.UUID(bytes_le=ug)),
    )
    th = tail[258048:258048+92]
    bcur, bback, _b, _l = struct.unpack("<QQQQ", th[24:56])
    bent = struct.unpack("<Q", th[72:80])[0]
    bcrc = struct.unpack("<I", th[16:20])[0]
    th2 = bytearray(th); th2[16:20] = b"\0"*4
    ok["backup"] = (bcur, bback, bent, bcrc == zlib.crc32(th2) & 0xffffffff,
                    tail[241664:241664+8192] == ents)
    print(label, ok)
    return ok

if __name__ == "__main__":
    if len(sys.argv) >= 3:
        check(sys.argv[1], sys.argv[2], "device")
    else:
        # build synthetic full head for blob check
        a = open(os.path.join(HERE, "gpt/sde_head.bin"), "rb").read()
        nh = open(os.path.join(HERE, "sde_new_head.bin"), "rb").read()
        open(os.path.join(HERE, "_tmp_head_full.bin"), "wb").write(a[:4096] + nh)
        check(os.path.join(HERE, "_tmp_head_full.bin"), os.path.join(HERE, "sde_new_tail.bin"), "blob")
