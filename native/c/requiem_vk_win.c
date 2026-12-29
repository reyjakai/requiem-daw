// requiem_vk_win.c — Native Win32 Dark-Mode PerMonitorV2 Studio Window + Vulkan 1.3 UI Host
// Drives Blood's ui.Scene<Msg> FrameBuffers directly onto a 32-bit BGRA DIB backbuffer
// with ClearType GDI typography (Segoe UI / Consolas) and presents via Vulkan 1.3 (ZERO D3D12!).

#include "requiem_vk_raster.h"

#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif

typedef struct ReqVkCtx ReqVkCtx;
extern ReqVkCtx    *req_vk_create(HWND hwnd, uint32_t w, uint32_t h);
extern void         req_vk_destroy(ReqVkCtx *c);
extern const char  *req_vk_gpu_name(const ReqVkCtx *c);
extern int          req_vk_present_bgra(ReqVkCtx *c, const uint8_t *bgra, uint32_t w, uint32_t h);

#define REQ_EV_QUEUE_CAP 256u
#define REQ_FONT_CACHE   64u

typedef struct {
    uint8_t  face;
    int      px_h;
    HFONT    hfont;
} ReqFontEntry;

typedef struct {
    HWND          hwnd;
    ReqVkCtx     *vk;
    float         scale;
    int           fb_w;
    int           fb_h;
    float         logical_w;
    float         logical_h;
    int           fullscreen;
    WINDOWPLACEMENT prev_wp;
    DWORD         prev_style;

    HDC           dc_fb;
    HBITMAP       bmp_fb;
    uint8_t      *bits_fb;

    ReqFontEntry  fonts[REQ_FONT_CACHE];
    uint32_t      font_n;

    ReqHostEvent  ev_q[REQ_EV_QUEUE_CAP];
    uint32_t      ev_head;
    uint32_t      ev_tail;

    uint16_t      high_surrogate;
    int           mouse_buttons;
    int           closed;
} ReqWinHost;

static ReqWinHost g_win;
static int        g_win_class_reg = 0;

static uint64_t req_win_now_ns(void) {
    static LARGE_INTEGER s_freq = { 0 };
    if (s_freq.QuadPart == 0) QueryPerformanceFrequency(&s_freq);
    LARGE_INTEGER now;
    if (s_freq.QuadPart <= 0 || !QueryPerformanceCounter(&now)) {
        return (uint64_t)GetTickCount64() * 1000000ULL;
    }
    uint64_t ticks = (uint64_t)now.QuadPart;
    uint64_t freq = (uint64_t)s_freq.QuadPart;
    uint64_t secs = ticks / freq;
    uint64_t rem = ticks % freq;
    return secs * 1000000000ULL + (rem * 1000000000ULL) / freq;
}

static float req_win_query_scale(HWND hwnd) {
    UINT dpi = 96;
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    if (u32) {
        typedef UINT (WINAPI *get_dpi_fn)(HWND);
        get_dpi_fn fn = (get_dpi_fn)(void *)GetProcAddress(u32, "GetDpiForWindow");
        if (fn && hwnd) {
            UINT d = fn(hwnd);
            if (d >= 72 && d <= 480) dpi = d;
        }
    }
    return (float)dpi / 96.0f;
}

static void req_win_push_ev(ReqWinHost *w, uint32_t kind, uint32_t mods, int32_t a, int32_t b) {
    uint32_t next = (w->ev_tail + 1u) % REQ_EV_QUEUE_CAP;
    if (next == w->ev_head) {
        // Coalesce consecutive EV_MOVE events if queue is tight
        uint32_t last = (w->ev_tail + REQ_EV_QUEUE_CAP - 1u) % REQ_EV_QUEUE_CAP;
        if (kind == REQ_EV_MOVE && w->ev_q[last].kind == REQ_EV_MOVE) {
            w->ev_q[last].a = a;
            w->ev_q[last].b = b;
            w->ev_q[last].mods = mods;
            w->ev_q[last].t_ns = req_win_now_ns();
            return;
        }
        w->ev_head = (w->ev_head + 1u) % REQ_EV_QUEUE_CAP;
    } else if (kind == REQ_EV_MOVE && w->ev_head != w->ev_tail) {
        uint32_t last = (w->ev_tail + REQ_EV_QUEUE_CAP - 1u) % REQ_EV_QUEUE_CAP;
        if (w->ev_q[last].kind == REQ_EV_MOVE && w->ev_q[last].mods == mods) {
            w->ev_q[last].a = a;
            w->ev_q[last].b = b;
            w->ev_q[last].t_ns = req_win_now_ns();
            return;
        }
    }
    w->ev_q[w->ev_tail].kind = kind;
    w->ev_q[w->ev_tail].mods = mods;
    w->ev_q[w->ev_tail].a = a;
    w->ev_q[w->ev_tail].b = b;
    w->ev_q[w->ev_tail].t_ns = req_win_now_ns();
    w->ev_tail = next;
}

static uint32_t req_win_mods(void) {
    uint32_t m = 0u;
    if ((GetKeyState(VK_CONTROL) & 0x8000) != 0) m |= REQ_MOD_CMD;
    if ((GetKeyState(VK_SHIFT) & 0x8000) != 0)   m |= REQ_MOD_SHIFT;
    if ((GetKeyState(VK_MENU) & 0x8000) != 0)    m |= REQ_MOD_OPT;
    if (((GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) & 0x8000) != 0) m |= REQ_MOD_CTRL;
    return m;
}

static int32_t req_win_vk_to_key(WPARAM vk) {
    switch (vk) {
        case VK_TAB:    return REQ_KEY_TAB;
        case VK_RETURN: return REQ_KEY_ENTER;
        case VK_ESCAPE: return REQ_KEY_ESCAPE;
        case VK_SPACE:  return REQ_KEY_SPACE;
        case VK_BACK:   return REQ_KEY_BACKSPACE;
        case VK_UP:     return REQ_KEY_UP;
        case VK_DOWN:   return REQ_KEY_DOWN;
        case VK_LEFT:   return REQ_KEY_LEFT;
        case VK_RIGHT:  return REQ_KEY_RIGHT;
        case VK_INSERT: return REQ_KEY_INSERT;
        case VK_DELETE: return REQ_KEY_DELETE;
        case VK_HOME:   return REQ_KEY_HOME;
        case VK_END:    return REQ_KEY_END;
        case VK_PRIOR:  return REQ_KEY_PAGE_UP;
        case VK_NEXT:   return REQ_KEY_PAGE_DOWN;
        case VK_F1:     return REQ_KEY_F1;
        case VK_F2:     return REQ_KEY_F2;
        case VK_F3:     return REQ_KEY_F3;
        case VK_F4:     return REQ_KEY_F4;
        case VK_F5:     return REQ_KEY_F5;
        case VK_F6:     return REQ_KEY_F6;
        case VK_F7:     return REQ_KEY_F7;
        case VK_F8:     return REQ_KEY_F8;
        case VK_F9:     return REQ_KEY_F9;
        case VK_F10:    return REQ_KEY_F10;
        case VK_F11:    return REQ_KEY_F11;
        case VK_F12:    return REQ_KEY_F12;
        default: break;
    }
    if (vk >= 'A' && vk <= 'Z') return (int32_t)(vk + ('a' - 'A'));
    if (vk >= '0' && vk <= '9') return (int32_t)vk;
    if (vk == VK_OEM_2) {
        return ((GetKeyState(VK_SHIFT) & 0x8000) != 0) ? (int32_t)'?' : (int32_t)'/';
    }
    UINT ch = MapVirtualKeyW((UINT)vk, MAPVK_VK_TO_CHAR) & 0xFFFFu;
    if (ch >= 32u && ch < 127u) {
        if (ch >= 'A' && ch <= 'Z') ch += ('a' - 'A');
        return (int32_t)ch;
    }
    return 0;
}

static void req_win_ensure_fb(ReqWinHost *w, int pw, int ph) {
    if (pw < 1) pw = 1;
    if (ph < 1) ph = 1;
    if (w->dc_fb && w->bmp_fb && w->fb_w == pw && w->fb_h == ph) return;
    if (w->bmp_fb) { DeleteObject(w->bmp_fb); w->bmp_fb = NULL; }
    if (!w->dc_fb) {
        HDC sdc = GetDC(NULL);
        w->dc_fb = CreateCompatibleDC(sdc);
        ReleaseDC(NULL, sdc);
        SetBkMode(w->dc_fb, TRANSPARENT);
    }
    BITMAPINFO bi;
    ZeroMemory(&bi, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = pw;
    bi.bmiHeader.biHeight = -ph; // top-down BGRA
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void *bits = NULL;
    w->bmp_fb = CreateDIBSection(w->dc_fb, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (w->bmp_fb) {
        SelectObject(w->dc_fb, w->bmp_fb);
        w->bits_fb = (uint8_t *)bits;
        w->fb_w = pw;
        w->fb_h = ph;
    }
}

static HFONT req_win_get_font(ReqWinHost *w, uint8_t face, float size_pt, float scale) {
    // 1:1 logical pixel sizing matching Blood's ui layout engine (never scaled by 96/72).
    int px_h = (int)(size_pt * scale + 0.5f);
    if (px_h < 8) px_h = 8;
    if (px_h > 120) px_h = 120;
    for (uint32_t i = 0; i < w->font_n; i++) {
        if (w->fonts[i].face == face && w->fonts[i].px_h == px_h) {
            return w->fonts[i].hfont;
        }
    }
    int weight = FW_NORMAL;
    const wchar_t *family = L"Segoe UI";
    if (face == 1u) weight = FW_MEDIUM;
    else if (face == 2u) weight = FW_SEMIBOLD;
    else if (face == 3u) weight = FW_BOLD;
    else if (face == 4u || face == 6u) { family = L"Consolas"; weight = FW_NORMAL; }
    else if (face == 5u) weight = FW_LIGHT;

    HFONT hf = CreateFontW(
        -px_h, 0, 0, 0, weight, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, family
    );
    if (w->font_n < REQ_FONT_CACHE) {
        w->fonts[w->font_n].face = face;
        w->fonts[w->font_n].px_h = px_h;
        w->fonts[w->font_n].hfont = hf;
        w->font_n++;
    } else {
        DeleteObject(w->fonts[0].hfont);
        w->fonts[0].face = face;
        w->fonts[0].px_h = px_h;
        w->fonts[0].hfont = hf;
    }
    return hf;
}

static void req_win_draw_text_run(
    void *ctx,
    const ReqTextRun *r,
    const uint8_t *text, size_t text_len,
    const ReqClipRect *clips, size_t clip_n,
    float scale
) {
    ReqWinHost *w = (ReqWinHost *)ctx;
    if (!w || !w->dc_fb || !text || r->byte_len == 0u) return;
    if ((size_t)r->byte_off + (size_t)r->byte_len > text_len) return;
    if (r->rgba[3] == 0u) return;

    ReqPixClip cl;
    if ((r->align & REQ_RUN_CLIP_IX) != 0u) {
        uint32_t slot = req_f32_bits(r->clip[0]);
        if (!req_resolve_clip_slot(slot, clips, clip_n, scale, w->fb_w, w->fb_h, &cl)) return;
    } else {
        if (!req_resolve_clip_aabb(r->clip, scale, w->fb_w, w->fb_h, &cl)) return;
    }

    float size_pt = (float)r->size_milli / 64.0f;
    if (!(size_pt > 0.5f)) size_pt = 11.0f;
    float rx = (r->rect[0] + r->shift[0]) * scale;
    float ry = (r->rect[1] + r->shift[1]) * scale;
    float rw = r->rect[2] * scale;
    float rh = r->rect[3] * scale;
    if (rw < 0.5f) rw = (float)w->fb_w;
    if (rh < 0.5f) rh = size_pt * scale * 1.5f;

    wchar_t wbuf[1024];
    int wn = MultiByteToWideChar(
        CP_UTF8, 0,
        (const char *)(text + r->byte_off), (int)r->byte_len,
        wbuf, 1023
    );
    if (wn <= 0) return;
    wbuf[wn] = L'\0';

    HFONT hf = req_win_get_font(w, r->face, size_pt, scale);
    HGDIOBJ old_f = SelectObject(w->dc_fb, hf);
    SetTextColor(w->dc_fb, RGB(r->rgba[0], r->rgba[1], r->rgba[2]));
    SetBkMode(w->dc_fb, TRANSPARENT);

    HRGN rgn = CreateRectRgn(cl.x0, cl.y0, cl.x1, cl.y1);
    SelectClipRgn(w->dc_fb, rgn);

    RECT rc;
    rc.left   = (LONG)floorf(rx);
    rc.top    = (LONG)floorf(ry);
    rc.right  = (LONG)ceilf(rx + rw);
    rc.bottom = (LONG)ceilf(ry + rh);

    uint8_t halign = r->align & 3u;
    UINT fmt = DT_NOPREFIX;
    if (halign == 1u) fmt |= DT_CENTER;
    else if (halign == 2u) fmt |= DT_RIGHT;
    else fmt |= DT_LEFT;

    int wrapped = ((r->align & REQ_RUN_TRIM_CAP) == 0u) && (r->rect[3] > size_pt * 2.2f);
    if (wrapped) {
        fmt |= DT_WORDBREAK | DT_TOP;
    } else {
        fmt |= DT_SINGLELINE | DT_VCENTER | DT_NOCLIP;
    }

    DrawTextW(w->dc_fb, wbuf, wn, &rc, fmt);

    SelectClipRgn(w->dc_fb, NULL);
    DeleteObject(rgn);
    SelectObject(w->dc_fb, old_f);
}

static LRESULT CALLBACK req_win_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    ReqWinHost *w = &g_win;
    switch (msg) {
        case WM_CLOSE:
            w->closed = 1;
            req_win_push_ev(w, REQ_EV_QUIT, 0u, 0, 0);
            return 0;

        case WM_DESTROY:
            w->closed = 1;
            return 0;

        case WM_GETMINMAXINFO: {
            MINMAXINFO *mm = (MINMAXINFO *)lp;
            float sc = w->scale > 0.5f ? w->scale : 1.0f;
            mm->ptMinTrackSize.x = (LONG)(960.0f * sc);
            mm->ptMinTrackSize.y = (LONG)(600.0f * sc);
            return 0;
        }

        case WM_DPICHANGED: {
            UINT ndpi = HIWORD(wp);
            if (ndpi >= 72 && ndpi <= 480) w->scale = (float)ndpi / 96.0f;
            const RECT *sug = (const RECT *)lp;
            if (sug) {
                SetWindowPos(
                    hwnd, NULL, sug->left, sug->top,
                    sug->right - sug->left, sug->bottom - sug->top,
                    SWP_NOZORDER | SWP_NOACTIVATE
                );
            }
            RECT rc;
            if (GetClientRect(hwnd, &rc)) {
                int pw = rc.right - rc.left;
                int ph = rc.bottom - rc.top;
                if (pw > 0 && ph > 0) {
                    w->logical_w = (float)pw / w->scale;
                    w->logical_h = (float)ph / w->scale;
                    req_win_push_ev(w, REQ_EV_RESIZE, 0u, (int32_t)(w->logical_w * 16.0f + 0.5f), (int32_t)(w->logical_h * 16.0f + 0.5f));
                }
            }
            return 0;
        }

        case WM_SIZE: {
            int pw = LOWORD(lp);
            int ph = HIWORD(lp);
            if (pw > 0 && ph > 0 && wp != SIZE_MINIMIZED) {
                w->scale = req_win_query_scale(hwnd);
                w->logical_w = (float)pw / w->scale;
                w->logical_h = (float)ph / w->scale;
                req_win_push_ev(w, REQ_EV_RESIZE, 0u, (int32_t)(w->logical_w * 16.0f + 0.5f), (int32_t)(w->logical_h * 16.0f + 0.5f));
            }
            return 0;
        }

        case WM_SETFOCUS:
            req_win_push_ev(w, REQ_EV_FOCUS, 0u, 0, 0);
            return 0;

        case WM_KILLFOCUS:
            w->mouse_buttons = 0;
            req_win_push_ev(w, REQ_EV_BLUR, 0u, 0, 0);
            return 0;

        case WM_MOUSEMOVE: {
            float lx = (float)GET_X_LPARAM(lp) / w->scale;
            float ly = (float)GET_Y_LPARAM(lp) / w->scale;
            req_win_push_ev(w, REQ_EV_MOVE, req_win_mods(), (int32_t)(lx * 16.0f), (int32_t)(ly * 16.0f));
            return 0;
        }

        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK: {
            float lx = (float)GET_X_LPARAM(lp) / w->scale;
            float ly = (float)GET_Y_LPARAM(lp) / w->scale;
            if (w->mouse_buttons == 0) SetCapture(hwnd);
            w->mouse_buttons |= 1;
            req_win_push_ev(w, REQ_EV_DOWN, req_win_mods() | (0u << REQ_BUTTON_SHIFT), (int32_t)(lx * 16.0f), (int32_t)(ly * 16.0f));
            return 0;
        }
        case WM_LBUTTONUP: {
            float lx = (float)GET_X_LPARAM(lp) / w->scale;
            float ly = (float)GET_Y_LPARAM(lp) / w->scale;
            w->mouse_buttons &= ~1;
            if (w->mouse_buttons == 0 && GetCapture() == hwnd) ReleaseCapture();
            req_win_push_ev(w, REQ_EV_UP, req_win_mods() | (0u << REQ_BUTTON_SHIFT), (int32_t)(lx * 16.0f), (int32_t)(ly * 16.0f));
            return 0;
        }
        case WM_RBUTTONDOWN:
        case WM_RBUTTONDBLCLK: {
            float lx = (float)GET_X_LPARAM(lp) / w->scale;
            float ly = (float)GET_Y_LPARAM(lp) / w->scale;
            if (w->mouse_buttons == 0) SetCapture(hwnd);
            w->mouse_buttons |= 2;
            req_win_push_ev(w, REQ_EV_DOWN, req_win_mods() | (1u << REQ_BUTTON_SHIFT), (int32_t)(lx * 16.0f), (int32_t)(ly * 16.0f));
            return 0;
        }
        case WM_RBUTTONUP: {
            float lx = (float)GET_X_LPARAM(lp) / w->scale;
            float ly = (float)GET_Y_LPARAM(lp) / w->scale;
            w->mouse_buttons &= ~2;
            if (w->mouse_buttons == 0 && GetCapture() == hwnd) ReleaseCapture();
            req_win_push_ev(w, REQ_EV_UP, req_win_mods() | (1u << REQ_BUTTON_SHIFT), (int32_t)(lx * 16.0f), (int32_t)(ly * 16.0f));
            return 0;
        }
        case WM_MBUTTONDOWN: {
            float lx = (float)GET_X_LPARAM(lp) / w->scale;
            float ly = (float)GET_Y_LPARAM(lp) / w->scale;
            if (w->mouse_buttons == 0) SetCapture(hwnd);
            w->mouse_buttons |= 4;
            req_win_push_ev(w, REQ_EV_DOWN, req_win_mods() | (2u << REQ_BUTTON_SHIFT), (int32_t)(lx * 16.0f), (int32_t)(ly * 16.0f));
            return 0;
        }
        case WM_MBUTTONUP: {
            float lx = (float)GET_X_LPARAM(lp) / w->scale;
            float ly = (float)GET_Y_LPARAM(lp) / w->scale;
            w->mouse_buttons &= ~4;
            if (w->mouse_buttons == 0 && GetCapture() == hwnd) ReleaseCapture();
            req_win_push_ev(w, REQ_EV_UP, req_win_mods() | (2u << REQ_BUTTON_SHIFT), (int32_t)(lx * 16.0f), (int32_t)(ly * 16.0f));
            return 0;
        }

        case WM_MOUSEWHEEL: {
            int16_t delta = (int16_t)HIWORD(wp);
            // +b is content down / viewport up, matching Blood HostEvent.input negation
            int32_t b16 = (int32_t)(((float)delta / 120.0f) * 48.0f * 16.0f);
            req_win_push_ev(w, REQ_EV_SCROLL, req_win_mods(), 0, b16);
            return 0;
        }
        case WM_MOUSEHWHEEL: {
            int16_t delta = (int16_t)HIWORD(wp);
            int32_t a16 = (int32_t)((-(float)delta / 120.0f) * 48.0f * 16.0f);
            req_win_push_ev(w, REQ_EV_SCROLL, req_win_mods(), a16, 0);
            return 0;
        }

        case WM_KEYDOWN:
        case WM_SYSKEYDOWN: {
            if (wp == VK_F4 && (GetKeyState(VK_MENU) & 0x8000)) {
                return DefWindowProcW(hwnd, msg, wp, lp);
            }
            uint32_t mods = req_win_mods();
            if ((lp & (1LL << 30)) != 0) mods |= REQ_MOD_REPEAT;
            int is_named = (wp == VK_TAB || wp == VK_RETURN || wp == VK_ESCAPE ||
                            wp == VK_SPACE || wp == VK_BACK || wp == VK_UP ||
                            wp == VK_DOWN || wp == VK_LEFT || wp == VK_RIGHT ||
                            wp == VK_INSERT || wp == VK_DELETE || wp == VK_HOME ||
                            wp == VK_END || wp == VK_PRIOR || wp == VK_NEXT ||
                            (wp >= VK_F1 && wp <= VK_F12));
            int has_chord = ((mods & (REQ_MOD_CMD | REQ_MOD_OPT | REQ_MOD_CTRL)) != 0u);
            if (is_named || has_chord) {
                int32_t k = req_win_vk_to_key(wp);
                if (k != 0) {
                    req_win_push_ev(w, REQ_EV_KEY, mods, k, (int32_t)wp);
                }
            }
            return 0;
        }

        case WM_CHAR: {
            uint32_t ch = (uint32_t)wp;
            if (ch >= 0xD800u && ch <= 0xDBFFu) {
                w->high_surrogate = (uint16_t)ch;
                return 0;
            }
            if (ch >= 0xDC00u && ch <= 0xDFFFu) {
                if (w->high_surrogate) {
                    ch = 0x10000u + (((uint32_t)(w->high_surrogate - 0xD800u) << 10) | (ch - 0xDC00u));
                    w->high_surrogate = 0;
                } else {
                    return 0;
                }
            } else {
                w->high_surrogate = 0;
            }
            // Space and control keys are emitted via WM_KEYDOWN so nothing ever double-fires!
            if (ch > 32u && ch != 127u && ((GetKeyState(VK_CONTROL) & 0x8000) == 0)) {
                uint32_t mods = req_win_mods();
                if ((lp & (1LL << 30)) != 0) mods |= REQ_MOD_REPEAT;
                req_win_push_ev(w, REQ_EV_TEXT, mods, (int32_t)ch, (int32_t)ch);
            }
            return 0;
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            if (!w->vk && w->dc_fb && w->bits_fb && w->fb_w > 0 && w->fb_h > 0) {
                BitBlt(hdc, 0, 0, w->fb_w, w->fb_h, w->dc_fb, 0, 0, SRCCOPY);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

uint64_t req_ui_open(uint32_t w_pt, uint32_t h_pt, const uint8_t *title, size_t title_len, int32_t maximized) {
    memset(&g_win, 0, sizeof(g_win));

    // Enable PerMonitorV2 DPI awareness dynamically
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    if (u32) {
        typedef BOOL (WINAPI *set_dpi_ctx_fn)(HANDLE);
        set_dpi_ctx_fn fn = (set_dpi_ctx_fn)(void *)GetProcAddress(u32, "SetProcessDpiAwarenessContext");
        if (fn) fn((HANDLE)(intptr_t)-4); // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
    }

    HINSTANCE hinst = GetModuleHandleW(NULL);
    if (!g_win_class_reg) {
        WNDCLASSEXW wc;
        ZeroMemory(&wc, sizeof(wc));
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = req_win_wndproc;
        wc.hInstance = hinst;
        wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
        wc.hbrBackground = NULL;
        wc.lpszClassName = L"RequiemVulkanWindow";
        RegisterClassExW(&wc);
        g_win_class_reg = 1;
    }

    wchar_t wtitle[256];
    int tn = 0;
    if (title && title_len > 0) {
        tn = MultiByteToWideChar(CP_UTF8, 0, (const char *)title, (int)title_len, wtitle, 255);
    }
    if (tn <= 0) {
        wcscpy_s(wtitle, 256, L"REQUIEM — Obsidian Studio DAW (Vulkan)");
    } else {
        wtitle[tn] = L'\0';
    }

    // Query primary monitor DPI for crisp initial window sizing
    HDC sdc = GetDC(NULL);
    int init_dpi = sdc ? GetDeviceCaps(sdc, LOGPIXELSX) : 96;
    if (sdc) ReleaseDC(NULL, sdc);
    float sc = (init_dpi >= 72 && init_dpi <= 480) ? ((float)init_dpi / 96.0f) : 1.0f;

    int cw = (int)((float)(w_pt > 320 ? w_pt : 1520) * sc + 0.5f);
    int ch = (int)((float)(h_pt > 240 ? h_pt : 920) * sc + 0.5f);
    RECT adj = { 0, 0, cw, ch };
    DWORD style = WS_OVERLAPPEDWINDOW | WS_VISIBLE;
    AdjustWindowRectEx(&adj, style, FALSE, 0);

    // Clamp initial size inside work area so window never opens off-screen
    RECT wa;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int win_w = adj.right - adj.left;
    int win_h = adj.bottom - adj.top;
    int wa_w = wa.right - wa.left;
    int wa_h = wa.bottom - wa.top;
    if (win_w > wa_w) win_w = wa_w;
    if (win_h > wa_h) win_h = wa_h;
    int pos_x = wa.left + (wa_w - win_w) / 2;
    int pos_y = wa.top + (wa_h - win_h) / 2;

    g_win.scale = sc;
    HWND hwnd = CreateWindowExW(
        0, L"RequiemVulkanWindow", wtitle, style,
        pos_x, pos_y, win_w, win_h,
        NULL, NULL, hinst, NULL
    );
    if (!hwnd) return 0uLL;
    g_win.hwnd = hwnd;

    BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));

    if (maximized) {
        ShowWindow(hwnd, SW_MAXIMIZE);
    } else {
        ShowWindow(hwnd, SW_SHOW);
    }
    UpdateWindow(hwnd);

    g_win.scale = req_win_query_scale(hwnd);
    RECT rc;
    GetClientRect(hwnd, &rc);
    int pw = rc.right - rc.left;
    int ph = rc.bottom - rc.top;
    if (pw < 1) pw = 1;
    if (ph < 1) ph = 1;
    g_win.logical_w = (float)pw / g_win.scale;
    g_win.logical_h = (float)ph / g_win.scale;

    req_win_ensure_fb(&g_win, pw, ph);
    g_win.vk = req_vk_create(hwnd, (uint32_t)pw, (uint32_t)ph);
    return 1uLL;
}

void req_ui_close(uint64_t handle) {
    if (handle == 0uLL) return;
    if (g_win.vk) {
        req_vk_destroy(g_win.vk);
        g_win.vk = NULL;
    }
    for (uint32_t i = 0; i < g_win.font_n; i++) {
        if (g_win.fonts[i].hfont) DeleteObject(g_win.fonts[i].hfont);
    }
    g_win.font_n = 0;
    if (g_win.bmp_fb) { DeleteObject(g_win.bmp_fb); g_win.bmp_fb = NULL; }
    if (g_win.dc_fb)  { DeleteDC(g_win.dc_fb); g_win.dc_fb = NULL; }
    g_win.bits_fb = NULL;
    if (g_win.hwnd && IsWindow(g_win.hwnd)) {
        DestroyWindow(g_win.hwnd);
    }
    g_win.hwnd = NULL;
    g_win.closed = 1;
}

uint64_t req_ui_poll(uint64_t handle, uint32_t wait_ms, ReqHostEvent *ev_buf, size_t ev_cap) {
    if (handle == 0uLL || !ev_buf || ev_cap == 0) return 0uLL;
    MSG msg;
    if (g_win.ev_head == g_win.ev_tail && wait_ms > 0u) {
        if (!PeekMessageW(&msg, NULL, 0, 0, PM_NOREMOVE)) {
            MsgWaitForMultipleObjects(0, NULL, FALSE, wait_ms > 100u ? 100u : wait_ms, QS_ALLINPUT);
        }
    }
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            g_win.closed = 1;
            req_win_push_ev(&g_win, REQ_EV_QUIT, 0u, 0, 0);
            break;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    uint64_t n = 0uLL;
    while (g_win.ev_head != g_win.ev_tail && n < ev_cap) {
        ev_buf[n++] = g_win.ev_q[g_win.ev_head];
        g_win.ev_head = (g_win.ev_head + 1u) % REQ_EV_QUEUE_CAP;
    }
    return n;
}

uint32_t req_ui_present(
    uint64_t handle,
    const ReqQuadInst *quads, size_t qn,
    const ReqTriInst *tris, size_t tn,
    const ReqStrokeInst *strokes, size_t sn,
    const ReqTextRun *runs, size_t rn,
    const ReqClipRect *clips, size_t cn,
    const uint8_t *text, size_t text_len
) {
    if (handle == 0uLL || !g_win.hwnd || g_win.closed) return 0u;
    if (IsIconic(g_win.hwnd)) return 1u;

    RECT rc;
    if (!GetClientRect(g_win.hwnd, &rc)) return 0u;
    int pw = rc.right - rc.left;
    int ph = rc.bottom - rc.top;
    if (pw < 1 || ph < 1) return 1u;

    g_win.scale = req_win_query_scale(g_win.hwnd);
    g_win.logical_w = (float)pw / g_win.scale;
    g_win.logical_h = (float)ph / g_win.scale;
    req_win_ensure_fb(&g_win, pw, ph);
    if (!g_win.bits_fb) return 0u;

    req_raster_frame(
        g_win.bits_fb, g_win.fb_w, g_win.fb_h, g_win.scale,
        quads, qn, tris, tn, strokes, sn, runs, rn, clips, cn,
        text, text_len,
        req_win_draw_text_run, &g_win
    );

    if (g_win.vk) {
        if (req_vk_present_bgra(g_win.vk, g_win.bits_fb, (uint32_t)g_win.fb_w, (uint32_t)g_win.fb_h)) {
            return 1u;
        }
    }
    // Software GDI fallback if Vulkan driver unavailable or surface temporarily lost
    HDC hdc = GetDC(g_win.hwnd);
    if (hdc) {
        BitBlt(hdc, 0, 0, g_win.fb_w, g_win.fb_h, g_win.dc_fb, 0, 0, SRCCOPY);
        ReleaseDC(g_win.hwnd, hdc);
    }
    return 1u;
}

int32_t req_ui_gpu_name(uint64_t handle, uint8_t *out, size_t out_cap) {
    if (!out || out_cap == 0) return 0;
    const char *name = (handle != 0uLL && g_win.vk) ? req_vk_gpu_name(g_win.vk) : "Vulkan (Offline)";
    size_t n = strlen(name);
    if (n > out_cap) n = out_cap;
    memcpy(out, name, n);
    return (int32_t)n;
}

float req_ui_scale(uint64_t handle) {
    if (handle == 0uLL || g_win.scale <= 0.1f) return 1.0f;
    return g_win.scale;
}

void req_ui_size_pt(uint64_t handle, float *out_wh, size_t out_cap) {
    if (!out_wh || out_cap < 2) return;
    if (handle == 0uLL) {
        out_wh[0] = 1520.0f;
        out_wh[1] = 920.0f;
        return;
    }
    out_wh[0] = g_win.logical_w > 1.0f ? g_win.logical_w : 1520.0f;
    out_wh[1] = g_win.logical_h > 1.0f ? g_win.logical_h : 920.0f;
}

void req_ui_toggle_fullscreen(uint64_t handle) {
    if (handle == 0uLL || !g_win.hwnd) return;
    if (!g_win.fullscreen) {
        g_win.prev_style = (DWORD)GetWindowLongPtrW(g_win.hwnd, GWL_STYLE);
        g_win.prev_wp.length = sizeof(WINDOWPLACEMENT);
        GetWindowPlacement(g_win.hwnd, &g_win.prev_wp);
        MONITORINFO mi = { sizeof(mi) };
        if (GetMonitorInfoW(MonitorFromWindow(g_win.hwnd, MONITOR_DEFAULTTOPRIMARY), &mi)) {
            SetWindowLongPtrW(g_win.hwnd, GWL_STYLE, g_win.prev_style & ~WS_OVERLAPPEDWINDOW);
            SetWindowPos(
                g_win.hwnd, HWND_TOP,
                mi.rcMonitor.left, mi.rcMonitor.top,
                mi.rcMonitor.right - mi.rcMonitor.left,
                mi.rcMonitor.bottom - mi.rcMonitor.top,
                SWP_NOOWNERZORDER | SWP_FRAMECHANGED
            );
            g_win.fullscreen = 1;
        }
    } else {
        SetWindowLongPtrW(g_win.hwnd, GWL_STYLE, g_win.prev_style);
        SetWindowPlacement(g_win.hwnd, &g_win.prev_wp);
        SetWindowPos(g_win.hwnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        g_win.fullscreen = 0;
    }
}

int32_t req_ui_clipboard_get(uint8_t *out, size_t out_cap) {
    if (!out || out_cap == 0) return 0;
    if (!OpenClipboard(g_win.hwnd)) return 0;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    int32_t written = 0;
    if (h) {
        const wchar_t *ws = (const wchar_t *)GlobalLock(h);
        if (ws) {
            int n = WideCharToMultiByte(CP_UTF8, 0, ws, -1, (char *)out, (int)out_cap, NULL, NULL);
            if (n > 1) written = n - 1;
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return written;
}

void req_ui_clipboard_set(const uint8_t *txt, size_t txt_len) {
    if (!OpenClipboard(g_win.hwnd)) return;
    EmptyClipboard();
    if (txt && txt_len > 0) {
        int wn = MultiByteToWideChar(CP_UTF8, 0, (const char *)txt, (int)txt_len, NULL, 0);
        if (wn > 0) {
            HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, (size_t)(wn + 1) * sizeof(wchar_t));
            if (hg) {
                wchar_t *dst = (wchar_t *)GlobalLock(hg);
                if (dst) {
                    MultiByteToWideChar(CP_UTF8, 0, (const char *)txt, (int)txt_len, dst, wn);
                    dst[wn] = L'\0';
                    GlobalUnlock(hg);
                    SetClipboardData(CF_UNICODETEXT, hg);
                } else {
                    GlobalFree(hg);
                }
            }
        }
    }
    CloseClipboard();
}

int32_t req_ui_save_bmp(uint64_t handle, const uint8_t *path, size_t path_len) {
    if (handle == 0uLL || !g_win.bits_fb || g_win.fb_w <= 0 || g_win.fb_h <= 0 || !path || path_len == 0) return 0;
    wchar_t wpath[1024];
    int pn = MultiByteToWideChar(CP_UTF8, 0, (const char *)path, (int)path_len, wpath, 1023);
    if (pn <= 0) return 0;
    wpath[pn] = L'\0';
    FILE *fp = _wfopen(wpath, L"wb");
    if (!fp) return 0;
    uint32_t w = (uint32_t)g_win.fb_w;
    uint32_t h = (uint32_t)g_win.fb_h;
    uint32_t img_sz = w * h * 4u;
    uint8_t hdr[54];
    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 'B'; hdr[1] = 'M';
    uint32_t fsz = 54u + img_sz;
    uint32_t off = 54u;
    uint32_t bih = 40u;
    int32_t neg_h = -(int32_t)h;
    uint16_t planes = 1u, bpp = 32u;
    memcpy(hdr + 2, &fsz, 4);
    memcpy(hdr + 10, &off, 4);
    memcpy(hdr + 14, &bih, 4);
    memcpy(hdr + 18, &w, 4);
    memcpy(hdr + 22, &neg_h, 4);
    memcpy(hdr + 26, &planes, 2);
    memcpy(hdr + 28, &bpp, 2);
    memcpy(hdr + 34, &img_sz, 4);
    fwrite(hdr, 1, 54, fp);
    fwrite(g_win.bits_fb, 1, img_sz, fp);
    fclose(fp);
    return 1;
}
