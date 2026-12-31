// Hardcoded copy of the stories260K.bin checkpoint's Config header (karpathy/tinyllamas), so the
// firmware doesn't need to parse it off flash at runtime -- it's baked in at build time instead.
// Regenerate by hand if ever swapping to a different llama2.c checkpoint (see MODELS.md-equivalent
// note in README.md): the 7 ints at the start of any such .bin are, in order, dim, hidden_dim,
// n_layers, n_heads, n_kv_heads, vocab_size, seq_len.
#pragma once

#define MODEL_DIM 64
#define MODEL_HIDDEN_DIM 172
#define MODEL_N_LAYERS 5
#define MODEL_N_HEADS 8
#define MODEL_N_KV_HEADS 4
#define MODEL_VOCAB_SIZE 512
#define MODEL_TRAINED_SEQ_LEN 512 // the model's own training context length
#define MODEL_SHARED_WEIGHTS 1 // vocab_size was positive in the checkpoint -> wcls == token_embedding_table

// How many tokens of KV cache this firmware actually allocates -- independent of (and much
// smaller than) MODEL_TRAINED_SEQ_LEN, since a 512-deep float32 KV cache (~640KB for this model)
// doesn't fit in the RP2040's 264KB of SRAM. Generation simply stops if it ever reaches this
// many tokens. See README.md for the RAM budget this was sized against.
#define RUNTIME_MAX_SEQ_LEN 64

// Where in flash the model weights (raw, Config header already stripped -- see
// scripts/model_to_uf2.py) are flashed, as a byte offset from the start of flash (not an XIP
// address). Must stay comfortably above this firmware's own size; must leave room below
// PICO_FLASH_SIZE_BYTES (2MiB) for the full weights blob.
#define MODEL_FLASH_OFFSET 0x100000
