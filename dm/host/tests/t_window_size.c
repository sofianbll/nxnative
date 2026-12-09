// The Mac game window's sizes (window_size.h): presets, fill, the screen's limit, sizes dragged by hand and which choice starts a game. No screen, no window.
#include <stdio.h>
#include "../window_size.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; fprintf(stderr, "FAIL line %d: ", __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)
static void size_is(const char *spec, double aw, double ah, double ew, double eh) {
    ws_choice c; int ok = ws_parse(spec, &c); double w, h; ws_size(c, aw, ah, &w, &h);
    CHECK(ok && w == ew && h == eh, "%s on %gx%g: %gx%g, expected %gx%g", spec, aw, ah, w, h, ew, eh);
}

int main(void) {
    ws_choice c; char t[32];
    // Spellings, and what they read back as
    const char *good[] = {"1x", "1", "1.5x", "1,5x", "1.5", "2X", "2", "fill", "1600x900", "1600X900"};
    const char *back[] = {"1x", "1x", "1.5x", "1.5x", "1.5x", "2x", "2x", "fill", "1600x900", "1600x900"};
    for (int i = 0; i < 10; i++) { CHECK(ws_parse(good[i], &c), "%s parses", good[i]); ws_format(c, t, sizeof t); CHECK(!strcmp(t, back[i]), "%s reads back as %s, not %s", good[i], back[i], t); }
    const char *bad[] = {"", "3x", "0", "big", "1600x", "x900", "100x100", "99999x900", "1600x900x2", "1600 x 900", "fullscreen", NULL};
    for (int i = 0; bad[i]; i++) CHECK(!ws_parse(bad[i], &c) && c.kind == WS_NONE, "'%s' is refused", bad[i]);
    CHECK(!ws_parse(NULL, &c), "NULL is refused");

    // A 1512 x 945 MacBook Pro 14" visible area less the title bar and menu bar (about 1512 x 920 of content), a 2560 x 1415 one (1440p screen), unknown (0 x 0)
    size_is("1x", 2560, 1415, 1280, 720);
    size_is("1.5x", 2560, 1415, 1920, 1080);
    size_is("2x", 2560, 1415, 2515, 1415);   // 2560 x 1440 does not fit: the largest 16:9 that does
    size_is("fill", 2560, 1415, 2515, 1415);
    size_is("fill", 1512, 920, 1512, 850);
    size_is("1.5x", 1512, 920, 1512, 850);   // 1920 x 1080 does not fit: fill instead
    size_is("1x", 1512, 920, 1280, 720);
    size_is("2x", 0, 0, 2560, 1440);   // screen unknown: no limit
    size_is("fill", 0, 0, 1280, 720);
    size_is("1600x900", 2560, 1415, 1600, 900);
    size_is("3000x900", 2560, 1415, 2560, 900);   // a custom size keeps its shape, cut to the screen
    size_is("1x", 600, 300, 640, 360);   // never below half of 1x

    // A size dragged by hand: a preset when within 2 points, fill on this screen, else custom
    c = ws_from_size(1281, 719, 2560, 1415); CHECK(c.kind == WS_1X, "1281x719 is 1x");
    c = ws_from_size(1920, 1080, 2560, 1415); CHECK(c.kind == WS_1_5X, "1920x1080 is 1.5x");
    c = ws_from_size(2514, 1415, 2560, 1415); CHECK(c.kind == WS_FILL, "the screen's fill size is fill");
    c = ws_from_size(1700.4, 950.6, 2560, 1415); ws_format(c, t, sizeof t); CHECK(c.kind == WS_CUSTOM && !strcmp(t, "1700x951"), "a free size is custom: %s", t);
    c = ws_from_size(100, 100, 0, 0); CHECK(c.kind == WS_CUSTOM && c.w == 640 && c.h == 360, "a tiny drag keeps the minimum");

    // Which choice starts: the kept one while the launcher's value is the one it was kept under
    int drop;
    c = ws_start(NULL, NULL, NULL, 1, &drop); CHECK(c.kind == WS_1X && !drop, "nothing set: 1x");
    c = ws_start("2x", NULL, NULL, 1, &drop); CHECK(c.kind == WS_2X && !drop, "the launcher's 2x");
    c = ws_start("2x", "fill", "2x", 1, &drop); CHECK(c.kind == WS_FILL && !drop, "kept under the same 2x: fill wins");
    c = ws_start(NULL, "1600x900", "", 1, &drop); CHECK(c.kind == WS_CUSTOM && c.w == 1600 && !drop, "kept with nothing set, nothing set now: kept wins");
    c = ws_start("1.5x", "fill", "2x", 1, &drop); CHECK(c.kind == WS_1_5X && drop, "the launcher changed since: its 1.5x wins, the kept one is dropped");
    c = ws_start("2x", "fill", "2x", 0, &drop); CHECK(c.kind == WS_2X && !drop, "DM_WINDOW_REMEMBER=0: the kept one is not read, nor dropped");
    c = ws_start("2x", "junk", "2x", 1, &drop); CHECK(c.kind == WS_2X && drop, "a damaged kept value is dropped");
    c = ws_start("huge", NULL, NULL, 1, &drop); CHECK(c.kind == WS_1X, "a bad launcher value: 1x");

    printf("window sizes: presets, fill, screen limit, drags, start choice: %s\n", fails ? "FAILED" : "OK");
    return fails != 0;
}
