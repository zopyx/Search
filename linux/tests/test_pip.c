#include "pip.h"

#include <locale.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures = 0;
#define EXPECT(cond, what)                                                       \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s\n", what);                                  \
            failures++;                                                          \
        }                                                                        \
    } while (0)

static void expect_time(double seconds, const char *wanted) {
    char buf[32];
    pip_format_time(seconds, buf, sizeof(buf));
    if (strcmp(buf, wanted) != 0) {
        fprintf(stderr, "  pip_format_time(%f) = '%s', wanted '%s'\n", seconds, buf, wanted);
        EXPECT(FALSE, "format time");
    }
}

int main(void) {
    // ── commands ───────────────────────────────────────────────────────────
    PipCommand cmd;
    EXPECT(pip_command_parse("play", &cmd) && cmd == PIP_CMD_PLAY, "parse play");
    EXPECT(pip_command_parse("seek", &cmd) && cmd == PIP_CMD_SEEK, "parse seek");
    EXPECT(pip_command_parse("skip-ad", &cmd) && cmd == PIP_CMD_SKIP_AD, "parse skip-ad");
    EXPECT(!pip_command_parse("eval", &cmd), "unknown command rejected");
    EXPECT(!pip_command_parse(NULL, &cmd), "NULL command rejected");
    EXPECT(strcmp(pip_command_name(PIP_CMD_TOGGLE), "toggle") == 0, "command name");
    char *js = pip_js_command(PIP_CMD_SEEK, 42.5, TRUE);
    EXPECT(strstr(js, "command(\"seek\",42.500)") != NULL, "seek JS has value");
    EXPECT(strstr(js, "__searchPip") != NULL, "JS talks to __searchPip");
    g_free(js);
    // The number must keep a dot even under a comma-decimal locale.
    if (setlocale(LC_NUMERIC, "de_DE.UTF-8") == NULL)
        setlocale(LC_NUMERIC, "de_DE.utf8");
    js = pip_js_command(PIP_CMD_SEEK, 0.5, TRUE);
    EXPECT(strstr(js, "command(\"seek\",0.500)") != NULL, "seek JS is locale-independent");
    g_free(js);
    setlocale(LC_NUMERIC, "C");
    js = pip_js_command(PIP_CMD_PLAY, 0, FALSE);
    EXPECT(strstr(js, "command(\"play\")") != NULL, "play JS");
    g_free(js);
    js = pip_js_command(PIP_CMD_UNMUTE, 0, FALSE);
    EXPECT(strstr(js, "command(\"mute\",false)") != NULL, "unmute JS sets mute false");
    g_free(js);
    js = pip_js_command(PIP_CMD_MUTE, 0, FALSE);
    EXPECT(strstr(js, "command(\"mute\")") != NULL, "mute JS toggles");
    g_free(js);

    // ── page script snippets ───────────────────────────────────────────────
    js = pip_js_frames(TRUE, 8);
    EXPECT(strstr(js, "__searchPip.frames(true,8)") != NULL, "frames on JS");
    g_free(js);
    js = pip_js_frames(FALSE, 8);
    EXPECT(strstr(js, "__searchPip.frames(false,8)") != NULL, "frames off JS");
    g_free(js);
    js = pip_js_frames(TRUE, 999);
    EXPECT(strstr(js, "frames(true,15)") != NULL, "fps clamped");
    g_free(js);
    js = pip_js_probe();
    EXPECT(strstr(js, "__searchPip.tick(true)") != NULL, "probe JS");
    g_free(js);

    // ── hosts ──────────────────────────────────────────────────────────────
    EXPECT(pip_host_is_youtube("www.youtube.com"), "youtube host");
    EXPECT(pip_host_is_youtube("youtube.com"), "youtube apex");
    EXPECT(pip_host_is_youtube("music.youtube.com"), "youtube subdomain");
    EXPECT(pip_host_is_youtube("www.youtube-nocookie.com"), "youtube nocookie");
    EXPECT(pip_host_is_youtube("youtu.be"), "youtu.be");
    EXPECT(!pip_host_is_youtube("notyoutube.com"), "not youtube suffix");
    EXPECT(!pip_host_is_youtube("youtube.com.evil.test"), "not youtube prefix");
    EXPECT(!pip_host_is_youtube(NULL), "NULL host");
    EXPECT(pip_host_is_soundcloud("soundcloud.com"), "soundcloud apex");
    EXPECT(pip_host_is_soundcloud("m.soundcloud.com"), "soundcloud subdomain");
    EXPECT(!pip_host_is_soundcloud("soundcloud.com.example"), "not soundcloud");
    EXPECT(pip_host_supports_skip_ad("www.youtube.com"), "youtube has skip-ad");
    EXPECT(!pip_host_supports_skip_ad("soundcloud.com"), "soundcloud no skip-ad");

    // ── time formatting ────────────────────────────────────────────────────
    expect_time(0, "0:00");
    expect_time(5.4, "0:05");
    expect_time(65, "1:05");
    expect_time(3723, "1:02:03");
    expect_time(-1, "-:--");
    expect_time(NAN, "-:--");
    expect_time(INFINITY, "-:--");
    char buf[32];
    pip_format_time(125, buf, 5);
    EXPECT(strlen(buf) == 4, "truncates to buffer");
    char *progress = pip_format_progress(12, 225);
    EXPECT(strcmp(progress, "0:12 / 3:45") == 0, "progress text");
    g_free(progress);
    progress = pip_format_progress(12, 0);
    EXPECT(strcmp(progress, "0:12 / 0:00") == 0, "progress unknown duration");
    g_free(progress);

    // ── frame payload decoding ─────────────────────────────────────────────
    // 2x2 RGBA pixels, base64 of 16 bytes (0..15).
    static const guint8 raw[16] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
    char *b64 = g_base64_encode(raw, sizeof(raw));
    gsize len = 0;
    guint8 *decoded = pip_decode_rgba_frame(b64, 2, 2, &len);
    EXPECT(decoded != NULL && len == 16, "decode 2x2 frame");
    EXPECT(decoded != NULL && memcmp(decoded, raw, 16) == 0, "frame bytes match");
    g_free(decoded);
    EXPECT(pip_decode_rgba_frame(b64, 3, 2, &len) == NULL, "wrong size rejected");
    EXPECT(pip_decode_rgba_frame(b64, 0, 2, &len) == NULL, "zero width rejected");
    EXPECT(pip_decode_rgba_frame(b64, 4097, 1, &len) == NULL, "oversize width rejected");
    EXPECT(pip_decode_rgba_frame(NULL, 2, 2, &len) == NULL, "NULL payload rejected");
    EXPECT(pip_decode_rgba_frame("not base64!!", 2, 2, &len) == NULL || len == 0,
           "garbage payload rejected");
    g_free(b64);

    // ── snapshot crop geometry ─────────────────────────────────────────────
    int x = 0, y = 0, w = 0, h = 0;
    EXPECT(pip_crop_rect(100, 50, 400, 200, 1000, 500, 2000, 1000, &x, &y, &w, &h),
           "crop scales 2x");
    EXPECT(x == 200 && y == 100 && w == 800 && h == 400, "crop geometry 2x");
    // Rect partly off the left edge is clamped.
    EXPECT(pip_crop_rect(-50, -20, 200, 100, 1000, 500, 1000, 500, &x, &y, &w, &h),
           "off-edge crop");
    EXPECT(x == 0 && y == 0 && w == 150 && h == 80, "off-edge clamped");
    // Rect entirely outside the viewport gives nothing.
    EXPECT(!pip_crop_rect(1200, 0, 100, 100, 1000, 500, 1000, 500, &x, &y, &w, &h),
           "outside rect rejected");
    EXPECT(!pip_crop_rect(10, 20, 0, 100, 1000, 500, 1000, 500, &x, &y, &w, &h),
           "zero rect rejected");
    EXPECT(!pip_crop_rect(10, 20, 100, 100, 0, 500, 1000, 500, &x, &y, &w, &h),
           "zero viewport rejected");

    // ── RGBA crop and blank detection ──────────────────────────────────────
    guint8 *buf4 = g_malloc0(4 * 4 * 4); // 4x4
    for (int i = 0; i < 4 * 4; i++) {
        buf4[i * 4 + 0] = (guint8)(i & 0xff);
        buf4[i * 4 + 1] = 0x40;
        buf4[i * 4 + 2] = 0x80;
        buf4[i * 4 + 3] = 0xff;
    }
    guint8 *crop = pip_crop_rgba(buf4, 4, 4, 1, 1, 2, 2);
    EXPECT(crop != NULL, "crop rgba allocated");
    if (crop != NULL) {
        EXPECT(crop[0] == 5 && crop[1] == 0x40, "crop starts at (1,1)");
        EXPECT(crop[8] == 9, "crop second row is pixel 9");
    }
    g_free(crop);
    EXPECT(pip_crop_rgba(buf4, 4, 4, 3, 3, 2, 2) == NULL, "out-of-bounds crop refused");
    EXPECT(pip_crop_rgba(buf4, 4, 4, 0, 0, 0, 2) == NULL, "zero crop refused");
    EXPECT(!pip_rgba_is_dark(buf4, 4, 4), "colourful frame not dark");
    EXPECT(!pip_rgba_is_flat(buf4, 4, 4), "colourful frame not flat");
    guint8 *dark = g_malloc0(8 * 8 * 4);
    EXPECT(pip_rgba_is_dark(dark, 8, 8), "black frame is dark");
    EXPECT(pip_rgba_is_flat(dark, 8, 8), "black frame is flat");
    dark[0] = 200;
    EXPECT(!pip_rgba_is_dark(dark, 8, 8), "one lit pixel means not dark");
    EXPECT(!pip_rgba_is_flat(dark, 8, 8), "one lit pixel means not flat");
    guint8 *grey = g_malloc(8 * 8 * 4);
    for (int i = 0; i < 8 * 8; i++) {
        grey[i * 4 + 0] = 200; grey[i * 4 + 1] = 200; grey[i * 4 + 2] = 200; grey[i * 4 + 3] = 255;
    }
    EXPECT(pip_rgba_is_flat(grey, 8, 8), "uniform grey snapshot is flat");
    EXPECT(pip_rgba_is_blank(grey, 8, 8), "uniform grey snapshot is blank");
    // A grey video box with control chrome on top is still blank.
    guint8 *greybox = g_malloc0(100 * 60 * 4);
    for (int i = 0; i < 100 * 60; i++) {
        greybox[i * 4 + 0] = 200; greybox[i * 4 + 1] = 200; greybox[i * 4 + 2] = 200;
        greybox[i * 4 + 3] = 255;
    }
    for (int y = 45; y < 60; y++)
        for (int x = 0; x < 100; x++) {
            greybox[(y * 100 + x) * 4 + 0] = 40;
            greybox[(y * 100 + x) * 4 + 1] = 40;
            greybox[(y * 100 + x) * 4 + 2] = 40;
        }
    EXPECT(pip_rgba_is_blank(greybox, 100, 60), "grey video box with controls is blank");
    guint8 *varied = g_malloc(8 * 8 * 4);
    for (int i = 0; i < 8 * 8; i++) {
        varied[i * 4 + 0] = (guint8)((i * 4) & 0xff);
        varied[i * 4 + 1] = (guint8)(255 - ((i * 3) & 0xff));
        varied[i * 4 + 2] = (guint8)((i * 7) & 0xff);
        varied[i * 4 + 3] = 255;
    }
    EXPECT(!pip_rgba_is_blank(varied, 8, 8), "colourful frame not blank");
    g_free(varied);
    g_free(greybox);
    g_free(grey);
    g_free(dark);
    g_free(buf4);

    // ── MPRIS helpers ──────────────────────────────────────────────────────
    EXPECT(strcmp(pip_mpris_status(FALSE, FALSE), "Stopped") == 0, "mpris stopped");
    EXPECT(strcmp(pip_mpris_status(TRUE, FALSE), "Paused") == 0, "mpris paused");
    EXPECT(strcmp(pip_mpris_status(TRUE, TRUE), "Playing") == 0, "mpris playing");
    char *id1 = pip_mpris_track_id("https://example.test/a.mp4");
    char *id2 = pip_mpris_track_id("https://example.test/a.mp4");
    char *id3 = pip_mpris_track_id("https://example.test/b.mp4");
    EXPECT(g_str_has_prefix(id1, "/org/search/MediaPlayer2/Track/"), "track id path");
    EXPECT(strcmp(id1, id2) == 0, "track id stable");
    EXPECT(strcmp(id1, id3) != 0, "track id unique per URI");
    g_free(id1);
    g_free(id2);
    g_free(id3);

    if (failures == 0) printf("test_pip: all checks passed\n");
    return failures == 0 ? 0 : 1;
}
