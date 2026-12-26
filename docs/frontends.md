# Front ends

A graphical app that packs games, keeps a library of them or starts them is a project of its own that builds on nxnative. [NX2Apple](https://github.com/LNPANDY/NX2Apple), [NX Play](https://github.com/varyform/nx-native-wrapper) and [NxNative Launcher](https://github.com/rennan101us/nxnative_Launcher) are such apps. This page lists what such an app can rely on: how it runs a build and follows it, what a built app says about its game's settings, and how it starts a game with them. None of it needs a change to nxnative; when a front end needs more, the piece it needs is an issue or a small PR here.

- [Building: the NSP script](#building-the-nsp-script)
- [The settings list](#the-settings-list)
- [Starting a game](#starting-a-game)
- [Mac controller assignment](#mac-controller-assignment)
- [Mac Home menu and background pause](#mac-home-menu-and-background-pause)
- [Session events](#session-events)
- [An app that hosts the engine](#an-app-that-hosts-the-engine)
- [Microphone input on Mac](#microphone-input-on-mac)
- [Nextendo on Mac](#nextendo-on-mac)
- [Following main](#following-main)
- [What a front end cannot see yet](#what-a-front-end-cannot-see-yet)

## Building: the NSP script

`scripts/build_ipa_from_nsp.py <NSP folder>` builds one game: an IPA by default, a Mac app with `--platform mac-app`, at the path `-o` names. Its options are in [The packing script in detail](development.md#the-packing-script-in-detail) and `--help`.

For RomFS mods packed into an IPA, Xcode project, or Mac app (or included in a `--platform mac` run command), pass `--romfs-overlay <folder>` for each enabled mod's `romfs` folder, the first winning, as a Mac start lists them in `DM_ROMFS_OVERLAY` (runtime `DM_ROMFS_OVERLAY` from the launch environment or `env.txt` still takes precedence over packed folders). For a NUP without embedded DLC, pass `--aoc-dir <folder>` on each build to include the player's numbered DLC images. Keep this input folder outside the build directory so cleanup can remove staged copies safely. [Separate DLC for a NUP](reference/packing.md#separate-dlc-for-a-nup)

With `--progress json` it asks nothing and writes one JSON object per line on stdout. Every object has `ev` (the event) and `t` (Unix time, seconds):

| `ev` | Fields | When |
|---|---|---|
| `stage` | `k`, `n` (stage k of n), `name`, `step` | a stage starts; `n` can grow during the build (a provisional profile's heap check) |
| `step` | `k`, `name`, `step` | a new step within the stage; its count starts again |
| `progress` | `k`, `name`, `step`, `done`, `total`, `unit` (`''`, `'B'` for bytes, `'files'`, …), `est` (the total is an estimate), `note`, `frac` (0 to 0.99, or `null` when the work cannot be counted), `eta` (seconds or `null`), `elapsed` | the count changes; at most every 0.5 s while only the count moves |
| `stage_end` | `k`, `name`, `ok`, `summary`, `elapsed`; `warn` (`true`, only when the stage finished without what it makes, with `ok` true: a pipeline archive that failed, so the app is packed without one) | a stage ends |
| `shaders_stale` | `reason` (`'chain'`: libraries of another translation chain `DMSH_CHAIN`; `'inputs'`: the profile's shader inputs differ from the library's stamp `inputs.tsv`), `old` (the chain folders `b-<V>` or the stamp's digest), `new` (`b-<V>` now or the digest now), `count` (base libraries scheduled: one per current shader key and selected target, including cache restores) | once per shader step, before rebuilding after a chain or profile change; interrupted chain rebuilds still report it until the selected targets have stamped libraries. A step that reuses its libraries, or has none cached for its targets, sends none. A `say` with the same news follows |
| `game` | `title_id` (the base game's, as the app's `DMTitleID`), `name`, `version`, `bundle_id` (what the app will carry, after `--app-name` and `--bundle-id`), `out` (the IPA or Mac app the build will write; `null` for `--prepare-xcode`), `icon` (the image given with `--icon`, else the game's own icon as extracted, a 256×256 `icon.jpg` in the build folder, else the image given with `--fallback-icon`, or `null` without any; pass a stand-in with `--fallback-icon` rather than `--icon`, so a game that carries an icon keeps it), `build` (the game's disposable script-owned `<title ID>_build` folder, or `null` when `--work-dir` named the folder, an existing build folder or a path inside it is the game input, `--prepare-xcode` or `--romfs separate` is used, the build output is inside the folder, or the folder holds CLI play data (`run/`) or an Xcode project (`xcode/DmIOS.xcodeproj`); a front end may delete it for space after the build, and the next build makes it again, from the extraction on) | once, when the app's name, version and bundle ID are settled, before the shader stages; not for `--platform mac`, which makes no app. Copy the icon before the build ends: an IPA build without `--keep-extracted` deletes the extraction it is in. A `say` with the same news follows |
| `say` | `msg` | a message; one starting with `[RED] ` is an error |

In a `progress` event, `done`, `total`, `frac` and `eta` describe the current step. For example, `<arch>: render` and `<arch>: compute` each start a new count and estimate (`eta` is `null` until there is enough data), while `elapsed` is the time since the stage began.

The exit code is 0 for a finished build, 1 for a build that stopped on an error (its last `say` says why, starting with `[RED] `; an unexpected error also prints its traceback on stderr), 2 for invalid command-line arguments, 130 when interrupted, 129 when the terminal it runs in closed (SIGHUP, stopped as for SIGTERM), and 143 when stopped by SIGTERM (a front end's cancel: as for an interrupt, the running tool and everything it started get the signal first, and what is left of them 5 seconds later is killed; [Stopping a build left its tools running](reference/packing.md#stopping-a-build-left-its-tools-running)). Argument parsing happens before JSON mode starts: an argument error writes its usage and error to stderr and emits no JSON events. A front end must check the process's exit status and capture stderr as well as the JSON stream. Each tool's full output goes to `<NSP folder>/<title ID>_build/logs/`, not to stdout. The build folder `<title ID>_build/` keeps what the next build can reuse, so a second build after a change takes a fraction of the first. A front end that keeps each game's build elsewhere passes `--work-dir <folder>`: that folder is the build folder, used as given (the script does not add `<title ID>_build`), so the front end names it per game; the logs are in its `logs/`, and the provisional profile of a game without one in `profile/`, so a front end that reuses the folder for a game keeps its profile (one from an earlier run in `<NSP folder>/<title ID>_build/profile` is copied there once, and stays). Without `-o`, the IPA or Mac app goes to the folder holding it, so give `-o` to put it somewhere else.

## The settings list

A built app carries the settings its game supports, as the iPhone app's settings screen shows them ([Settings](settings.md)): `dm/launcher.json` in the app inside an IPA, `Contents/Resources/dm/launcher.json` in a Mac app. The Mac app's list leaves out the settings only the iPhone app reads (the frame-rate counter, touch feedback). `dm/games/settings.py` writes it from `dm/games/settings.tsv`, whose header describes the rows. Breath of the Wild's Mac list, shortened:

```json
{"schema": 1, "game": "01007EF00011E000", "settings": [
 {"env": "DM_FPS_TARGET", "kind": "choice", "section": "Game", "label": "Frame rate", "note": "…", "default": "60",
  "options": [["30", "30 fps"], ["60", "60 fps"]], "level": "basic"},
 {"env": "DM_RENDER_SCALE", "kind": "range", "section": "Game", "label": "Render scale", "note": "…", "default": "1.0", "min": 0.5, "max": 1.0, "step": 0.05},
 {"env": "DM_FPS_HOLD", "kind": "toggle", "section": "Performance", "label": "Hold frames when late", "note": "…", "default": "on", "on": "on", "off": "off"}
]}
```

- `env`: the environment switch the setting sets. `kind`: `choice` (one of `options`, each `[value, label]`; only the values offered for this game: HDR's Game's HDR only for a game whose modules import `nn::vi::QueryDisplayHdrStatus`), `range` (a number from `min` to `max` in `step`s) or `toggle` (`on` or `off`, the values the switch takes).
- `option_notes` (optional): maps offered `choice` values to short strings; use the setting's `note` as a fallback.
- `section`: the heading the row goes under, today `Game`, `Controls` or `Performance`. Sections come in the order of their first rows, and rows in the order to show them. A new section may appear in schema 1: a reader draws a section it does not know like the others, under its name, as the iPhone app does.
- `default`: the value for this app's platform ([Tested defaults](settings.md#tested-defaults)), with profile defaults resolved for its game. A front end that keeps only the choices that differ from it lets a newer build's tested defaults reach the player, as the iPhone app does.
- `base` (optional, render scale only): `{"docked": [w, h], "handheld": [w, h]}`, the 3D views' size that the scale multiplies, so a front end can show 0.75 as 1200×675 docked. It comes from the game's profile (`render_base`), and only some games have it.
- `level` (optional): `basic` marks a setting to show first, for a front end that shows a short list and puts the rest behind a second step. Without it, the front end decides.
- `needs` (optional): `<VAR>=<value>` makes the row a sub-setting of the row that sets `<VAR>`, drawn only while that row has that value (Rumble strength only while rumble is on). A row naming a variable the list does not have stays drawn.
- An app without the file has no settings to offer: start it as it is.

**Compatibility.** [launcher.schema.json](launcher.schema.json) describes the file as a JSON Schema, so a front end can check it and generate its types from it. `schema` is 1, and schema 1 grows only by optional fields: a reader ignores fields it does not know, draws sections it does not know, and a field never changes its meaning. A new `kind` would be schema 2, since a reader cannot draw a kind it does not know. A list written before the field existed has no `schema` and is 1. The last column of `settings.tsv` is `meta` (`key=value` pairs separated by `;`); a new meta key is added in `settings.py`'s `META`, here and in the schema together, and `test_launcher_settings.py` fails when the three disagree.

## Starting a game

**A Mac app** is started like any app, or by running its `Contents/MacOS/nxnative` with the chosen settings in its environment (`DM_FPS_TARGET=30`, …). The launcher there runs the host as a child, forwards SIGTERM, SIGINT and SIGHUP to it and exits with its exit code: 0 for a quit (⌘Q, the Home prompt, closing the window), 70 after the alert that macOS stopped running the game's GPU work ([A GPU whose access macOS revoked stops the game](reference/rendering.md#a-gpu-whose-access-macos-revoked-stops-the-game)), 134 for an abort. A variable already in the environment wins; then come `~/Library/Application Support/nxnative/<title ID>/env.txt` and the bundle's `dm/env.txt`, one `KEY=VALUE` per line ([A Mac app](development.md#a-mac-app)). The save is in `save/` in that Application Support folder; screenshots (exported through `nn::album::SaveScreenshot` or taken via ⌘⇧S) go to `~/Pictures/nxnative/<title ID>/` as PNG files (`DM_ALBUM_DIR` overrides the folder, created on first save); the log is `~/Library/Logs/nxnative/<title ID>.log`, the previous run's `<title ID>.prev.log`. The title ID is `DMTitleID` in the app's `Info.plist`.

A Mac app shows its own settings window before the game, drawn from its `launcher.json` and keeping its choices in the same store ([Saved choices](#saved-choices), [The Mac settings window](settings.md#the-mac-settings-window)). It shows a variable the launch environment or an `env.txt` sets as fixed. A front end that draws the settings itself starts the app with `DM_LAUNCHER=0` in its environment (or `--no-launcher` on its command line) to skip the window. The saved choices still apply, so a front end that writes them gets the same game as the window would. With `DM_PREFLIGHT` set in its environment the app exits at once, before it reads anything, rolls its log or touches the saves: a front end opens a new build that way (through LaunchServices, `NSWorkspace.openApplication`), so macOS runs its first-start check of the bundle then, not when the player starts the game. The check scans every file of an ad hoc signed app and takes minutes with a RomFS of several GB, and macOS remembers it until the app changes.

A front end that runs `Contents/MacOS/nxnative` as its own child process needs the usage strings for Bluetooth, microphone and local network in its own `Info.plist` ([Privacy permissions on Mac](#privacy-permissions-on-mac)).

Localize the Mac overlay through `DM_HOME_QUIT_TEXT` as described below. For the prompt that waits when a game asks for more players than have joined (Mac and iOS), use `DM_CTRL_PROMPT_TEXT`, one per line: the title ("{min} players wanted"), the hint ("Press a button on each controller to join."), the count ("Players: {joined} of {min}"), Done and Cancel. `{min}`, `{max}` and `{joined}` are replaced by the numbers.

Settings a player chose in a front end and wants kept, also for a start from Finder or the Dock, go in the app's saved choices ([Saved choices](#saved-choices)), not in its environment.

**An IPA** is installed by the player (sideloading); its own settings screen starts the game. Lines in the app's `Documents/env.txt` win over that screen ([Settings in a file](settings.md#settings-in-a-file)). The save, `log.txt` and album PNGs (`Documents/album/`, overridable with `DM_ALBUM_DIR`) are in the app's Documents folder. In-game screenshots (**Take Screenshot** in the gear menu or a controller's Capture/Share button) save to the Photos library (packed IPAs include `NSPhotoLibraryAddUsageDescription`; custom front ends or container hosts must declare it to save to Photos) and fall back to `DM_ALBUM_DIR` when Photos is denied or unavailable.

An iOS front end can localize the in-game gear menu with `DM_GAME_MENU_TEXT`. Pass up to seven lines in order: "More settings on the start screen", "Controller layout" (reserved legacy slot, unused now that 2D/3D layouts are unified), "Tap", "Set in env.txt", "Take Screenshot", "Touch controls", and "Quit Game". For a packaged IPA, join the labels with literal `\n` in the app's `dm/env.txt` so the variable takes one line. A missing or blank label (including older four-, five-, or six-line payloads) keeps its English text without shifting later labels.

### Mac controller assignment

Set `DM_PAD_MERGE=1` to combine all physical controllers into player 1, or `2` through `8` to combine them into that player on the Mac. The keyboard still plays player 1. `0` or unset gives controllers separate players. Press-to-join does not apply in merge mode. A one-player game takes the merged slot's input as player 1; a multiplayer game ignores it if it does not support the target npad.

For separate controllers, pass `DM_PAD_ORDER` in the Mac launch environment as `player:hash[,player:hash,…]`. Player numbers are `1` through `8` and need not be consecutive or sorted. Each hash is exactly 64 lowercase hex digits, computed as SHA-256 over these UTF-8 bytes (at most 511 bytes, without quotes, newline or NUL):

```text
nxnative-pad-v1:<transport>:<vid>:<pid>:<serial>
```

- `<transport>` is `hid` for a device the host reads directly through IOKit. Use its `kIOHIDSerialNumberKey` string exactly as returned, without trimming or changing case, and its vendor and product IDs as four lowercase hex digits each. For a Pro Controller 2 on the Switch 2 BLE transport, use `sw2`, its reported vendor and product IDs and the serial from its identity reply.
- Front ends must hash locally and pass **only the hash**, not the serial. The host does not log either. Fingerprints are stable identifiers, not anonymous data; do not send them to telemetry. Only use a serial known to be unique for that vendor, product and transport.
- A listed controller gets its slot back after reconnecting on a supported input path, even with another of the same model connected. Unlisted controllers take the lowest free **unreserved** slot. An empty reservation does not register a controller; player 1 remains available to the keyboard. Devices without a usable identity, including controllers read only through GameController (no public individual HID identity) and Joy-Con groups, are unlisted. The option does not switch a controller's input transport or distinguish devices that report the same serial.
- With `DM_PAD_PRESS_TO_JOIN=1`, the button press confirms entry; the configured slots still decide who plays where. Raw HID devices that already require a first press continue to do so. A one-player game still takes all joined controllers as player 1; in a multiplayer game, controllers on unsupported npads are not used.
- Omit the variable for the usual automatic assignment. A malformed value, repeated slot or repeated hash discards the whole list. `DM_KBD_PLAYER=own` is compatible only if player 1 is not reserved in the list. If `DM_PAD_MERGE` is enabled, the host rejects the order and uses merge mode.

### Mac Home menu and background pause

The Mac overlay does not pause the game. By default, tap Home for the full overlay or hold it for 0.5 seconds for **Quick access**. Menu (+ / Options) goes straight to the game. Set `DM_OVERLAY_MENU_HOLD=1` to also use held Menu for the overlay; with this opt-in, short Menu taps reach the game on release. A selects, B goes back, Home closes, and Y opens the full overlay from Quick access. The shoulders switch tabs, Quick access cards, or the two HUD pages; Q/E does the same. F9 follows the long gesture; F10 follows the short gesture. Arrows, Enter/Escape and I are the navigation, choose/back and Y equivalents. Use `DM_OVERLAY_KEYS=F9,F10` with any two distinct F1–F12 keys, or `0` to disable them.

**Game settings → Home Button** reverses both gestures immediately and saves the choice for this Mac. A front end can pass `DM_OVERLAY_HOME_SWAP=1` to start reversed, or `0` for the default. If passed, it takes precedence when the game opens; if omitted, the saved overlay choice applies. Changing the row in-game still takes effect immediately, even with an explicit launch value.

**Quick access → Fullscreen / Window** takes effect immediately. **Game settings → Display** does the same: it toggles native fullscreen on the current screen, blocks guest input during the transition, and remembers the resulting mode for this game (ahead of `DM_FULLSCREEN` on future launches). **Quick access → HUD** configures Apple's Metal HUD ([details](reference/frame-rate.md#mac-in-game-performance-hud)).

Set `DM_SCREEN` at launch to the display UUID string from `CGDisplayCreateUUIDFromDisplayID` (`CFUUIDCreateString`, case-insensitive; not a display number or name). It places the initial window before applying the saved window/fullscreen mode; it does not pin the window to that display. Unset or empty uses AppKit's main screen. An invalid or disconnected UUID also uses the main screen and logs the fallback.

`DM_HOME_MENU=0` disables both overlays and releases Menu to the game. `DM_HOME_QUIT=0` disables controller holds for the overlay and removes **Quit** from both views; short Home and the keyboard shortcuts remain available. **Quit** always opens a confirmation with **Cancel** selected. As a limitation, all local pads share overlay input and are withheld from the game while it is open and until overlay controls are released.

For localization, `DM_HOME_QUIT_TEXT` still uses lines 2–8 for confirmation title, warning, Quit, Cancel, Resume, launcher return and game title, respectively. Line 1 was the old two-second-quit instruction and is ignored. Built-in strings are French or English according to macOS's preferred language; empty or absent launcher lines retain those defaults.

Launchers may pass `DM_OVERLAY_COVER` (absolute path to a local image) and `DM_OVERLAY_PLAY_TIME` (formatted total play time). Capture is not shown without a capture provider. The Session Nextendo fact uses only the host's cached sign-in and online-play permission, not a new request or a claim that the game has joined a server.

`DM_OVERLAY_THEME_V1` is an optional launch-only JSON object: `{"ink":"#FFFFFFFF","surface":"#14181FF5","scrim":"#000000FF","focus":"#FFFFFFFF","onFocus":"#111111FF"}`. Supply exactly these five keys in any order, with `#RRGGBBAA` sRGB strings; duplicates, unknown keys, invalid values and poor text/focus contrast use the built-in Selene palette. Do not write the theme to `env.txt`: the Mac launcher ignores it there.

`DM_HOME_MENU_LAUNCHER=1` opts in to the **Return to Arcane** action and the existing notifications below. It is not needed for either overlay.

#### Overlay data

Set `DM_OVERLAY_DATA` in the launch environment to the absolute path of a UTF-8 JSON file in the game's temporary directory. The Mac host reads the snapshot once at startup, never writes or fetches it, and ignores the key in `env.txt`. Use a regular file owned by the current user, not writable by group/others (for example mode `0600`), no symlink, at most 512 KiB. The optional top-level objects each enable one tab; omit a section if you do not have its data. An empty object shows its empty state instead. This replaces the old plain-text `DM_OVERLAY_SOCIAL_V1`.

```json
{
  "profile": {"name":"Koya Mori","color":"#9CCBFF","nextendo":"Koya","status":"online","week":"2 h 14 min"},
  "friends": {"shared":true,"items":[{"name":"Lina","status":"playing","game":"Pokémon Legends: Z-A"},{"name":"Milo","status":"offline"}]},
  "achievements": {"total":50,"unlocked":12,"recent":["Premiers pas","Explorateur d’Illumis"]}
}
```

`profile` and each friend can optionally have an `avatar` (base64 PNG or JPEG, no data-URL prefix, at most 128 KiB encoded) and `color` (`#RRGGBB`); without an image the host draws initials. Text fields are single-line and at most 160 characters; `week` and `DM_OVERLAY_PLAY_TIME` are preformatted durations. Status values are `playing`, `online` and `offline`; missing/unknown means presence not shared. `friends.shared:false` suppresses the list and counts; up to 100 entries are read, online first. Send `recent` titles newest first; the host shows up to four. **View in Arcane** uses the same handoff as **Return to Arcane**, only when authorized by `DM_HOME_MENU_LAUNCHER=1`. No credentials, URLs or private tokens belong in the file.

The host scales each avatar proportionally to fill its circle and crops from the center. Front ends do not need to add a circular mask or padding.

#### Free the Home button for the overlay

Connect the controller. On macOS 27, open **System Settings → Game Controllers → Home Button → Home Button Overrides → Edit…** (**Réglages Système → Manettes de jeu → Bouton principal → Substitutions du bouton principal → Modifier…**) and add the game's `.app`, not its launcher. To turn the system action off everywhere, disable **Enable Home Button Actions**. On macOS 26, look under **Game Controllers → Controller Shortcuts** (**Manettes de jeu → Raccourcis de manette**) and disable controller shortcuts if the option is present. Use F9/F10 or opt in to Menu hold if Home is not delivered. Apple's Game Overlay and its Games app are separate; the available behaviour depends on the OS, controller and settings.

On macOS 27 the host reads `GCControllerHomeButtonSettingsManager` with a controller connected and requests exclusive Home gesture delivery on the physical profile when the in-app action is `.defer`. On macOS 26 it requests delivery using `preferredSystemGestureState`; neither path guarantees the event will arrive on all controllers. See [Apple Home Button Overrides](https://support.apple.com/en-us/111099), [macOS 26 release notes](https://developer.apple.com/documentation/macos-release-notes/macos-26-release-notes#Game-Controller), [Apple's manager and `.defer`](https://developer.apple.com/documentation/gamecontroller/gccontrollerhomebuttonsettinginappaction/defer), and [26/27 settings screenshots](https://www.journaldulapin.com/2026/06/24/bouton-home-manette-golden-gate/).

#### Launcher handoff

Back to console mode releases input, reports background focus (`3`) and suspends audio and graphics as when minimizing the game. The host exits fullscreen before hiding (or hides if macOS refuses the exit). Set `DM_LAUNCHER_BUNDLE_ID` to the launcher's bundle identifier so the host yields activation to it or opens it if installed but not running. Without a usable bundle identifier the game still hides. This is not a process stop (`SIGSTOP`/`SIGCONT`); it does not pause Nextendo's network session, which can time out while the game is paused.

The wire names and payloads match [NX2Apple patch 0035](https://github.com/LNPANDY/NX2Apple/blob/7541e9e2f15b8beda26ff5d7b405e234e4015ed2/patches/0035-mac-home-menu-and-background-pause.patch). Use the macOS distributed notification center in the same login session. `<pid>` is the decimal PID of the **`dmhost` child**, not the outer `Contents/MacOS/nxnative` launcher. Subscribe for that PID; all four notifications use `object: nil`, `userInfo: nil` and immediate delivery. Games that have not enabled the menu neither listen nor post.

| Notification | Sender → receiver | Meaning |
|---|---|---|
| `org.nxnative.paused.<pid>` | Host → launcher | Audio and graphics are suspended and the game is hidden. |
| `org.nxnative.resume.<pid>` | Launcher → host | Unhide, restore audio and graphics, return input when the window is key and return to fullscreen if it was fullscreen. If already running, bring the game forward without a state notification. |
| `org.nxnative.resumed.<pid>` | Host → launcher | The background pause is over, including when the player brought the game forward via the Dock or app switcher. Fullscreen re-entry can finish asynchronously. |
| `org.nxnative.quit.<pid>` | Launcher → host | Quit like ⌘Q, lifting the pause for the exit handlers if needed. Observe process exit; there is no quit acknowledgement. |

The launcher should yield activation to the game (`yieldActivation(to:)` or `yieldActivation(toApplicationWithBundleIdentifier:)`) before requesting resume. The host also logs `front end: paused in the background` and `front end: resumed`. These are local, unauthenticated notifications, not a durable session channel.
## Session events

When `DM_EVENTS` is set in the launch environment (or an `env.txt`), the host and launchers append newline-delimited JSON objects to that path on both macOS and iOS (nothing is opened or written when unset or empty; on iOS a relative path resolves under `Documents`, including before `chdir` on boot failure). Every line has `schema` (`1`), `ev`, `t` (Unix time in seconds, millisecond precision), and `pid`:

| `ev` | Fields | When |
|---|---|---|
| `start` | `title_id` (`DMTitleID` in `Info.plist`, else the profile ID), `version` (`CFBundleShortVersionString` or `null`), `commit` (`DMCommit` or `null`), `chain` (`DMChain` or `null`; `null` for Vulkan/GL apps) | once, immediately before the game runs (after any settings window, pre-flight checks, and host module load). Cancelling the settings window emits neither `start` nor `end`. |
| `end` | `outcome`: `quit`, `crash`, `gpu_lost`, or `boot_failed`; `sig` (POSIX signal number on signal crashes); `exit_code` (on non-signal fatal host exits such as `svcBreak` 42, memory watchdog 86, or guest-file low-disk guard 87); plus `title_id`, `version`, `commit`, `chain` whenever no `start` preceded it (`boot_failed` or a crash during preload) | at most once per process. A `start` with no matching `end` for that `pid` means the system killed the process (memory/Jetsam or background termination). |

The file descriptor is pre-opened with `O_APPEND | O_CLOEXEC` and metadata is pre-formatted at startup, so `end` writes directly through `write(2)` without allocation or locks, including from crash signal handlers before the crash dump touches `stderr`. Schema 1 grows only by optional fields; readers ignore unknown fields.

## Local users and the account selector

The account applet uses `front_user_select()` (`dm/host/front.h`) on the guest thread; the front end presents native UI on its main thread and blocks the caller until a choice or cancellation. The built-in Mac dialog accepts mouse/keyboard input, and the iOS dialog accepts touches. Show the host-supplied users (including their in-use labels), and Add user / Skip only when allowed. Return the user's slot or the named `FRONT_USER_*` action. A front end without an interactive surface returns `FRONT_USER_CANCEL`; it must not guess an account from the number of controllers. The host validates the answer, owns registration and session state, and applies the game's exclusions and permitted automatic selection.

User 1 keeps the original UID, `DM_NICK`, and `DM_SAVE` directory. Additional local users have stable UIDs; their saves are sibling directories `<DM_SAVE>_userN` (N = 2 through 8). Registered slots are stored in `<DM_SAVE>.users` (a small `nxnative-users-1` record with a hexadecimal slot mask); do not edit it while the game runs. Registration is atomic and separate from save commits. Open sessions are never persisted.

For local play, pass optional launch environment variables `DM_USER_2_NAME` through `DM_USER_8_NAME`. The selector and the game's nickname API use the same names, defaulting to `Player N`; user 1 still uses `DM_NICK` or `Player`. Names must be nonempty valid UTF-8 and are cut to at most 32 bytes without splitting a code point. Names do not register users or change their saves. Nextendo ignores the new keys and keeps its existing rules: `DM_NICK` overrides user 1's nickname, otherwise the active user's nickname is the Nextendo username when available, and other users retain their default names.

For portraits exposed by the game's `LoadProfileImage`, pass `DM_USER_1_IMAGE` through `DM_USER_8_IMAGE` in the launch environment. Each value is an absolute path to a regular local JPEG file (no final symlink), exactly 256×256 pixels and at most 128 KiB. The host reads it on first use for a registered user and keeps that result until the next launch. A missing override, unknown user, rejected file, or Nextendo mode returns the built-in plain JPEG; a rejected override logs the reason once for that slot without including the path.

User 1 is preselected at launch. Games can open other registered users through the in-game account selector.

When moving, backing up or restoring an app's local saves, preserve `<DM_SAVE>.users` and all committed account directories together, as well as the existing device save (`<DM_SAVE>_device`). The transaction work directories (`.work` / `.new`) are not committed saves. Cloud saves (`DM_SAVE_SYNC`) sync User 1 and the shared device save in `<title ID>/save.dmsync`. Additional user saves and the account registry stay local. Front ends that ask before syncing use `save_sync_report()` (`dm/host/save_sync.h`).

## Saved choices

Each app keeps the player's choices in its own preferences domain, its bundle ID (`CFBundleIdentifier` in `Info.plist`, `org.nxnative.<title ID>` unless the app was packed with another): one string per setting, under the key `launcher.<env>` (`launcher.DM_FPS_TARGET` = `"30"`). The iPhone app's settings screen keeps them there, and a Mac app's launcher (`dm/mac/launcher.c`) reads them at every start, so a start from Finder or the Dock has them too. A front end writes the same keys (`CFPreferencesSetAppValue` with the app's bundle ID, or `defaults write org.nxnative.<title ID> launcher.DM_FPS_TARGET -string 30`), and a settings window inside the app would too: there is one set of choices, and every view of it agrees.

- **Only choices that differ from the tested default are kept.** A setting the player left at its default follows the defaults of a later build. Remove a key when the player picks the default again. For "Reset to tested defaults", remove the keys of the settings the player can change; the app's own screen does that when Play applies the defaults, and keeps the saved choice of a setting fixed for this start.
- **Checked when read.** The launcher uses a saved value only when this build still offers it: one of a `choice`'s options, a `toggle`'s `on` or `off`, or a number from a `range`'s `min` to `max`. It checks against the app's own `dm/launcher.json` on both windowed and no-window launches. Any other value, a value that is not a string, or a key no setting has is ignored; it stays saved until the settings screen's Play replaces it with the player's choice. So a rebuild that stops offering a value falls back to its tested default.
- **Arcane compatibility.** A Mac app with `launcher.json` includes an empty `DMSettings` array in `Info.plist` so existing Arcane versions can detect saved choices. The rules come only from `launcher.json`.
- **The order**, the first that sets a variable wins:
  1. the launch environment (a front end's launch overrides, a terminal);
  2. the player's `env.txt` (`~/Library/Application Support/nxnative/<title ID>/env.txt`; on the iPhone, `Documents/env.txt`);
  3. the bundle's `dm/env.txt`;
  4. saved choices;
  5. the bundle's tested defaults (`dm/launcher.json`, then the host's built-in fallbacks).
- **Launch overrides are temporary.** A front end that starts the game with a variable in its environment overrides the saved choice for that start only. It writes the store only when the player means to keep the choice.
- **`DM_SAVED_CHOICES=0`** (in the environment or an `env.txt`) starts with the tested defaults and leaves the saved choices as they are. **`DM_LAUNCHER=0`** only skips the settings screen (the iPhone's, or a Mac app's window): saved choices and `dm/launcher.json` defaults still apply in the same order without writing the store.
- **A sandboxed front end** cannot write another app's preferences domain; this store is for front ends outside the App Sandbox, as NX2Apple is.

### The cloud saves folder

The folder a Mac app's save is synced through ([Cloud saves](settings.md#cloud-saves)) is not a row of the settings list, since a folder is none of its kinds. It has a key of its own in the same store: `cloudSaves.folder`, a string with the folder's absolute path (`defaults write org.nxnative.<title ID> cloudSaves.folder "$HOME/Library/Mobile Documents/com~apple~CloudDocs/My Saves"`). Remove the key, or write an empty string, to turn cloud saves off. The app's settings window shows and changes the same key, so the player sees the folder a front end chose.

- **Read at every start** by `dm/mac/launcher.c`, with or without the window, and passed on to the host as `DM_SAVE_SYNC`. A change takes effect at the game's next start.
- **The order** is that of the saved choices: `DM_SAVE_SYNC` in the launch environment wins (a folder for this start only, or `0` to start without cloud saves), then an `env.txt`, then this key. `DM_SAVE_SYNC=icloud` is iCloud Drive › nxnative Saves.
- **One folder serves every game.** Each game keeps its own `<title ID>/save.dmsync` in it, so a front end can write the same path into each app's domain to give its whole library one cloud folder. A path that already ends in the game's title ID is taken as that game's own folder.
- **Archives stay compatible with older apps.** The cloud file uses v1 directory and file entries only. Save capacity records (`.size`) stay local; reading a compatible archive does not remove an existing local record. A device without the record starts with the game's control-data capacity and can re-extend it without altering progress.
- **The iPhone app** keeps its folder as a security-scoped bookmark that only its own folder picker can make, so it is chosen there.
- **The player's choice.** A front end compares saves with `save_sync_report()` (see `dm/host/save_sync.h`) and passes the player's answer as `DM_SAVE_SYNC_CHOICE`. The integer `DMSaveSyncChoice=1` in the Mac app's `Info.plist` signals support for this variable, not the stronger protections of a particular host revision. `ask` means no conflict was found; the host must not resolve a new one by date. `cloud:<hash>` brings in the cloud's save with that hash; `local:<hash>` lets this device replace the named **cloud** save. The copy not chosen goes to `<DM_SAVE>-backups`. `offline` disables all sync for the session (the player chose to play without the cloud, or it could not be read before the start; no send either, including the Mac post-exit send); the host still recovers interrupted pulls locally.
- **Mac startup without settings.** The hidden-window preference still asks on conflicts, without a second comparison. `DM_LAUNCHER=0`, `--no-launcher`, and missing or invalid settings compare silently for up to two seconds, then stay local if a decision is needed or the comparison fails. Both routes honor an explicit choice before comparing. A bare host without a front end may choose by date when both saves are readable; it does not treat a missing copy with a known base as permission to send. The Mac post-exit retry requires authorization from the actual mount, not the initial report.
- **Cloud copy missing after a previous sync.** A `base` in `<DM_SAVE>.sync` means an invisible cloud save is not presumed empty. The report says `conflict=1` with `cloud=0`. Only an explicit `local:none` lets the host try once to create the cloud file. The host keeps the previous base until publication succeeds, refuses a visible file or placeholder, and backs up the unsent save if the destination reappears. The Mac launcher does not retry the permission after exit. This cannot detect a remote copy iCloud has not made visible locally. With no previous base, first sync still works.
- **Concurrent writes.** A replacement swaps out the actual destination and keeps it as `save.dmsync.conflict-*.nosync` next to the cloud archive if it is not the file that was compared or cannot be verified. This is a recovery file on the publishing device, not a guarantee of iCloud replication. The launcher leaves unconfirmed work for the next start if it cannot finish the post-exit send in ten seconds.

## Cheats

Cheats are files, not settings: the host (`dm/host/hle_cheats.c`) reads Atmosphère-format cheat files for the running game's build and keeps the player's toggles beside them. A front end that wants to install cheats or pick which ones run, before the game starts, writes the same files; the Mac game window's Cheats menu and panel are one view of them. The engine itself and the format of a cheat line are described in [the cheats reference](reference/cheats.md); this section is the contract for the files.

- **The folder.** `DM_CHEATS=<folder>`, else `<DM_ROOT>/cheats`, which for a Mac app is `~/Library/Application Support/nxnative/<title ID>/cheats` (the launcher sets `DM_ROOT` to that folder; once a `dataFolder` moves the app's files, the cheats folder moves with it, as everything under `DM_ROOT` does). Two layouts are read: flat, `<folder>/<build ID>.txt`, and a Switch SD card's tree under it, `<folder>/atmosphere/contents/<title ID>/cheats/<build ID>.txt` (or without `atmosphere/`). The build ID is the first 16 hex digits of the main NSO's build ID, upper case, as cheat sites name their files; the game note of a profile lists its builds. With no file for the running build nothing changes in the game, and the folder is never created by the host.
- **The state and companion files**, all plain text, written by the host and readable by anyone (state files `<build ID>.enabled`, `<build ID>.values`, `.cheats-off-<title ID>`, and `.cheats-running-<title ID>` always live in the cheats root folder `<folder>`, even when `<build ID>.txt` is nested under `atmosphere/contents/<title ID>/cheats/` or `contents/<title ID>/cheats/`; `<build ID>.meta.tsv` lives beside `<build ID>.txt`):
  - `<build ID>.enabled`: the cheats that are on, one name per line, in the file's own spelling (`Max HP`); a duplicate name's later entries are `Name #2`, `Name #3`, …. Masters (`{Name}` entries) are always on and are not listed; labels and one-pass cheats never are. The host rewrites the file on every toggle (a temporary file renamed over it, so it is never half-written) and reads it when the file is loaded. A front end that installs a file and wants some cheats on from the first start writes this file before the start.
  - `<build ID>.meta.tsv`: optional, written by `scripts/cheat_anchor.py` beside a file it compiled: one row per entry (columns by header name: `name`, `kind`, `section`, `type`, `action`, `ask`, `value_words`, `once`, `pair`, `resolved`, `note`, `address`), which gives the panel sections, notes, on / off pairs, typed values and run-once cheats. A hand-made or downloaded file has none, and needs none.
  - `<build ID>.values`: the typed values of `ask` cheats, `name<TAB>value` per line, written when the player sets one.
  - `.cheats-off-<title ID>`: the master switch. While this file exists no cheat of the game runs, toggles kept. `.cheats-running-<title ID>` is the host's own safe-mode flag (Mac only): it exists while cheats run and goes with a clean exit; found at the next start it means the last run crashed with cheats on, and the game starts with every cheat off until the player restores them. A front end leaves it alone.
- **What a front end may write while the game runs.** `<build ID>.enabled` and the folder's `.cheats-off-<title ID>` flag: once a cheat file is loaded, the host looks at both twice a second and follows a change it did not make itself (the file's inode, size and modification time differ from its own last write or read), each cheat as the menu's click turns it (an on / off pair's restore included), without writing the file back; a change that turns a cheat on in safe mode ends safe mode, as a click does (clearing the file keeps safe mode intact). Write `<build ID>.enabled` whole and rename it into place (Swift's `write(to:atomically:)`), so the host never reads half of it. The cheat file itself is read at the start and on the player's "Reload cheats" (⌘R in the Mac window), never watched. The panel's refresh while it is open reads the engine's state, not the files. For one start, `DM_CHEATS_ON=<name>,<name>,…` in the launch environment turns the named cheats on without touching `.enabled` (case-insensitive, by name); `DM_CHEATS_ANY_BUILD=1` loads the folder's single file of another build when the running build has none (its addresses may not fit: for checking a carried file), and `DM_CHEATS_DEBUG=1` logs every write. The three are diagnostics, not settings: they are not in `launcher.json`.
- **The iPhone.** The engine is compiled into the iOS host too (without safe mode), with the same folder rule, but the iOS app sets neither `DM_CHEATS` nor `DM_ROOT`, so cheats are off there unless `Documents/env.txt` names a folder with `DM_CHEATS`; even then they write data only, never code (the app's code pages are signed). Giving the iOS app a default, `Documents/cheats`, is the natural next step once a front end wants to manage cheats on a device; it is not in this change.
- **Carrying a file to another build.** `scripts/cheat_anchor.py` imports a cheat file into a version-independent source and compiles it for any build of the game ([the rewriter reference](reference/rewriter.md#cheats-carried-across-game-updates)). A front end need not know about it: the compiled `<build ID>.txt` is an ordinary cheat file, and its `.meta.tsv` makes the panel richer.

## An app that hosts the engine

An app that links the host and the front end's game view into its own process (a launcher holding several games, say) has these hooks in `dm/host/front.h`. nxnative's own apps do not use them, so its tests and regression runs do not cover them. Each one is unset by default, and a hook must be set before the game starts.

- **`front_progress_hook`**: draws the prepare step's progress ("Preparing shaders", "Preparing pipelines") instead of the front end's screen. With a window, it gets each call's title, done and total on the main thread; the title is `NULL` when the step ends.
- **`front_message`**: a front end that replaces nxnative's Mac or iOS front end may implement it to show the error applet's dialog (`title`: the error code or heading; `text`: the game's message, both valid UTF-8 literal text), blocking the calling thread until the player closes it and returning `1`, or `-1` with no window / unable to present. Without it, `hle_err.c`'s weak default returns `-1` (log line only).
- **`dm_set_game_image_header`** (iOS): names the image that carries the game's embedded sections (rewritten modules, packed NROs, and any embedded JIT image from `gen_embed.py`), when the app links them into a framework it `dlopen`s from its signed bundle instead of into the image that holds the host. Call it with that image's mach header before `dm_host_preload_start`; unset (or `NULL`), they are read from the image that holds the host (executable or framework). The host's own registration tables always come from the image that holds the host.

A front end that replaces nxnative's own game view (`front_mac.m`, `front_ios.m`) and wants the [HDR](settings.md#hdr) setting (`DM_HDR=1` or `2`) to work implements two more functions of `dm/host/front.h`. Without them the graphics layer's weak defaults keep the SDR present, and vi reports SDR to the game.

- **`front_layer_hdr(mode)`**: the present thread asks for a layer: 0 SDR (`BGRA8Unorm` in `kCGColorSpaceSRGB`, set by the front end when it makes the layer and again whenever it leaves HDR, never left to the format's default; never NULL, which turns colour matching off), 1 HDR for both HDR routes, the BT.2446 inverse tone map and a PQ window (`RGBA16Float`, `wantsExtendedDynamicRangeContent`, `kCGColorSpaceExtendedLinearSRGB` on any screen). The present writes BT.709 values in either route, and a PQ window's colours outside BT.709 as negative values, shown as the SDR layer shows its bytes. Change the format, colour space and extended range in one `CATransaction` with actions disabled. Never leave an `RGBA16Float` layer without a colour space. No `CAEDRMetadata`. Apply it on the main thread without blocking the caller. The present reads the drawable's format at every frame and, as its last step before presenting, drops a drawable whose format the layer no longer has; a change that lands after that check can still show one frame at the wrong brightness.
- **`front_edr_poll()`**: read the game view's screen's EDR headroom on the main thread and pass it to `mtl_present_edr(potential, live)` (`dm/gfx/nvn/nvn_mtl.h`): on the Mac `NSScreen`'s `maximumPotentialExtendedDynamicRangeColorComponentValue` and `maximumExtendedDynamicRangeColorComponentValue`, on iOS `UIScreen`'s `potentialEDRHeadroom` and `currentEDRHeadroom`. It is called every 32 presents while `DM_HDR` is set. Both bundled views also push the headroom on screen refresh before boot so games querying HDR once at startup see it.

A front end that lets the player switch the HDR mode while the game runs, as the Mac app's Window › HDR menu does (`front_mac.m` `DmHdrMenu`), calls `mtl_hdr_set_requested(mode)` (`0` Off, `1` BT.2446, `2` Game's HDR) instead of mutating `DM_HDR` in the process's environment: the present and vi read it atomically at every frame, so it takes effect at once. It reads the menu's state from `dm/gfx/nvn/nvn_mtl.h`, any thread:

- `mtl_hdr_requested()`: `DM_HDR` as the host reads it now.
- `mtl_hdr_game_native()`: the game can render HDR itself (its modules import `nn::vi::QueryDisplayHdrStatus`); known once the modules are loaded.
- `mtl_hdr_mode_shown(requested, game_native)`: the mode that runs, to tick: Game's HDR for a game without HDR runs as BT.2446.
- `mtl_hdr_mode_allowed(mode, game_native, screen_edr)` and `mtl_hdr_mode_next(shown, game_native, screen_edr)`: which items to grey out and where a cycling shortcut goes. `screen_edr` is the front end's own reading of the game view's screen (potential EDR headroom above 1), so the menu follows a move to another screen at once; the chosen mode is kept on a screen without EDR, where the present shows SDR.

To keep the choice for the next start, write it as the saved choice `launcher.DM_HDR` ([Saved choices](#saved-choices)); the Mac app's host does this itself in its app's preferences domain, and removes the key for Off, the tested default.

An iOS front end that supplies its own audio-session lifecycle also implements `int dm_ios_output_channels(void)`, returning its active `AVAudioSession.outputNumberOfChannels`. After activating a session or changing routes, request stereo (`2` channels, clamped to `maximumOutputNumberOfChannels` on mono routes) by default—calling `setPreferredOutputNumberOfChannels:` explicitly even for `2` when `outputNumberOfChannels` differs or the route supports more than two channels, since HDMI routes can otherwise stay at 6 channels and go silent on stereo-only TVs/adapters; request `6` channels only when `DM_AUDIO_CHANNELS` opts into surround (`6`, `0`, or `auto`) and `maximumOutputNumberOfChannels >= 6`. On `AVAudioSessionRouteChangeNotification`, apply that preference before calling `dm_audio_route_changed()` for a change in output ports or channel count. Compare ports by type and UID so a stereo-to-stereo move is reported. Keep the existing suspend/resume and media-services-reset calls. The bundled `front_ios.m` implements this contract. The Mac host watches its output routes itself. See [Output channels](reference/audio.md#output-channels).

## Privacy permissions on Mac

macOS checks a request for Bluetooth, the microphone or the local network against the responsible process: an app started from Finder, the Dock, `open` or `NSWorkspace` (Launch Services) answers for itself, but a process that an app starts as its child (`Process`, `posix_spawn`, `fork`) is that app's. A front end that runs a game app's `Contents/MacOS/nxnative`, or the host, as its child is therefore the app macOS asks, and it reads the usage strings from the front end's `Info.plist`, not the game's: with no Bluetooth or microphone string there, macOS ends the game at its first request for that ([A game started from the Mac GUI ends at its first Bluetooth request](reference/services.md#a-game-started-from-the-mac-gui-ends-at-its-first-bluetooth-request)); what local network discovery does without the front end's strings is not checked. Such a front end carries the strings a packed app carries (`dm/mac/pack_app.py`): `NSBluetoothAlwaysUsageDescription` (Switch 2 controllers, `DM_SW2`), `NSMicrophoneUsageDescription` (`DM_MIC`), and `NSLocalNetworkUsageDescription` with `NSBonjourServices` containing `_http._tcp` (`DM_NETWORK=lan`). The system's alert then names the front end, and its answer holds for every game the front end starts, until the front end is rebuilt (an ad-hoc signed app is asked again after each build, as a game app is). Input Monitoring, which has no usage string, moves the same way: a game's keyboard or HID gamepad reader that macOS refuses wants the front end allowed in System Settings, not the game. Running `Contents/MacOS/nxnative` from a terminal makes the terminal app the one macOS asks. The repository's GUI (`gui/build_app.sh`) carries all four strings (`dm/tools/tests/test_gui_app.py` checks them against `pack_app.py`). A front end that starts the app through Launch Services leaves each game to answer for itself and needs none of them.

## Microphone input on Mac

A packed Mac app exposes `DM_MIC` in its settings list when a game imports a supported audio input open (SDK 21 polling `OpenInputStream` or legacy `AudioIn`). Its default is off. The app requests macOS permission before it starts the host on the first enabled launch, including with `DM_LAUNCHER=0`. A denied request starts the game with input disabled. Front ends that spawn the host themselves must request consent in their own app and include `NSMicrophoneUsageDescription` in its Info.plist. A front end that runs the app as its child needs only the string: the app's launcher still asks, and macOS takes the request as the front end's ([Privacy permissions on Mac](#privacy-permissions-on-mac)).

The Mac launcher stores a selected input device's Core Audio UID as the string `launcher.DM_MIC_DEVICE` in the app's preferences. A `DM_MIC_DEVICE` set at launch or in an env file takes precedence. Use `default` to follow the system input. `DM_MIC_GAIN` uses the saved choices described above.

## Nextendo on Mac

Build with `--platform mac-app --nextendo`. Offer Nextendo only when `launcher.json` lists it under `DM_NETWORK`; the Mac default is `offline`. Pass `DM_NETWORK=nextendo` (or `auto` for local and online capabilities together) at launch, or persist `launcher.DM_NETWORK` as a string in the bundle's preference domain. `offline`, `lan` and `ldn` do not use Nextendo routes, identity or patched `main`; neither does `auto` in a build without Nextendo. The launcher locates the shipped routes from the bundle's current path. If their ownership or permissions would make the host reject them, it checks the public files against the sealed bundle inventory and uses a private copy for that run. An explicit absolute `DM_NEXTENDO_ROUTES` overrides the bundled profile when Nextendo is active and must pass the host's checks. A missing or damaged profile never stops the game: it starts offline, with a line in its log.

In explicit Nextendo mode, the host publishes the running title after the game's first successful authentication and refreshes it every 45 seconds. Set `DM_NEXTENDO_PRESENCE=0` at launch to disable all presence uploads. This does not change the cached sign-in indicator in the Mac overlay.

Register a public OAuth client (PKCE, no client secret). Set `DM_NEXTENDO_CLIENT_ID` for the build to stamp `DMNextendoClientID` in the app's `Info.plist`, or set it at launch to override that value. Sign-in and game launch must use the same public client ID. A front end can invoke `dm/host/nextendo_login` (`make -C dm/host nextendo_login`) with that ID for `sign-in`, `status` and `sign-out`; the helper is not bundled in the game. A front end implementing its own sign-in must use the same store as the host (`dm/host/nextendo_login_apple.inc`):

- `~/Library/Application Support/nxnative/nextendo/refresh_token`, shared by titles for this user; `DM_NEXTENDO_LOGIN_DIR` can select a different directory if both sign-in and game use it.
- The directory is private (`0700`), the refresh token is plain UTF-8 in a regular, non-symlink file owned by the user (`0600`, at most 8192 bytes). Hold the exclusive `flock` on `.lock` in that directory across a sign-in, refresh or sign-out that changes the token. Replace it atomically. The host can rotate the stored refresh token when it fetches a game token; the front end must not write back a stale copy.
- Only the refresh token is persisted. Never pass it, an access token or a game token through environment variables, arguments, logs, preferences or the bundle.

## Following main

nxnative has no releases or tags: a front end pins a commit and moves it forward. Between the commit it has (`A`) and the one it moves to (`B`), two things say what changed for it.

**What git shows.** These need no note from anyone, and no commit adds one:

| What changed | The command |
|---|---|
| This page, the settings list's schema, the settings a game can offer | `git log -p A..B -- docs/frontends.md docs/launcher.schema.json dm/games/settings.tsv` |
| The NSP script's options | `git diff A..B -- scripts/build_ipa_from_nsp.py \| grep add_argument` |
| The environment switches, with each one's class (`switch`, `path`, `diagnostic`) | `git diff A..B -- docs/env_switches.tsv` |
| The shader chain: each game's shaders are rebuilt at its next build, which the `shaders_stale` event reports | `git log --oneline A..B -- dm/gfx/nvn/dmsh_chain.h` |

**What only the author can say.** A commit a front end has to act on, in a way the commands above do not show, says so in a line of its own in its message, one line per thing, and `git log A..B --grep='^Front-ends:'` finds them:

```
Front-ends: break: what stopped working, and what to do about it
Front-ends: interface: an existing variable, argument, event, field or path that now means something else
Front-ends: new: a kind of input or game, or a requirement, that a front end could offer or has to meet
```

Most commits have none, and commits from before this section have none either. A line is the author's knowledge, so its absence is no proof that nothing changed.

**Data a player already has moves by itself.** When a change makes the host read saves or other kept data differently, the host carries the old form forward, as with [saves named before backslash paths](reference/services.md#saves-named-before-backslash-paths): a front end has nothing to patch, and a player of nxnative's own apps gets the same fix.

## What a front end cannot see yet

Session start and final outcomes have the `DM_EVENTS` JSON-lines interface above. Everything else while a game runs—periodic frame-rate and timing summaries, a controller that connects or goes away, shader/pipeline preparation progress (outside an embedded `front_progress_hook`), and red diagnostic lines—is still written only to the log as text meant for people; treat those log lines as diagnostics, not as a stable interface.
