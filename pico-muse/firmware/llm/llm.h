// A from-scratch port of the inference core of karpathy/llama2.c's run.c (MIT license) to the
// RP2040: weights are read directly from flash via the XIP memory-mapped address instead of
// mmap()'d from a file, buffer sizes come from model_config.h's compile-time Config instead of
// a runtime-read header, and the tokenizer vocab comes from the compiled-in tok512_data.h
// instead of a second file. The actual transformer math (rmsnorm/softmax/matmul/forward/RoPE/
// attention) and the BPE tokenizer's encode/decode logic follow run.c's algorithm.
#pragma once
#include <stdbool.h>
#include <stdint.h>

// Loads the model weights pointer (XIP flash address, no copying) and zeroes the KV cache etc.
// Must be called once before llm_generate(). Returns false if the flash region doesn't look
// like a valid checkpoint (all-0xFF, i.e. never flashed).
bool llm_init(void);

// Encodes `prompt` (may be "" for an unconditional story), then runs the transformer forward
// pass step by step up to `max_tokens`, calling `on_token` with each generated piece of text as
// soon as it's decoded (so a caller can stream it to serial/a display token by token, the same
// way llama2.c's own generate() prints as it goes). Stops early on the model's own end-of-text
// token, or when RUNTIME_MAX_SEQ_LEN is reached (see model_config.h for why that cap exists).
void llm_generate(const char *prompt, int max_tokens, void (*on_token)(const char *piece));
