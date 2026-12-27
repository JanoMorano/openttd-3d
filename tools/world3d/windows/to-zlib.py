#!/usr/bin/env python3
"""Rewrites an LZMA savegame as a zlib one, which the Windows trial can read. to-zlib.py SOURCE TARGET"""
import lzma, sys, zlib
data = open(sys.argv[1], "rb").read()
if data[:4] == b"OTTX":
    data = b"OTTZ" + data[4:8] + zlib.compress(lzma.decompress(data[8:]), 6)
assert data[:4] == b"OTTZ", "unknown savegame format"
open(sys.argv[2], "wb").write(data)
