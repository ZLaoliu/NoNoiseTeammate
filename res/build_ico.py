# -*- coding: utf-8 -*-
"""将多尺寸 PNG 打包为 Windows 多尺寸 .ico（无需第三方库）。
每个尺寸以 PNG 原始字节直接写入 ICO 目录项（Windows Vista+ 支持 PNG-in-ICO）。
"""
import struct
import os

HERE = os.path.dirname(os.path.abspath(__file__))
SIZES = [16, 32, 48, 64, 128, 256]
entries = []
for sz in SIZES:
    p = os.path.join(HERE, "icons", "icon_%d.png" % sz)
    with open(p, "rb") as f:
        entries.append((sz, f.read()))

# ICONDIR + 每个图像一个 ICONDIRENTRY（16 字节）
img_offset = 6 + 16 * len(entries)
buf = bytearray()
buf += struct.pack("<HHH", 0, 1, len(entries))

offset = img_offset
for sz, png in entries:
    bw = sz if sz < 256 else 0   # 256 及以上约定用 0 表示
    bh = sz if sz < 256 else 0
    buf += struct.pack("<BBBBHHII", bw, bh, 0, 0, 1, 32, len(png), offset)
    offset += len(png)

for _, png in entries:
    buf += png

out = os.path.join(HERE, "app.ico")
with open(out, "wb") as f:
    f.write(buf)

print("written:", out, "bytes:", len(buf), "images:", len(entries))
