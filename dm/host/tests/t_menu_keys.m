// The Mac menus' ⌘ shortcuts on a digit or a sign work as the menu shows them, without Shift, on AZERTY, QWERTY and other layouts (menu_keys_mac.h). Key presses are
// made up for layouts read from the system by ID: this Mac's layout does not change, and no window opens. Built with -DMK_APPKIT_ONLY it shows AppKit alone, which fails on AZERTY.
#include "../menu_keys_mac.h"

static int checks, fails;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL line %d: ", __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)
static NSString *fired; static BOOL off;
@interface Target : NSObject @end
@implementation Target
- (void)go:(NSMenuItem *)it { fired = fired ? [fired stringByAppendingFormat:@" + %@", it.title] : it.title; }
- (BOOL)validateMenuItem:(NSMenuItem *)it { (void)it; return !off; }
@end
static TISInputSourceRef layout(NSString *id) {
    NSArray *list = CFBridgingRelease(TISCreateInputSourceList((__bridge CFDictionaryRef)@{(__bridge NSString *)kTISPropertyInputSourceID: id}, true));
    return list.count ? (TISInputSourceRef)CFBridgingRetain(list[0]) : NULL;
}
// The key that carries ch, alone or with Shift; -1 when none does
static int key_of(const void *uchr, NSString *ch) {
    for (int shift = 0; shift < 2; shift++) for (int c = 0; c <= kVK_ANSI_Grave; c++) if ([mk_char(uchr, (unsigned short)c, shift) isEqualToString:ch]) return c;
    return -1;
}
static NSEvent *event(const void *uchr, int key, NSEventModifierFlags mods, BOOL repeat) {
    NSString *ch = mk_char(uchr, (unsigned short)key, (mods & NSEventModifierFlagShift) != 0) ?: @"";
    return [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:mods timestamp:0 windowNumber:0 context:nil
                          characters:ch charactersIgnoringModifiers:ch isARepeat:repeat keyCode:(unsigned short)key];
}
// The key pressed as front_mac.m's key monitor deals with it: what ran, or nil
static NSString *press(NSMenu *bar, const void *uchr, int key, NSEventModifierFlags mods, BOOL repeat) {
    NSEvent *e = event(uchr, key, mods, repeat);
    assert(e);
    fired = nil;
#ifndef MK_APPKIT_ONLY
    if (mk_key(bar, e, uchr)) return fired;
#endif
    [bar performKeyEquivalent:e];
    return fired;
}

int main(void) { @autoreleasepool {
    [NSApplication sharedApplication]; [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];
    Target *t = [Target new]; NSMenu *bar = [NSMenu new], *wm = [[NSMenu alloc] initWithTitle:@"Window"], *cm = [[NSMenu alloc] initWithTitle:@"Controls"];
    [[bar addItemWithTitle:@"" action:nil keyEquivalent:@""] setSubmenu:wm]; [[bar addItemWithTitle:@"" action:nil keyEquivalent:@""] setSubmenu:cm];
    // front_mac.m's menus: the five shortcuts, and the other ones beside them
    NSArray *keys = @[@"1", @"2", @"3", @"4", @"/"];
    for (NSString *k in keys) mk_add([k isEqualToString:@"/"] ? cm : wm, k, @selector(go:), t, k);
    NSMenuItem *cheats = [wm addItemWithTitle:@"cheats" action:@selector(go:) keyEquivalent:@"c"]; cheats.target = t; cheats.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagShift;
    [wm addItemWithTitle:@"reload" action:@selector(go:) keyEquivalent:@"r"].target = t;
    NSApp.mainMenu = bar;
    NSArray *names = @[@"French", @"French-PC", @"ABC-AZERTY", @"Belgian", @"US", @"ABC", @"British", @"German", @"SwissFrench", @"Canadian-CSA", @"Spanish-ISO", @"Czech"];
    int tested = 0; NSMutableArray *how = [NSMutableArray array];
    for (NSString *n in names) {
        TISInputSourceRef src = layout([@"com.apple.keylayout." stringByAppendingString:n]); const void *u = kl_source_data(src);
        if (!u) { fprintf(stderr, "layout %s is not on this Mac\n", n.UTF8String); if (src) CFRelease(src); continue; }
        tested++;
        for (NSString *k in keys) {
            int key = key_of(u, k);
            if (key < 0) { fprintf(stderr, "%s types no %s\n", n.UTF8String, k.UTF8String); continue; }
            NSString *got = press(bar, u, key, NSEventModifierFlagCommand, NO);
            CHECK([got isEqualToString:k], "%s: the menu shows ⌘%s, ⌘ and that key (%s) ran %s", n.UTF8String, k.UTF8String, mk_char(u, (unsigned short)key, NO).UTF8String, got ? got.UTF8String : "nothing");
            if ([k isEqualToString:@"/"]) continue;
            CHECK(!press(bar, u, key, NSEventModifierFlagCommand | NSEventModifierFlagShift, NO), "%s: ⇧⌘%s stays the system's (screenshots)", n.UTF8String, k.UTF8String);
            CHECK(!press(bar, u, key, NSEventModifierFlagCommand | NSEventModifierFlagOption, NO) && !press(bar, u, key, NSEventModifierFlagCommand | NSEventModifierFlagControl, NO), "%s: ⌥⌘%s and ⌃⌘%s run nothing", n.UTF8String, k.UTF8String, k.UTF8String);
        }
        int c = key_of(u, @"c"), r = key_of(u, @"r");
        CHECK(!mk_key(bar, event(u, c, NSEventModifierFlagCommand, NO), u) && !mk_key(bar, event(u, r, NSEventModifierFlagCommand, NO), u), "%s: letters are left to AppKit", n.UTF8String);
        CHECK([press(bar, u, r, NSEventModifierFlagCommand, NO) isEqualToString:@"reload"], "%s: ⌘R still runs once", n.UTF8String);
        [how addObject:[NSString stringWithFormat:@"%@ ⌘%@", n, mk_char(u, (unsigned short)key_of(u, @"1"), NO)]];
        CFRelease(src);
    }
    CHECK(tested >= 6, "at least six layouts, AZERTY and QWERTY among them: %d", tested);
    // What the menu shows does not change with the layout; fullscreen turns the sizes off; a key held down runs once
    for (NSString *k in keys) { NSMenuItem *it = mk_find(bar, k); CHECK(it && !it.allowsAutomaticKeyEquivalentLocalization, "⌘%s is shown as it is", k.UTF8String); }
    TISInputSourceRef fr = layout(@"com.apple.keylayout.French"); const void *f = kl_source_data(fr); CHECK(f, "the French layout");
    off = YES; CHECK(!press(bar, f, kVK_ANSI_1, NSEventModifierFlagCommand, NO), "an item that is off does not run"); off = NO;
    CHECK(!press(bar, f, kVK_ANSI_1, NSEventModifierFlagCommand, YES), "a key held down does not run again");
    kl_release(fr);
    printf("menu keys: %d checks, %d failures (the key marked 1: %s)\n", checks, fails, [how componentsJoinedByString:@", "].UTF8String);
    return fails != 0;
} }
