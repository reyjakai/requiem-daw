// requiem_vk_types.h — Exact C23 ABI mirror of Blood 0.0.26 ui.engine GPU structs
// (QuadInst 80B, TriInst 64B, StrokeInst 64B, TextRun 64B, ClipRect 32B, HostEvent 24B).
#pragma once
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct __attribute__((aligned(16))) {
    float    rect[4];       // x, y, w, h in points
    float    clip[4];       // x, y, w, h in points (all-zero = unclipped)
    uint32_t kind;          // 0=RECT, 1=VIBRANCY, 2=GLASS, 3=GLASS_PILL, 4=GLOW, 5=GRADIENT
    uint32_t flags;         // bit0=SQUIRCLE, bit2=OVERLAY, bit5=CLIP_INDEX, bits8..15=band, bits16..31=clip_slot
    uint16_t radii[4];      // f16x4: tl, tr, br, bl
    uint16_t border[4];     // f16x4: border_w, ...
    uint16_t fill[4];       // f16x4: linear-premultiplied RGBA
    uint16_t second_ink[4]; // f16x4: border or gradient end linear-premultiplied RGBA
    uint16_t shadow[4];     // f16x4: sigma, dy, spread, alpha
} ReqQuadInst;
_Static_assert(sizeof(ReqQuadInst) == 80, "ReqQuadInst size");
_Static_assert(_Alignof(ReqQuadInst) == 16, "ReqQuadInst align");

typedef struct __attribute__((aligned(16))) {
    float    a[2];
    float    b[2];
    float    c[2];
    uint16_t ink_a[4];
    uint16_t ink_b[4];
    uint16_t ink_c[4];
    uint32_t meta[4];       // [clip_ix, flags (bit2=overlay, bits8..15=band), 0, 0]
} ReqTriInst;
_Static_assert(sizeof(ReqTriInst) == 64, "ReqTriInst size");
_Static_assert(_Alignof(ReqTriInst) == 16, "ReqTriInst align");

typedef struct __attribute__((aligned(16))) {
    float    ctrl[4];       // LINE/BEZ: p0.xy, p1.xy; ARC: center.xy, a0, a1
    float    end_w[4];      // LINE/BEZ: p2.xy, half_w, arc_len; ARC: radius, 0, half_w, arc_len
    uint16_t arc[4];        // f16x4: s0, s1, feather, dash_period
    uint16_t ink[4];        // f16x4: linear-premultiplied RGBA
    uint32_t meta[4];       // [clip_ix, dash_duty_q8, flags (bit0=round_cap, bit2=overlay, bit4=dash, bits8..15=band), kind (0=LINE,1=BEZ,2=ARC)]
} ReqStrokeInst;
_Static_assert(sizeof(ReqStrokeInst) == 64, "ReqStrokeInst size");
_Static_assert(_Alignof(ReqStrokeInst) == 16, "ReqStrokeInst align");

typedef struct __attribute__((aligned(16))) {
    float    rect[4];       // x, y, w, h in points
    float    clip[4];       // AABB or packed (clip_ix, band|style, scale_x, scale_y) when RUN_CLIP_INDEX/RUN_BANDED
    uint32_t byte_off;
    uint32_t byte_len;
    uint16_t size_milli;    // size_pt * 64
    uint8_t  face;          // 0..3 regular/med/semibold/bold, 4 mono, 5 light, 6 tabular mono
    uint8_t  align;         // bits0..1=align, bit2=TRIM_CAP, bit3=BANDED, bit6=CLIP_INDEX, bit7=OVERLAY
    uint8_t  rgba[4];       // sRGB RGBA 0..255
    float    shift[2];
    float    loose;
    float    fade_y;
} ReqTextRun;
_Static_assert(sizeof(ReqTextRun) == 64, "ReqTextRun size");
_Static_assert(_Alignof(ReqTextRun) == 16, "ReqTextRun align");

typedef struct __attribute__((aligned(16))) {
    float rect[4];
    float radii[4];
} ReqClipRect;
_Static_assert(sizeof(ReqClipRect) == 32, "ReqClipRect size");
_Static_assert(_Alignof(ReqClipRect) == 16, "ReqClipRect align");

typedef struct __attribute__((aligned(8))) {
    uint32_t kind;
    uint32_t mods;
    int32_t  a;
    int32_t  b;
    uint64_t t_ns;
} ReqHostEvent;
_Static_assert(sizeof(ReqHostEvent) == 24, "ReqHostEvent size");
_Static_assert(_Alignof(ReqHostEvent) == 8, "ReqHostEvent align");

// HostEvent constants matching pkg/ui/window/core.blood
#define REQ_EV_TICK        1u
#define REQ_EV_RESIZE      2u
#define REQ_EV_MOVE        3u
#define REQ_EV_DOWN        4u
#define REQ_EV_UP          5u
#define REQ_EV_SCROLL      6u
#define REQ_EV_KEY         7u
#define REQ_EV_TEXT        8u
#define REQ_EV_MENU        9u
#define REQ_EV_QUIT        10u
#define REQ_EV_BLUR        12u
#define REQ_EV_FOCUS       13u

#define REQ_MOD_CMD        1u
#define REQ_MOD_SHIFT      2u
#define REQ_MOD_OPT        4u
#define REQ_MOD_CTRL       8u
#define REQ_MOD_REPEAT     16u
#define REQ_BUTTON_SHIFT   16u

#define REQ_KEY_TAB        9
#define REQ_KEY_ENTER      13
#define REQ_KEY_ESCAPE     27
#define REQ_KEY_SPACE      32
#define REQ_KEY_BACKSPACE  127
#define REQ_KEY_UP         0xF700
#define REQ_KEY_DOWN       0xF701
#define REQ_KEY_LEFT       0xF702
#define REQ_KEY_RIGHT      0xF703
#define REQ_KEY_F1         0xF704
#define REQ_KEY_F2         0xF705
#define REQ_KEY_F3         0xF706
#define REQ_KEY_F4         0xF707
#define REQ_KEY_F5         0xF708
#define REQ_KEY_F6         0xF709
#define REQ_KEY_F7         0xF70A
#define REQ_KEY_F8         0xF70B
#define REQ_KEY_F9         0xF70C
#define REQ_KEY_F10        0xF70D
#define REQ_KEY_F11        0xF70E
#define REQ_KEY_F12        0xF70F
#define REQ_KEY_INSERT     0xF727
#define REQ_KEY_DELETE     0xF728
#define REQ_KEY_HOME       0xF729
#define REQ_KEY_END        0xF72B
#define REQ_KEY_PAGE_UP    0xF72C
#define REQ_KEY_PAGE_DOWN  0xF72D

#define REQ_NO_CLIP        0xFFFFFFFFu
#define REQ_QUAD_OVERLAY   4u
#define REQ_QUAD_CLIP_IX   32u
#define REQ_RUN_TRIM_CAP   4u
#define REQ_RUN_BANDED     8u
#define REQ_RUN_CLIP_IX    64u
#define REQ_RUN_OVERLAY    128u

static inline float req_f16_to_f32(uint16_t h) {
    uint32_t sign = ((uint32_t)h & 0x8000u) << 16;
    uint32_t exp  = ((uint32_t)h >> 10) & 0x1Fu;
    uint32_t mant = (uint32_t)h & 0x03FFu;
    uint32_t u;
    if (exp == 0u) {
        if (mant == 0u) {
            u = sign;
        } else {
            uint32_t e = 0u;
            while ((mant & 0x0400u) == 0u) { mant <<= 1; e++; }
            mant &= 0x03FFu;
            u = sign | ((127u - 14u - e) << 23) | (mant << 13);
        }
    } else if (exp == 0x1Fu) {
        u = sign | 0x7F800000u | (mant << 13);
    } else {
        u = sign | ((exp + (127u - 15u)) << 23) | (mant << 13);
    }
    float f = 0.0f;
    memcpy(&f, &u, sizeof(f));
    return f;
}

static inline uint32_t req_f32_bits(float f) {
    uint32_t u = 0u;
    memcpy(&u, &f, sizeof(u));
    return u;
}

// Fast 4096-entry linear [0..1] -> sRGB [0..255] LUT
static uint8_t g_lin_to_srgb_lut[4097];
static int     g_lin_lut_ready = 0;

static inline void req_init_color_luts(void) {
    if (g_lin_lut_ready) return;
    for (int i = 0; i <= 4096; i++) {
        float lin = (float)i / 4096.0f;
        float s = (lin <= 0.0031308f) ? (lin * 12.92f) : (1.055f * powf(lin, 1.0f / 2.4f) - 0.055f);
        int v = (int)(s * 255.0f + 0.5f);
        if (v < 0) v = 0;
        if (v > 255) v = 255;
        g_lin_to_srgb_lut[i] = (uint8_t)v;
    }
    g_lin_lut_ready = 1;
}

static inline uint8_t req_lin_to_srgb8(float lin) {
    if (lin <= 0.0f) return 0u;
    if (lin >= 1.0f) return 255u;
    int idx = (int)(lin * 4096.0f + 0.5f);
    if (idx < 0) idx = 0;
    if (idx > 4096) idx = 4096;
    return g_lin_to_srgb_lut[idx];
}

// Unpack Blood's linear-premultiplied f16x4 color into straight sRGB RGBA8 + float alpha
typedef struct {
    uint8_t r, g, b, a;
    float   af;
} ReqSrgbColor;

static inline ReqSrgbColor req_unpack_premul_srgb(const uint16_t f16[4]) {
    ReqSrgbColor c = { 0, 0, 0, 0, 0.0f };
    float a = req_f16_to_f32(f16[3]);
    if (!(a > 0.0005f)) return c;
    if (a > 1.0f) a = 1.0f;
    float inv_a = 1.0f / a;
    float lr = req_f16_to_f32(f16[0]) * inv_a;
    float lg = req_f16_to_f32(f16[1]) * inv_a;
    float lb = req_f16_to_f32(f16[2]) * inv_a;
    c.r = req_lin_to_srgb8(lr);
    c.g = req_lin_to_srgb8(lg);
    c.b = req_lin_to_srgb8(lb);
    int ai = (int)(a * 255.0f + 0.5f);
    c.a = (uint8_t)(ai > 255 ? 255 : (ai < 0 ? 0 : ai));
    c.af = a;
    return c;
}
