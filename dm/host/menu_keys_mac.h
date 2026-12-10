// The Mac front end's ⌘ shortcuts on a digit or a sign (Window › ⌘1 to ⌘4, Controls › ⌘/), true on every keyboard layout (front_mac.m; tests/t_menu_keys.m).
// A menu shows "⌘1", but on a French AZERTY keyboard the key marked 1 types "&" and needs Shift for the digit, so AppKit matches ⌘1 only with Shift held; and ⇧⌘3
// and ⇧⌘4 are macOS's screenshots. As Chromium does for ⌘ and a number key (ui/base/cocoa/nsmenuitem_additions.mm), ⌘ with the key that carries the character runs the item,
// without Shift: what the menu shows is what the player presses. The items turn AppKit's own remapping off (allowsAutomaticKeyEquivalentLocalization, which Apple
// documents for an app that does this itself), so the menu keeps showing ⌘1. With Shift, a digit's item does not run: ⇧⌘ and a digit stay the system's.
#pragma once
#import <Cocoa/Cocoa.h>
#include "key_labels_mac.h"

// Adds an item whose shortcut is ⌘ and key (a digit or a sign)
static NSMenuItem *mk_add(NSMenu *m, NSString *title, SEL action, id target, NSString *key) {
    NSMenuItem *it = [m addItemWithTitle:title action:action keyEquivalent:key];
    it.target = target; it.keyEquivalentModifierMask = NSEventModifierFlagCommand;
    it.allowsAutomaticKeyEquivalentLocalization = NO;
    return it;
}
// What key types on the layout data uchr, alone or with Shift; nil when nothing
static NSString *mk_char(const void *uchr, unsigned short key, BOOL shift) {
    UInt32 dead = 0; UniChar c[4]; UniCharCount n = 0;
    OSStatus st = UCKeyTranslate((const UCKeyboardLayout *)uchr, key, kUCKeyActionDown, shift ? shiftKey >> 8 : 0, LMGetKbdType(), kUCKeyTranslateNoDeadKeysMask, &dead, 4, &n, c);
    return st == noErr && n > 0 ? [NSString stringWithCharacters:c length:n] : nil;
}
// The item whose shortcut is ⌘ alone and key, in menu or below it
static NSMenuItem *mk_find(NSMenu *menu, NSString *key) {
    for (NSMenuItem *it in menu.itemArray) {
        if (it.submenu) { NSMenuItem *f = mk_find(it.submenu, key); if (f) return f; }
        else if (it.keyEquivalentModifierMask == NSEventModifierFlagCommand && [it.keyEquivalent isEqualToString:key]) return it;
    }
    return nil;
}
// A key pressed with ⌘, before AppKit's menus see it: YES when it is dealt with here. uchr: the current layout's data (kl_current)
static BOOL mk_key(NSMenu *bar, NSEvent *e, const void *uchr) {
    NSEventModifierFlags mods = e.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagShift | NSEventModifierFlagControl | NSEventModifierFlagOption);
    BOOL shift = mods == (NSEventModifierFlagCommand | NSEventModifierFlagShift);
    if (!uchr || (!shift && mods != NSEventModifierFlagCommand) || (e.modifierFlags & NSEventModifierFlagNumericPad)) return NO;
    NSString *plain = mk_char(uchr, e.keyCode, NO), *upper = mk_char(uchr, e.keyCode, YES);
    if (upper.length != 1 || [plain isEqualToString:upper] || [NSCharacterSet.letterCharacterSet characterIsMember:[upper characterAtIndex:0]]) return NO;   // a letter's two cases are AppKit's: ⌘C is not ⇧⌘C
    if (!shift && plain && mk_find(bar, plain)) return NO;   // the key's own character is a shortcut: AppKit runs it
    NSMenuItem *it = mk_find(bar, upper);
    if (!it) return NO;
    if (shift) return [NSCharacterSet.decimalDigitCharacterSet characterIsMember:[upper characterAtIndex:0]];
    [it.menu update];   // validateMenuItem: off in fullscreen
    if (!it.enabled) return NO;
    if (!e.isARepeat) [it.menu performActionForItemAtIndex:[it.menu indexOfItem:it]];
    return YES;
}
