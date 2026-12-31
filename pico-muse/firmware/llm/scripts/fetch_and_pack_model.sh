#!/usr/bin/env bash
# Downloads karpathy/tinyllamas's stories260K checkpoint (MIT) and packs it into a flashable
# UF2 -- not committed to the repo, same reason the AiChat Android app downloads its GGUF
# models at install time instead of vendoring them: keeps the git repo small, and the files are
# a `curl` away from their canonical, license-labeled source.
set -euo pipefail
cd "$(dirname "$0")"

MODEL_URL="https://huggingface.co/karpathy/tinyllamas/resolve/main/stories260K/stories260K.bin"
OUT_DIR="${1:-/tmp}"

echo "Downloading stories260K.bin (MIT, karpathy/tinyllamas) to $OUT_DIR ..."
curl -fsSL -o "$OUT_DIR/stories260K.bin" "$MODEL_URL"

echo "Packing into a flashable UF2 at flash offset 0x100000 (matches model_config.h's MODEL_FLASH_OFFSET) ..."
python3 model_to_uf2.py "$OUT_DIR/stories260K.bin" 0x100000 "$OUT_DIR/aichat_model.uf2"

echo "Done: $OUT_DIR/aichat_model.uf2 -- copy this to the RPI-RP2 BOOTSEL drive to flash the model."
