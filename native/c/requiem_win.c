// RequiemDAW Native Windows Bridge:
// - Lock-free SPSC ring-buffered real-time stereo waveOut audio engine (44.1 kHz, ~11 ms blocks)
// - Native Win32 Open/Save file dialogs (UTF-8)
// - Native Win32 64-bit VST2 floating GUI host on a dedicated COM STA pump thread
// - User path helpers (%APPDATA%, %USERPROFILE%)

#include <windows.h>
#include <mmsystem.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <objbase.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

// ============================================================================
// 1. Lock-free SPSC Stereo Audio Ring Buffer + Dedicated waveOut Thread
// ============================================================================

#define REQ_RING_CAP   32768u  // Power of two stereo frames (~743 ms max buffer)
#define REQ_RING_MASK  (REQ_RING_CAP - 1u)
#define REQ_BUF_FRAMES 512u    // ~11.6 ms per hardware block
#define REQ_NUM_HDRS   8u

static float          g_ring_l[REQ_RING_CAP];
static float          g_ring_r[REQ_RING_CAP];
static volatile LONG  g_ring_write = 0;
static volatile LONG  g_ring_read  = 0;
static volatile LONG  g_audio_run  = 0;
static volatile LONG  g_underruns  = 0;
static HANDLE         g_audio_thread = NULL;
static HWAVEOUT       g_wave_out = NULL;
static uint32_t       g_sample_rate = 44100u;
static volatile LONG  g_ring_flush_req = 0;
static float          g_last_out_l = 0.0f;
static float          g_last_out_r = 0.0f;
static int            g_out_was_active = 0;
static int            g_fade_in_next = 0;

static inline int16_t float_to_i16(float x) {
    if (!(x == x)) return 0; // NaN guard
    if (x > 1.0f) x = 1.0f;
    else if (x < -1.0f) x = -1.0f;
    return (int16_t)(x * 32767.0f);
}

static void fill_wave_block(int16_t *dst, uint32_t frames) {
    LONG r = InterlockedCompareExchange(&g_ring_read, 0, 0);
    LONG w = InterlockedCompareExchange(&g_ring_write, 0, 0);
    int flushed = (InterlockedExchange(&g_ring_flush_req, 0) != 0);
    if (flushed) {
        r = w;
        InterlockedExchange(&g_ring_read, r);
        g_fade_in_next = 1;
    }
    uint32_t avail = (uint32_t)(w - r);
    if (avail > REQ_RING_CAP) avail = 0;

    uint32_t n = frames < avail ? frames : avail;
    if (!flushed && n < frames && (n > 0 || g_out_was_active)) {
        InterlockedIncrement(&g_underruns);
    }

    float max_abs = 0.0f;
    float last_l = g_last_out_l;
    float last_r = g_last_out_r;

    for (uint32_t i = 0; i < n; i++) {
        uint32_t idx = ((uint32_t)r + i) & REQ_RING_MASK;
        float fl = g_ring_l[idx];
        float fr = g_ring_r[idx];
        if (!(fl == fl)) fl = 0.0f;
        if (!(fr == fr)) fr = 0.0f;
        if (g_fade_in_next && i < 32u) {
            float g = (float)(i + 1u) / 32.0f;
            fl *= g;
            fr *= g;
        }
        float a = fabsf(fl) > fabsf(fr) ? fabsf(fl) : fabsf(fr);
        if (a > max_abs) max_abs = a;
        dst[i * 2u]      = float_to_i16(fl);
        dst[i * 2u + 1u] = float_to_i16(fr);
        last_l = fl;
        last_r = fr;
    }
    if (n > 0) {
        g_fade_in_next = 0;
        InterlockedExchange(&g_ring_read, r + (LONG)n);
    }

    if (n < frames) {
        // Smooth 64-sample (~1.45ms) anti-click ramp to zero on flush or starvation!
        uint32_t rem = frames - n;
        uint32_t ramp = rem < 64u ? rem : 64u;
        for (uint32_t k = 0; k < ramp; k++) {
            float g = 1.0f - (float)(k + 1u) / (float)ramp;
            dst[(n + k) * 2u]      = float_to_i16(last_l * g);
            dst[(n + k) * 2u + 1u] = float_to_i16(last_r * g);
        }
        for (uint32_t i = n + ramp; i < frames; i++) {
            dst[i * 2u]      = 0;
            dst[i * 2u + 1u] = 0;
        }
        last_l = 0.0f;
        last_r = 0.0f;
        g_out_was_active = 0;
        g_fade_in_next = 1;
    } else {
        g_out_was_active = (max_abs > 0.0005f) ? 1 : 0;
    }
    g_last_out_l = last_l;
    g_last_out_r = last_r;
}

static DWORD WINAPI req_audio_thread_proc(LPVOID param) {
    (void)param;
    timeBeginPeriod(1);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);

    HANDLE evt = CreateEventW(NULL, FALSE, FALSE, NULL);
    WAVEFORMATEX wfx;
    memset(&wfx, 0, sizeof(wfx));
    wfx.wFormatTag      = WAVE_FORMAT_PCM;
    wfx.nChannels       = 2;
    wfx.nSamplesPerSec  = g_sample_rate;
    wfx.wBitsPerSample  = 16;
    wfx.nBlockAlign     = 4;
    wfx.nAvgBytesPerSec = g_sample_rate * 4u;

    if (waveOutOpen(&g_wave_out, WAVE_MAPPER, &wfx, (DWORD_PTR)evt, 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) {
        if (evt) CloseHandle(evt);
        timeEndPeriod(1);
        InterlockedExchange(&g_audio_run, 0);
        return 1;
    }

    g_last_out_l = 0.0f;
    g_last_out_r = 0.0f;
    g_out_was_active = 0;
    g_fade_in_next = 1;

    int16_t *pcm_bufs[REQ_NUM_HDRS];
    WAVEHDR  hdrs[REQ_NUM_HDRS];
    memset(hdrs, 0, sizeof(hdrs));

    for (uint32_t i = 0; i < REQ_NUM_HDRS; i++) {
        pcm_bufs[i] = (int16_t *)calloc(REQ_BUF_FRAMES * 2u, sizeof(int16_t));
        hdrs[i].lpData         = (LPSTR)pcm_bufs[i];
        hdrs[i].dwBufferLength = REQ_BUF_FRAMES * 4u;
        waveOutPrepareHeader(g_wave_out, &hdrs[i], sizeof(WAVEHDR));
        waveOutWrite(g_wave_out, &hdrs[i], sizeof(WAVEHDR));
    }

    // Strict FIFO submission cursor guarantees completed buffers NEVER reorder across wrap-around!
    uint32_t next_hdr = 0;
    while (InterlockedCompareExchange(&g_audio_run, 0, 0) != 0) {
        WaitForSingleObject(evt, 10);
        uint32_t drained = 0;
        while (drained < REQ_NUM_HDRS && (hdrs[next_hdr].dwFlags & WHDR_DONE)) {
            fill_wave_block(pcm_bufs[next_hdr], REQ_BUF_FRAMES);
            hdrs[next_hdr].dwFlags &= ~WHDR_DONE;
            waveOutWrite(g_wave_out, &hdrs[next_hdr], sizeof(WAVEHDR));
            next_hdr = (next_hdr + 1u) % REQ_NUM_HDRS;
            drained++;
        }
    }

    waveOutReset(g_wave_out);
    for (uint32_t i = 0; i < REQ_NUM_HDRS; i++) {
        waveOutUnprepareHeader(g_wave_out, &hdrs[i], sizeof(WAVEHDR));
        free(pcm_bufs[i]);
    }
    waveOutClose(g_wave_out);
    g_wave_out = NULL;
    if (evt) CloseHandle(evt);
    timeEndPeriod(1);
    return 0;
}

int32_t req_audio_start(uint32_t sample_rate) {
    if (InterlockedCompareExchange(&g_audio_run, 0, 0) != 0) {
        return 1;
    }
    g_sample_rate = sample_rate > 8000u ? sample_rate : 44100u;
    InterlockedExchange(&g_ring_read, 0);
    InterlockedExchange(&g_ring_write, 0);
    InterlockedExchange(&g_audio_run, 1);
    g_audio_thread = CreateThread(NULL, 0, req_audio_thread_proc, NULL, 0, NULL);
    if (!g_audio_thread) {
        InterlockedExchange(&g_audio_run, 0);
        return 0;
    }
    return 1;
}

void req_audio_stop(void) {
    if (InterlockedCompareExchange(&g_audio_run, 0, 0) == 0) {
        return;
    }
    InterlockedExchange(&g_audio_run, 0);
    if (g_audio_thread) {
        WaitForSingleObject(g_audio_thread, 1500);
        CloseHandle(g_audio_thread);
        g_audio_thread = NULL;
    }
}

uint32_t req_audio_queued_frames(void) {
    LONG r = InterlockedCompareExchange(&g_ring_read, 0, 0);
    LONG w = InterlockedCompareExchange(&g_ring_write, 0, 0);
    uint32_t q = (uint32_t)(w - r);
    return q > REQ_RING_CAP ? 0u : q;
}

uint32_t req_audio_push(const float *left, size_t left_len, const float *right, size_t right_len) {
    uint32_t n = (uint32_t)(left_len < right_len ? left_len : right_len);
    if (n == 0 || !left || !right) return 0;

    LONG r = InterlockedCompareExchange(&g_ring_read, 0, 0);
    LONG w = InterlockedCompareExchange(&g_ring_write, 0, 0);
    uint32_t used = (uint32_t)(w - r);
    if (used >= REQ_RING_CAP) return 0;
    uint32_t free_space = REQ_RING_CAP - used - 1u;
    if (n > free_space) n = free_space;

    for (uint32_t i = 0; i < n; i++) {
        uint32_t idx = ((uint32_t)w + i) & REQ_RING_MASK;
        g_ring_l[idx] = left[i];
        g_ring_r[idx] = right[i];
    }
    InterlockedExchange(&g_ring_write, w + (LONG)n);
    return n;
}

void req_audio_flush(void) {
    // Signal consumer thread to advance g_ring_read safely (preserves strict SPSC ownership!)
    InterlockedExchange(&g_ring_flush_req, 1);
}

uint32_t req_audio_underruns(void) {
    return (uint32_t)InterlockedCompareExchange(&g_underruns, 0, 0);
}

// ============================================================================
// 1b. Lock-free SPSC Stereo Audio INPUT Capture (waveIn for Guitar / Vocals)
// ============================================================================

#define REQ_IN_RING_CAP   32768u
#define REQ_IN_RING_MASK  (REQ_IN_RING_CAP - 1u)
#define REQ_IN_BUF_FRAMES 512u
#define REQ_IN_NUM_HDRS   4u

static float          g_in_l[REQ_IN_RING_CAP];
static float          g_in_r[REQ_IN_RING_CAP];
static volatile LONG  g_in_w = 0;
static volatile LONG  g_in_r_idx = 0;
static volatile LONG  g_in_run = 0;
static HANDLE         g_in_thread = NULL;
static HWAVEIN        g_wave_in = NULL;
static uint32_t       g_in_sr = 44100u;
static uint32_t       g_in_ch = 2u;

static void push_in_pcm(const int16_t *src, uint32_t bytes) {
    uint32_t frame_bytes = g_in_ch * 2u;
    if (frame_bytes == 0 || !src) return;
    uint32_t frames = bytes / frame_bytes;
    if (frames == 0) return;

    LONG r = InterlockedCompareExchange(&g_in_r_idx, 0, 0);
    LONG w = InterlockedCompareExchange(&g_in_w, 0, 0);
    uint32_t used = (uint32_t)(w - r);
    if (used >= REQ_IN_RING_CAP) return;
    uint32_t free_sp = REQ_IN_RING_CAP - used - 1u;
    if (frames > free_sp) frames = free_sp;

    for (uint32_t i = 0; i < frames; i++) {
        uint32_t idx = ((uint32_t)w + i) & REQ_IN_RING_MASK;
        float fl = (float)src[i * g_in_ch] / 32768.0f;
        float fr = (g_in_ch > 1u) ? ((float)src[i * g_in_ch + 1u] / 32768.0f) : fl;
        g_in_l[idx] = fl;
        g_in_r[idx] = fr;
    }
    InterlockedExchange(&g_in_w, w + (LONG)frames);
}

static DWORD WINAPI req_audio_in_thread_proc(LPVOID param) {
    (void)param;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    HANDLE evt = CreateEventW(NULL, FALSE, FALSE, NULL);
    WAVEFORMATEX wfx;
    memset(&wfx, 0, sizeof(wfx));
    wfx.wFormatTag      = WAVE_FORMAT_PCM;
    wfx.nChannels       = 2;
    wfx.nSamplesPerSec  = g_in_sr;
    wfx.wBitsPerSample  = 16;
    wfx.nBlockAlign     = 4;
    wfx.nAvgBytesPerSec = g_in_sr * 4u;
    g_in_ch = 2u;

    if (waveInOpen(&g_wave_in, WAVE_MAPPER, &wfx, (DWORD_PTR)evt, 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) {
        wfx.nChannels       = 1;
        wfx.nBlockAlign     = 2;
        wfx.nAvgBytesPerSec = g_in_sr * 2u;
        g_in_ch = 1u;
        if (waveInOpen(&g_wave_in, WAVE_MAPPER, &wfx, (DWORD_PTR)evt, 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) {
            if (evt) CloseHandle(evt);
            InterlockedExchange(&g_in_run, 0);
            return 1;
        }
    }

    int16_t *pcm[REQ_IN_NUM_HDRS];
    WAVEHDR  hdrs[REQ_IN_NUM_HDRS];
    memset(hdrs, 0, sizeof(hdrs));
    uint32_t bsz = REQ_IN_BUF_FRAMES * g_in_ch * 2u;
    for (uint32_t i = 0; i < REQ_IN_NUM_HDRS; i++) {
        pcm[i] = (int16_t *)calloc(REQ_IN_BUF_FRAMES * g_in_ch, sizeof(int16_t));
        hdrs[i].lpData = (LPSTR)pcm[i];
        hdrs[i].dwBufferLength = bsz;
        waveInPrepareHeader(g_wave_in, &hdrs[i], sizeof(WAVEHDR));
        waveInAddBuffer(g_wave_in, &hdrs[i], sizeof(WAVEHDR));
    }
    waveInStart(g_wave_in);

    while (InterlockedCompareExchange(&g_in_run, 0, 0) != 0) {
        WaitForSingleObject(evt, 15);
        for (uint32_t i = 0; i < REQ_IN_NUM_HDRS; i++) {
            if (hdrs[i].dwFlags & WHDR_DONE) {
                push_in_pcm(pcm[i], hdrs[i].dwBytesRecorded);
                hdrs[i].dwFlags &= ~WHDR_DONE;
                hdrs[i].dwBytesRecorded = 0;
                waveInAddBuffer(g_wave_in, &hdrs[i], sizeof(WAVEHDR));
            }
        }
    }

    waveInStop(g_wave_in);
    waveInReset(g_wave_in);
    for (uint32_t i = 0; i < REQ_IN_NUM_HDRS; i++) {
        waveInUnprepareHeader(g_wave_in, &hdrs[i], sizeof(WAVEHDR));
        free(pcm[i]);
    }
    waveInClose(g_wave_in);
    g_wave_in = NULL;
    if (evt) CloseHandle(evt);
    return 0;
}

int32_t req_audio_in_start(uint32_t sample_rate) {
    if (InterlockedCompareExchange(&g_in_run, 0, 0) != 0) return 1;
    if (waveInGetNumDevs() == 0) return 0;
    g_in_sr = sample_rate > 8000u ? sample_rate : 44100u;
    InterlockedExchange(&g_in_w, 0);
    InterlockedExchange(&g_in_r_idx, 0);
    InterlockedExchange(&g_in_run, 1);
    g_in_thread = CreateThread(NULL, 0, req_audio_in_thread_proc, NULL, 0, NULL);
    if (!g_in_thread) {
        InterlockedExchange(&g_in_run, 0);
        return 0;
    }
    return 1;
}

void req_audio_in_stop(void) {
    if (InterlockedCompareExchange(&g_in_run, 0, 0) == 0) return;
    InterlockedExchange(&g_in_run, 0);
    if (g_in_thread) {
        WaitForSingleObject(g_in_thread, 1500);
        CloseHandle(g_in_thread);
        g_in_thread = NULL;
    }
}

uint32_t req_audio_in_pop(float *out_l, size_t l_len, float *out_r, size_t r_len) {
    uint32_t cap = (uint32_t)(l_len < r_len ? l_len : r_len);
    if (cap == 0 || !out_l || !out_r) return 0;
    LONG r = InterlockedCompareExchange(&g_in_r_idx, 0, 0);
    LONG w = InterlockedCompareExchange(&g_in_w, 0, 0);
    uint32_t avail = (uint32_t)(w - r);
    if (avail == 0 || avail > REQ_IN_RING_CAP) return 0;
    uint32_t n = avail < cap ? avail : cap;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t idx = ((uint32_t)r + i) & REQ_IN_RING_MASK;
        out_l[i] = g_in_l[idx];
        out_r[i] = g_in_r[idx];
    }
    InterlockedExchange(&g_in_r_idx, r + (LONG)n);
    return n;
}

// ============================================================================
// 2. Native Win32 Open / Save File Dialogs (UTF-8) + FL Studio Path Detection
// ============================================================================

static int32_t copy_wide_to_utf8(const wchar_t *src, uint8_t *out, size_t out_cap) {
    if (!src || !out || out_cap == 0) return 0;
    int need = WideCharToMultiByte(CP_UTF8, 0, src, -1, NULL, 0, NULL, NULL);
    if (need <= 1 || (size_t)need > out_cap) return 0;
    WideCharToMultiByte(CP_UTF8, 0, src, -1, (char *)out, (int)out_cap, NULL, NULL);
    return need - 1;
}

static int read_reg_str(HKEY root, const wchar_t *subkey, const wchar_t *val_name, wchar_t *out, DWORD out_chars) {
    HKEY hk = NULL;
    if (RegOpenKeyExW(root, subkey, 0, KEY_READ, &hk) != ERROR_SUCCESS) return 0;
    DWORD type = 0;
    DWORD bytes = out_chars * (DWORD)sizeof(wchar_t);
    LONG rc = RegQueryValueExW(hk, val_name, NULL, &type, (LPBYTE)out, &bytes);
    RegCloseKey(hk);
    if (rc != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) || bytes < 2) return 0;
    out[out_chars - 1] = L'\0';
    // Strip trailing slash for clean joining
    size_t n = wcslen(out);
    while (n > 3 && (out[n - 1] == L'\\' || out[n - 1] == L'/')) {
        out[--n] = L'\0';
    }
    return n > 0 ? 1 : 0;
}

static int dir_exists_w(const wchar_t *p) {
    DWORD a = GetFileAttributesW(p);
    return (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) ? 1 : 0;
}

static int find_fl_install_dir_w(wchar_t *out, DWORD out_chars) {
    if (read_reg_str(HKEY_CURRENT_USER, L"Software\\Image-Line\\Shared\\Paths", L"Install path", out, out_chars) && dir_exists_w(out)) return 1;
    if (read_reg_str(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Image-Line\\Shared\\Paths", L"Install path", out, out_chars) && dir_exists_w(out)) return 1;
    static const wchar_t *cands[] = {
        L"C:\\Program Files\\Image-Line\\FL Studio 2026",
        L"C:\\Program Files\\Image-Line\\FL Studio 2025",
        L"C:\\Program Files\\Image-Line\\FL Studio 2024",
        L"C:\\Program Files\\Image-Line\\FL Studio 21",
        L"C:\\Program Files\\Image-Line\\FL Studio 20",
        L"C:\\Program Files (x86)\\Image-Line\\FL Studio 20",
    };
    for (size_t i = 0; i < sizeof(cands) / sizeof(cands[0]); i++) {
        if (dir_exists_w(cands[i])) {
            wcscpy_s(out, out_chars, cands[i]);
            return 1;
        }
    }
    return 0;
}

static int find_fl_data_dir_w(wchar_t *out, DWORD out_chars) {
    if (read_reg_str(HKEY_CURRENT_USER, L"Software\\Image-Line\\Shared\\Paths", L"Shared data", out, out_chars) && dir_exists_w(out)) return 1;
    wchar_t up[1024];
    DWORD n = GetEnvironmentVariableW(L"USERPROFILE", up, 1024);
    if (n > 0 && n < 900) {
        wcscpy_s(out, out_chars, up);
        wcscat_s(out, out_chars, L"\\Documents\\Image-Line");
        if (dir_exists_w(out)) return 1;
    }
    return 0;
}

// filter_kind: 0=Project/FLP/MIDI/GP5/Tracker/FST, 1=WAV Audio, 2=VST Plugin, 3=Save Project, 4=Save WAV, 5=Save MIDI, 6=Portable Kit, 7=Harmor FST, 18=Save Guitar Tablature
int32_t req_dialog_file(int32_t is_save, int32_t filter_kind, uint8_t *out, size_t out_cap) {
    wchar_t buf[2048];
    buf[0] = L'\0';
    wchar_t init_dir[1024];
    init_dir[0] = L'\0';

    const wchar_t *filter = L"Requiem / FLP / MIDI / GP5 / Tracker (*.requiem;*.json;*.flp;*.mid;*.gp5;*.mod;*.xm)\0*.requiem;*.requiem.json;*.prism.json;*.json;*.flp;*.gp5;*.mid;*.midi;*.fst;*.mod;*.xm\0Requiem / Prism Project (*.json)\0*.json\0FL Studio Project (*.flp)\0*.flp\0Guitar Pro 5 Tab (*.gp5)\0*.gp5\0Tracker Module (*.mod;*.xm)\0*.mod;*.xm\0FL Harmor Preset (*.fst)\0*.fst\0MIDI File (*.mid)\0*.mid;*.midi\0All Files (*.*)\0*.*\0";
    const wchar_t *def_ext = L"json";
    if (filter_kind == 1) {
        filter = L"WAV Audio (*.wav)\0*.wav\0All Files (*.*)\0*.*\0";
        def_ext = L"wav";
    } else if (filter_kind == 2) {
        filter = L"VST Plugins (*.vst3;*.dll)\0*.vst3;*.dll\0All Files (*.*)\0*.*\0";
        def_ext = L"vst3";
        if (!read_reg_str(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Image-Line\\Shared\\Paths", L"VST plugins", init_dir, 1024) || !dir_exists_w(init_dir)) {
            if (dir_exists_w(L"C:\\Program Files\\Common Files\\VST3")) wcscpy_s(init_dir, 1024, L"C:\\Program Files\\Common Files\\VST3");
            else if (dir_exists_w(L"C:\\Program Files\\VstPlugins")) wcscpy_s(init_dir, 1024, L"C:\\Program Files\\VstPlugins");
        }
    } else if (filter_kind == 4) {
        filter = L"WAV Audio (*.wav)\0*.wav\0";
        def_ext = L"wav";
    } else if (filter_kind == 5) {
        filter = L"MIDI File (*.mid)\0*.mid\0";
        def_ext = L"mid";
    } else if (filter_kind == 6) {
        filter = L"Kits & SFZ (*.prismkit;*.requiemkit;*.sfz)\0*.prismkit;*.requiemkit;*.sfz\0Portable Kit (*.prismkit;*.requiemkit)\0*.prismkit;*.requiemkit\0SFZ Instrument (*.sfz)\0*.sfz\0All Files (*.*)\0*.*\0";
        def_ext = L"sfz";
    } else if (filter_kind == 7) {
        filter = L"FL Studio Harmor Preset (*.fst)\0*.fst\0All Files (*.*)\0*.*\0";
        def_ext = L"fst";
        // Open directly inside the user's installed FL Studio Harmor presets folder!
        wchar_t base[1024];
        if (find_fl_install_dir_w(base, 1024)) {
            wcscpy_s(init_dir, 1024, base);
            wcscat_s(init_dir, 1024, L"\\Data\\Patches\\Plugin presets\\Generators\\Harmor");
            if (!dir_exists_w(init_dir)) init_dir[0] = L'\0';
        }
        if (init_dir[0] == L'\0' && find_fl_data_dir_w(base, 1024)) {
            wcscpy_s(init_dir, 1024, base);
            wcscat_s(init_dir, 1024, L"\\FL Studio\\Presets\\Plugin presets\\Generators\\Harmor");
            if (!dir_exists_w(init_dir)) init_dir[0] = L'\0';
        }
    } else if (filter_kind == 8) {
        filter = L"User Harmor Preset (*.fst)\0*.fst\0All Files (*.*)\0*.*\0";
        def_ext = L"fst";
        // Open directly inside the user's custom saved Harmor presets folder (Documents\Image-Line\FL Studio\Presets\...)!
        wchar_t base[1024];
        if (find_fl_data_dir_w(base, 1024)) {
            wcscpy_s(init_dir, 1024, base);
            wcscat_s(init_dir, 1024, L"\\FL Studio\\Presets\\Plugin presets\\Generators\\Harmor");
            if (!dir_exists_w(init_dir)) init_dir[0] = L'\0';
        }
        if (init_dir[0] == L'\0' && find_fl_install_dir_w(base, 1024)) {
            wcscpy_s(init_dir, 1024, base);
            wcscat_s(init_dir, 1024, L"\\Data\\Patches\\Plugin presets\\Generators\\Harmor");
            if (!dir_exists_w(init_dir)) init_dir[0] = L'\0';
        }
    } else if (filter_kind == 9) {
        filter = L"MP3 Audio (*.mp3)\0*.mp3\0";
        def_ext = L"mp3";
    } else if (filter_kind == 10) {
        filter = L"OGG Vorbis Audio (*.ogg)\0*.ogg\0";
        def_ext = L"ogg";
    } else if (filter_kind == 11) {
        filter = L"FLAC Lossless Audio (*.flac)\0*.flac\0";
        def_ext = L"flac";
    } else if (filter_kind == 12) {
        filter = L"M4A / AAC Audio (*.m4a)\0*.m4a\0";
        def_ext = L"m4a";
    } else if (filter_kind == 13) {
        filter = L"AIFF Lossless Audio (*.aiff)\0*.aiff\0";
        def_ext = L"aiff";
    } else if (filter_kind == 14) {
        filter = L"Neural Amp Modeler (*.nam)\0*.nam\0All Files (*.*)\0*.*\0";
        def_ext = L"nam";
    } else if (filter_kind == 15) {
        filter = L"Cabinet Impulse Response (*.wav)\0*.wav\0All Files (*.*)\0*.*\0";
        def_ext = L"wav";
    } else if (filter_kind == 16) {
        filter = L"Sega Genesis VGM (*.vgm)\0*.vgm\0";
        def_ext = L"vgm";
    } else if (filter_kind == 17) {
        filter = L"DefleMask FM Patch (*.dmp)\0*.dmp\0All Files (*.*)\0*.*\0";
        def_ext = L"dmp";
    } else if (filter_kind == 18) {
        filter = L"Guitar Tablature (*.txt)\0*.txt\0All Files (*.*)\0*.*\0";
        def_ext = L"txt";
    } else if (filter_kind == 0 && !is_save) {
        wchar_t base[1024];
        if (find_fl_data_dir_w(base, 1024)) {
            wcscpy_s(init_dir, 1024, base);
            wcscat_s(init_dir, 1024, L"\\FL Studio\\Projects");
            if (!dir_exists_w(init_dir)) init_dir[0] = L'\0';
        }
    }

    OPENFILENAMEW ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize     = sizeof(ofn);
    ofn.hwndOwner       = GetActiveWindow();
    ofn.lpstrFilter     = filter;
    ofn.lpstrFile       = buf;
    ofn.nMaxFile        = 2048;
    ofn.lpstrDefExt     = def_ext;
    ofn.lpstrInitialDir = (init_dir[0] != L'\0') ? init_dir : NULL;

    BOOL ok = FALSE;
    if (is_save) {
        ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        ok = GetSaveFileNameW(&ofn);
    } else {
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        ok = GetOpenFileNameW(&ofn);
    }
    if (!ok) return 0;
    return copy_wide_to_utf8(buf, out, out_cap);
}

int32_t req_dialog_folder(uint8_t *out, size_t out_cap) {
    BROWSEINFOW bi;
    memset(&bi, 0, sizeof(bi));
    bi.hwndOwner = GetActiveWindow();
    bi.lpszTitle = L"Select a Sample, Preset, or Project Folder to Add to RequiemDAW Browser";
    bi.ulFlags   = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (!pidl) return 0;
    wchar_t path[1024];
    int ok = SHGetPathFromIDListW(pidl, path) ? 1 : 0;
    CoTaskMemFree(pidl);
    if (!ok) return 0;
    return copy_wide_to_utf8(path, out, out_cap);
}

// ============================================================================
// 3. Dedicated COM STA VST2 Floating Native Editor Window
// ============================================================================

typedef intptr_t (*vst_host_cb_t)(void *effect, int32_t opcode, int32_t index, intptr_t value, void *ptr, float opt);
typedef struct ReqVstAEffect {
    int32_t magic;
    intptr_t (*dispatcher)(struct ReqVstAEffect *e, int32_t op, int32_t idx, intptr_t val, void *ptr, float opt);
    void (*process)(struct ReqVstAEffect *e, float **in, float **out, int32_t frames);
    void (*set_param)(struct ReqVstAEffect *e, int32_t idx, float val);
    float (*get_param)(struct ReqVstAEffect *e, int32_t idx);
    int32_t num_programs;
    int32_t num_params;
    int32_t num_inputs;
    int32_t num_outputs;
    int32_t flags;
} ReqVstAEffect;

typedef ReqVstAEffect *(*vst_entry_t)(vst_host_cb_t cb);

typedef struct ReqVstRect {
    int16_t top;
    int16_t left;
    int16_t bottom;
    int16_t right;
} ReqVstRect;

static intptr_t req_vst_host_cb(void *effect, int32_t opcode, int32_t index, intptr_t value, void *ptr, float opt) {
    (void)effect; (void)index; (void)value; (void)opt;
    if (opcode == 1) return 2400; // audioMasterVersion
    if (opcode == 16) return 44100; // audioMasterGetSampleRate
    if (opcode == 17) return 512; // audioMasterGetBlockSize
    if (opcode == 32 && ptr) { memcpy(ptr, "RequiemDAW", 11); return 1; }
    if (opcode == 33 && ptr) { memcpy(ptr, "RequiemDAW", 11); return 1; }
    return 0;
}

typedef struct ReqVstEditorArgs {
    wchar_t dll_path[1024];
    wchar_t title[256];
} ReqVstEditorArgs;

static LRESULT CALLBACK req_vst_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_CLOSE) {
        DestroyWindow(hwnd);
        return 0;
    }
    if (msg == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static DWORD WINAPI req_vst_sta_thread(LPVOID raw) {
    ReqVstEditorArgs *args = (ReqVstEditorArgs *)raw;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    HMODULE mod = LoadLibraryW(args->dll_path);
    if (!mod) {
        free(args);
        CoUninitialize();
        return 1;
    }
    vst_entry_t entry = (vst_entry_t)(void *)GetProcAddress(mod, "VSTPluginMain");
    if (!entry) entry = (vst_entry_t)(void *)GetProcAddress(mod, "main");
    if (!entry) {
        FreeLibrary(mod);
        free(args);
        CoUninitialize();
        return 2;
    }

    ReqVstAEffect *fx = entry(req_vst_host_cb);
    if (!fx || !fx->dispatcher) {
        FreeLibrary(mod);
        free(args);
        CoUninitialize();
        return 3;
    }

    fx->dispatcher(fx, 0, 0, 0, NULL, 0.0f);       // effOpen
    fx->dispatcher(fx, 10, 0, 0, NULL, 44100.0f);  // effSetSampleRate
    fx->dispatcher(fx, 11, 0, 512, NULL, 0.0f);    // effSetBlockSize
    fx->dispatcher(fx, 12, 0, 1, NULL, 0.0f);      // effMainsChanged(on)

    ReqVstRect *er = NULL;
    fx->dispatcher(fx, 13, 0, 0, &er, 0.0f);       // effEditGetRect
    int w = 720, h = 480;
    if (er && er->right > er->left && er->bottom > er->top) {
        w = er->right - er->left;
        h = er->bottom - er->top;
    }

    WNDCLASSW wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc   = req_vst_wnd_proc;
    wc.hInstance     = GetModuleHandleW(NULL);
    wc.lpszClassName = L"RequiemVstEditorWnd";
    wc.hCursor       = LoadCursorW(NULL, IDC_ARROW);
    RegisterClassW(&wc);

    RECT wr = { 0, 0, w, h };
    AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW, FALSE);
    HWND hwnd = CreateWindowExW(
        0, L"RequiemVstEditorWnd", args->title,
        WS_OVERLAPPEDWINDOW | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT,
        wr.right - wr.left, wr.bottom - wr.top,
        NULL, NULL, wc.hInstance, NULL
    );

    if (hwnd) {
        fx->dispatcher(fx, 14, 0, 0, (void *)hwnd, 0.0f); // effEditOpen
        SetTimer(hwnd, 1, 25, NULL);
        MSG m;
        while (GetMessageW(&m, NULL, 0, 0) > 0) {
            if (m.message == WM_TIMER) {
                fx->dispatcher(fx, 19, 0, 0, NULL, 0.0f); // effEditIdle
            }
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        fx->dispatcher(fx, 15, 0, 0, NULL, 0.0f); // effEditClose
    }

    fx->dispatcher(fx, 12, 0, 0, NULL, 0.0f); // effMainsChanged(off)
    fx->dispatcher(fx, 1, 0, 0, NULL, 0.0f);  // effClose
    FreeLibrary(mod);
    free(args);
    CoUninitialize();
    return 0;
}

int32_t req_vst_open_editor(const uint8_t *path_utf8, size_t path_len, const uint8_t *title_utf8, size_t title_len) {
    if (!path_utf8 || path_len == 0) return 0;
    ReqVstEditorArgs *args = (ReqVstEditorArgs *)calloc(1, sizeof(ReqVstEditorArgs));
    if (!args) return 0;
    int pn = MultiByteToWideChar(CP_UTF8, 0, (const char *)path_utf8, (int)path_len, args->dll_path, 1023);
    if (pn <= 0) { free(args); return 0; }
    args->dll_path[pn] = L'\0';
    if (title_utf8 && title_len > 0) {
        int tn = MultiByteToWideChar(CP_UTF8, 0, (const char *)title_utf8, (int)title_len, args->title, 255);
        args->title[tn > 0 ? tn : 0] = L'\0';
    } else {
        wcscpy_s(args->title, 256, L"Requiem VST Editor");
    }
    HANDLE th = CreateThread(NULL, 0, req_vst_sta_thread, args, 0, NULL);
    if (!th) { free(args); return 0; }
    CloseHandle(th);
    return 1;
}

// ============================================================================
// 4. Environment Path Helpers (UTF-8)
// ============================================================================

int32_t req_get_env_path(int32_t kind, uint8_t *out, size_t out_cap) {
    // kind: 0 = APPDATA, 1 = USERPROFILE, 2 = FL Studio Install Path, 3 = Image-Line Shared Data Path
    wchar_t buf[1024];
    if (kind == 2) {
        if (!find_fl_install_dir_w(buf, 1024)) return 0;
        return copy_wide_to_utf8(buf, out, out_cap);
    }
    if (kind == 3) {
        if (!find_fl_data_dir_w(buf, 1024)) return 0;
        return copy_wide_to_utf8(buf, out, out_cap);
    }
    const wchar_t *name = (kind == 0) ? L"APPDATA" : L"USERPROFILE";
    DWORD n = GetEnvironmentVariableW(name, buf, 1024);
    if (n == 0 || n >= 1024) return 0;
    return copy_wide_to_utf8(buf, out, out_cap);
}

// ============================================================================
// 5. Fast Safe VST Binary Probe + Explorer Reveal + Windows Right-Click Poll
// ============================================================================

// Returns: 0 = missing/broken, 1 = valid 64-bit VST2 DLL, 2 = valid VST3 bundle/file
int32_t req_vst_probe(const uint8_t *path_utf8, size_t path_len) {
    if (!path_utf8 || path_len == 0) return 0;
    wchar_t wpath[1024];
    int n = MultiByteToWideChar(CP_UTF8, 0, (const char *)path_utf8, (int)path_len, wpath, 1023);
    if (n <= 0) return 0;
    wpath[n] = L'\0';

    DWORD attr = GetFileAttributesW(wpath);
    if (attr == INVALID_FILE_ATTRIBUTES) return 0;

    // Check if it ends with .vst3
    if (n >= 5 && _wcsicmp(wpath + n - 5, L".vst3") == 0) {
        return 2;
    }

    // For VST2 .dll: safely load without executing DllMain (DONT_RESOLVE_DLL_REFERENCES)
    // and check for VSTPluginMain or main export!
    HMODULE mod = LoadLibraryExW(wpath, NULL, DONT_RESOLVE_DLL_REFERENCES);
    if (!mod) return 0;
    FARPROC e1 = GetProcAddress(mod, "VSTPluginMain");
    FARPROC e2 = GetProcAddress(mod, "main");
    FreeLibrary(mod);
    return (e1 || e2) ? 1 : 0;
}

int32_t req_reveal_in_explorer(const uint8_t *path_utf8, size_t path_len) {
    if (!path_utf8 || path_len == 0) return 0;
    wchar_t wpath[1024];
    int n = MultiByteToWideChar(CP_UTF8, 0, (const char *)path_utf8, (int)path_len, wpath, 1023);
    if (n <= 0) return 0;
    wpath[n] = L'\0';
    // Normalize forward slashes to backslashes for explorer /select
    for (int i = 0; i < n; i++) {
        if (wpath[i] == L'/') wpath[i] = L'\\';
    }
    wchar_t arg[1100];
    wcscpy_s(arg, 1100, L"/select,\"");
    wcscat_s(arg, 1100, wpath);
    wcscat_s(arg, 1100, L"\"");
    HINSTANCE res = ShellExecuteW(NULL, L"open", L"explorer.exe", arg, NULL, SW_SHOWNORMAL);
    return ((intptr_t)res > 32) ? 1 : 0;
}

static int g_prev_rbtn = 0;

// Edge-triggered Windows right-click detector for our foreground Requiem window.
// Writes logical (DPI-unscaled) client coordinates into out_xy[0]=x, out_xy[1]=y and returns 1 on press.
int32_t req_poll_right_click(float *out_xy, size_t out_len) {
    if (!out_xy || out_len < 2) return 0;
    int down = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) ? 1 : 0;
    int edge = (down && !g_prev_rbtn) ? 1 : 0;
    g_prev_rbtn = down;
    if (!edge) return 0;

    HWND fg = GetForegroundWindow();
    if (!fg) return 0;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    if (pid != GetCurrentProcessId()) return 0;

    POINT pt;
    if (!GetCursorPos(&pt)) return 0;
    if (!ScreenToClient(fg, &pt)) return 0;

    RECT rc;
    GetClientRect(fg, &rc);
    if (pt.x < 0 || pt.y < 0 || pt.x >= rc.right || pt.y >= rc.bottom) return 0;

    UINT dpi = 96;
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    if (u32) {
        typedef UINT (WINAPI *get_dpi_fn)(HWND);
        get_dpi_fn fn = (get_dpi_fn)(void *)GetProcAddress(u32, "GetDpiForWindow");
        if (fn) {
            UINT d = fn(fg);
            if (d >= 72 && d <= 480) dpi = d;
        }
    }
    float scale = (float)dpi / 96.0f;
    out_xy[0] = (float)pt.x / scale;
    out_xy[1] = (float)pt.y / scale;
    return 1;
}

// ============================================================================
// 6. Live Hardware USB MIDI Keyboard Input (winmm midiInOpen + Lock-Free Ring)
// ============================================================================

#define REQ_MIDI_CAP  256u
#define REQ_MIDI_MASK (REQ_MIDI_CAP - 1u)
static uint32_t       g_midi_ring[REQ_MIDI_CAP];
static volatile LONG  g_midi_w = 0;
static volatile LONG  g_midi_r = 0;
static HMIDIIN        g_midi_in = NULL;

static void CALLBACK req_midi_cb(HMIDIIN hmi, UINT msg, DWORD_PTR inst, DWORD_PTR p1, DWORD_PTR p2) {
    (void)hmi; (void)inst; (void)p2;
    if (msg == MIM_DATA) {
        uint32_t raw = (uint32_t)p1;
        // Drop System Realtime (0xF8 Clock / 0xFE Active Sensing) so clock bursts never drop NoteOffs!
        if ((raw & 0xF0u) == 0xF0u) return;
        LONG w = InterlockedCompareExchange(&g_midi_w, 0, 0);
        LONG r = InterlockedCompareExchange(&g_midi_r, 0, 0);
        if ((uint32_t)(w - r) < REQ_MIDI_CAP - 1u) {
            g_midi_ring[(uint32_t)w & REQ_MIDI_MASK] = raw;
            InterlockedExchange(&g_midi_w, w + 1);
        }
    }
}

int32_t req_midi_start(void) {
    if (g_midi_in) return 1;
    if (midiInGetNumDevs() == 0) return 0;
    if (midiInOpen(&g_midi_in, 0, (DWORD_PTR)req_midi_cb, 0, CALLBACK_FUNCTION) != MMSYSERR_NOERROR) {
        g_midi_in = NULL;
        return 0;
    }
    midiInStart(g_midi_in);
    return 1;
}

void req_midi_stop(void) {
    if (!g_midi_in) return;
    midiInStop(g_midi_in);
    midiInReset(g_midi_in);
    midiInClose(g_midi_in);
    g_midi_in = NULL;
}

uint32_t req_midi_poll(void) {
    LONG r = InterlockedCompareExchange(&g_midi_r, 0, 0);
    LONG w = InterlockedCompareExchange(&g_midi_w, 0, 0);
    if (r == w) return 0;
    uint32_t ev = g_midi_ring[(uint32_t)r & REQ_MIDI_MASK];
    InterlockedExchange(&g_midi_r, r + 1);
    return ev;
}

// ============================================================================
// 6b. Hardware MIDI Output (winmm midiOutOpen / midiOutShortMsg)
// ============================================================================

static HMIDIOUT g_midi_out = NULL;
static SRWLOCK  g_midi_out_lock = SRWLOCK_INIT;

int32_t req_midi_out_open(void) {
    AcquireSRWLockShared(&g_midi_out_lock);
    if (g_midi_out != NULL) {
        ReleaseSRWLockShared(&g_midi_out_lock);
        return 1;
    }
    ReleaseSRWLockShared(&g_midi_out_lock);
    if (midiOutGetNumDevs() == 0) return 0;
    HMIDIOUT hmo = NULL;
    if (midiOutOpen(&hmo, 0, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR || !hmo) {
        return 0;
    }
    HMIDIOUT dup = NULL;
    AcquireSRWLockExclusive(&g_midi_out_lock);
    if (g_midi_out == NULL) {
        g_midi_out = hmo;
    } else {
        dup = hmo;
    }
    ReleaseSRWLockExclusive(&g_midi_out_lock);
    if (dup) midiOutClose(dup);
    return 1;
}

void req_midi_out_close(void) {
    AcquireSRWLockExclusive(&g_midi_out_lock);
    HMIDIOUT hmo = g_midi_out;
    g_midi_out = NULL;
    ReleaseSRWLockExclusive(&g_midi_out_lock);
    if (hmo) {
        midiOutReset(hmo);
        midiOutClose(hmo);
    }
}

void req_midi_out_send(uint32_t status, uint32_t data1, uint32_t data2) {
    if (!TryAcquireSRWLockShared(&g_midi_out_lock)) return;
    if (g_midi_out) {
        DWORD msg = (DWORD)((status & 0xFFu) | ((data1 & 0x7Fu) << 8) | ((data2 & 0x7Fu) << 16));
        midiOutShortMsg(g_midi_out, msg);
    }
    ReleaseSRWLockShared(&g_midi_out_lock);
}

// ============================================================================
// 7. Smooth Middle-Mouse Drag Panning + Window Maximize Persistence
// ============================================================================

static int   g_mbtn_prev = 0;
static float g_mbtn_last_x = 0.0f;
static float g_mbtn_last_y = 0.0f;

// out_vals: [0]=x, [1]=y, [2]=dx, [3]=dy. Returns 1 while dragging with middle mouse.
int32_t req_poll_middle_drag(float *out_vals, size_t out_len) {
    if (!out_vals || out_len < 4) return 0;
    int down = (GetAsyncKeyState(VK_MBUTTON) & 0x8000) ? 1 : 0;
    if (!down) {
        g_mbtn_prev = 0;
        return 0;
    }
    HWND fg = GetForegroundWindow();
    if (!fg) { g_mbtn_prev = 0; return 0; }
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    if (pid != GetCurrentProcessId()) { g_mbtn_prev = 0; return 0; }

    POINT pt;
    if (!GetCursorPos(&pt) || !ScreenToClient(fg, &pt)) return 0;

    UINT dpi = 96;
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    if (u32) {
        typedef UINT (WINAPI *get_dpi_fn)(HWND);
        get_dpi_fn fn = (get_dpi_fn)(void *)GetProcAddress(u32, "GetDpiForWindow");
        if (fn) {
            UINT d = fn(fg);
            if (d >= 72 && d <= 480) dpi = d;
        }
    }
    float scale = (float)dpi / 96.0f;
    float lx = (float)pt.x / scale;
    float ly = (float)pt.y / scale;
    if (!g_mbtn_prev) {
        g_mbtn_prev = 1;
        g_mbtn_last_x = lx;
        g_mbtn_last_y = ly;
        return 0;
    }
    float dx = lx - g_mbtn_last_x;
    float dy = ly - g_mbtn_last_y;
    g_mbtn_last_x = lx;
    g_mbtn_last_y = ly;
    if (fabsf(dx) < 0.05f && fabsf(dy) < 0.05f) return 0;
    out_vals[0] = lx;
    out_vals[1] = ly;
    out_vals[2] = dx;
    out_vals[3] = dy;
    return 1;
}

static HWND g_own_hwnd_found = NULL;
static int  g_last_maximized = 1;

static BOOL CALLBACK enum_own_win_cb(HWND hw, LPARAM lp) {
    DWORD target_pid = (DWORD)lp;
    DWORD pid = 0;
    GetWindowThreadProcessId(hw, &pid);
    if (pid == target_pid && IsWindowVisible(hw) && GetWindow(hw, GW_OWNER) == NULL) {
        LONG style = GetWindowLongW(hw, GWL_STYLE);
        if ((style & WS_CHILD) == 0) {
            g_own_hwnd_found = hw;
            return FALSE;
        }
    }
    return TRUE;
}

static HWND find_own_main_hwnd(void) {
    if (g_own_hwnd_found && IsWindow(g_own_hwnd_found) && IsWindowVisible(g_own_hwnd_found)) {
        return g_own_hwnd_found;
    }
    g_own_hwnd_found = NULL;
    EnumWindows(enum_own_win_cb, (LPARAM)GetCurrentProcessId());
    if (g_own_hwnd_found) return g_own_hwnd_found;
    HWND fg = GetForegroundWindow();
    if (fg) {
        DWORD pid = 0;
        GetWindowThreadProcessId(fg, &pid);
        if (pid == GetCurrentProcessId()) return fg;
    }
    return NULL;
}

void req_maximize_window(void) {
    HWND hw = find_own_main_hwnd();
    if (hw) {
        ShowWindow(hw, SW_MAXIMIZE);
        g_last_maximized = IsZoomed(hw) ? 1 : 1;
    }
}

int32_t req_is_maximized(void) {
    HWND hw = find_own_main_hwnd();
    if (hw && IsWindow(hw)) {
        g_last_maximized = IsZoomed(hw) ? 1 : 0;
    }
    return g_last_maximized;
}

// ============================================================================
// 7. In-Process Thread WH_GETMESSAGE Mouse Wheel Hook (Exact WM_MOUSEWHEEL)
// ============================================================================

static HHOOK         g_wheel_hook = NULL;
static volatile LONG g_wheel_delta = 0;
static volatile LONG g_wheel_hdelta = 0;
static volatile LONG g_wheel_mods = 0;

static LRESULT CALLBACK req_wheel_getmsg_proc(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION && wp == PM_REMOVE && lp) {
        MSG *m = (MSG *)lp;
        if (m->message == WM_LBUTTONDBLCLK) {
            // Convert rapid second clicks into normal WM_LBUTTONDOWN so fast button tapping never drops!
            m->message = WM_LBUTTONDOWN;
        } else if (m->message == WM_MOUSEWHEEL) {
            int16_t d = (int16_t)HIWORD(m->wParam);
            InterlockedExchangeAdd(&g_wheel_delta, (LONG)d);
            LONG mods = 0;
            if (GetKeyState(VK_CONTROL) & 0x8000) mods |= 1;
            if (GetKeyState(VK_SHIFT)   & 0x8000) mods |= 2;
            if (GetKeyState(VK_MENU)    & 0x8000) mods |= 4;
            InterlockedExchange(&g_wheel_mods, mods);
        } else if (m->message == WM_MOUSEHWHEEL) {
            int16_t d = (int16_t)HIWORD(m->wParam);
            InterlockedExchangeAdd(&g_wheel_hdelta, (LONG)d);
        }
    }
    return CallNextHookEx(g_wheel_hook, code, wp, lp);
}

static void ensure_wheel_hook(void) {
    if (!g_wheel_hook) {
        g_wheel_hook = SetWindowsHookExW(WH_GETMESSAGE, req_wheel_getmsg_proc, NULL, GetCurrentThreadId());
    }
}

// out_vals: [logical_x, logical_y, v_notches (+up / -down), h_notches, mods_mask (1=Ctrl, 2=Shift), win_w, win_h]
int32_t req_poll_wheel(float *out_vals, size_t out_len) {
    ensure_wheel_hook();
    if (!out_vals || out_len < 7) return 0;
    LONG dv = InterlockedExchange(&g_wheel_delta, 0);
    LONG dh = InterlockedExchange(&g_wheel_hdelta, 0);
    if (dv == 0 && dh == 0) return 0;

    HWND fg = GetForegroundWindow();
    if (!fg) return 0;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    if (pid != GetCurrentProcessId()) return 0;

    POINT pt;
    if (!GetCursorPos(&pt)) return 0;
    if (!ScreenToClient(fg, &pt)) return 0;
    RECT rc;
    if (!GetClientRect(fg, &rc)) return 0;

    UINT dpi = 96;
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    if (u32) {
        typedef UINT (WINAPI *get_dpi_fn)(HWND);
        get_dpi_fn fn = (get_dpi_fn)(void *)GetProcAddress(u32, "GetDpiForWindow");
        if (fn) {
            UINT d = fn(fg);
            if (d >= 72 && d <= 480) dpi = d;
        }
    }
    float scale = (float)dpi / 96.0f;
    out_vals[0] = (float)pt.x / scale;
    out_vals[1] = (float)pt.y / scale;
    out_vals[2] = (float)dv / 120.0f;
    out_vals[3] = (float)dh / 120.0f;
    out_vals[4] = (float)InterlockedCompareExchange(&g_wheel_mods, 0, 0);
    out_vals[5] = (float)(rc.right - rc.left) / scale;
    out_vals[6] = (float)(rc.bottom - rc.top) / scale;
    return 1;
}

uint64_t req_monotonic_ms(void) {
    return (uint64_t)GetTickCount64();
}

uint64_t req_monotonic_us(void) {
    static volatile LONGLONG s_qpc_freq = 0;
    LONGLONG freq_ll = InterlockedCompareExchange64(&s_qpc_freq, 0, 0);
    if (freq_ll == 0) {
        LARGE_INTEGER fi;
        if (QueryPerformanceFrequency(&fi) && fi.QuadPart > 0) {
            freq_ll = fi.QuadPart;
            InterlockedCompareExchange64(&s_qpc_freq, freq_ll, 0);
        }
    }
    LARGE_INTEGER now;
    if (freq_ll <= 0 || !QueryPerformanceCounter(&now)) {
        return (uint64_t)GetTickCount64() * 1000ULL;
    }
    uint64_t ticks = (uint64_t)now.QuadPart;
    uint64_t freq  = (uint64_t)freq_ll;
    uint64_t secs  = ticks / freq;
    uint64_t rem   = ticks % freq;
    return secs * 1000000ULL + (rem * 1000000ULL) / freq;
}

// ============================================================================
// 8. Hidden Native Transcoder (MP3 320k, OGG Vorbis + VGM LOOPSTART, FLAC, M4A)
// ============================================================================

// fmt_kind: 0=MP3 320k, 1=OGG Vorbis, 2=FLAC, 3=M4A AAC
int32_t req_transcode_audio(
    const uint8_t *in_wav, size_t in_len,
    const uint8_t *out_path, size_t out_len,
    int32_t fmt_kind,
    uint32_t sample_rate,
    uint32_t loop_start,
    uint32_t loop_len
) {
    if (!in_wav || in_len == 0 || !out_path || out_len == 0) return 0;
    wchar_t win_in[1024], win_out[1024];
    int n1 = MultiByteToWideChar(CP_UTF8, 0, (const char *)in_wav, (int)in_len, win_in, 1023);
    int n2 = MultiByteToWideChar(CP_UTF8, 0, (const char *)out_path, (int)out_len, win_out, 1023);
    if (n1 <= 0 || n2 <= 0) return 0;
    win_in[n1] = L'\0';
    win_out[n2] = L'\0';
    // Reject quotes / trailing backslashes / control chars to prevent ffmpeg argument injection!
    for (int i = 0; i < n1; i++) {
        if (win_in[i] == L'"' || win_in[i] < 32) return 0;
    }
    for (int i = 0; i < n2; i++) {
        if (win_out[i] == L'"' || win_out[i] < 32) return 0;
    }
    if (win_in[n1 - 1] == L'\\' || win_out[n2 - 1] == L'\\') return 0;

    const wchar_t *codec = L"-c:a libmp3lame -b:a 320k";
    if (fmt_kind == 1) codec = L"-c:a libvorbis -q:a 7";
    else if (fmt_kind == 2) codec = L"-c:a flac -compression_level 8";
    else if (fmt_kind == 3) codec = L"-c:a aac -b:a 256k";

    wchar_t meta[256];
    meta[0] = L'\0';
    if (loop_len > 0 && (fmt_kind == 1 || fmt_kind == 2)) {
        swprintf(meta, 256, L"-metadata LOOPSTART=%u -metadata LOOPLENGTH=%u ", loop_start, loop_len);
    }

    wchar_t cmd[4096];
    swprintf(cmd, 4096, L"ffmpeg -y -v error -i \"%ls\" -ar %u %ls%ls \"%ls\"",
             win_in, sample_rate > 0 ? sample_rate : 44100u, meta, codec, win_out);

    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    memset(&pi, 0, sizeof(pi));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;

    if (!CreateProcessW(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        return 0;
    }
    WaitForSingleObject(pi.hProcess, 60000);
    DWORD exit_code = 1;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return (exit_code == 0) ? 1 : 0;
}
