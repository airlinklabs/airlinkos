#!/usr/bin/env python3
"""Pack a directory into an AIMG ramfs image (used as a Multiboot2 module).
Format: magic "AIRLINK1" (8), u32 version=1, u32 count, then count entries of
96-byte path (no leading slash) + u32 offset + u32 size + u32 isdir, then file data."""
import os, struct, sys

def main():
    root, out = sys.argv[1], sys.argv[2]
    entries, data = [], bytearray()
    for dp, dns, fns in os.walk(root):
        dns.sort(); fns.sort()
        for d in dns:
            rel = os.path.relpath(os.path.join(dp, d), root).replace("\\", "/")
            entries.append((rel, 0, 0, 1))
        for f in fns:
            full = os.path.join(dp, f)
            rel = os.path.relpath(full, root).replace("\\", "/")
            blob = open(full, "rb").read()
            entries.append((rel, len(data), len(blob), 0))
            data += blob
    entries.sort(key=lambda e: e[0])
    hdr = b"AIRLINK1" + struct.pack("<II", 1, len(entries))
    table = bytearray()
    for rel, off, size, isdir in entries:
        pb = rel.encode("utf-8")[:95]
        table += pb + b"\0" * (96 - len(pb)) + struct.pack("<III", off, size, isdir)
    with open(out, "wb") as f:
        f.write(hdr + table + data)
    print(f"AIMG: {len(entries)} entries, {len(hdr)+len(table)+len(data)} bytes")

main()
