// RequiemDAW Native Unix/Linux/macOS Bridge (safe fallback when not on Windows)
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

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
int32_t req_dialog_folder(uint8_t *out, size_t out_cap) {
    (void)out; (void)out_cap;
    return 0;
}
int32_t req_vst_open_editor(const uint8_t *path_utf8, size_t path_len, const uint8_t *title_utf8, size_t title_len) {
    (void)path_utf8; (void)path_len; (void)title_utf8; (void)title_len;
    return 0;
}
int32_t req_get_env_path(int32_t kind, uint8_t *out, size_t out_cap) {
    const char *v = getenv(kind == 0 ? "XDG_CONFIG_HOME" : "HOME");
    if (!v || !out || out_cap == 0) return 0;
    size_t len = strlen(v);
    if (len >= out_cap) return 0;
    memcpy(out, v, len);
    return (int32_t)len;
}
int32_t req_vst_probe(const uint8_t *path_utf8, size_t path_len) {
    (void)path_utf8; (void)path_len;
    return 0;
}
int32_t req_reveal_in_explorer(const uint8_t *path_utf8, size_t path_len) {
    (void)path_utf8; (void)path_len;
    return 0;
}
int32_t req_poll_right_click(float *out_xy, size_t out_len) {
    (void)out_xy; (void)out_len;
    return 0;
}
int32_t req_midi_start(void) { return 0; }
void req_midi_stop(void) {}
uint32_t req_midi_poll(void) { return 0; }
int32_t req_poll_middle_drag(float *out_vals, size_t out_len) {
    (void)out_vals; (void)out_len;
    return 0;
}
void req_maximize_window(void) {}
int32_t req_is_maximized(void) { return 0; }
int32_t req_poll_wheel(float *out_vals, size_t out_len) {
    (void)out_vals; (void)out_len;
    return 0;
}
int32_t req_vst_create(const uint8_t *p, size_t pl, const uint8_t *s, size_t sl) { (void)p;(void)pl;(void)s;(void)sl; return 0; }
int32_t req_vst_status(int32_t h) { (void)h; return 0; }
void req_vst_destroy(int32_t h) { (void)h; }
void req_vst_destroy_all(void) {}
void req_vst_midi(int32_t h, uint32_t st, uint32_t d1, uint32_t d2) { (void)h;(void)st;(void)d1;(void)d2; }
int32_t req_vst_show_gui(int32_t h, const uint8_t *t, size_t tl) { (void)h;(void)t;(void)tl; return 0; }
int32_t req_vst_process(int32_t h, double bpm, double beat, int32_t playing, float *l, size_t ll, float *r, size_t rl) {
    (void)h;(void)bpm;(void)beat;(void)playing;(void)l;(void)ll;(void)r;(void)rl;
    return 0;
}
int32_t req_transcode_audio(const uint8_t *iw, size_t il, const uint8_t *op, size_t ol, int32_t fk, uint32_t sr, uint32_t ls, uint32_t ll) {
    (void)iw;(void)il;(void)op;(void)ol;(void)fk;(void)sr;(void)ls;(void)ll;
    return 0;
}
