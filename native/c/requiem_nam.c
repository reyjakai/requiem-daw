// RequiemDAW — Zero-Dependency C23 Neural Amp Modeler (`.nam`) Inference Engine
// Supports standard open-source NeuralAmpModelerCore `.nam` JSON files (Tone3000 / NAM):
// - Architecture 1: WaveNet (standard A1/A2/Lite/Feather/Nano 5150/Rectifier/Engl captures!)
// - Architecture 2: LSTM (1-layer & multi-layer recurrent amp captures!)
// Pure portable C23 (compiles on Windows, Linux, and macOS with zero external libraries).

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <math.h>

#define NAM_MAX_SLOTS    16
#define NAM_MAX_ARRAYS   4
#define NAM_MAX_LAYERS   16
#define NAM_MAX_CH       32

typedef enum {
    NAM_ACT_TANH = 0,
    NAM_ACT_RELU = 1,
    NAM_ACT_LEAKY_RELU = 2,
    NAM_ACT_SILU = 3,
    NAM_ACT_SIGMOID = 4
} NamAct;

typedef struct {
    int dilation;
    int kernel_size;
    int channels;
    int condition_size;
    int gated;
    NamAct act;
    int buf_len;          // power of 2 >= dilation * kernel_size
    int buf_mask;
    uint32_t write_pos[2]; // Independent Left & Right ring cursors (True Stereo, unsigned wrap-safe!)
    float *ring[2];        // [2][buf_len * channels]
    // Views into model->weights:
    const float *w_conv;  // [out_ch, channels, kernel_size] (out_ch = gated ? 2*ch : ch)
    const float *b_conv;  // [out_ch]
    const float *w_cond;  // [out_ch, condition_size]
    const float *w_1x1;   // [channels, channels]
    const float *b_1x1;   // [channels]
} NamDilLayer;

typedef struct {
    int input_size;
    int condition_size;
    int head_size;
    int channels;
    int kernel_size;
    int num_layers;
    int head_bias;
    const float *w_rechannel; // [channels, input_size] (no bias)
    const float *w_head;      // [head_size, channels]
    const float *b_head;      // [head_size] if head_bias
    NamDilLayer layers[NAM_MAX_LAYERS];
} NamWaveNetArray;

typedef struct {
    int num_layers;
    int hidden_size;
    float *h[2];  // Independent L & R hidden states [num_layers * hidden_size]
    float *c[2];  // Independent L & R cell states   [num_layers * hidden_size]
    float *h0;    // Initial checkpoint hidden state for clean req_nam_reset()
    float *c0;    // Initial checkpoint cell state   for clean req_nam_reset()
    const float *w_ih[4];
    const float *w_hh[4];
    const float *b_ih[4];
    const float *w_head;
    float b_head;
} NamLstm;

typedef struct {
    int in_use;
    int arch; // 1=WaveNet, 2=LSTM
    float head_scale;
    float model_sr;         // Native capture sample rate from `.nam` JSON (default 48000 Hz)
    double rs_phase[2];     // Internal linear resampler phase per channel (for 44.1k <-> 48k parity!)
    float rs_prev_in[2];
    float rs_last_out[2];
    float rs_cur_out[2];
    float *weights;
    size_t num_weights;
    int num_arrays;
    NamWaveNetArray arrays[NAM_MAX_ARRAYS];
    NamLstm lstm;
} NamInstance;

static NamInstance g_nam[NAM_MAX_SLOTS];

// ============================================================================
// Fast Minimal JSON Helpers for `.nam` Files
// ============================================================================

static const char *skip_ws(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    return p;
}

static const char *find_key_in_range(const char *start, const char *end, const char *key) {
    size_t klen = strlen(key);
    const char *p = start;
    // Skip leading '{' so depth==0 represents top-level keys of this object!
    p = skip_ws(p);
    if (p < end && *p == '{') p++;
    int depth = 0;
    while (p < end) {
        if (*p == '"') {
            if (depth == 0 && (size_t)(end - p) > klen + 2 && memcmp(p + 1, key, klen) == 0 && p[klen + 1] == '"') {
                const char *after = skip_ws(p + klen + 2);
                if (after < end && *after == ':') return skip_ws(after + 1);
            }
            p++;
            while (p < end && *p != '"') {
                if (*p == '\\' && p + 1 < end) p++;
                p++;
            }
        } else if (*p == '{' || *p == '[') {
            depth++;
        } else if (*p == '}' || *p == ']') {
            if (depth > 0) depth--;
            else break;
        }
        p++;
    }
    return NULL;
}

static const char *find_matching_delim(const char *open_p, const char *end, char open_c, char close_c) {
    if (!open_p || open_p >= end || *open_p != open_c) return NULL;
    int depth = 0;
    const char *p = open_p;
    while (p < end) {
        if (*p == '"') {
            p++;
            while (p < end && *p != '"') {
                if (*p == '\\' && p + 1 < end) p++;
                p++;
            }
        } else if (*p == open_c) {
            depth++;
        } else if (*p == close_c) {
            depth--;
            if (depth == 0) return p;
        }
        p++;
    }
    return NULL;
}

static int parse_int_key(const char *s, const char *e, const char *key, int fb) {
    const char *v = find_key_in_range(s, e, key);
    if (!v) return fb;
    return (int)strtol(v, NULL, 10);
}

static float parse_float_key(const char *s, const char *e, const char *key, float fb) {
    const char *v = find_key_in_range(s, e, key);
    if (!v) return fb;
    return strtof(v, NULL);
}

static int parse_bool_key(const char *s, const char *e, const char *key, int fb) {
    const char *v = find_key_in_range(s, e, key);
    if (!v) return fb;
    if (strncmp(v, "true", 4) == 0) return 1;
    if (strncmp(v, "false", 5) == 0) return 0;
    return fb;
}

static NamAct parse_act_key(const char *s, const char *e, const char *key) {
    const char *v = find_key_in_range(s, e, key);
    if (!v || *v != '"') return NAM_ACT_TANH;
    v++;
    if (strncmp(v, "LeakyReLU", 9) == 0) return NAM_ACT_LEAKY_RELU;
    if (strncmp(v, "ReLU", 4) == 0) return NAM_ACT_RELU;
    if (strncmp(v, "SiLU", 4) == 0 || strncmp(v, "Swish", 5) == 0) return NAM_ACT_SILU;
    if (strncmp(v, "Sigmoid", 7) == 0) return NAM_ACT_SIGMOID;
    return NAM_ACT_TANH;
}

static inline float eval_act(NamAct a, float x) {
    switch (a) {
        case NAM_ACT_RELU:       return x > 0.0f ? x : 0.0f;
        case NAM_ACT_LEAKY_RELU: return x > 0.0f ? x : 0.01f * x;
        case NAM_ACT_SILU:       return x / (1.0f + expf(-x));
        case NAM_ACT_SIGMOID:    return 1.0f / (1.0f + expf(-x));
        default:                 return tanhf(x);
    }
}

static float *parse_float_array(const char *arr_start, const char *arr_end, size_t *out_count) {
    if (!arr_start || !arr_end || *arr_start != '[') return NULL;
    size_t cap = 4096;
    size_t n = 0;
    float *vals = (float *)malloc(cap * sizeof(float));
    if (!vals) return NULL;
    const char *p = arr_start + 1;
    while (p < arr_end) {
        p = skip_ws(p);
        if (p >= arr_end || *p == ']') break;
        if (*p == ',') { p++; continue; }
        char *nxt = NULL;
        float v = strtof(p, &nxt);
        if (nxt == p) break;
        if (!isfinite(v)) v = 0.0f;
        if (n >= cap) {
            cap *= 2;
            float *nv = (float *)realloc(vals, cap * sizeof(float));
            if (!nv) { free(vals); return NULL; }
            vals = nv;
        }
        vals[n++] = v;
        p = nxt;
    }
    *out_count = n;
    return vals;
}

static void free_nam_slot(NamInstance *inst) {
    if (!inst) return;
    for (int a = 0; a < NAM_MAX_ARRAYS; a++) {
        for (int l = 0; l < NAM_MAX_LAYERS; l++) {
            free(inst->arrays[a].layers[l].ring[0]);
            free(inst->arrays[a].layers[l].ring[1]);
            inst->arrays[a].layers[l].ring[0] = NULL;
            inst->arrays[a].layers[l].ring[1] = NULL;
        }
    }
    free(inst->lstm.h[0]); free(inst->lstm.h[1]);
    free(inst->lstm.c[0]); free(inst->lstm.c[1]);
    free(inst->lstm.h0);   free(inst->lstm.c0);
    free(inst->weights);
    memset(inst, 0, sizeof(NamInstance));
}

// ============================================================================
// Public C23 FFI Entry Points (`req_nam_*`)
// ============================================================================

int32_t req_nam_load(const uint8_t *path_utf8, size_t path_len) {
    if (!path_utf8 || path_len == 0 || path_len > 1000) return 0;
    char path[1024];
    memcpy(path, path_utf8, path_len);
    path[path_len] = '\0';

    FILE *fp = fopen(path, "rb");
    if (!fp) return 0;
    fseek(fp, 0, SEEK_END);
    long fsz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (fsz <= 16 || fsz > 64 * 1024 * 1024) { fclose(fp); return 0; }
    char *json = (char *)malloc((size_t)fsz + 1);
    if (!json) { fclose(fp); return 0; }
    size_t rd = fread(json, 1, (size_t)fsz, fp);
    fclose(fp);
    json[rd] = '\0';

    const char *j_start = json;
    const char *j_end = json + rd;

    int slot = -1;
    for (int i = 0; i < NAM_MAX_SLOTS; i++) {
        if (!g_nam[i].in_use) { slot = i; break; }
    }
    if (slot < 0) { free(json); return 0; }

    NamInstance *inst = &g_nam[slot];
    memset(inst, 0, sizeof(NamInstance));

    float parsed_sr = parse_float_key(j_start, j_end, "sample_rate", 0.0f);
    if (parsed_sr < 8000.0f || parsed_sr > 384000.0f) {
        const char *meta_v = find_key_in_range(j_start, j_end, "metadata");
        const char *meta_end = meta_v ? find_matching_delim(meta_v, j_end, '{', '}') : NULL;
        if (meta_v && meta_end) {
            parsed_sr = parse_float_key(meta_v, meta_end, "sample_rate", 48000.0f);
        } else {
            parsed_sr = 48000.0f;
        }
    }
    if (!isfinite(parsed_sr) || parsed_sr < 8000.0f || parsed_sr > 384000.0f) parsed_sr = 48000.0f;
    inst->model_sr = parsed_sr;

    const char *arch_v = find_key_in_range(j_start, j_end, "architecture");
    const char *cfg_v = find_key_in_range(j_start, j_end, "config");
    const char *w_v = find_key_in_range(j_start, j_end, "weights");
    if (!arch_v || !cfg_v || !w_v) { free(json); return 0; }

    const char *cfg_end = find_matching_delim(cfg_v, j_end, '{', '}');
    const char *w_end = find_matching_delim(w_v, j_end, '[', ']');
    if (!cfg_end || !w_end) { free(json); return 0; }

    size_t nw = 0;
    float *weights = parse_float_array(w_v, w_end, &nw);
    if (!weights || nw == 0) { free(weights); free(json); return 0; }
    inst->weights = weights;
    inst->num_weights = nw;

    if (strncmp(arch_v, "\"WaveNet\"", 9) == 0) {
        inst->arch = 1;
        inst->head_scale = parse_float_key(cfg_v, cfg_end, "head_scale", 0.02f);
        const char *la_v = find_key_in_range(cfg_v, cfg_end, "layers");
        if (!la_v) la_v = find_key_in_range(cfg_v, cfg_end, "layers_configs");
        const char *la_end = la_v ? find_matching_delim(la_v, cfg_end, '[', ']') : NULL;
        if (!la_v || !la_end) { free_nam_slot(inst); free(json); return 0; }

        size_t w_off = 0;
        int expected_in_sz = 1;
        const char *p = la_v + 1;
        while (p < la_end && inst->num_arrays < NAM_MAX_ARRAYS) {
            p = skip_ws(p);
            if (*p == ',') { p++; continue; }
            if (*p != '{') break;
            const char *obj_end = find_matching_delim(p, la_end, '{', '}');
            if (!obj_end) break;

            NamWaveNetArray *arr = &inst->arrays[inst->num_arrays];
            arr->input_size = parse_int_key(p, obj_end, "input_size", expected_in_sz);
            arr->condition_size = parse_int_key(p, obj_end, "condition_size", 1);
            arr->channels = parse_int_key(p, obj_end, "channels", 8);
            arr->head_size = parse_int_key(p, obj_end, "head_size", 8);
            arr->kernel_size = parse_int_key(p, obj_end, "kernel_size", 3);
            arr->head_bias = parse_bool_key(p, obj_end, "head_bias", 0);
            int gated = parse_bool_key(p, obj_end, "gated", 0);
            NamAct act = parse_act_key(p, obj_end, "activation");

            if (arr->input_size != expected_in_sz ||
                arr->condition_size < 1 || arr->condition_size > NAM_MAX_CH ||
                arr->channels <= 0 || arr->channels > NAM_MAX_CH ||
                arr->head_size <= 0 || arr->head_size > NAM_MAX_CH ||
                arr->kernel_size < 1 || arr->kernel_size > 64) {
                free_nam_slot(inst); free(json); return 0;
            }
            if (inst->num_arrays > 0 && arr->channels > inst->arrays[inst->num_arrays - 1].head_size) {
                // Ensure carried head_acc matches array channels safely
                free_nam_slot(inst); free(json); return 0;
            }

            // Rechannel conv1x1 weights: [channels, input_size]
            size_t rech_n = (size_t)arr->channels * (size_t)arr->input_size;
            if (rech_n > nw - w_off) { free_nam_slot(inst); free(json); return 0; }
            arr->w_rechannel = weights + w_off;
            w_off += rech_n;

            // Parse dilations array
            const char *dil_v = find_key_in_range(p, obj_end, "dilations");
            const char *dil_end = dil_v ? find_matching_delim(dil_v, obj_end, '[', ']') : NULL;
            if (!dil_v || !dil_end) { free_nam_slot(inst); free(json); return 0; }
            const char *dp = dil_v + 1;
            int nl = 0;
            while (dp < dil_end && nl < NAM_MAX_LAYERS) {
                dp = skip_ws(dp);
                if (*dp == ',') { dp++; continue; }
                if (*dp == ']') break;
                char *nxt = NULL;
                long dil_l = strtol(dp, &nxt, 10);
                if (nxt == dp || dil_l <= 0 || dil_l > 65536) { free_nam_slot(inst); free(json); return 0; }
                int dil = (int)dil_l;
                dp = nxt;

                NamDilLayer *ly = &arr->layers[nl];
                ly->dilation = dil;
                ly->kernel_size = arr->kernel_size;
                ly->channels = arr->channels;
                ly->condition_size = arr->condition_size;
                ly->gated = gated;
                ly->act = act;

                size_t need_buf = (size_t)dil * (size_t)arr->kernel_size + 2u;
                size_t blen = 1u;
                while (blen < need_buf && blen < (1u << 22)) blen <<= 1;
                if (blen < need_buf) { free_nam_slot(inst); free(json); return 0; }
                ly->buf_len = (int)blen;
                ly->buf_mask = (int)(blen - 1u);
                ly->ring[0] = (float *)calloc(blen * (size_t)arr->channels, sizeof(float));
                ly->ring[1] = (float *)calloc(blen * (size_t)arr->channels, sizeof(float));
                if (!ly->ring[0] || !ly->ring[1]) { free_nam_slot(inst); free(json); return 0; }

                int out_ch = gated ? (arr->channels * 2) : arr->channels;
                size_t n_wconv = (size_t)out_ch * (size_t)arr->channels * (size_t)arr->kernel_size;
                size_t n_bconv = (size_t)out_ch;
                size_t n_wcond = (size_t)out_ch * (size_t)arr->condition_size;
                size_t n_w1x1  = (size_t)arr->channels * (size_t)arr->channels;
                size_t n_b1x1  = (size_t)arr->channels;
                size_t layer_w = n_wconv + n_bconv + n_wcond + n_w1x1 + n_b1x1;
                if (layer_w > nw - w_off) {
                    free_nam_slot(inst); free(json); return 0;
                }
                ly->w_conv = weights + w_off; w_off += n_wconv;
                ly->b_conv = weights + w_off; w_off += n_bconv;
                ly->w_cond = weights + w_off; w_off += n_wcond;
                ly->w_1x1  = weights + w_off; w_off += n_w1x1;
                ly->b_1x1  = weights + w_off; w_off += n_b1x1;
                nl++;
            }
            if (nl == 0) { free_nam_slot(inst); free(json); return 0; }
            arr->num_layers = nl;

            // Array head_rechannel: [head_size, channels] (+ optional head_bias)
            size_t n_wh = (size_t)arr->head_size * (size_t)arr->channels;
            size_t n_bh = arr->head_bias ? (size_t)arr->head_size : 0;
            if (n_wh + n_bh > nw - w_off) { free_nam_slot(inst); free(json); return 0; }
            arr->w_head = weights + w_off; w_off += n_wh;
            arr->b_head = arr->head_bias ? (weights + w_off) : NULL; w_off += n_bh;

            expected_in_sz = arr->channels;
            inst->num_arrays++;
            p = obj_end + 1;
        }
        if (inst->num_arrays == 0) { free_nam_slot(inst); free(json); return 0; }
        if (w_off < nw) {
            float hs_w = weights[w_off++];
            if (isfinite(hs_w)) inst->head_scale = hs_w;
        }
        if (!isfinite(inst->head_scale)) inst->head_scale = 0.02f;
        inst->in_use = 1;
    } else if (strncmp(arch_v, "\"LSTM\"", 6) == 0) {
        inst->arch = 2;
        int nl = parse_int_key(cfg_v, cfg_end, "num_layers", 1);
        int hs = parse_int_key(cfg_v, cfg_end, "hidden_size", 16);
        if (nl <= 0 || nl > 4 || hs <= 0 || hs > 64) { free_nam_slot(inst); free(json); return 0; }
        inst->lstm.num_layers = nl;
        inst->lstm.hidden_size = hs;
        size_t state_n = (size_t)nl * (size_t)hs;
        inst->lstm.h[0] = (float *)calloc(state_n, sizeof(float));
        inst->lstm.h[1] = (float *)calloc(state_n, sizeof(float));
        inst->lstm.c[0] = (float *)calloc(state_n, sizeof(float));
        inst->lstm.c[1] = (float *)calloc(state_n, sizeof(float));
        inst->lstm.h0 = (float *)calloc(state_n, sizeof(float));
        inst->lstm.c0 = (float *)calloc(state_n, sizeof(float));
        if (!inst->lstm.h[0] || !inst->lstm.h[1] || !inst->lstm.c[0] || !inst->lstm.c[1] || !inst->lstm.h0 || !inst->lstm.c0) {
            free_nam_slot(inst); free(json); return 0;
        }
        // Compute exact expected weight count with vs without per-layer initial h0/c0 states
        size_t total_no_hc = (size_t)hs + 1u;
        for (int l = 0; l < nl; l++) {
            int in_d = (l == 0) ? 1 : hs;
            total_no_hc += (size_t)(4 * hs) * (size_t)(in_d + hs) + (size_t)(4 * hs);
        }
        size_t total_with_hc = total_no_hc + (size_t)nl * (size_t)(2 * hs);
        int has_hc = (nw >= total_with_hc);
        size_t w_off = 0;
        for (int l = 0; l < nl; l++) {
            int in_d = (l == 0) ? 1 : hs;
            size_t n_w = (size_t)(4 * hs) * (size_t)(in_d + hs);
            size_t n_b = (size_t)(4 * hs);
            if (n_w + n_b > nw - w_off) { free_nam_slot(inst); free(json); return 0; }
            inst->lstm.w_ih[l] = weights + w_off;
            inst->lstm.w_hh[l] = weights + w_off;
            w_off += n_w;
            inst->lstm.b_ih[l] = weights + w_off;
            w_off += n_b;
            if (has_hc && (size_t)(2 * hs) <= nw - w_off) {
                memcpy(inst->lstm.h0 + l * hs, weights + w_off, (size_t)hs * sizeof(float));
                memcpy(inst->lstm.c0 + l * hs, weights + w_off + hs, (size_t)hs * sizeof(float));
                memcpy(inst->lstm.h[0] + l * hs, weights + w_off, (size_t)hs * sizeof(float));
                memcpy(inst->lstm.h[1] + l * hs, weights + w_off, (size_t)hs * sizeof(float));
                memcpy(inst->lstm.c[0] + l * hs, weights + w_off + hs, (size_t)hs * sizeof(float));
                memcpy(inst->lstm.c[1] + l * hs, weights + w_off + hs, (size_t)hs * sizeof(float));
                w_off += (size_t)(2 * hs);
            }
        }
        if ((size_t)hs + 1u > nw - w_off) { free_nam_slot(inst); free(json); return 0; }
        inst->lstm.w_head = weights + w_off; w_off += (size_t)hs;
        inst->lstm.b_head = weights[w_off];
        inst->in_use = 1;
    } else {
        free_nam_slot(inst);
        free(json);
        return 0;
    }

    free(json);
    return slot + 1;
}

void req_nam_reset(int32_t handle) {
    if (handle <= 0 || handle > NAM_MAX_SLOTS) return;
    NamInstance *inst = &g_nam[handle - 1];
    if (!inst->in_use) return;
    for (int ch = 0; ch < 2; ch++) {
        inst->rs_phase[ch] = 0.0;
        inst->rs_prev_in[ch] = 0.0f;
        inst->rs_last_out[ch] = 0.0f;
        inst->rs_cur_out[ch] = 0.0f;
    }
    if (inst->arch == 1) {
        for (int a = 0; a < inst->num_arrays; a++) {
            NamWaveNetArray *arr = &inst->arrays[a];
            for (int l = 0; l < arr->num_layers; l++) {
                NamDilLayer *ly = &arr->layers[l];
                size_t bytes = (size_t)ly->buf_len * (size_t)ly->channels * sizeof(float);
                if (ly->ring[0]) memset(ly->ring[0], 0, bytes);
                if (ly->ring[1]) memset(ly->ring[1], 0, bytes);
                ly->write_pos[0] = 0;
                ly->write_pos[1] = 0;
            }
        }
    } else if (inst->arch == 2) {
        size_t bytes = (size_t)inst->lstm.num_layers * (size_t)inst->lstm.hidden_size * sizeof(float);
        if (inst->lstm.h0 && inst->lstm.c0) {
            if (inst->lstm.h[0]) memcpy(inst->lstm.h[0], inst->lstm.h0, bytes);
            if (inst->lstm.h[1]) memcpy(inst->lstm.h[1], inst->lstm.h0, bytes);
            if (inst->lstm.c[0]) memcpy(inst->lstm.c[0], inst->lstm.c0, bytes);
            if (inst->lstm.c[1]) memcpy(inst->lstm.c[1], inst->lstm.c0, bytes);
        }
    }
}

void req_nam_unload(int32_t handle) {
    if (handle <= 0 || handle > NAM_MAX_SLOTS) return;
    free_nam_slot(&g_nam[handle - 1]);
}

void req_nam_unload_all(void) {
    for (int i = 0; i < NAM_MAX_SLOTS; i++) {
        if (g_nam[i].in_use) free_nam_slot(&g_nam[i]);
    }
}

static float process_wavenet_sample(NamInstance *inst, int ch_idx, float x) {
    if (!isfinite(x)) x = 0.0f;
    float arr_in[NAM_MAX_CH] = {0};
    float head_acc[NAM_MAX_CH] = {0};
    float layer_out[NAM_MAX_CH] = {0};
    float z[NAM_MAX_CH * 2] = {0};

    arr_in[0] = x;
    int cur_in_sz = 1;

    for (int a = 0; a < inst->num_arrays; a++) {
        NamWaveNetArray *arr = &inst->arrays[a];
        int ch = arr->channels;
        float h_buf[NAM_MAX_CH];
        // Rechannel input -> channels
        for (int c = 0; c < ch; c++) {
            float s = 0.0f;
            for (int k = 0; k < cur_in_sz; k++) s += arr->w_rechannel[c * cur_in_sz + k] * arr_in[k];
            h_buf[c] = s;
            head_acc[c] = (a == 0) ? 0.0f : head_acc[c];
        }

        // Dilated causal conv stack
        for (int li = 0; li < arr->num_layers; li++) {
            NamDilLayer *ly = &arr->layers[li];
            float *ring = ly->ring[ch_idx];
            int wp = (int)(ly->write_pos[ch_idx] & (uint32_t)ly->buf_mask);
            for (int c = 0; c < ch; c++) ring[wp * ch + c] = h_buf[c];

            int out_ch = ly->gated ? (ch * 2) : ch;
            int ks = ly->kernel_size;
            for (int oc = 0; oc < out_ch; oc++) {
                float acc = ly->b_conv[oc] + ly->w_cond[oc * ly->condition_size] * x;
                const float *wc_row = ly->w_conv + oc * (ch * ks);
                for (int ic = 0; ic < ch; ic++) {
                    const float *wk = wc_row + ic * ks;
                    for (int k = 0; k < ks; k++) {
                        int tap = (wp - (ks - 1 - k) * ly->dilation) & ly->buf_mask;
                        acc += wk[k] * ring[tap * ch + ic];
                    }
                }
                z[oc] = acc;
            }
            ly->write_pos[ch_idx] = (uint32_t)((wp + 1) & ly->buf_mask);

            if (ly->gated) {
                for (int c = 0; c < ch; c++) {
                    float f = eval_act(ly->act, z[c]);
                    float g = 1.0f / (1.0f + expf(-z[c + ch]));
                    layer_out[c] = f * g;
                }
            } else {
                for (int c = 0; c < ch; c++) layer_out[c] = eval_act(ly->act, z[c]);
            }

            // Skip -> head_acc, 1x1 residual -> h_buf
            for (int c = 0; c < ch; c++) {
                head_acc[c] += layer_out[c];
                float r = ly->b_1x1[c];
                const float *w1 = ly->w_1x1 + c * ch;
                for (int ic = 0; ic < ch; ic++) r += w1[ic] * layer_out[ic];
                h_buf[c] += r;
            }
        }

        // Array head rechannel -> next head_acc
        float next_head[NAM_MAX_CH];
        for (int ho = 0; ho < arr->head_size; ho++) {
            float s = arr->head_bias ? arr->b_head[ho] : 0.0f;
            const float *wh = arr->w_head + ho * ch;
            for (int c = 0; c < ch; c++) s += wh[c] * head_acc[c];
            next_head[ho] = s;
        }
        for (int c = 0; c < ch; c++) arr_in[c] = h_buf[c];
        for (int ho = 0; ho < arr->head_size; ho++) head_acc[ho] = next_head[ho];
        cur_in_sz = ch;
    }

    float y = head_acc[0] * inst->head_scale;
    if (!isfinite(y)) y = 0.0f;
    else if (y > 4.0f) y = 4.0f;
    else if (y < -4.0f) y = -4.0f;
    return y;
}

static float process_lstm_sample(NamInstance *inst, int ch_idx, float x) {
    if (!isfinite(x)) x = 0.0f;
    int nl = inst->lstm.num_layers;
    int hs = inst->lstm.hidden_size;
    float in_vec[64] = {0};
    in_vec[0] = x;
    int in_d = 1;

    for (int l = 0; l < nl; l++) {
        float *h = inst->lstm.h[ch_idx] + l * hs;
        float *c = inst->lstm.c[ch_idx] + l * hs;
        const float *w_row_base = inst->lstm.w_ih[l];
        const float *b = inst->lstm.b_ih[l];
        int stride = in_d + hs;
        float new_h[64];
        for (int j = 0; j < hs; j++) {
            float g[4];
            for (int k = 0; k < 4; k++) {
                int row = k * hs + j;
                const float *wr = w_row_base + row * stride;
                float acc = b[row];
                for (int ii = 0; ii < in_d; ii++) acc += wr[ii] * in_vec[ii];
                for (int hh = 0; hh < hs; hh++) acc += wr[in_d + hh] * h[hh];
                g[k] = acc;
            }
            float i_g = 1.0f / (1.0f + expf(-g[0]));
            float f_g = 1.0f / (1.0f + expf(-g[1]));
            float c_t = tanhf(g[2]);
            float o_g = 1.0f / (1.0f + expf(-g[3]));
            c[j] = f_g * c[j] + i_g * c_t;
            new_h[j] = o_g * tanhf(c[j]);
        }
        memcpy(h, new_h, (size_t)hs * sizeof(float));
        memcpy(in_vec, new_h, (size_t)hs * sizeof(float));
        in_d = hs;
    }

    float y = inst->lstm.b_head;
    const float *last_h = inst->lstm.h[ch_idx] + (nl - 1) * hs;
    for (int j = 0; j < hs; j++) y += inst->lstm.w_head[j] * last_h[j];
    if (!isfinite(y)) y = 0.0f;
    else if (y > 4.0f) y = 4.0f;
    else if (y < -4.0f) y = -4.0f;
    return y;
}

static inline float eval_nam_ch(NamInstance *inst, int ch_idx, float x) {
    return (inst->arch == 1) ? process_wavenet_sample(inst, ch_idx, x) : process_lstm_sample(inst, ch_idx, x);
}

int32_t req_nam_process_sr(int32_t handle, float session_sr, float *buf_l, size_t len_l, float *buf_r, size_t len_r) {
    if (handle <= 0 || handle > NAM_MAX_SLOTS || !buf_l || !buf_r) return 0;
    NamInstance *inst = &g_nam[handle - 1];
    if (!inst->in_use) return 0;
    size_t n = len_l < len_r ? len_l : len_r;
    float ssr = (isfinite(session_sr) && session_sr >= 8000.0f && session_sr <= 384000.0f) ? session_sr : 44100.0f;
    float msr = inst->model_sr > 8000.0f ? inst->model_sr : 48000.0f;

    if (fabsf(ssr - msr) < 1.0f) {
        for (size_t i = 0; i < n; i++) {
            buf_l[i] = eval_nam_ch(inst, 0, buf_l[i]);
            buf_r[i] = eval_nam_ch(inst, 1, buf_r[i]);
        }
        return 1;
    }

    // Zero-alloc True Stereo sample-rate matching (e.g. 44.1 kHz session <-> 48 kHz Tone3000 capture!)
    double ratio = (double)msr / (double)ssr;
    for (size_t i = 0; i < n; i++) {
        float in_pair[2] = {
            isfinite(buf_l[i]) ? buf_l[i] : 0.0f,
            isfinite(buf_r[i]) ? buf_r[i] : 0.0f
        };
        float out_pair[2];
        for (int ch = 0; ch < 2; ch++) {
            double ph0 = inst->rs_phase[ch];
            double ph1 = ph0 + ratio;
            float prev_x = inst->rs_prev_in[ch];
            float cur_x = in_pair[ch];
            int steps = (int)floor(ph1);
            for (int k = 1; k <= steps; k++) {
                double t = ((double)k - ph0) / ratio;
                if (t < 0.0) t = 0.0;
                if (t > 1.0) t = 1.0;
                float xi = prev_x + (cur_x - prev_x) * (float)t;
                inst->rs_last_out[ch] = inst->rs_cur_out[ch];
                inst->rs_cur_out[ch] = eval_nam_ch(inst, ch, xi);
            }
            double rem = ph1 - (double)steps;
            inst->rs_phase[ch] = rem;
            inst->rs_prev_in[ch] = cur_x;
            out_pair[ch] = inst->rs_last_out[ch] + (inst->rs_cur_out[ch] - inst->rs_last_out[ch]) * (float)rem;
        }
        buf_l[i] = out_pair[0];
        buf_r[i] = out_pair[1];
    }
    return 1;
}

int32_t req_nam_process(int32_t handle, float *buf_l, size_t len_l, float *buf_r, size_t len_r) {
    return req_nam_process_sr(handle, 44100.0f, buf_l, len_l, buf_r, len_r);
}
