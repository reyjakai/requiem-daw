// RequiemDAW Native Unix/Linux/macOS Bridge:
// - Real-time lock-free SPSC stereo ALSA playback & capture via runtime dlopen("libasound.so.2")
//   (works automatically on ALSA, PipeWire, and PulseAudio with zero link-time libasound dependency)
// - Native ffmpeg multi-format audio transcoder (MP3 320k, OGG Vorbis + VGM LOOPSTART, FLAC, M4A)
// - Native zenity file/folder dialogs & xdg-open file manager reveal

#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>
#include <time.h>

#if defined(__linux__)
#include <dlfcn.h>
#include <pthread.h>
#include <unistd.h>
#include <sys/wait.h>
#include <errno.h>

// ============================================================================
// 1. Dynamic ALSA Playback & Capture (libasound.so.2 via dlopen)
// ============================================================================

typedef struct _snd_pcm snd_pcm_t;
typedef long snd_pcm_sframes_t;
typedef unsigned long snd_pcm_uframes_t;

#define SND_PCM_STREAM_PLAYBACK 0
#define SND_PCM_STREAM_CAPTURE  1
#define SND_PCM_FORMAT_S16_LE   2
#define SND_PCM_ACCESS_RW_INTERLEAVED 3

typedef int (*fn_pcm_open)(snd_pcm_t **, const char *, int, int);
typedef int (*fn_pcm_close)(snd_pcm_t *);
typedef int (*fn_pcm_set_params)(snd_pcm_t *, int, int, unsigned int, unsigned int, int, unsigned int);
typedef snd_pcm_sframes_t (*fn_pcm_writei)(snd_pcm_t *, const void *, snd_pcm_uframes_t);
typedef snd_pcm_sframes_t (*fn_pcm_readi)(snd_pcm_t *, void *, snd_pcm_uframes_t);
typedef int (*fn_pcm_recover)(snd_pcm_t *, int, int);
typedef int (*fn_pcm_drop)(snd_pcm_t *);

static void *g_alsa_dl = NULL;
static fn_pcm_open       p_pcm_open = NULL;
static fn_pcm_close      p_pcm_close = NULL;
static fn_pcm_set_params p_pcm_set_params = NULL;
static fn_pcm_writei     p_pcm_writei = NULL;
static fn_pcm_readi      p_pcm_readi = NULL;
static fn_pcm_recover    p_pcm_recover = NULL;
static fn_pcm_drop       p_pcm_drop = NULL;

typedef struct snd_rawmidi snd_rawmidi_t;
typedef int (*fn_rawmidi_open)(snd_rawmidi_t **, snd_rawmidi_t **, const char *, int);
typedef int (*fn_rawmidi_close)(snd_rawmidi_t *);
typedef ssize_t (*fn_rawmidi_write)(snd_rawmidi_t *, const void *, size_t);
typedef int (*fn_rawmidi_drain)(snd_rawmidi_t *);

static fn_rawmidi_open  p_rawmidi_open = NULL;
static fn_rawmidi_close p_rawmidi_close = NULL;
static fn_rawmidi_write p_rawmidi_write = NULL;
static fn_rawmidi_drain p_rawmidi_drain = NULL;
static pthread_mutex_t  g_rawmidi_mtx = PTHREAD_MUTEX_INITIALIZER;
static snd_rawmidi_t   *g_rawmidi_out = NULL;

static int load_alsa(void) {
    if (g_alsa_dl) return p_pcm_open != NULL;
    g_alsa_dl = dlopen("libasound.so.2", RTLD_LAZY);
    if (!g_alsa_dl) g_alsa_dl = dlopen("libasound.so", RTLD_LAZY);
    if (!g_alsa_dl) return 0;
    p_pcm_open       = (fn_pcm_open)dlsym(g_alsa_dl, "snd_pcm_open");
    p_pcm_close      = (fn_pcm_close)dlsym(g_alsa_dl, "snd_pcm_close");
    p_pcm_set_params = (fn_pcm_set_params)dlsym(g_alsa_dl, "snd_pcm_set_params");
    p_pcm_writei     = (fn_pcm_writei)dlsym(g_alsa_dl, "snd_pcm_writei");
    p_pcm_readi      = (fn_pcm_readi)dlsym(g_alsa_dl, "snd_pcm_readi");
    p_pcm_recover    = (fn_pcm_recover)dlsym(g_alsa_dl, "snd_pcm_recover");
    p_pcm_drop       = (fn_pcm_drop)dlsym(g_alsa_dl, "snd_pcm_drop");
    p_rawmidi_open   = (fn_rawmidi_open)dlsym(g_alsa_dl, "snd_rawmidi_open");
    p_rawmidi_close  = (fn_rawmidi_close)dlsym(g_alsa_dl, "snd_rawmidi_close");
    p_rawmidi_write  = (fn_rawmidi_write)dlsym(g_alsa_dl, "snd_rawmidi_write");
    p_rawmidi_drain  = (fn_rawmidi_drain)dlsym(g_alsa_dl, "snd_rawmidi_drain");
    return (p_pcm_open && p_pcm_close && p_pcm_set_params && p_pcm_writei && p_pcm_recover);
}

#define REQ_RING_CAP   32768u
#define REQ_RING_MASK  (REQ_RING_CAP - 1u)
#define REQ_BLK_FRAMES 512u

static float g_out_l[REQ_RING_CAP];
static float g_out_r[REQ_RING_CAP];
static _Atomic uint32_t g_out_w = 0;
static _Atomic uint32_t g_out_r_idx = 0;
static _Atomic int      g_out_run = 0;
static _Atomic int      g_out_flush_req = 0;
static _Atomic uint32_t g_underruns = 0;
static pthread_t g_out_thr;
static uint32_t  g_out_sr = 44100u;

static inline int16_t f32_to_i16(float x) {
    if (!(x == x)) return 0;
    if (x > 1.0f) x = 1.0f;
    else if (x < -1.0f) x = -1.0f;
    return (int16_t)(x * 32767.0f);
}

static void *alsa_out_thread(void *arg) {
    (void)arg;
    snd_pcm_t *pcm = NULL;
    if (p_pcm_open(&pcm, "default", SND_PCM_STREAM_PLAYBACK, 0) < 0 || !pcm) {
        atomic_store(&g_out_run, 0);
        return NULL;
    }
    if (p_pcm_set_params(pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 2, g_out_sr, 1, 25000) < 0) {
        p_pcm_close(pcm);
        atomic_store(&g_out_run, 0);
        return NULL;
    }

    int16_t buf[REQ_BLK_FRAMES * 2u];
    float last_l = 0.0f, last_r = 0.0f;
    int was_active = 0;
    int fade_in = 1;
    while (atomic_load(&g_out_run) != 0) {
        uint32_t r = atomic_load(&g_out_r_idx);
        uint32_t w = atomic_load(&g_out_w);
        int flushed = (atomic_exchange(&g_out_flush_req, 0) != 0);
        if (flushed) {
            r = w;
            atomic_store(&g_out_r_idx, r);
            fade_in = 1;
        }
        uint32_t avail = w - r;
        if (avail > REQ_RING_CAP) avail = 0;
        uint32_t n = avail < REQ_BLK_FRAMES ? avail : REQ_BLK_FRAMES;
        if (!flushed && n < REQ_BLK_FRAMES && (n > 0 || was_active)) {
            atomic_fetch_add(&g_underruns, 1u);
        }

        float max_abs = 0.0f;
        for (uint32_t i = 0; i < n; i++) {
            uint32_t idx = (r + i) & REQ_RING_MASK;
            float fl = g_out_l[idx];
            float fr = g_out_r[idx];
            if (!(fl == fl)) fl = 0.0f;
            if (!(fr == fr)) fr = 0.0f;
            if (fade_in && i < 32u) {
                float g = (float)(i + 1u) / 32.0f;
                fl *= g;
                fr *= g;
            }
            float al = fl < 0.0f ? -fl : fl;
            float ar = fr < 0.0f ? -fr : fr;
            float a = al > ar ? al : ar;
            if (a > max_abs) max_abs = a;
            buf[i * 2u]      = f32_to_i16(fl);
            buf[i * 2u + 1u] = f32_to_i16(fr);
            last_l = fl;
            last_r = fr;
        }
        if (n > 0) {
            fade_in = 0;
            atomic_store(&g_out_r_idx, r + n);
        }
        if (n < REQ_BLK_FRAMES) {
            uint32_t rem = REQ_BLK_FRAMES - n;
            uint32_t ramp = rem < 64u ? rem : 64u;
            for (uint32_t k = 0; k < ramp; k++) {
                float g = 1.0f - (float)(k + 1u) / (float)ramp;
                buf[(n + k) * 2u]      = f32_to_i16(last_l * g);
                buf[(n + k) * 2u + 1u] = f32_to_i16(last_r * g);
            }
            for (uint32_t i = n + ramp; i < REQ_BLK_FRAMES; i++) {
                buf[i * 2u] = 0;
                buf[i * 2u + 1u] = 0;
            }
            last_l = 0.0f;
            last_r = 0.0f;
            was_active = 0;
            fade_in = 1;
        } else {
            was_active = (max_abs > 0.0005f) ? 1 : 0;
        }

        snd_pcm_sframes_t written = p_pcm_writei(pcm, buf, REQ_BLK_FRAMES);
        if (written < 0) {
            p_pcm_recover(pcm, (int)written, 1);
        }
    }
    if (p_pcm_drop) p_pcm_drop(pcm);
    p_pcm_close(pcm);
    return NULL;
}

int32_t req_audio_start(uint32_t sample_rate) {
    if (atomic_load(&g_out_run) != 0) return 1;
    if (!load_alsa()) return 0;
    g_out_sr = sample_rate > 8000u ? sample_rate : 44100u;
    atomic_store(&g_out_r_idx, 0u);
    atomic_store(&g_out_w, 0u);
    atomic_store(&g_out_run, 1);
    if (pthread_create(&g_out_thr, NULL, alsa_out_thread, NULL) != 0) {
        atomic_store(&g_out_run, 0);
        return 0;
    }
    return 1;
}

void req_audio_stop(void) {
    if (atomic_load(&g_out_run) == 0) return;
    atomic_store(&g_out_run, 0);
    pthread_join(g_out_thr, NULL);
}

uint32_t req_audio_queued_frames(void) {
    uint32_t r = atomic_load(&g_out_r_idx);
    uint32_t w = atomic_load(&g_out_w);
    uint32_t q = w - r;
    return q > REQ_RING_CAP ? 0u : q;
}

uint32_t req_audio_push(const float *left, size_t left_len, const float *right, size_t right_len) {
    uint32_t n = (uint32_t)(left_len < right_len ? left_len : right_len);
    if (n == 0 || !left || !right) return 0;
    uint32_t r = atomic_load(&g_out_r_idx);
    uint32_t w = atomic_load(&g_out_w);
    uint32_t used = w - r;
    if (used >= REQ_RING_CAP) return 0;
    uint32_t free_sp = REQ_RING_CAP - used - 1u;
    if (n > free_sp) n = free_sp;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t idx = (w + i) & REQ_RING_MASK;
        g_out_l[idx] = left[i];
        g_out_r[idx] = right[i];
    }
    atomic_store(&g_out_w, w + n);
    return n;
}

void req_audio_flush(void) {
    atomic_store(&g_out_flush_req, 1);
}

uint32_t req_audio_underruns(void) {
    return atomic_load(&g_underruns);
}

// Live ALSA Capture (for guitar/vocal input monitoring & recording on Linux)
static float g_in_l[REQ_RING_CAP];
static float g_in_r[REQ_RING_CAP];
static _Atomic uint32_t g_in_w = 0;
static _Atomic uint32_t g_in_r = 0;
static _Atomic int      g_in_run = 0;
static pthread_t g_in_thr;
static uint32_t  g_in_sr = 44100u;

static void *alsa_in_thread(void *arg) {
    (void)arg;
    snd_pcm_t *pcm = NULL;
    if (!p_pcm_readi || p_pcm_open(&pcm, "default", SND_PCM_STREAM_CAPTURE, 0) < 0 || !pcm) {
        atomic_store(&g_in_run, 0);
        return NULL;
    }
    unsigned int ch = 2;
    if (p_pcm_set_params(pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 2, g_in_sr, 1, 25000) < 0) {
        ch = 1;
        if (p_pcm_set_params(pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 1, g_in_sr, 1, 25000) < 0) {
            p_pcm_close(pcm);
            atomic_store(&g_in_run, 0);
            return NULL;
        }
    }
    int16_t buf[REQ_BLK_FRAMES * 2u];
    while (atomic_load(&g_in_run) != 0) {
        snd_pcm_sframes_t got = p_pcm_readi(pcm, buf, REQ_BLK_FRAMES);
        if (got < 0) {
            p_pcm_recover(pcm, (int)got, 1);
            continue;
        }
        if (got == 0) continue;
        uint32_t r = atomic_load(&g_in_r);
        uint32_t w = atomic_load(&g_in_w);
        uint32_t used = w - r;
        if (used >= REQ_RING_CAP) continue;
        uint32_t free_sp = REQ_RING_CAP - used - 1u;
        uint32_t n = (uint32_t)got < free_sp ? (uint32_t)got : free_sp;
        for (uint32_t i = 0; i < n; i++) {
            uint32_t idx = (w + i) & REQ_RING_MASK;
            float fl = (float)buf[i * ch] / 32768.0f;
            float fr = (ch > 1u) ? ((float)buf[i * ch + 1u] / 32768.0f) : fl;
            g_in_l[idx] = fl;
            g_in_r[idx] = fr;
        }
        atomic_store(&g_in_w, w + n);
    }
    if (p_pcm_drop) p_pcm_drop(pcm);
    p_pcm_close(pcm);
    return NULL;
}

int32_t req_audio_in_start(uint32_t sample_rate) {
    if (atomic_load(&g_in_run) != 0) return 1;
    if (!load_alsa() || !p_pcm_readi) return 0;
    g_in_sr = sample_rate > 8000u ? sample_rate : 44100u;
    atomic_store(&g_in_r, 0u);
    atomic_store(&g_in_w, 0u);
    atomic_store(&g_in_run, 1);
    if (pthread_create(&g_in_thr, NULL, alsa_in_thread, NULL) != 0) {
        atomic_store(&g_in_run, 0);
        return 0;
    }
    return 1;
}

void req_audio_in_stop(void) {
    if (atomic_load(&g_in_run) == 0) return;
    atomic_store(&g_in_run, 0);
    pthread_join(g_in_thr, NULL);
}

uint32_t req_audio_in_pop(float *out_l, size_t l_len, float *out_r, size_t r_len) {
    uint32_t cap = (uint32_t)(l_len < r_len ? l_len : r_len);
    if (cap == 0 || !out_l || !out_r) return 0;
    uint32_t r = atomic_load(&g_in_r);
    uint32_t w = atomic_load(&g_in_w);
    uint32_t avail = w - r;
    if (avail == 0 || avail > REQ_RING_CAP) return 0;
    uint32_t n = avail < cap ? avail : cap;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t idx = (r + i) & REQ_RING_MASK;
        out_l[i] = g_in_l[idx];
        out_r[i] = g_in_r[idx];
    }
    atomic_store(&g_in_r, r + n);
    return n;
}

// ============================================================================
// 2. Native Linux ffmpeg Transcode, zenity Dialogs & xdg-open
// ============================================================================

static int32_t run_cmd_capture(const char *cmd, uint8_t *out, size_t out_cap) {
    if (!cmd || !out || out_cap == 0) return 0;
    FILE *fp = popen(cmd, "r");
    if (!fp) return 0;
    size_t n = fread(out, 1, out_cap - 1, fp);
    int rc = pclose(fp);
    if (rc != 0 || n == 0) return 0;
    while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == '\r')) n--;
    out[n] = '\0';
    return (int32_t)n;
}

int32_t req_dialog_file(int32_t is_save, int32_t filter_kind, uint8_t *out, size_t out_cap) {
    (void)filter_kind;
    const char *cmd = is_save
        ? "zenity --file-selection --save --confirm-overwrite 2>/dev/null"
        : "zenity --file-selection 2>/dev/null";
    return run_cmd_capture(cmd, out, out_cap);
}

int32_t req_dialog_folder(uint8_t *out, size_t out_cap) {
    return run_cmd_capture("zenity --file-selection --directory 2>/dev/null", out, out_cap);
}

int32_t req_reveal_in_explorer(const uint8_t *path_utf8, size_t path_len) {
    if (!path_utf8 || path_len == 0 || path_len > 900) return 0;
    char p[1024];
    memcpy(p, path_utf8, path_len);
    p[path_len] = '\0';
    pid_t pid = fork();
    if (pid == 0) {
        execlp("xdg-open", "xdg-open", p, (char *)NULL);
        _exit(127);
    }
    return pid > 0 ? 1 : 0;
}

int32_t req_transcode_audio(
    const uint8_t *iw, size_t il,
    const uint8_t *op, size_t ol,
    int32_t fk, uint32_t sr, uint32_t ls, uint32_t ll
) {
    if (!iw || il == 0 || !op || ol == 0 || il > 900 || ol > 900) return 0;
    char in_p[1024], out_p[1024], sr_s[32], ls_m[64], ll_m[64];
    memcpy(in_p, iw, il); in_p[il] = '\0';
    memcpy(out_p, op, ol); out_p[ol] = '\0';
    snprintf(sr_s, sizeof(sr_s), "%u", sr > 0 ? sr : 44100u);
    snprintf(ls_m, sizeof(ls_m), "LOOPSTART=%u", ls);
    snprintf(ll_m, sizeof(ll_m), "LOOPLENGTH=%u", ll);

    pid_t pid = fork();
    if (pid == 0) {
        const char *argv[24];
        int k = 0;
        argv[k++] = "ffmpeg";
        argv[k++] = "-y";
        argv[k++] = "-v";
        argv[k++] = "error";
        argv[k++] = "-i";
        argv[k++] = in_p;
        argv[k++] = "-ar";
        argv[k++] = sr_s;
        if (ll > 0 && (fk == 1 || fk == 2)) {
            argv[k++] = "-metadata";
            argv[k++] = ls_m;
            argv[k++] = "-metadata";
            argv[k++] = ll_m;
        }
        if (fk == 1) { argv[k++] = "-c:a"; argv[k++] = "libvorbis"; argv[k++] = "-q:a"; argv[k++] = "7"; }
        else if (fk == 2) { argv[k++] = "-c:a"; argv[k++] = "flac"; argv[k++] = "-compression_level"; argv[k++] = "8"; }
        else if (fk == 3) { argv[k++] = "-c:a"; argv[k++] = "aac"; argv[k++] = "-b:a"; argv[k++] = "256k"; }
        else { argv[k++] = "-c:a"; argv[k++] = "libmp3lame"; argv[k++] = "-b:a"; argv[k++] = "320k"; }
        argv[k++] = out_p;
        argv[k++] = NULL;
        execvp("ffmpeg", (char *const *)argv);
        _exit(127);
    }
    if (pid < 0) return 0;
    int status = 0;
    waitpid(pid, &status, 0);
    return (WIFEXITED(status) && WEXITSTATUS(status) == 0) ? 1 : 0;
}

#else
// Non-Linux Unix / macOS safe stubs
int32_t req_audio_start(uint32_t sample_rate) { (void)sample_rate; return 0; }
void req_audio_stop(void) {}
uint32_t req_audio_queued_frames(void) { return 0; }
uint32_t req_audio_push(const float *left, size_t left_len, const float *right, size_t right_len) {
    (void)left; (void)left_len; (void)right; (void)right_len;
    return 0;
}
void req_audio_flush(void) {}
uint32_t req_audio_underruns(void) { return 0; }
int32_t req_audio_in_start(uint32_t sample_rate) { (void)sample_rate; return 0; }
void req_audio_in_stop(void) {}
uint32_t req_audio_in_pop(float *out_l, size_t l_len, float *out_r, size_t r_len) {
    (void)out_l; (void)l_len; (void)out_r; (void)r_len;
    return 0;
}
int32_t req_dialog_file(int32_t is_save, int32_t filter_kind, uint8_t *out, size_t out_cap) {
    (void)is_save; (void)filter_kind; (void)out; (void)out_cap;
    return 0;
}
int32_t req_dialog_folder(uint8_t *out, size_t out_cap) { (void)out; (void)out_cap; return 0; }
int32_t req_reveal_in_explorer(const uint8_t *path_utf8, size_t path_len) { (void)path_utf8; (void)path_len; return 0; }
int32_t req_transcode_audio(const uint8_t *iw, size_t il, const uint8_t *op, size_t ol, int32_t fk, uint32_t sr, uint32_t ls, uint32_t ll) {
    (void)iw;(void)il;(void)op;(void)ol;(void)fk;(void)sr;(void)ls;(void)ll;
    return 0;
}
#endif

// ============================================================================
// 3. Shared Cross-Platform Helpers & Stubs
// ============================================================================

int32_t req_get_env_path(int32_t kind, uint8_t *out, size_t out_cap) {
    if (kind >= 2) return 0;
    const char *v = getenv(kind == 0 ? "XDG_CONFIG_HOME" : "HOME");
    if (!v && kind == 0) v = getenv("HOME");
    if (!v || !out || out_cap == 0) return 0;
    size_t len = strlen(v);
    if (len >= out_cap) return 0;
    memcpy(out, v, len);
    return (int32_t)len;
}

int32_t req_vst_open_editor(const uint8_t *path_utf8, size_t path_len, const uint8_t *title_utf8, size_t title_len) {
    (void)path_utf8; (void)path_len; (void)title_utf8; (void)title_len;
    return 0;
}
int32_t req_vst_probe(const uint8_t *path_utf8, size_t path_len) { (void)path_utf8; (void)path_len; return 0; }
int32_t req_poll_right_click(float *out_xy, size_t out_len) { (void)out_xy; (void)out_len; return 0; }
int32_t req_midi_start(void) { return 0; }
void req_midi_stop(void) {}
uint32_t req_midi_poll(void) { return 0; }
int32_t req_midi_out_open(void) {
#if defined(__linux__)
    load_alsa();
    if (!p_rawmidi_open || !p_rawmidi_close || !p_rawmidi_write) return 0;
    pthread_mutex_lock(&g_rawmidi_mtx);
    if (g_rawmidi_out != NULL) {
        pthread_mutex_unlock(&g_rawmidi_mtx);
        return 1;
    }
    const char *devs[3] = { "default", "hw:0,0", "virtual" };
    snd_rawmidi_t *rm = NULL;
    for (int i = 0; i < 3; i++) {
        if (p_rawmidi_open(NULL, &rm, devs[i], 2 /* SND_RAWMIDI_NONBLOCK */) == 0 && rm != NULL) {
            g_rawmidi_out = rm;
            pthread_mutex_unlock(&g_rawmidi_mtx);
            return 1;
        }
    }
    pthread_mutex_unlock(&g_rawmidi_mtx);
#endif
    return 0;
}
void req_midi_out_close(void) {
#if defined(__linux__)
    pthread_mutex_lock(&g_rawmidi_mtx);
    snd_rawmidi_t *rm = g_rawmidi_out;
    g_rawmidi_out = NULL;
    pthread_mutex_unlock(&g_rawmidi_mtx);
    if (rm) {
        if (p_rawmidi_drain) p_rawmidi_drain(rm);
        if (p_rawmidi_close) p_rawmidi_close(rm);
    }
#endif
}
void req_midi_out_send(uint32_t status, uint32_t data1, uint32_t data2) {
#if defined(__linux__)
    if (!p_rawmidi_write) return;
    if (pthread_mutex_trylock(&g_rawmidi_mtx) != 0) return;
    if (g_rawmidi_out != NULL) {
        uint8_t st = (uint8_t)(status & 0xFFu);
        uint8_t hi = (uint8_t)(st & 0xF0u);
        uint8_t msg[3] = { st, (uint8_t)(data1 & 0x7Fu), (uint8_t)(data2 & 0x7Fu) };
        size_t len = (hi == 0xC0u || hi == 0xD0u) ? 2u : 3u;
        (void)p_rawmidi_write(g_rawmidi_out, msg, len);
    }
    pthread_mutex_unlock(&g_rawmidi_mtx);
#else
    (void)status; (void)data1; (void)data2;
#endif
}
int32_t req_poll_middle_drag(float *out_vals, size_t out_len) { (void)out_vals; (void)out_len; return 0; }
void req_maximize_window(void) {}
int32_t req_is_maximized(void) { return 0; }
int32_t req_poll_wheel(float *out_vals, size_t out_len) { (void)out_vals; (void)out_len; return 0; }
uint64_t req_monotonic_ms(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) {
        return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
    }
    return 0;
}
uint64_t req_monotonic_us(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) {
        return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)(ts.tv_nsec / 1000L);
    }
    return 0;
}
int32_t req_vst_create(const uint8_t *p, size_t pl, const uint8_t *s, size_t sl) { (void)p;(void)pl;(void)s;(void)sl; return 0; }
int32_t req_vst_status(int32_t h) { (void)h; return 0; }
void req_vst_destroy(int32_t h) { (void)h; }
void req_vst_destroy_all(void) {}
void req_vst_midi(int32_t h, uint32_t st, uint32_t d1, uint32_t d2) { (void)h;(void)st;(void)d1;(void)d2; }
int32_t req_vst_show_gui(int32_t h, const uint8_t *t, size_t tl) { (void)h;(void)t;(void)tl; return 0; }
int32_t req_vst_process(int32_t h, double bpm, double beat, int32_t playing, int32_t sn, int32_t sd, float *l, size_t ll, float *r, size_t rl) {
    (void)h;(void)bpm;(void)beat;(void)playing;(void)sn;(void)sd;(void)l;(void)ll;(void)r;(void)rl;
    return 0;
}
int32_t req_vst_process_fx(int32_t h, double bpm, double beat, int32_t playing, int32_t sn, int32_t sd, float *l, size_t ll, float *r, size_t rl) {
    (void)h;(void)bpm;(void)beat;(void)playing;(void)sn;(void)sd;(void)l;(void)ll;(void)r;(void)rl;
    return 0;
}
int32_t req_vst_get_state(int32_t h, uint8_t *out, size_t cap) {
    (void)h;(void)out;(void)cap;
    return 0;
}
int32_t req_vst_param_count(int32_t h) { (void)h; return 0; }
int32_t req_vst_param_name(int32_t h, int32_t idx, uint8_t *out, size_t cap) {
    (void)h; (void)idx; (void)out; (void)cap;
    return 0;
}
float req_vst_get_param(int32_t h, int32_t idx) { (void)h; (void)idx; return 0.0f; }
void req_vst_set_param(int32_t h, int32_t idx, float value) { (void)h; (void)idx; (void)value; }
