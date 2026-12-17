#include "pip.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static const struct {
    PipCommand cmd;
    const char *name;
} commands[] = {
    { PIP_CMD_PLAY, "play" },
    { PIP_CMD_PAUSE, "pause" },
    { PIP_CMD_TOGGLE, "toggle" },
    { PIP_CMD_MUTE, "mute" },
    { PIP_CMD_UNMUTE, "unmute" },
    { PIP_CMD_SEEK, "seek" },
    { PIP_CMD_SKIP_AD, "skip-ad" },
    { PIP_CMD_NEXT, "next" },
    { PIP_CMD_PREVIOUS, "previous" },
    { PIP_CMD_STOP, "stop" },
};

const char *pip_command_name(PipCommand cmd) {
    for (guint i = 0; i < G_N_ELEMENTS(commands); i++) {
        if (commands[i].cmd == cmd) return commands[i].name;
    }
    return "play";
}

gboolean pip_command_parse(const char *name, PipCommand *out) {
    if (name == NULL || out == NULL) return FALSE;
    for (guint i = 0; i < G_N_ELEMENTS(commands); i++) {
        if (strcmp(commands[i].name, name) == 0) {
            *out = commands[i].cmd;
            return TRUE;
        }
    }
    return FALSE;
}

static gboolean host_is(const char *host, const char *base) {
    if (host == NULL || host[0] == '\0') return FALSE;
    char *low = g_ascii_strdown(host, -1);
    gsize blen = strlen(base);
    gboolean match = FALSE;
    if (strcmp(low, base) == 0) {
        match = TRUE;
    } else if (g_str_has_suffix(low, base)) {
        gsize len = strlen(low);
        if (len > blen + 1 && low[len - blen - 1] == '.') match = TRUE;
    }
    g_free(low);
    return match;
}

gboolean pip_host_is_youtube(const char *host) {
    return host_is(host, "youtube.com") || host_is(host, "youtu.be") ||
           host_is(host, "youtube-nocookie.com");
}

gboolean pip_host_is_soundcloud(const char *host) {
    return host_is(host, "soundcloud.com");
}

// Only YouTube shows a Skip Ad button the page can reach; SoundCloud audio
// ads are stopped at the network level by data/adblock-media.txt.
gboolean pip_host_supports_skip_ad(const char *host) {
    return pip_host_is_youtube(host);
}

void pip_format_time(double seconds, char *out, gsize size) {
    if (out == NULL || size == 0) return;
    if (!isfinite(seconds) || seconds < 0) {
        g_strlcpy(out, "-:--", size);
        return;
    }
    long total = (long)floor(seconds + 0.5);
    long hours = total / 3600;
    long minutes = (total % 3600) / 60;
    long secs = total % 60;
    if (hours > 0) g_snprintf(out, size, "%ld:%02ld:%02ld", hours, minutes, secs);
    else g_snprintf(out, size, "%ld:%02ld", minutes, secs);
}

char *pip_format_progress(double time, double duration) {
    char left[32], right[32];
    pip_format_time(time, left, sizeof(left));
    pip_format_time(duration, right, sizeof(right));
    return g_strdup_printf("%s / %s", left, right);
}

// A controlled JS snippet: only commands from our own allowlist ever reach
// the page, and the numeric argument is formatted by us, not pasted in.
char *pip_js_command(PipCommand cmd, double value, gboolean has_value) {
    if (cmd == PIP_CMD_UNMUTE) {
        return g_strdup("(function(){try{return !!(window.__searchPip&&"
                        "window.__searchPip.command(\"mute\",false));}catch(e){return false;}})()");
    }
    if (cmd == PIP_CMD_MUTE && !has_value) {
        return g_strdup("(function(){try{return !!(window.__searchPip&&"
                        "window.__searchPip.command(\"mute\"));}catch(e){return false;}})()");
    }
    const char *name = pip_command_name(cmd);
    if (has_value) {
        double v = isfinite(value) ? value : 0.0;
        char num[G_ASCII_DTOSTR_BUF_SIZE];
        // Locale-independent: a German locale would format 0.5 as "0,5"
        // and turn the JS call into two arguments.
        g_ascii_formatd(num, sizeof(num), "%.3f", v);
        return g_strdup_printf(
            "(function(){try{return !!(window.__searchPip&&window.__searchPip.command(\"%s\",%s));}"
            "catch(e){return false;}})()",
            name, num);
    }
    return g_strdup_printf(
        "(function(){try{return !!(window.__searchPip&&window.__searchPip.command(\"%s\"));}"
        "catch(e){return false;}})()",
        name);
}

char *pip_js_frames(gboolean on, int fps) {
    if (fps < 1) fps = 1;
    if (fps > 15) fps = 15;
    return g_strdup_printf(
        "(function(){try{if(window.__searchPip){window.__searchPip.frames(%s,%d);return true;}"
        "return false;}catch(e){return false;}})()",
        on ? "true" : "false", fps);
}

char *pip_js_probe(void) {
    return g_strdup("(function(){try{if(window.__searchPip)window.__searchPip.tick(true);"
                    "return true;}catch(e){return false;}})()");
}

guint8 *pip_decode_rgba_frame(const char *base64, int width, int height, gsize *out_len) {
    if (out_len != NULL) *out_len = 0;
    if (base64 == NULL || width <= 0 || height <= 0) return NULL;
    if (width > 4096 || height > 4096) return NULL;
    gsize want = (gsize)width * (gsize)height * 4;
    if (want == 0 || want > 32u * 1024u * 1024u) return NULL;
    gsize len = 0;
    guint8 *data = g_base64_decode(base64, &len);
    if (data == NULL) return NULL;
    if (len != want) {
        g_free(data);
        return NULL;
    }
    if (out_len != NULL) *out_len = len;
    return data;
}

gboolean pip_crop_rect(double rx, double ry, double rw, double rh, double vw, double vh,
                       int tw, int th, int *out_x, int *out_y, int *out_w, int *out_h) {
    if (out_x == NULL || out_y == NULL || out_w == NULL || out_h == NULL) return FALSE;
    *out_x = *out_y = *out_w = *out_h = 0;
    if (vw <= 0 || vh <= 0 || tw <= 0 || th <= 0) return FALSE;
    if (!isfinite(rx) || !isfinite(ry) || !isfinite(rw) || !isfinite(rh)) return FALSE;
    if (rw <= 0 || rh <= 0) return FALSE;
    double sx = (double)tw / vw;
    double sy = (double)th / vh;
    double x0 = rx * sx, y0 = ry * sy;
    double x1 = (rx + rw) * sx, y1 = (ry + rh) * sy;
    if (x1 <= 0 || y1 <= 0 || x0 >= tw || y0 >= th) return FALSE;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > tw) x1 = tw;
    if (y1 > th) y1 = th;
    int ix = (int)floor(x0 + 0.5);
    int iy = (int)floor(y0 + 0.5);
    int iw = (int)floor(x1 - x0 + 0.5);
    int ih = (int)floor(y1 - y0 + 0.5);
    if (ix < 0) ix = 0;
    if (iy < 0) iy = 0;
    if (iw < 1 || ih < 1) return FALSE;
    if (ix + iw > tw) iw = tw - ix;
    if (iy + ih > th) ih = th - iy;
    if (iw < 1 || ih < 1) return FALSE;
    *out_x = ix;
    *out_y = iy;
    *out_w = iw;
    *out_h = ih;
    return TRUE;
}

guint8 *pip_crop_rgba(const guint8 *src, int sw, int sh, int x, int y, int cw, int ch) {
    if (src == NULL || sw <= 0 || sh <= 0 || cw <= 0 || ch <= 0) return NULL;
    if (x < 0 || y < 0 || x + cw > sw || y + ch > sh) return NULL;
    gsize row = (gsize)cw * 4;
    guint8 *out = g_malloc(row * (gsize)ch);
    for (int j = 0; j < ch; j++) {
        memcpy(out + row * (gsize)j, src + ((gsize)(y + j) * (gsize)sw + (gsize)x) * 4, row);
    }
    return out;
}

gboolean pip_rgba_is_dark(const guint8 *data, int w, int h) {
    if (data == NULL || w <= 0 || h <= 0) return TRUE;
    gsize pixels = (gsize)w * (gsize)h;
    // Sample a spread of pixels; enough to catch a black/blank frame without
    // walking a large texture every tick.
    gsize step = pixels > 4000 ? pixels / 4000 : 1;
    if (step < 1) step = 1;
    for (gsize i = 0; i < pixels; i += step) {
        const guint8 *p = data + i * 4;
        if (p[0] > 10 || p[1] > 10 || p[2] > 10) return FALSE;
    }
    return TRUE;
}

gboolean pip_rgba_is_flat(const guint8 *data, int w, int h) {
    if (data == NULL || w <= 0 || h <= 0) return TRUE;
    gsize pixels = (gsize)w * (gsize)h;
    gsize step = pixels > 4000 ? pixels / 4000 : 1;
    if (step < 1) step = 1;
    const guint8 *first = data;
    for (gsize i = step; i < pixels; i += step) {
        const guint8 *p = data + i * 4;
        if (abs((int)p[0] - (int)first[0]) > 2 || abs((int)p[1] - (int)first[1]) > 2 ||
            abs((int)p[2] - (int)first[2]) > 2)
            return FALSE;
    }
    return TRUE;
}

gboolean pip_rgba_is_blank(const guint8 *data, int w, int h) {
    if (data == NULL || w <= 0 || h <= 0) return TRUE;
    gsize pixels = (gsize)w * (gsize)h;
    gsize step = pixels > 4000 ? pixels / 4000 : 1;
    if (step < 1) step = 1;
    gsize cx = (gsize)(w / 2), cy = (gsize)(h / 2);
    const guint8 *ref = data + (cy * (gsize)w + cx) * 4;
    gsize total = 0, same = 0;
    for (gsize i = 0; i < pixels; i += step) {
        const guint8 *p = data + i * 4;
        total++;
        if (abs((int)p[0] - (int)ref[0]) <= 12 && abs((int)p[1] - (int)ref[1]) <= 12 &&
            abs((int)p[2] - (int)ref[2]) <= 12)
            same++;
    }
    return total > 0 && same * 100 >= total * 60;
}

char *pip_mpris_track_id(const char *uri) {
    char *hash = g_compute_checksum_for_string(G_CHECKSUM_MD5, uri ? uri : "", -1);
    char *id = g_strdup_printf("/org/search/MediaPlayer2/Track/%s", hash);
    g_free(hash);
    return id;
}

const char *pip_mpris_status(gboolean active, gboolean playing) {
    if (!active) return "Stopped";
    return playing ? "Playing" : "Paused";
}
