#!/usr/bin/env python3
"""Packs a llama2.c-format checkpoint's raw weight bytes (skipping its 28-byte Config header --
the C firmware hardcodes the same Config, see model_config.h) into a UF2 file targeting a fixed
RP2040 flash offset, so it can be flashed by just copying onto the RPI-RP2 BOOTSEL drive like any
other UF2 -- no picotool needed.

Independent implementation of the UF2 format (https://github.com/microsoft/uf2), not copied from
any other project: 512-byte blocks, 256-byte payload each, RP2040 family ID 0xe48bff56.

Usage: python3 model_to_uf2.py <checkpoint.bin> <flash_offset_hex> <out.uf2>
e.g.:  python3 model_to_uf2.py stories260K.bin 0x100000 model.uf2
"""
import struct
import sys

UF2_MAGIC_START0 = 0x0A324655
UF2_MAGIC_START1 = 0x9E5D5157
UF2_MAGIC_END = 0x0AB16F30
UF2_FLAG_FAMILY_ID_PRESENT = 0x00002000
RP2040_FAMILY_ID = 0xE48BFF56
PAYLOAD_SIZE = 256
XIP_BASE = 0x10000000
CONFIG_HEADER_BYTES = 28  # sizeof(Config): 7 x int32 (dim, hidden_dim, n_layers, n_heads, n_kv_heads, vocab_size, seq_len)


def pack_uf2(payload_chunks, start_addr):
    num_blocks = len(payload_chunks)
    blocks = []
    for i, chunk in enumerate(payload_chunks):
        # The UF2 spec's data area is a fixed 476 bytes per block regardless of payloadSize
        # (512 total - 32-byte header - 4-byte end magic) -- only the first payloadSize bytes
        # are meaningful, but the full 476 must still be present to keep every block 512 bytes.
        padded = chunk + b"\x00" * (476 - len(chunk))
        block = struct.pack(
            "<IIIIIIII",
            UF2_MAGIC_START0,
            UF2_MAGIC_START1,
            UF2_FLAG_FAMILY_ID_PRESENT,
            start_addr + i * PAYLOAD_SIZE,
            PAYLOAD_SIZE,
            i,
            num_blocks,
            RP2040_FAMILY_ID,
        )
        block += padded
        block += struct.pack("<I", UF2_MAGIC_END)
        assert len(block) == 512
        blocks.append(block)
    return b"".join(blocks)


def main():
    if len(sys.argv) != 4:
        print(f"usage: {sys.argv[0]} <checkpoint.bin> <flash_offset_hex> <out.uf2>", file=sys.stderr)
        sys.exit(1)
    checkpoint_path, offset_hex, out_path = sys.argv[1], sys.argv[2], sys.argv[3]
    flash_offset = int(offset_hex, 16)

    with open(checkpoint_path, "rb") as f:
        data = f.read()
    weights = data[CONFIG_HEADER_BYTES:]

    chunks = [weights[i:i + PAYLOAD_SIZE] for i in range(0, len(weights), PAYLOAD_SIZE)]
    uf2_data = pack_uf2(chunks, XIP_BASE + flash_offset)

    with open(out_path, "wb") as f:
        f.write(uf2_data)
    print(f"Wrote {out_path}: {len(weights)} bytes of weights in {len(chunks)} UF2 blocks, "
          f"targeting flash offset {offset_hex} (XIP address 0x{XIP_BASE + flash_offset:08x}).")


if __name__ == "__main__":
    main()
