// The C and Objective-C functions the Swift front end calls. project.yml points SWIFT_OBJC_BRIDGING_HEADER here.
#import "CloudSaves.h"
#import "DmGameMenu.h"
#import "NextendoSignIn.h"
#import "DmRotation.h"
#include "save_sync.h"
int front_screen_max_fps(void);   // front.h, front_ios.m: the Frame rate row offers 40 and 120 only on a 120 Hz screen (LauncherSettings.swift offeredOptions)
