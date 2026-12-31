#!/usr/bin/env python3
"""Extracts Hangul syllables + compatibility jamo from GNU Unifont's hex format into a
compact C header: a flash-resident table of {codepoint, 32-byte 16x16 bitmap}, sorted
ascending by codepoint for binary search at runtime.

GNU Unifont is dual-licensed GPLv2+ (with font embedding exception) / SIL OFL 1.1, both of
which permit redistributing embedded/subsetted glyph data in a firmware image like this.
"""
import sys

def in_ranges(cp):
    return (0x3131 <= cp <= 0x3163) or (0xAC00 <= cp <= 0xD7A3)

entries = []
with open("/tmp/unifont_all.hex", "r", encoding="utf-8") as f:
    for line in f:
        line = line.strip()
        if not line or ":" not in line:
            continue
        cp_hex, data = line.split(":", 1)
        cp = int(cp_hex, 16)
        if not in_ranges(cp):
            continue
        if len(data) != 64:
            print(f"WARN: unexpected width for U+{cp:04X}: {len(data)} hex chars", file=sys.stderr)
            continue
        entries.append((cp, data))

entries.sort(key=lambda e: e[0])
print(f"Collected {len(entries)} glyphs", file=sys.stderr)

with open("hangul_font.h", "w") as out:
    out.write("// Auto-generated from GNU Unifont (unifont_all-17.0.01.hex) by gen_hangul_font.py.\n")
    out.write("// GNU Unifont is dual-licensed GNU GPLv2+ (with font embedding exception) / SIL OFL 1.1.\n")
    out.write("// Covers: Hangul Compatibility Jamo (U+3131-U+3163) + Hangul Syllables (U+AC00-U+D7A3).\n")
    out.write("// Each glyph is a 16x16 1bpp bitmap, 2 bytes per row, MSB-first, 32 bytes total.\n")
    out.write("#pragma once\n#include <stdint.h>\n\n")
    out.write("typedef struct {\n    uint16_t codepoint;\n    uint8_t bitmap[32];\n} hangul_glyph_t;\n\n")
    out.write(f"#define HANGUL_FONT_COUNT {len(entries)}\n\n")
    out.write("static const hangul_glyph_t hangul_font[HANGUL_FONT_COUNT] = {\n")
    for cp, data in entries:
        bytes_list = [data[i:i+2] for i in range(0, 64, 2)]
        byte_str = ", ".join(f"0x{b}" for b in bytes_list)
        out.write(f"    {{0x{cp:04X}, {{{byte_str}}}}},\n")
    out.write("};\n")

print("Wrote hangul_font.h", file=sys.stderr)
