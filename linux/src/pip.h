// Picture-in-Picture helpers: media commands sent to the page's data/pip.js,
// the geometry used to crop a WebKit snapshot when a page's video cannot be
// drawn to a canvas (cross-origin video), and the small pieces MPRIS needs.
// Plain GLib, no GTK, so all of it is unit tested headless.
#ifndef SEARCH_PIP_H
#define SEARCH_PIP_H

#include <glib.h>

typedef enum {
    PIP_CMD_PLAY,
    PIP_CMD_PAUSE,
    PIP_CMD_TOGGLE,
    PIP_CMD_MUTE,   // toggle when no value, set when one is given
    PIP_CMD_UNMUTE,
    PIP_CMD_SEEK,   // absolute seconds
    PIP_CMD_SKIP_AD,
    PIP_CMD_NEXT,
    PIP_CMD_PREVIOUS,
    PIP_CMD_STOP,
} PipCommand;

const char *pip_command_name(PipCommand cmd);
gboolean pip_command_parse(const char *name, PipCommand *out);

// Hosts with site-specific handling (YouTube ad skip/next, SoundCloud next).
gboolean pip_host_is_youtube(const char *host);
gboolean pip_host_is_soundcloud(const char *host);
gboolean pip_host_supports_skip_ad(const char *host);

// "1:05", "1:02:03"; a negative or non-finite number is "-:--".
void pip_format_time(double seconds, char *out, gsize size);
// "0:12 / 3:45" (or "0:12 / -:--" while the duration is unknown).
char *pip_format_progress(double time, double duration);

// JavaScript snippets evaluated with webkit_web_view_evaluate_javascript().
char *pip_js_command(PipCommand cmd, double value, gboolean has_value);
char *pip_js_frames(gboolean on, int fps);
char *pip_js_probe(void);

// Canvas frames arrive as base64-encoded RGBA pixels (row-major, 4 bytes per
// pixel, straight alpha). NULL when the size is out of bounds or the payload
// does not have exactly width * height * 4 bytes.
guint8 *pip_decode_rgba_frame(const char *base64, int width, int height, gsize *out_len);

// Maps a video element's CSS rect (rx, ry, rw, rh inside a vw x vh viewport)
// onto a snapshot texture's pixel dimensions (tw x th). FALSE when nothing of
// the rect is visible.
gboolean pip_crop_rect(double rx, double ry, double rw, double rh, double vw, double vh,
                       int tw, int th, int *out_x, int *out_y, int *out_w, int *out_h);

// Copies a rectangle out of an RGBA buffer (g_malloc'd; width * height * 4
// bytes). NULL for an empty or out-of-bounds rectangle.
guint8 *pip_crop_rgba(const guint8 *src, int sw, int sh, int x, int y, int cw, int ch);

// TRUE for an all-but-black frame: a video snapshot WebKit could not paint
// (or a canvas frame from a decoder that has not produced a picture yet).
gboolean pip_rgba_is_dark(const guint8 *data, int w, int h);

// TRUE for a single-colour frame: WebKit's snapshot draws a grey box where a
// hardware video overlay sits, which is not a frame either.
gboolean pip_rgba_is_flat(const guint8 *data, int w, int h);

// TRUE for a mostly single-colour frame with some overlay chrome: WebKit's
// snapshot of a hardware-overlaid <video> is a grey box plus the video
// controls. A real video frame has colour across the whole area.
gboolean pip_rgba_is_blank(const guint8 *data, int w, int h);

// MPRIS: an object path per media URL and the PlaybackStatus string.
char *pip_mpris_track_id(const char *uri);
const char *pip_mpris_status(gboolean active, gboolean playing);

#endif
