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
int32_t req_dialog_file(int32_t is_save, int32_t filter_kind, uint8_t *out, size_t out_cap) {
    (void)is_save; (void)filter_kind; (void)out; (void)out_cap;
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
