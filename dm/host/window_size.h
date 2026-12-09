// The Mac game window's size (front_mac.m; pure, so tests/t_window_size.c checks it without a screen or a window).
// DM_WINDOW_SIZE picks the window's starting content size, in points: 1x is the Switch's docked picture (1280 x 720), 1.5x and 2x multiply it, fill is the largest
// 16:9 window the screen's visible area holds, and <W>x<H> (from a window the player sized by hand, e.g. 1600x900) is that size. Fullscreen stays DM_FULLSCREEN.
// A size larger than the screen's visible area becomes the largest 16:9 size that fits, and no window is smaller than half of 1x (640 x 360).
// The size the player last chose for this game (Window menu or drag) is kept with the DM_WINDOW_SIZE it replaced, and wins at the next start while DM_WINDOW_SIZE is
// still that value: a new value from the launcher means a newer choice, so it wins and the kept one is dropped (ws_start). DM_WINDOW_REMEMBER=0 keeps nothing.
#pragma once
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

typedef enum { WS_NONE = 0, WS_1X, WS_1_5X, WS_2X, WS_FILL, WS_CUSTOM } ws_kind;
typedef struct { ws_kind kind; double w, h; } ws_choice;   // w, h only for WS_CUSTOM
enum { WS_BASE_W = 1280, WS_BASE_H = 720, WS_MIN_W = 640, WS_MIN_H = 360, WS_MAX = 16384 };

// "1x", "1", "1.5x", "1,5x", "1.5", "2x", "2", "fill", or "<W>x<H>" with whole points; anything else is WS_NONE (the caller logs it)
static int ws_parse(const char *s, ws_choice *out) {
    *out = (ws_choice){WS_NONE, 0, 0};
    if (!s || !*s) return 0;
    if (!strcasecmp(s, "1x") || !strcmp(s, "1")) { out->kind = WS_1X; return 1; }
    if (!strcasecmp(s, "1.5x") || !strcasecmp(s, "1,5x") || !strcmp(s, "1.5") || !strcmp(s, "1,5")) { out->kind = WS_1_5X; return 1; }
    if (!strcasecmp(s, "2x") || !strcmp(s, "2")) { out->kind = WS_2X; return 1; }
    if (!strcasecmp(s, "fill")) { out->kind = WS_FILL; return 1; }
    unsigned w, h; char x, end;
    if (strlen(s) <= 11 && sscanf(s, "%u%c%u%c", &w, &x, &h, &end) == 3 && (x == 'x' || x == 'X') && w >= WS_MIN_W && h >= WS_MIN_H && w <= WS_MAX && h <= WS_MAX) {
        out->kind = WS_CUSTOM; out->w = w; out->h = h; return 1;
    }
    return 0;
}
// The text ws_parse reads back: "1x", "1.5x", "2x", "fill", "<W>x<H>"; "" for WS_NONE
static void ws_format(ws_choice c, char *buf, size_t n) {
    switch (c.kind) {
    case WS_1X: snprintf(buf, n, "1x"); break;
    case WS_1_5X: snprintf(buf, n, "1.5x"); break;
    case WS_2X: snprintf(buf, n, "2x"); break;
    case WS_FILL: snprintf(buf, n, "fill"); break;
    case WS_CUSTOM: snprintf(buf, n, "%ux%u", (unsigned)lround(c.w), (unsigned)lround(c.h)); break;
    default: if (n) buf[0] = 0;
    }
}
// The largest 16:9 size inside area_w x area_h
static void ws_fit(double area_w, double area_h, double *w, double *h) {
    double s = fmin(area_w / WS_BASE_W, area_h / WS_BASE_H);
    *w = floor(WS_BASE_W * s); *h = floor(WS_BASE_H * s);
}
// The content size, in points, for a choice on a screen whose visible area holds area_w x area_h of content (0 x 0 when unknown: no limit)
static void ws_size(ws_choice c, double area_w, double area_h, double *w, double *h) {
    double k = c.kind == WS_1_5X ? 1.5 : c.kind == WS_2X ? 2 : 1;
    int known = area_w > 0 && area_h > 0;
    if (c.kind == WS_FILL) { if (known) ws_fit(area_w, area_h, w, h); else { *w = WS_BASE_W; *h = WS_BASE_H; } }
    else if (c.kind == WS_CUSTOM) { *w = c.w; *h = c.h; }
    else { *w = WS_BASE_W * k; *h = WS_BASE_H * k; }
    if (known && (*w > area_w || *h > area_h)) {
        if (c.kind == WS_CUSTOM) { *w = fmin(*w, area_w); *h = fmin(*h, area_h); }   // the player's own shape, cut to the screen
        else ws_fit(area_w, area_h, w, h);
    }
    *w = fmax(*w, WS_MIN_W); *h = fmax(*h, WS_MIN_H);
}
// A size the player dragged to: the preset it matches within 2 points, else a custom size. A multiple counts only where it fits whole (2x cut to the screen
// is fill's size, and reads as fill); fill only on a known screen
static ws_choice ws_from_size(double w, double h, double area_w, double area_h) {
    static const ws_kind presets[] = {WS_1X, WS_1_5X, WS_2X, WS_FILL};
    static const double scale[] = {1, 1.5, 2, 0};
    int known = area_w > 0 && area_h > 0;
    for (size_t i = 0; i < sizeof presets / sizeof *presets; i++) {
        double pw, ph;
        if (presets[i] == WS_FILL) { if (!known) continue; ws_fit(area_w, area_h, &pw, &ph); }
        else { pw = WS_BASE_W * scale[i]; ph = WS_BASE_H * scale[i]; if (known && (pw > area_w || ph > area_h)) continue; }
        if (fabs(pw - w) <= 2 && fabs(ph - h) <= 2) return (ws_choice){presets[i], 0, 0};
    }
    ws_choice c = {WS_CUSTOM, round(w), round(h)};
    if (c.w < WS_MIN_W) c.w = WS_MIN_W;
    if (c.h < WS_MIN_H) c.h = WS_MIN_H;
    return c;
}
// The starting choice: the kept one (saved, with the DM_WINDOW_SIZE it was kept under) while DM_WINDOW_SIZE is still that value, else DM_WINDOW_SIZE, else 1x.
// *drop_saved says the kept one is stale (the launcher's value changed since): the caller forgets it
static ws_choice ws_start(const char *env, const char *saved, const char *saved_env, int remember, int *drop_saved) {
    ws_choice c; const char *e = env ? env : "", *se = saved_env ? saved_env : "";
    *drop_saved = 0;
    if (remember && saved && *saved) {
        if (!strcmp(e, se) && ws_parse(saved, &c)) return c;
        *drop_saved = 1;
    }
    if (ws_parse(e, &c)) return c;
    return (ws_choice){WS_1X, 0, 0};
}
