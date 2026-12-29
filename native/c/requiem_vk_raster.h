// requiem_vk_raster.h — Shared high-speed studio 2D rasterizer for Blood ui.engine FrameBuffers
// Renders QuadInst (SDF rounded rects, borders, gradients, glows), TriInst (AA triangles),
// StrokeInst (AA lines, quadratic Beziers, circular arcs), ClipRect (AABB + rounded clip),
// and delegates TextRun to the platform text callback (ClearType GDI/DW on Windows, bitmap on Linux)
// in exact Blood two-layer ascending draw-band order!
#pragma once
#include "requiem_vk_types.h"
#include <math.h>
#include <stdlib.h>

typedef struct {
    int   x0, y0, x1, y1; // Inclusive-exclusive pixel clip bounds
    int   has_round;
    float rx0, ry0, rx1, ry1; // Physical pixel clip box for rounded clip
    float tl, tr, br, bl;     // Physical pixel clip corner radii
} ReqPixClip;

typedef void (*ReqDrawTextFn)(
    void *ctx,
    const ReqTextRun *r,
    const uint8_t *text, size_t text_len,
    const ReqClipRect *clips, size_t clip_n,
    float scale
);

static inline float req_clamp01(float x) {
    return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x);
}

static inline void req_blend_bgra(uint8_t *px, uint8_t sr, uint8_t sg, uint8_t sb, uint32_t sa) {
    if (sa == 0u) return;
    if (sa >= 255u) {
        px[0] = sb;
        px[1] = sg;
        px[2] = sr;
        px[3] = 255u;
        return;
    }
    uint32_t inv = 255u - sa;
    px[0] = (uint8_t)((sb * sa + px[0] * inv + 127u) / 255u);
    px[1] = (uint8_t)((sg * sa + px[1] * inv + 127u) / 255u);
    px[2] = (uint8_t)((sr * sa + px[2] * inv + 127u) / 255u);
    px[3] = 255u;
}

static inline int req_resolve_clip_aabb(
    const float c[4], float scale, int fb_w, int fb_h, ReqPixClip *out
) {
    out->has_round = 0;
    if (c[0] == 0.0f && c[1] == 0.0f && c[2] == 0.0f && c[3] == 0.0f) {
        out->x0 = 0; out->y0 = 0; out->x1 = fb_w; out->y1 = fb_h;
        return 1;
    }
    if (!(c[2] > 0.0f && c[3] > 0.0f)) return 0;
    int x0 = (int)floorf(c[0] * scale);
    int y0 = (int)floorf(c[1] * scale);
    int x1 = (int)ceilf((c[0] + c[2]) * scale);
    int y1 = (int)ceilf((c[1] + c[3]) * scale);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > fb_w) x1 = fb_w;
    if (y1 > fb_h) y1 = fb_h;
    if (x0 >= x1 || y0 >= y1) return 0;
    out->x0 = x0; out->y0 = y0; out->x1 = x1; out->y1 = y1;
    return 1;
}

static inline int req_resolve_clip_slot(
    uint32_t slot, const ReqClipRect *clips, size_t cn,
    float scale, int fb_w, int fb_h, ReqPixClip *out
) {
    if (slot == REQ_NO_CLIP) {
        out->has_round = 0;
        out->x0 = 0; out->y0 = 0; out->x1 = fb_w; out->y1 = fb_h;
        return 1;
    }
    if (slot >= cn) return 0;
    const ReqClipRect *cr = &clips[slot];
    if (!req_resolve_clip_aabb(cr->rect, scale, fb_w, fb_h, out)) return 0;
    float tl = (cr->radii[0] > 0.01f && cr->radii[0] < 1e9f) ? cr->radii[0] * scale : 0.0f;
    float tr = (cr->radii[1] > 0.01f && cr->radii[1] < 1e9f) ? cr->radii[1] * scale : 0.0f;
    float br = (cr->radii[2] > 0.01f && cr->radii[2] < 1e9f) ? cr->radii[2] * scale : 0.0f;
    float bl = (cr->radii[3] > 0.01f && cr->radii[3] < 1e9f) ? cr->radii[3] * scale : 0.0f;
    if (tl > 0.01f || tr > 0.01f || br > 0.01f || bl > 0.01f) {
        out->has_round = 1;
        out->rx0 = cr->rect[0] * scale;
        out->ry0 = cr->rect[1] * scale;
        out->rx1 = (cr->rect[0] + cr->rect[2]) * scale;
        out->ry1 = (cr->rect[1] + cr->rect[3]) * scale;
        out->tl = tl; out->tr = tr; out->br = br; out->bl = bl;
    }
    return 1;
}

static inline float req_clip_round_cov(const ReqPixClip *cl, float px, float py) {
    if (!cl->has_round) return 1.0f;
    float d = -1e9f;
    if (cl->tl > 0.0f && px < cl->rx0 + cl->tl && py < cl->ry0 + cl->tl) {
        float dx = px - (cl->rx0 + cl->tl), dy = py - (cl->ry0 + cl->tl);
        float cd = sqrtf(dx * dx + dy * dy) - cl->tl;
        if (cd > d) d = cd;
    }
    if (cl->tr > 0.0f && px > cl->rx1 - cl->tr && py < cl->ry0 + cl->tr) {
        float dx = px - (cl->rx1 - cl->tr), dy = py - (cl->ry0 + cl->tr);
        float cd = sqrtf(dx * dx + dy * dy) - cl->tr;
        if (cd > d) d = cd;
    }
    if (cl->br > 0.0f && px > cl->rx1 - cl->br && py > cl->ry1 - cl->br) {
        float dx = px - (cl->rx1 - cl->br), dy = py - (cl->ry1 - cl->br);
        float cd = sqrtf(dx * dx + dy * dy) - cl->br;
        if (cd > d) d = cd;
    }
    if (cl->bl > 0.0f && px < cl->rx0 + cl->bl && py > cl->ry1 - cl->bl) {
        float dx = px - (cl->rx0 + cl->bl), dy = py - (cl->ry1 - cl->bl);
        float cd = sqrtf(dx * dx + dy * dy) - cl->bl;
        if (cd > d) d = cd;
    }
    if (d < -1e8f) return 1.0f;
    return req_clamp01(0.5f - d);
}

static inline float req_sdf_rrect_px(float px, float py, float hw, float hh, float r) {
    float min_h = hw < hh ? hw : hh;
    float rad = r < min_h ? r : min_h;
    if (rad < 0.0f) rad = 0.0f;
    float qx = fabsf(px) - (hw - rad);
    float qy = fabsf(py) - (hh - rad);
    float mx = qx > 0.0f ? qx : 0.0f;
    float my = qy > 0.0f ? qy : 0.0f;
    float m2 = qx > qy ? qx : qy;
    return sqrtf(mx * mx + my * my) + (m2 < 0.0f ? m2 : 0.0f) - rad;
}

static void req_raster_quad(
    uint8_t *fb, int fb_w, int fb_h, float scale,
    const ReqQuadInst *q, const ReqClipRect *clips, size_t cn
) {
    if (q->kind != 0u && q->kind != 4u && q->kind != 5u) return;
    if (!(q->rect[2] > 0.0f && q->rect[3] > 0.0f)) return;

    ReqPixClip cl;
    if ((q->flags & REQ_QUAD_CLIP_IX) != 0u) {
        if (!req_resolve_clip_slot(q->flags >> 16u, clips, cn, scale, fb_w, fb_h, &cl)) return;
    } else {
        if (!req_resolve_clip_aabb(q->clip, scale, fb_w, fb_h, &cl)) return;
    }

    float rx0 = q->rect[0] * scale;
    float ry0 = q->rect[1] * scale;
    float rw  = q->rect[2] * scale;
    float rh  = q->rect[3] * scale;
    float rx1 = rx0 + rw;
    float ry1 = ry0 + rh;

    int x0 = (int)floorf(rx0) - 1;
    int y0 = (int)floorf(ry0) - 1;
    int x1 = (int)ceilf(rx1) + 1;
    int y1 = (int)ceilf(ry1) + 1;
    if (x0 < cl.x0) x0 = cl.x0;
    if (y0 < cl.y0) y0 = cl.y0;
    if (x1 > cl.x1) x1 = cl.x1;
    if (y1 > cl.y1) y1 = cl.y1;
    if (x0 >= x1 || y0 >= y1) return;

    ReqSrgbColor fill = req_unpack_premul_srgb(q->fill);
    ReqSrgbColor bcol = req_unpack_premul_srgb(q->second_ink);
    float bw = req_f16_to_f32(q->border[0]) * scale;
    int has_border = (q->kind == 0u && bw > 0.05f && bcol.a > 0u);

    float rtl = req_f16_to_f32(q->radii[0]) * scale;
    float rtr = req_f16_to_f32(q->radii[1]) * scale;
    float rbr = req_f16_to_f32(q->radii[2]) * scale;
    float rbl = req_f16_to_f32(q->radii[3]) * scale;
    float max_r = rtl;
    if (rtr > max_r) max_r = rtr;
    if (rbr > max_r) max_r = rbr;
    if (rbl > max_r) max_r = rbl;

    // Fast path: axis-aligned rectangular fill (and optional crisp rectangular border) with no rounded clip!
    if (q->kind == 0u && max_r <= 0.1f && !cl.has_round) {
        int ix0 = (int)floorf(rx0 + 0.5f);
        int iy0 = (int)floorf(ry0 + 0.5f);
        int ix1 = (int)floorf(rx1 + 0.5f);
        int iy1 = (int)floorf(ry1 + 0.5f);
        if (ix0 == ix1 && rw > 0.2f) ix1 = ix0 + 1;
        if (iy0 == iy1 && rh > 0.2f) iy1 = iy0 + 1;
        int fx0 = ix0 < cl.x0 ? cl.x0 : ix0;
        int fy0 = iy0 < cl.y0 ? cl.y0 : iy0;
        int fx1 = ix1 > cl.x1 ? cl.x1 : ix1;
        int fy1 = iy1 > cl.y1 ? cl.y1 : iy1;
        if (fx0 >= fx1 || fy0 >= fy1) return;

        if (fill.a > 0u) {
            if (fill.a == 255u) {
                uint32_t packed = (uint32_t)fill.b | ((uint32_t)fill.g << 8) | ((uint32_t)fill.r << 16) | 0xFF000000u;
                for (int y = fy0; y < fy1; y++) {
                    uint32_t *row = (uint32_t *)(fb + (size_t)y * (size_t)fb_w * 4u) + fx0;
                    int n = fx1 - fx0;
                    for (int i = 0; i < n; i++) row[i] = packed;
                }
            } else {
                uint32_t sa = fill.a;
                uint32_t inv = 255u - sa;
                uint32_t sb = fill.b * sa + 127u;
                uint32_t sg = fill.g * sa + 127u;
                uint32_t sr = fill.r * sa + 127u;
                for (int y = fy0; y < fy1; y++) {
                    uint8_t *row = fb + ((size_t)y * (size_t)fb_w + (size_t)fx0) * 4u;
                    for (int x = fx0; x < fx1; x++, row += 4) {
                        row[0] = (uint8_t)((sb + row[0] * inv) / 255u);
                        row[1] = (uint8_t)((sg + row[1] * inv) / 255u);
                        row[2] = (uint8_t)((sr + row[2] * inv) / 255u);
                        row[3] = 255u;
                    }
                }
            }
        }
        if (has_border) {
            int bi = (int)(bw + 0.5f);
            if (bi < 1) bi = 1;
            for (int y = fy0; y < fy1; y++) {
                int in_tb = (y < iy0 + bi) || (y >= iy1 - bi);
                uint8_t *row = fb + ((size_t)y * (size_t)fb_w + (size_t)fx0) * 4u;
                if (in_tb) {
                    for (int x = fx0; x < fx1; x++, row += 4) {
                        req_blend_bgra(row, bcol.r, bcol.g, bcol.b, bcol.a);
                    }
                } else {
                    for (int x = fx0; x < fx1; x++, row += 4) {
                        if (x < ix0 + bi || x >= ix1 - bi) {
                            req_blend_bgra(row, bcol.r, bcol.g, bcol.b, bcol.a);
                        }
                    }
                }
            }
        }
        return;
    }

    // General rounded-rect / gradient / glow SDF path (with interior scanline fast-fill!)
    if (fill.a == 0u && !has_border && q->kind != 5u) return;

    float hw = rw * 0.5f;
    float hh = rh * 0.5f;
    float cx = rx0 + hw;
    float cy = ry0 + hh;

    // For kind == 0 opaque interior, precompute interior safe box away from corners & border
    int use_inner_fast = (q->kind == 0u && !cl.has_round && fill.a == 255u);
    float pad_in = max_r + (has_border ? bw : 0.0f) + 1.5f;
    int in_x0 = (int)ceilf(rx0 + pad_in);
    int in_x1 = (int)floorf(rx1 - pad_in);
    int in_y0 = (int)ceilf(ry0 + (has_border ? bw : 0.0f) + 1.5f);
    int in_y1 = (int)floorf(ry1 - (has_border ? bw : 0.0f) - 1.5f);
    if (in_x0 < x0) in_x0 = x0;
    if (in_x1 > x1) in_x1 = x1;
    if (in_y0 < y0) in_y0 = y0;
    if (in_y1 > y1) in_y1 = y1;
    if (in_x0 >= in_x1 || in_y0 >= in_y1) use_inner_fast = 0;
    uint32_t packed_fill = (uint32_t)fill.b | ((uint32_t)fill.g << 8) | ((uint32_t)fill.r << 16) | 0xFF000000u;

    int is_vert_grad = (q->kind == 5u && req_f16_to_f32(q->shadow[0]) > 0.5f);

    for (int y = y0; y < y1; y++) {
        float py_abs = (float)y + 0.5f;
        float py = py_abs - cy;
        uint8_t *row_base = fb + (size_t)y * (size_t)fb_w * 4u;
        int fast_row = use_inner_fast && (y >= in_y0 && y < in_y1);

        for (int x = x0; x < x1; x++) {
            if (fast_row && x == in_x0) {
                uint32_t *p32 = (uint32_t *)(row_base + (size_t)x * 4u);
                int n = in_x1 - in_x0;
                for (int i = 0; i < n; i++) p32[i] = packed_fill;
                x = in_x1 - 1;
                continue;
            }
            float px_abs = (float)x + 0.5f;
            float px = px_abs - cx;

            float clip_cov = req_clip_round_cov(&cl, px_abs, py_abs);
            if (clip_cov <= 0.002f) continue;

            if (q->kind == 4u) {
                // Radial glow
                float ux = px / (hw > 1e-4f ? hw : 1e-4f);
                float uy = py / (hh > 1e-4f ? hh : 1e-4f);
                float d2 = ux * ux + uy * uy;
                if (d2 >= 1.0f) continue;
                float s0 = req_f16_to_f32(q->shadow[0]);
                float sig = s0 > 0.01f ? s0 : 0.45f;
                float k = 0.5f / (sig * sig);
                float edge = expf(-k);
                float fall = req_clamp01((expf(-k * d2) - edge) / (1.0f - edge > 1e-5f ? 1.0f - edge : 1e-5f)) * (1.0f - d2);
                uint32_t sa = (uint32_t)(fill.af * fall * clip_cov * 255.0f + 0.5f);
                if (sa > 0u) req_blend_bgra(row_base + (size_t)x * 4u, fill.r, fill.g, fill.b, sa);
                continue;
            }

            float rad = (px > 0.0f) ? ((py > 0.0f) ? rbr : rtr) : ((py > 0.0f) ? rbl : rtl);
            float d = req_sdf_rrect_px(px, py, hw, hh, rad);
            float fill_cov = req_clamp01(0.5f - d);
            if (fill_cov <= 0.002f) continue;

            if (q->kind == 5u) {
                float t = is_vert_grad ? req_clamp01((py_abs - ry0) / (rh > 1.0f ? rh : 1.0f))
                                       : req_clamp01((px_abs - rx0) / (rw > 1.0f ? rw : 1.0f));
                uint8_t gr = (uint8_t)(fill.r + (bcol.r - fill.r) * t + 0.5f);
                uint8_t gg = (uint8_t)(fill.g + (bcol.g - fill.g) * t + 0.5f);
                uint8_t gb = (uint8_t)(fill.b + (bcol.b - fill.b) * t + 0.5f);
                float ga = fill.af + (bcol.af - fill.af) * t;
                uint32_t sa = (uint32_t)(ga * fill_cov * clip_cov * 255.0f + 0.5f);
                if (sa > 0u) req_blend_bgra(row_base + (size_t)x * 4u, gr, gg, gb, sa);
                continue;
            }

            if (has_border) {
                float inner_cov = req_clamp01(0.5f - (d + bw));
                float ring_cov = req_clamp01(fill_cov - inner_cov);
                float interior_cov = fill_cov - ring_cov;
                if (interior_cov > 0.002f && fill.a > 0u) {
                    uint32_t fa = (uint32_t)(fill.af * interior_cov * clip_cov * 255.0f + 0.5f);
                    req_blend_bgra(row_base + (size_t)x * 4u, fill.r, fill.g, fill.b, fa);
                }
                if (ring_cov > 0.002f) {
                    uint32_t ba = (uint32_t)(bcol.af * ring_cov * clip_cov * 255.0f + 0.5f);
                    req_blend_bgra(row_base + (size_t)x * 4u, bcol.r, bcol.g, bcol.b, ba);
                }
            } else if (fill.a > 0u) {
                uint32_t fa = (uint32_t)(fill.af * fill_cov * clip_cov * 255.0f + 0.5f);
                req_blend_bgra(row_base + (size_t)x * 4u, fill.r, fill.g, fill.b, fa);
            }
        }
    }
}

static void req_raster_tri(
    uint8_t *fb, int fb_w, int fb_h, float scale,
    const ReqTriInst *t, const ReqClipRect *clips, size_t cn
) {
    ReqPixClip cl;
    if (!req_resolve_clip_slot(t->meta[0], clips, cn, scale, fb_w, fb_h, &cl)) return;

    float ax = t->a[0] * scale, ay = t->a[1] * scale;
    float bx = t->b[0] * scale, by = t->b[1] * scale;
    float cx = t->c[0] * scale, cy = t->c[1] * scale;

    float area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
    if (fabsf(area) < 1e-4f) return;
    if (area < 0.0f) {
        float tx = bx; bx = cx; cx = tx;
        float ty = by; by = cy; cy = ty;
        area = -area;
    }

    float minx = ax < bx ? (ax < cx ? ax : cx) : (bx < cx ? bx : cx);
    float maxx = ax > bx ? (ax > cx ? ax : cx) : (bx > cx ? bx : cx);
    float miny = ay < by ? (ay < cy ? ay : cy) : (by < cy ? by : cy);
    float maxy = ay > by ? (ay > cy ? ay : cy) : (by > cy ? by : cy);

    int x0 = (int)floorf(minx) - 1;
    int y0 = (int)floorf(miny) - 1;
    int x1 = (int)ceilf(maxx) + 1;
    int y1 = (int)ceilf(maxy) + 1;
    if (x0 < cl.x0) x0 = cl.x0;
    if (y0 < cl.y0) y0 = cl.y0;
    if (x1 > cl.x1) x1 = cl.x1;
    if (y1 > cl.y1) y1 = cl.y1;
    if (x0 >= x1 || y0 >= y1) return;

    ReqSrgbColor ca = req_unpack_premul_srgb(t->ink_a);
    if (ca.a == 0u) return;

    float e0x = bx - ax, e0y = by - ay, inv_e0 = 1.0f / (sqrtf(e0x * e0x + e0y * e0y) + 1e-5f);
    float e1x = cx - bx, e1y = cy - by, inv_e1 = 1.0f / (sqrtf(e1x * e1x + e1y * e1y) + 1e-5f);
    float e2x = ax - cx, e2y = ay - cy, inv_e2 = 1.0f / (sqrtf(e2x * e2x + e2y * e2y) + 1e-5f);

    for (int y = y0; y < y1; y++) {
        float py = (float)y + 0.5f;
        uint8_t *row = fb + (size_t)y * (size_t)fb_w * 4u;
        for (int x = x0; x < x1; x++) {
            float px = (float)x + 0.5f;
            float d0 = ((px - ax) * e0y - (py - ay) * e0x) * inv_e0;
            float d1 = ((px - bx) * e1y - (py - by) * e1x) * inv_e1;
            float d2 = ((px - cx) * e2y - (py - cy) * e2x) * inv_e2;
            float d = d0 > d1 ? (d0 > d2 ? d0 : d2) : (d1 > d2 ? d1 : d2);
            float cov = req_clamp01(0.5f - d);
            if (cov <= 0.002f) continue;
            float cc = req_clip_round_cov(&cl, px, py);
            uint32_t sa = (uint32_t)(ca.af * cov * cc * 255.0f + 0.5f);
            if (sa > 0u) req_blend_bgra(row + (size_t)x * 4u, ca.r, ca.g, ca.b, sa);
        }
    }
}

static void req_raster_capsule(
    uint8_t *fb, int fb_w, int fb_h, const ReqPixClip *cl,
    float x0f, float y0f, float x1f, float y1f, float hw,
    ReqSrgbColor col
) {
    float pad = hw + 1.5f;
    int ix0 = (int)floorf((x0f < x1f ? x0f : x1f) - pad);
    int iy0 = (int)floorf((y0f < y1f ? y0f : y1f) - pad);
    int ix1 = (int)ceilf((x0f > x1f ? x0f : x1f) + pad);
    int iy1 = (int)ceilf((y0f > y1f ? y0f : y1f) + pad);
    if (ix0 < cl->x0) ix0 = cl->x0;
    if (iy0 < cl->y0) iy0 = cl->y0;
    if (ix1 > cl->x1) ix1 = cl->x1;
    if (iy1 > cl->y1) iy1 = cl->y1;
    if (ix0 >= ix1 || iy0 >= iy1) return;

    float dx = x1f - x0f;
    float dy = y1f - y0f;
    float len2 = dx * dx + dy * dy;
    float inv_len2 = (len2 > 1e-6f) ? (1.0f / len2) : 0.0f;

    for (int y = iy0; y < iy1; y++) {
        float py = (float)y + 0.5f;
        uint8_t *row = fb + (size_t)y * (size_t)fb_w * 4u;
        for (int x = ix0; x < ix1; x++) {
            float px = (float)x + 0.5f;
            float t = (len2 > 1e-6f) ? req_clamp01(((px - x0f) * dx + (py - y0f) * dy) * inv_len2) : 0.0f;
            float qx = px - (x0f + dx * t);
            float qy = py - (y0f + dy * t);
            float dist = sqrtf(qx * qx + qy * qy) - hw;
            float cov = req_clamp01(0.5f - dist);
            if (cov <= 0.002f) continue;
            float cc = req_clip_round_cov(cl, px, py);
            uint32_t sa = (uint32_t)(col.af * cov * cc * 255.0f + 0.5f);
            if (sa > 0u) req_blend_bgra(row + (size_t)x * 4u, col.r, col.g, col.b, sa);
        }
    }
}

static void req_raster_stroke(
    uint8_t *fb, int fb_w, int fb_h, float scale,
    const ReqStrokeInst *s, const ReqClipRect *clips, size_t cn
) {
    ReqPixClip cl;
    if (!req_resolve_clip_slot(s->meta[0], clips, cn, scale, fb_w, fb_h, &cl)) return;

    ReqSrgbColor col = req_unpack_premul_srgb(s->ink);
    if (col.a == 0u) return;

    float hw = s->end_w[2] * scale;
    if (hw < 0.35f) hw = 0.35f;
    uint32_t kind = s->meta[3];

    if (kind == 0u) {
        // Straight line
        req_raster_capsule(fb, fb_w, fb_h, &cl,
                           s->ctrl[0] * scale, s->ctrl[1] * scale,
                           s->end_w[0] * scale, s->end_w[1] * scale,
                           hw, col);
        return;
    }

    if (kind == 1u) {
        // Quadratic Bezier subdivided into smooth segments
        float p0x = s->ctrl[0] * scale, p0y = s->ctrl[1] * scale;
        float p1x = s->ctrl[2] * scale, p1y = s->ctrl[3] * scale;
        float p2x = s->end_w[0] * scale, p2y = s->end_w[1] * scale;
        float px = p0x, py = p0y;
        const int segs = 16;
        for (int i = 1; i <= segs; i++) {
            float t = (float)i / (float)segs;
            float m = 1.0f - t;
            float nx = m * m * p0x + 2.0f * m * t * p1x + t * t * p2x;
            float ny = m * m * p0y + 2.0f * m * t * p1y + t * t * p2y;
            req_raster_capsule(fb, fb_w, fb_h, &cl, px, py, nx, ny, hw, col);
            px = nx; py = ny;
        }
        return;
    }

    if (kind == 2u) {
        // Exact circular arc matching pkg/ui/win/shaders.hlsl
        float cx = s->ctrl[0] * scale;
        float cy = s->ctrl[1] * scale;
        float a0 = s->ctrl[2];
        float a1 = s->ctrl[3];
        float rad = s->end_w[0] * scale;
        float s0 = req_f16_to_f32(s->arc[0]);
        float s1 = req_f16_to_f32(s->arc[1]);
        if (s1 <= s0) { s0 = 0.0f; s1 = 1.0f; }
        float sweep = a1 - a0;
        if (fabsf(sweep) < 1e-5f || rad <= 0.0f) return;

        float pad = rad + hw + 2.0f;
        int x0 = (int)floorf(cx - pad);
        int y0 = (int)floorf(cy - pad);
        int x1 = (int)ceilf(cx + pad);
        int y1 = (int)ceilf(cy + pad);
        if (x0 < cl.x0) x0 = cl.x0;
        if (y0 < cl.y0) y0 = cl.y0;
        if (x1 > cl.x1) x1 = cl.x1;
        if (y1 > cl.y1) y1 = cl.y1;
        if (x0 >= x1 || y0 >= y1) return;

        float e0a = a0 + sweep * s0;
        float e1a = a0 + sweep * s1;
        float e0x = cx + rad * cosf(e0a), e0y = cy + rad * sinf(e0a);
        float e1x = cx + rad * cosf(e1a), e1y = cy + rad * sinf(e1a);
        int round_cap = (s->meta[2] & 1u) != 0u;
        const float TWO_PI = 6.28318530718f;
        int full_circle = (fabsf(sweep * (s1 - s0)) >= TWO_PI - 0.01f);

        for (int y = y0; y < y1; y++) {
            float py = (float)y + 0.5f;
            float vy = py - cy;
            uint8_t *row = fb + (size_t)y * (size_t)fb_w * 4u;
            for (int x = x0; x < x1; x++) {
                float px = (float)x + 0.5f;
                float vx = px - cx;
                float rdist = sqrtf(vx * vx + vy * vy);
                float d_ring = fabsf(rdist - rad);
                if (d_ring > hw + 2.0f) continue;

                float d = d_ring;
                if (!full_circle) {
                    float ang = (rdist > 1e-5f) ? atan2f(vy, vx) : a0;
                    float rel = fmodf(ang - a0, TWO_PI);
                    if (sweep >= 0.0f) {
                        if (rel < 0.0f) rel += TWO_PI;
                    } else {
                        if (rel > 0.0f) rel -= TWO_PI;
                    }
                    float t = rel / sweep;
                    if (t < s0 || t > s1) {
                        if (!round_cap) continue;
                        float d0 = sqrtf((px - e0x) * (px - e0x) + (py - e0y) * (py - e0y));
                        float d1 = sqrtf((px - e1x) * (px - e1x) + (py - e1y) * (py - e1y));
                        d = d0 < d1 ? d0 : d1;
                    }
                }
                float cov = req_clamp01(0.5f - (d - hw));
                if (cov <= 0.002f) continue;
                float cc = req_clip_round_cov(&cl, px, py);
                uint32_t sa = (uint32_t)(col.af * cov * cc * 255.0f + 0.5f);
                if (sa > 0u) req_blend_bgra(row + (size_t)x * 4u, col.r, col.g, col.b, sa);
            }
        }
    }
}

static inline uint32_t req_text_band(const ReqTextRun *r) {
    if ((r->align & REQ_RUN_BANDED) != 0u) {
        return req_f32_bits(r->clip[1]) & 0xFFu;
    }
    return 0u;
}

static void req_raster_frame(
    uint8_t *fb, int fb_w, int fb_h, float scale,
    const ReqQuadInst *quads, size_t qn,
    const ReqTriInst *tris, size_t tn,
    const ReqStrokeInst *strokes, size_t sn,
    const ReqTextRun *runs, size_t rn,
    const ReqClipRect *clips, size_t cn,
    const uint8_t *text, size_t text_len,
    ReqDrawTextFn draw_text, void *text_ctx
) {
    req_init_color_luts();
    // Clear backbuffer to Requiem obsidian well (#0A0B0F)
    uint32_t bg = 0xFF0A0B0Fu;
    size_t total = (size_t)fb_w * (size_t)fb_h;
    uint32_t *fb32 = (uint32_t *)fb;
    for (size_t i = 0; i < total; i++) fb32[i] = bg;

    // Two layers: 0 = base, 1 = overlay
    for (int layer = 0; layer < 2; layer++) {
        uint8_t band_used[256];
        memset(band_used, 0, sizeof(band_used));
        uint32_t max_band = 0u;

        for (size_t i = 0; i < qn; i++) {
            int ov = ((quads[i].flags & REQ_QUAD_OVERLAY) != 0u) ? 1 : 0;
            if (ov != layer) continue;
            uint32_t b = (quads[i].flags >> 8u) & 0xFFu;
            band_used[b] = 1;
            if (b > max_band) max_band = b;
        }
        for (size_t i = 0; i < tn; i++) {
            int ov = ((tris[i].meta[1] & REQ_QUAD_OVERLAY) != 0u) ? 1 : 0;
            if (ov != layer) continue;
            uint32_t b = (tris[i].meta[1] >> 8u) & 0xFFu;
            band_used[b] = 1;
            if (b > max_band) max_band = b;
        }
        for (size_t i = 0; i < sn; i++) {
            int ov = ((strokes[i].meta[2] & REQ_QUAD_OVERLAY) != 0u) ? 1 : 0;
            if (ov != layer) continue;
            uint32_t b = (strokes[i].meta[2] >> 8u) & 0xFFu;
            band_used[b] = 1;
            if (b > max_band) max_band = b;
        }
        for (size_t i = 0; i < rn; i++) {
            int ov = ((runs[i].align & REQ_RUN_OVERLAY) != 0u) ? 1 : 0;
            if (ov != layer) continue;
            uint32_t b = req_text_band(&runs[i]);
            band_used[b] = 1;
            if (b > max_band) max_band = b;
        }

        for (uint32_t band = 0u; band <= max_band; band++) {
            if (!band_used[band]) continue;
            for (size_t i = 0; i < qn; i++) {
                int ov = ((quads[i].flags & REQ_QUAD_OVERLAY) != 0u) ? 1 : 0;
                if (ov == layer && (((quads[i].flags >> 8u) & 0xFFu) == band)) {
                    req_raster_quad(fb, fb_w, fb_h, scale, &quads[i], clips, cn);
                }
            }
            for (size_t i = 0; i < tn; i++) {
                int ov = ((tris[i].meta[1] & REQ_QUAD_OVERLAY) != 0u) ? 1 : 0;
                if (ov == layer && (((tris[i].meta[1] >> 8u) & 0xFFu) == band)) {
                    req_raster_tri(fb, fb_w, fb_h, scale, &tris[i], clips, cn);
                }
            }
            for (size_t i = 0; i < sn; i++) {
                int ov = ((strokes[i].meta[2] & REQ_QUAD_OVERLAY) != 0u) ? 1 : 0;
                if (ov == layer && (((strokes[i].meta[2] >> 8u) & 0xFFu) == band)) {
                    req_raster_stroke(fb, fb_w, fb_h, scale, &strokes[i], clips, cn);
                }
            }
            if (draw_text) {
                for (size_t i = 0; i < rn; i++) {
                    int ov = ((runs[i].align & REQ_RUN_OVERLAY) != 0u) ? 1 : 0;
                    if (ov == layer && req_text_band(&runs[i]) == band) {
                        draw_text(text_ctx, &runs[i], text, text_len, clips, cn, scale);
                    }
                }
            }
        }
    }
}
