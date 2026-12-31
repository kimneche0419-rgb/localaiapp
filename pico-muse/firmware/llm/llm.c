#include <math.h>
#include <stdio.h>
#include <string.h>

#include "llm.h"
#include "model_config.h"
#include "tok512_data.h"
#include "pico/rand.h"
#include "hardware/regs/addressmap.h" // XIP_BASE

// ----------------------------------------------------------------------------
// Compile-time derived dimensions (see model_config.h for the base Config values).
#define KV_DIM ((MODEL_DIM * MODEL_N_KV_HEADS) / MODEL_N_HEADS)
#define KV_MUL (MODEL_N_HEADS / MODEL_N_KV_HEADS)
#define HEAD_SIZE (MODEL_DIM / MODEL_N_HEADS)

// ----------------------------------------------------------------------------
// Weight pointers, all aimed directly at the XIP-mapped flash region the model was flashed to
// (scripts/model_to_uf2.py) -- no copying into RAM, matching llama2.c's original mmap() approach
// but for flash instead of a file.
typedef struct {
    const float *token_embedding_table; // (vocab_size, dim)
    const float *rms_att_weight;        // (layer, dim)
    const float *rms_ffn_weight;        // (layer, dim)
    const float *wq, *wk, *wv, *wo;
    const float *w1, *w2, *w3;
    const float *rms_final_weight;      // (dim,)
    const float *wcls;                  // (vocab_size, dim) -- aliases token_embedding_table here
} Weights;

static Weights g_w;

// RunState buffers, sized for RUNTIME_MAX_SEQ_LEN (not the model's trained seq_len -- see
// model_config.h) so this fits comfortably in the RP2040's 264KB of SRAM.
static float s_x[MODEL_DIM];
static float s_xb[MODEL_DIM];
static float s_xb2[MODEL_DIM];
static float s_hb[MODEL_HIDDEN_DIM];
static float s_hb2[MODEL_HIDDEN_DIM];
static float s_q[MODEL_DIM];
static float s_att[MODEL_N_HEADS * RUNTIME_MAX_SEQ_LEN];
static float s_logits[MODEL_VOCAB_SIZE];
static float s_key_cache[MODEL_N_LAYERS * RUNTIME_MAX_SEQ_LEN * KV_DIM];
static float s_value_cache[MODEL_N_LAYERS * RUNTIME_MAX_SEQ_LEN * KV_DIM];

// byte_pieces[i] holds the 2-byte {raw_byte, '\0'} string for byte-fallback tokens like
// "<0x41>" -- same technique as llama2.c's decode().
static char s_byte_pieces[256][2];

bool llm_init(void) {
    const float *base = (const float *)(XIP_BASE + MODEL_FLASH_OFFSET);

    // A model that was never flashed reads back as all-0xFF (erased flash) -- bail out instead
    // of "successfully" generating garbage from zeroed-out-looking NaNs/Infs.
    const uint8_t *raw = (const uint8_t *)base;
    bool all_ff = true;
    for (int i = 0; i < 64; i++) {
        if (raw[i] != 0xFF) { all_ff = false; break; }
    }
    if (all_ff) return false;

    const float *ptr = base;
    g_w.token_embedding_table = ptr; ptr += (size_t)MODEL_VOCAB_SIZE * MODEL_DIM;
    g_w.rms_att_weight        = ptr; ptr += (size_t)MODEL_N_LAYERS * MODEL_DIM;
    g_w.wq                    = ptr; ptr += (size_t)MODEL_N_LAYERS * MODEL_DIM * MODEL_DIM;
    g_w.wk                    = ptr; ptr += (size_t)MODEL_N_LAYERS * MODEL_DIM * KV_DIM;
    g_w.wv                    = ptr; ptr += (size_t)MODEL_N_LAYERS * MODEL_DIM * KV_DIM;
    g_w.wo                    = ptr; ptr += (size_t)MODEL_N_LAYERS * MODEL_DIM * MODEL_DIM;
    g_w.rms_ffn_weight        = ptr; ptr += (size_t)MODEL_N_LAYERS * MODEL_DIM;
    g_w.w1                    = ptr; ptr += (size_t)MODEL_N_LAYERS * MODEL_DIM * MODEL_HIDDEN_DIM;
    g_w.w2                    = ptr; ptr += (size_t)MODEL_N_LAYERS * MODEL_HIDDEN_DIM * MODEL_DIM;
    g_w.w3                    = ptr; ptr += (size_t)MODEL_N_LAYERS * MODEL_DIM * MODEL_HIDDEN_DIM;
    g_w.rms_final_weight      = ptr; ptr += MODEL_DIM;
    // The checkpoint file layout reserves space for RoPE's old freq_cis_real/imag tables, sized
    // by the model's *trained* seq_len -- even though this firmware (like modern llama2.c)
    // computes RoPE angles on the fly and never reads these bytes.
    ptr += (size_t)MODEL_TRAINED_SEQ_LEN * HEAD_SIZE / 2;
    ptr += (size_t)MODEL_TRAINED_SEQ_LEN * HEAD_SIZE / 2;
    g_w.wcls = MODEL_SHARED_WEIGHTS ? g_w.token_embedding_table : ptr;

    for (int i = 0; i < 256; i++) {
        s_byte_pieces[i][0] = (char)i;
        s_byte_pieces[i][1] = '\0';
    }
    return true;
}

// ----------------------------------------------------------------------------
// Neural net blocks (ported from llama2.c's run.c -- same math, dimensions now compile-time).

static void rmsnorm(float *o, const float *x, const float *weight, int size) {
    float ss = 0.0f;
    for (int j = 0; j < size; j++) ss += x[j] * x[j];
    ss /= size;
    ss += 1e-5f;
    ss = 1.0f / sqrtf(ss);
    for (int j = 0; j < size; j++) o[j] = weight[j] * (ss * x[j]);
}

static void softmax(float *x, int size) {
    float max_val = x[0];
    for (int i = 1; i < size; i++) if (x[i] > max_val) max_val = x[i];
    float sum = 0.0f;
    for (int i = 0; i < size; i++) { x[i] = expf(x[i] - max_val); sum += x[i]; }
    for (int i = 0; i < size; i++) x[i] /= sum;
}

static void matmul(float *xout, const float *x, const float *w, int n, int d) {
    // W (d,n) @ x (n,) -> xout (d,) -- the single hottest function in the whole forward pass.
    for (int i = 0; i < d; i++) {
        float val = 0.0f;
        const float *wrow = w + (size_t)i * n;
        for (int j = 0; j < n; j++) val += wrow[j] * x[j];
        xout[i] = val;
    }
}

static float *forward(int token, int pos) {
    float *x = s_x;
    memcpy(x, g_w.token_embedding_table + (size_t)token * MODEL_DIM, MODEL_DIM * sizeof(float));

    for (int l = 0; l < MODEL_N_LAYERS; l++) {
        rmsnorm(s_xb, x, g_w.rms_att_weight + (size_t)l * MODEL_DIM, MODEL_DIM);

        int loff = l * RUNTIME_MAX_SEQ_LEN * KV_DIM;
        float *k_row = s_key_cache + loff + pos * KV_DIM;
        float *v_row = s_value_cache + loff + pos * KV_DIM;

        matmul(s_q, s_xb, g_w.wq + (size_t)l * MODEL_DIM * MODEL_DIM, MODEL_DIM, MODEL_DIM);
        matmul(k_row, s_xb, g_w.wk + (size_t)l * MODEL_DIM * KV_DIM, MODEL_DIM, KV_DIM);
        matmul(v_row, s_xb, g_w.wv + (size_t)l * MODEL_DIM * KV_DIM, MODEL_DIM, KV_DIM);

        // RoPE relative positional encoding.
        for (int i = 0; i < MODEL_DIM; i += 2) {
            int head_dim = i % HEAD_SIZE;
            float freq = 1.0f / powf(10000.0f, head_dim / (float)HEAD_SIZE);
            float val = pos * freq;
            float fcr = cosf(val), fci = sinf(val);
            int rotn = i < KV_DIM ? 2 : 1;
            for (int v = 0; v < rotn; v++) {
                float *vec = v == 0 ? s_q : k_row;
                float v0 = vec[i], v1 = vec[i + 1];
                vec[i] = v0 * fcr - v1 * fci;
                vec[i + 1] = v0 * fci + v1 * fcr;
            }
        }

        // Multi-head attention.
        for (int h = 0; h < MODEL_N_HEADS; h++) {
            float *q = s_q + h * HEAD_SIZE;
            float *att = s_att + h * RUNTIME_MAX_SEQ_LEN;
            for (int t = 0; t <= pos; t++) {
                const float *k = s_key_cache + loff + t * KV_DIM + (h / KV_MUL) * HEAD_SIZE;
                float score = 0.0f;
                for (int i = 0; i < HEAD_SIZE; i++) score += q[i] * k[i];
                score /= sqrtf((float)HEAD_SIZE);
                att[t] = score;
            }
            softmax(att, pos + 1);

            float *xb = s_xb + h * HEAD_SIZE;
            memset(xb, 0, HEAD_SIZE * sizeof(float));
            for (int t = 0; t <= pos; t++) {
                const float *v = s_value_cache + loff + t * KV_DIM + (h / KV_MUL) * HEAD_SIZE;
                float a = att[t];
                for (int i = 0; i < HEAD_SIZE; i++) xb[i] += a * v[i];
            }
        }

        matmul(s_xb2, s_xb, g_w.wo + (size_t)l * MODEL_DIM * MODEL_DIM, MODEL_DIM, MODEL_DIM);
        for (int i = 0; i < MODEL_DIM; i++) x[i] += s_xb2[i];

        // FFN: SwiGLU.
        rmsnorm(s_xb, x, g_w.rms_ffn_weight + (size_t)l * MODEL_DIM, MODEL_DIM);
        matmul(s_hb, s_xb, g_w.w1 + (size_t)l * MODEL_DIM * MODEL_HIDDEN_DIM, MODEL_DIM, MODEL_HIDDEN_DIM);
        matmul(s_hb2, s_xb, g_w.w3 + (size_t)l * MODEL_DIM * MODEL_HIDDEN_DIM, MODEL_DIM, MODEL_HIDDEN_DIM);
        for (int i = 0; i < MODEL_HIDDEN_DIM; i++) {
            float v = s_hb[i];
            v *= (1.0f / (1.0f + expf(-v))); // SiLU
            s_hb[i] = v * s_hb2[i];
        }
        matmul(s_xb, s_hb, g_w.w2 + (size_t)l * MODEL_HIDDEN_DIM * MODEL_DIM, MODEL_HIDDEN_DIM, MODEL_DIM);
        for (int i = 0; i < MODEL_DIM; i++) x[i] += s_xb[i];
    }

    rmsnorm(x, x, g_w.rms_final_weight, MODEL_DIM);
    matmul(s_logits, x, g_w.wcls, MODEL_DIM, MODEL_VOCAB_SIZE);
    return s_logits;
}

// ----------------------------------------------------------------------------
// BPE tokenizer (ported from llama2.c's encode()/decode(), vocab from tok512_data.h).

static int str_lookup(const char *str, int len) {
    for (int i = 0; i < TOK512_VOCAB_SIZE; i++) {
        if ((int)strlen(tok512_vocab[i]) == len && memcmp(tok512_vocab[i], str, len) == 0) return i;
    }
    return -1;
}

static const char *piece_for(int prev_token, int token) {
    const char *piece = tok512_vocab[token];
    if (prev_token == 1 && piece[0] == ' ') piece++; // BOS strips one leading space, if any
    unsigned int byte_val;
    if (piece[0] == '<' && piece[1] == '0' && piece[2] == 'x' &&
        sscanf(piece, "<0x%02X>", &byte_val) == 1) {
        return s_byte_pieces[byte_val];
    }
    return piece;
}

// Encodes `text` into `tokens`, writing at most `max_tokens` of them, returns the count. Always
// BOS-prefixed (token 1); no EOS appended (this firmware only ever generates forward from here).
static int encode(const char *text, int *tokens, int max_tokens) {
    int n_tokens = 0;
    if (max_tokens > 0) tokens[n_tokens++] = 1; // BOS

    size_t text_len = strlen(text);
    char buf[TOK512_MAX_TOKEN_LENGTH * 4 + 2];
    for (size_t i = 0; i < text_len && n_tokens < max_tokens; i++) {
        // Group UTF-8 continuation bytes with their lead byte before a vocab lookup.
        size_t char_len = 1;
        if ((text[i] & 0xC0) == 0xC0) {
            while (char_len < 4 && (text[i + char_len] & 0xC0) == 0x80) char_len++;
        }
        memcpy(buf, text + i, char_len);
        buf[char_len] = '\0';
        int id = str_lookup(buf, (int)char_len);
        if (id != -1) {
            tokens[n_tokens++] = id;
        } else {
            // Byte-fallback: one token per raw byte (ids 3.. map to <0x00>.. per the vocab).
            for (size_t b = 0; b < char_len && n_tokens < max_tokens; b++) {
                tokens[n_tokens++] = (unsigned char)text[i + b] + 3;
            }
        }
        i += char_len - 1;
    }

    // Greedily merge the best-scoring adjacent pair until no merge improves anything.
    while (n_tokens > 1) {
        float best_score = -1e10f;
        int best_id = -1, best_idx = -1;
        for (int i = 0; i < n_tokens - 1; i++) {
            int len1 = (int)strlen(tok512_vocab[tokens[i]]);
            int len2 = (int)strlen(tok512_vocab[tokens[i + 1]]);
            if (len1 + len2 + 1 > (int)sizeof(buf)) continue;
            memcpy(buf, tok512_vocab[tokens[i]], len1);
            memcpy(buf + len1, tok512_vocab[tokens[i + 1]], len2);
            buf[len1 + len2] = '\0';
            int id = str_lookup(buf, len1 + len2);
            if (id != -1 && tok512_scores[id] > best_score) {
                best_score = tok512_scores[id];
                best_id = id;
                best_idx = i;
            }
        }
        if (best_idx == -1) break;
        tokens[best_idx] = best_id;
        for (int i = best_idx + 1; i < n_tokens - 1; i++) tokens[i] = tokens[i + 1];
        n_tokens--;
    }
    return n_tokens;
}

// ----------------------------------------------------------------------------
// Sampler: temperature + multinomial (no top-p truncation -- simplest correct option for a
// 512-token vocab, where top-p mainly matters for much larger vocabularies).

static int sample_mult(const float *probs, int n, float coin) {
    float cdf = 0.0f;
    for (int i = 0; i < n; i++) {
        cdf += probs[i];
        if (coin < cdf) return i;
    }
    return n - 1;
}

static float random_coin(void) {
    return (float)(get_rand_32() >> 8) / (float)(1 << 24);
}

// ----------------------------------------------------------------------------
void llm_generate(const char *prompt, int max_tokens, void (*on_token)(const char *piece)) {
    int tokens[64];
    int max_prompt_tokens = (int)(sizeof(tokens) / sizeof(tokens[0]));
    int n_prompt_tokens = encode(prompt ? prompt : "", tokens, max_prompt_tokens);

    if (max_tokens > RUNTIME_MAX_SEQ_LEN) max_tokens = RUNTIME_MAX_SEQ_LEN;
    const float temperature = 0.9f;

    int token = tokens[0]; // BOS
    int prev_token;
    for (int pos = 0; pos < max_tokens; pos++) {
        float *logits = forward(token, pos);

        int next;
        if (pos + 1 < n_prompt_tokens) {
            next = tokens[pos + 1]; // still feeding the prompt, not generating yet
        } else {
            for (int i = 0; i < MODEL_VOCAB_SIZE; i++) logits[i] /= temperature;
            softmax(logits, MODEL_VOCAB_SIZE);
            next = sample_mult(logits, MODEL_VOCAB_SIZE, random_coin());
        }

        prev_token = token;
        token = next;
        if (token == 2) break; // EOS ("\n</s>\n"), same convention as run.c

        if (pos + 1 >= n_prompt_tokens) {
            on_token(piece_for(prev_token, token));
        }
    }
}
