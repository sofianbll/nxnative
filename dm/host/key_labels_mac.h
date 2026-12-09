// The names of the Mac keyboard's keys as this Mac's keyboard layout prints them (front_mac.m: the Controls › Keyboard Keys help and the start log line;
// tests/t_key_labels.c checks French, US and German layouts without a window). The host reads keys by position (virtual key codes, input_map.h): on a French
// AZERTY Mac the left stick is the keys printed Z Q S D, and L R the keys printed A E. These names say so, instead of the US names W A S D and Q E.
// A key's name comes from UCKeyTranslate's display action on the layout's 'uchr' data (no dead-key state, no modifier), upper-cased; keys that type no
// character (Return, Tab, Space, the arrows, function keys) have fixed names. A layout without 'uchr' data (some input methods) falls back to the current
// ASCII-capable layout, then to the US names.
#pragma once
#include <Carbon/Carbon.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "input_map.h"

// A key that types no character: its fixed name, else NULL
static const char *kl_fixed(unsigned code, int fr) {
    switch (code) {
    case kVK_Return: return fr ? "Entrée" : "Return";
    case kVK_Tab: return "Tab";
    case kVK_Space: return fr ? "Espace" : "Space";
    case kVK_Delete: return fr ? "Effacer" : "Delete";
    case kVK_Escape: return fr ? "Échap" : "Esc";
    case kVK_LeftArrow: return "←";
    case kVK_RightArrow: return "→";
    case kVK_UpArrow: return "↑";
    case kVK_DownArrow: return "↓";
    case kVK_ANSI_KeypadEnter: return fr ? "Entrée (pavé)" : "Enter";
    case kVK_ForwardDelete: return fr ? "Suppr" : "Del";
    case kVK_Home: return fr ? "Début" : "Home";
    case kVK_End: return fr ? "Fin" : "End";
    case kVK_PageUp: return "Page ↑";
    case kVK_PageDown: return "Page ↓";
    }
    static const unsigned fkeys[] = {kVK_F1, kVK_F2, kVK_F3, kVK_F4, kVK_F5, kVK_F6, kVK_F7, kVK_F8, kVK_F9, kVK_F10, kVK_F11, kVK_F12};
    static const char *const fnames[] = {"F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12"};
    for (int i = 0; i < 12; i++) if (fkeys[i] == code) return fnames[i];
    return NULL;
}
// The US name of a printing key, for a Mac without layout data
static const char *kl_us(unsigned code) {
    static const char *const us[] = {
        [kVK_ANSI_A] = "A", [kVK_ANSI_S] = "S", [kVK_ANSI_D] = "D", [kVK_ANSI_F] = "F", [kVK_ANSI_H] = "H", [kVK_ANSI_G] = "G", [kVK_ANSI_Z] = "Z", [kVK_ANSI_X] = "X",
        [kVK_ANSI_C] = "C", [kVK_ANSI_V] = "V", [kVK_ANSI_B] = "B", [kVK_ANSI_Q] = "Q", [kVK_ANSI_W] = "W", [kVK_ANSI_E] = "E", [kVK_ANSI_R] = "R", [kVK_ANSI_Y] = "Y",
        [kVK_ANSI_T] = "T", [kVK_ANSI_1] = "1", [kVK_ANSI_2] = "2", [kVK_ANSI_3] = "3", [kVK_ANSI_4] = "4", [kVK_ANSI_6] = "6", [kVK_ANSI_5] = "5", [kVK_ANSI_9] = "9",
        [kVK_ANSI_7] = "7", [kVK_ANSI_8] = "8", [kVK_ANSI_0] = "0", [kVK_ANSI_O] = "O", [kVK_ANSI_U] = "U", [kVK_ANSI_I] = "I", [kVK_ANSI_P] = "P", [kVK_ANSI_L] = "L",
        [kVK_ANSI_J] = "J", [kVK_ANSI_K] = "K", [kVK_ANSI_N] = "N", [kVK_ANSI_M] = "M",
    };
    return code < sizeof us / sizeof *us ? us[code] : NULL;
}
// The name of key code on the layout data uchr (a UCKeyboardLayout, or NULL for the US names), UTF-8 into out; "#<code>" when nothing names it
static void kl_name(const void *uchr, unsigned code, int fr, char *out, size_t n) {
    const char *f = kl_fixed(code, fr);
    if (f) { snprintf(out, n, "%s", f); return; }
    if (uchr) {
        UInt32 dead = 0; UniChar chars[4]; UniCharCount len = 0;
        OSStatus st = UCKeyTranslate((const UCKeyboardLayout *)uchr, (UInt16)code, kUCKeyActionDisplay, 0, LMGetKbdType(),
                                     kUCKeyTranslateNoDeadKeysMask, &dead, 4, &len, chars);
        if (st == noErr && len > 0 && chars[0] > ' ') {
            CFMutableStringRef s = CFStringCreateMutable(NULL, 0);
            CFStringAppendCharacters(s, chars, (CFIndex)len);
            CFStringUppercase(s, NULL);
            int ok = CFStringGetCString(s, out, (CFIndex)n, kCFStringEncodingUTF8);
            CFRelease(s);
            if (ok) return;
        }
    }
    const char *us = kl_us(code);
    if (us) snprintf(out, n, "%s", us); else snprintf(out, n, "#%u", code);
}
// The 'uchr' data of an input source (kept alive by the source), or NULL
static const void *kl_source_data(TISInputSourceRef src) {
    if (!src) return NULL;
    CFDataRef d = TISGetInputSourceProperty(src, kTISPropertyUnicodeKeyLayoutData);
    return d ? CFDataGetBytePtr(d) : NULL;
}
// The current keyboard layout's data, else the current ASCII-capable layout's; *keep holds the source until the caller releases it (CFRelease, NULL-safe via kl_release)
static const void *kl_current(TISInputSourceRef *keep) {
    *keep = TISCopyCurrentKeyboardLayoutInputSource();
    const void *d = kl_source_data(*keep);
    if (d) return d;
    if (*keep) CFRelease(*keep);
    *keep = TISCopyCurrentASCIICapableKeyboardLayoutInputSource();
    return kl_source_data(*keep);
}
static void kl_release(TISInputSourceRef keep) { if (keep) CFRelease(keep); }
// The current layout's localized name ("French", "ABC"), UTF-8, or "" when unknown
static void kl_layout_name(TISInputSourceRef src, char *out, size_t n) {
    CFStringRef s = src ? TISGetInputSourceProperty(src, kTISPropertyLocalizedName) : NULL;
    if (!s || !CFStringGetCString(s, out, (CFIndex)n, kCFStringEncodingUTF8)) { if (n) out[0] = 0; }
}

// The key holding function fn in m (the lowest code), or -1
static int kl_key_of(const key_map *m, int fn) { for (int c = 0; c < IM_KEYS; c++) if (m->fn[c] == fn) return c; return -1; }
// Appends the names of the keys holding fns (space-separated, "—" for a function on no key)
static void kl_keys(const key_map *m, const void *uchr, int fr, const int *fns, int count, char *out, size_t n) {
    size_t at = strlen(out);
    for (int i = 0; i < count && at + 1 < n; i++) {
        int c = kl_key_of(m, fns[i]); char name[32];
        if (c < 0) snprintf(name, sizeof name, "—"); else kl_name(uchr, (unsigned)c, fr, name, sizeof name);
        at += (size_t)snprintf(out + at, n - at, "%s%s", i ? " " : "", name);
        if (at >= n) at = n - 1;
    }
}
// The keyboard help: one line per group of buttons, the keys named as this layout prints them. The right stick is Shift with the D-pad's keys unless DM_KEYMAP gives it keys
static void kl_help(const key_map *m, const void *uchr, int fr, char *out, size_t n) {
    static const struct { const char *en, *fr; int fns[4], count; } rows[] = {
        {"Left stick", "Stick gauche", {IM_LUP, IM_LLEFT, IM_LDOWN, IM_LRIGHT}, 4},
        {"A B X Y", "A B X Y", {0, 1, 2, 3}, 4},
        {"L R", "L R", {6, 7}, 2},
        {"ZL ZR", "ZL ZR", {8, 9}, 2},
        {"+ −", "+ −", {10, 11}, 2},
        {"D-pad", "Croix", {13, 12, 15, 14}, 4},
        {"Press left / right stick", "Clic stick gauche / droit", {4, 5}, 2},
        {"Shake", "Secouer", {IM_SHAKE}, 1},
    };
    if (!n) return;
    out[0] = 0;
    for (size_t r = 0; r < sizeof rows / sizeof *rows; r++) {
        size_t at = strlen(out);
        snprintf(out + at, n - at, "%s : ", fr ? rows[r].fr : rows[r].en);
        if (!fr) { char *colon = strstr(out + at, " : "); if (colon) memmove(colon, colon + 1, strlen(colon + 1) + 1); }   // English: "Left stick: …"
        kl_keys(m, uchr, fr, rows[r].fns, rows[r].count, out, n);
        at = strlen(out); if (at + 1 < n) { out[at] = '\n'; out[at + 1] = 0; }
    }
    size_t at = strlen(out);
    int right[4] = {IM_RUP, IM_RLEFT, IM_RDOWN, IM_RRIGHT}, mapped = 0;
    for (int i = 0; i < 4; i++) mapped |= kl_key_of(m, right[i]) >= 0;
    if (mapped) {
        snprintf(out + at, n - at, "%s", fr ? "Stick droit : " : "Right stick: ");
        kl_keys(m, uchr, fr, right, 4, out, n);
    } else snprintf(out + at, n - at, "%s", fr ? "Stick droit : Maj + les touches de la croix" : "Right stick: Shift + the D-pad keys");
}
