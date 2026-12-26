"""Split the pinned 32-bit LVGL cbin. Only trusted descriptors go into the app."""
import struct
import sys
import zlib
from pathlib import Path


def split_font(data):
    base = struct.unpack_from("<I", data, 24)[0]
    bitmap, glyphs, cmaps, kern = struct.unpack_from("<4I", data, base)
    if not (base == 36 and 0 < kern < bitmap < glyphs < cmaps < len(data) - base
            and (cmaps - glyphs) % 16 == 0 and data[base+19] == 0x28):
        raise ValueError("Unsupported Noto 30 4bpp cbin layout")
    meta = bytearray(data[:base+bitmap] + data[base+glyphs:])
    struct.pack_into("<III", meta, base, 0, bitmap, cmaps - glyphs + bitmap)
    checks = bytearray()
    for pos in range(base+glyphs, base+cmaps, 16):
        offset, _, w, h = struct.unpack_from("<IIHH", data, pos)
        size = (w * h + 1) // 2
        if size > 512 or offset + size > glyphs - bitmap:
            raise ValueError("Invalid glyph dimensions or bitmap offset")
        start = base + bitmap + offset
        checks.extend(struct.pack("<I", zlib.crc32(data[start:start+size])))
    return struct.pack("<IIII", len(data), base+bitmap, len(meta), len(checks)//4) + meta + checks


if __name__ == "__main__":
    source, index, dest = map(Path, sys.argv[1:])
    data = source.read_bytes()
    result = split_font(data)
    dest.parent.mkdir(parents=True, exist_ok=True)
    dest.write_bytes(data)
    index.write_bytes(result)
    # The LVGL loader dereferences 32-bit descriptors in flash.
    Path(str(index) + ".S").write_text(
        '.section .rodata.deskbot_font,"a"\n.balign 4\n'
        '.global _binary_deskbot_font_idx_start\n_binary_deskbot_font_idx_start:\n'
        f'.incbin "{index.as_posix()}"\n'
    )
