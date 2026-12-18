#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Build modified GPT for sde (LUN4): add entry #62 'linuxroot'.
Input:  work/ufs/gpt/sde_head.bin (LBA 0..63), sde_tail.bin (LBA 1048512..1048575)
Output: work/ufs/sde_new_head.bin (LBA 1..63 only, 63*4096), sde_new_tail.bin (64*4096, same layout as dump)
"""
import struct, zlib, uuid, os

HERE = os.path.dirname(os.path.abspath(__file__))
GPT = os.path.join(HERE, "gpt")
SEC = 4096
NEW_NAME = "linuxroot"
NEW_START = 389632          # 1 MiB aligned, after catecontentfv end 389387
NEW_END = 1048570           # last usable LBA
LINUX_FS_GUID = uuid.UUID("0FC63DAF-8483-4772-8E79-3D69D8477DE4")

head = bytearray(open(os.path.join(GPT, "sde_head.bin"), "rb").read())
tail = bytearray(open(os.path.join(GPT, "sde_tail.bin"), "rb").read())
assert len(head) == 64 * SEC and len(tail) == 64 * SEC
assert head[4096:4104] == b"EFI PART"

# --- parse primary header ---
h = bytearray(head[4096:4096+92])
rev, hsz, crc, res, cur, back, first, last = struct.unpack("<IIIIQQQQ", h[8:56])
disk_guid = bytes(h[56:72])
pe_lba, npe, pesz, pe_crc = struct.unpack("<QIII", h[72:92])
assert (cur, back, first, last, pe_lba, npe, pesz) == (1, 1048575, 6, 1048570, 2, 64, 128), (cur, back, first, last, pe_lba, npe, pesz)
ents = bytearray(head[2*SEC:2*SEC + npe*pesz])
assert len(ents) == 8192
# entry #62 is the flasher placeholder "last_parti" (zero type GUID) spanning the free tail -> repurpose it
e61 = bytes(ents[61*pesz:62*pesz])
name61 = e61[56:128].decode("utf-16le").split("\0")[0]
assert e61[:16] == b"\0"*16 and name61 == "last_parti", (e61[:16].hex(), name61)
for i in (62, 63):
    assert ents[i*pesz:(i+1)*pesz] == b"\0" * pesz, f"entry {i+1} not empty"
print("replacing entry #62 last_parti (first=%d last=%d)" % struct.unpack("<QQ", e61[32:48]))

# new entry #62 (index 61)
e = bytearray(128)
e[0:16] = LINUX_FS_GUID.bytes_le
e[16:32] = uuid.uuid4().bytes_le
struct.pack_into("<QQQ", e, 32, NEW_START, NEW_END, 0)
e[56:56+len(NEW_NAME)*2] = NEW_NAME.encode("utf-16le")
ents[61*pesz:62*pesz] = e
pe_crc_new = zlib.crc32(bytes(ents)) & 0xffffffff

def build_hdr(current, backup, pe_lba_):
    hh = bytearray(h)
    struct.pack_into("<QQ", hh, 24, current, backup)          # current/backup LBA
    struct.pack_into("<Q", hh, 72, pe_lba_)                   # entries LBA
    struct.pack_into("<I", hh, 88, pe_crc_new)                # entries CRC
    struct.pack_into("<I", hh, 16, 0)
    struct.pack_into("<I", hh, 16, zlib.crc32(bytes(hh[:hsz])) & 0xffffffff)
    return hh

prim_hdr = build_hdr(1, 1048575, 2)
back_hdr = build_hdr(1048575, 1, 1048571)

# --- primary: write header + entries into head copy (keep LBA0 MBR and rest) ---
new_head = bytearray(head)
new_head[4096:4096+92] = prim_hdr
new_head[2*SEC:2*SEC+8192] = ents

# --- backup: offset in tail: LBA 1048512 is file start ---
new_tail = bytearray(tail)
off_ent = (1048571 - 1048512) * SEC
off_hdr = (1048575 - 1048512) * SEC
new_tail[off_ent:off_ent+8192] = ents
new_tail[off_hdr:off_hdr+92] = back_hdr

open(os.path.join(HERE, "sde_new_head.bin"), "wb").write(new_head[SEC:])   # LBA 1..63 (63 blocks)
open(os.path.join(HERE, "sde_new_tail.bin"), "wb").write(new_tail)
print("wrote sde_new_head.bin (LBA1..63,", len(new_head)-SEC, "B) sde_new_tail.bin", len(new_tail), "B")
print("entries_crc=%08x prim_hdr_crc=%08x back_hdr_crc=%08x" % (
    pe_crc_new, struct.unpack("<I", prim_hdr[16:20])[0], struct.unpack("<I", back_hdr[16:20])[0]))
print("new entry guid", uuid.UUID(bytes_le=bytes(e[16:32])))
