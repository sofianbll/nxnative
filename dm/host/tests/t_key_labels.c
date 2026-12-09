// Key names by keyboard layout (key_labels_mac.h): the French AZERTY, US and German QWERTZ layouts are read from the system's installed layouts by ID, without
// changing this Mac's layout, and the help for the default map names the keys as each layout prints them. No window, no keyboard.
#include <assert.h>
#include "../key_labels_mac.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; fprintf(stderr, "FAIL line %d: ", __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

static TISInputSourceRef layout(const char *id) {
    CFStringRef sid = CFStringCreateWithCString(NULL, id, kCFStringEncodingUTF8);
    const void *k[] = {kTISPropertyInputSourceID}, *v[] = {sid};
    CFDictionaryRef filter = CFDictionaryCreate(NULL, k, v, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFArrayRef list = TISCreateInputSourceList(filter, true);   // installed layouts too, not only the enabled ones
    TISInputSourceRef src = list && CFArrayGetCount(list) ? (TISInputSourceRef)CFRetain(CFArrayGetValueAtIndex(list, 0)) : NULL;
    if (list) CFRelease(list);
    CFRelease(filter); CFRelease(sid);
    return src;
}
static void expect(const void *uchr, unsigned code, const char *want, int fr) {
    char got[32]; kl_name(uchr, code, fr, got, sizeof got);
    CHECK(!strcmp(got, want), "key %u: '%s', expected '%s'", code, got, want);
}

int main(void) {
    TISInputSourceRef fr = layout("com.apple.keylayout.French"), us = layout("com.apple.keylayout.US"), de = layout("com.apple.keylayout.German");
    CHECK(fr && us && de, "the French, US and German layouts are installed");
    const void *f = kl_source_data(fr), *u = kl_source_data(us), *d = kl_source_data(de);
    CHECK(f && u && d, "each layout has 'uchr' data");

    // AZERTY: the host's W A S D positions print Z Q S D; Q E (L R) print A E; Z C (ZL ZR) print W C
    expect(f, kVK_ANSI_W, "Z", 1); expect(f, kVK_ANSI_A, "Q", 1); expect(f, kVK_ANSI_S, "S", 1); expect(f, kVK_ANSI_D, "D", 1);
    expect(f, kVK_ANSI_Q, "A", 1); expect(f, kVK_ANSI_E, "E", 1); expect(f, kVK_ANSI_Z, "W", 1); expect(f, kVK_ANSI_C, "C", 1);
    expect(f, kVK_ANSI_J, "J", 1); expect(f, kVK_ANSI_M, ",", 1);   // the US M position prints a comma on AZERTY
    // US and QWERTZ
    expect(u, kVK_ANSI_W, "W", 0); expect(u, kVK_ANSI_Q, "Q", 0); expect(u, kVK_ANSI_Z, "Z", 0);
    expect(d, kVK_ANSI_Y, "Z", 0); expect(d, kVK_ANSI_Z, "Y", 0); expect(d, kVK_ANSI_W, "W", 0);
    // Keys that type no character, and a Mac without layout data
    expect(f, kVK_Return, "Entrée", 1); expect(f, kVK_Space, "Espace", 1); expect(u, kVK_Tab, "Tab", 0); expect(u, kVK_LeftArrow, "←", 0);
    expect(NULL, kVK_ANSI_W, "W", 0); expect(NULL, 127, "#127", 0);

    // The help for the default map
    key_map m; key_map_default(&m);
    char help[1024];
    kl_help(&m, f, 1, help, sizeof help);
    CHECK(strstr(help, "Stick gauche : Z Q S D\n"), "AZERTY help: left stick, got:\n%s", help);
    CHECK(strstr(help, "A B X Y : J K U I\n"), "AZERTY help: face buttons");
    CHECK(strstr(help, "L R : A E\n") && strstr(help, "ZL ZR : W C\n"), "AZERTY help: shoulders");
    CHECK(strstr(help, "+ − : Entrée Tab\n") && strstr(help, "Croix : ↑ ← ↓ →\n") && strstr(help, "Secouer : Espace\n"), "AZERTY help: other rows");
    CHECK(strstr(help, "Stick droit : Maj + les touches de la croix"), "AZERTY help: right stick by Shift");
    kl_help(&m, u, 0, help, sizeof help);
    CHECK(strstr(help, "Left stick: W A S D\n") && strstr(help, "L R: Q E\n") && strstr(help, "Right stick: Shift + the D-pad keys"), "US help, got:\n%s", help);
    // A remapped map (DM_KEYMAP): the names follow the keys, a function on no key reads "—", a right stick on keys is listed
    CHECK(!key_map_parse(&m, "LUp=126,RUp=13,RDown=1,RLeft=0,RRight=2,Shake=none"), "remap parses");
    kl_help(&m, f, 1, help, sizeof help);
    CHECK(strstr(help, "Stick gauche : ↑ — — —\n") && strstr(help, "Secouer : —\n") && strstr(help, "Stick droit : Z Q S D"), "remapped AZERTY help, got:\n%s", help);
    char tiny[8]; kl_help(&m, f, 1, tiny, sizeof tiny); CHECK(strlen(tiny) < sizeof tiny, "the help is cut to its buffer");

    kl_release(fr); kl_release(us); kl_release(de);
    printf("key labels: French, US and German layouts, help and remaps: %s\n", fails ? "FAILED" : "OK");
    return fails != 0;
}
