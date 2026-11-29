# Android

**Experimental.** The Android app is the game of the desktop builds (the 64-bit
[arm64 build](BUILDING.md#arm64)) with SDL3's Android activity around it. It needs your own disc image,
as every build does, and a controller for now. Building it: [BUILDING.md](BUILDING.md#android).

## Requirements

- Android 10 or newer, a 64-bit ARM phone or tablet (`arm64-v8a`; the APK also carries `x86_64` for
  emulators and x86 Chromebooks)
- OpenGL ES 3.0 that can draw into 16-bit float textures: OpenGL ES 3.2, or 3.0/3.1 with
  `GL_EXT_color_buffer_half_float` or `GL_EXT_color_buffer_float` (nearly every arm64 device; the game says
  so at start where it is missing)
- your own disc image of Resident Evil Code: Veronica X, the US PS2 release (SLUS-20184), as a `.iso`
  file on the device (internal storage, an SD card, or any app that offers files to the system's file
  picker); about 2 GB free for it, plus room for saves and mods
- a Bluetooth or USB gamepad (Xbox, PlayStation, Switch Pro and most others): on-screen touch controls
  are not there yet

## Installing

The APK is not on an app store. With the APK on the device, open it in a file manager and allow
"Install unknown apps" for that file manager when Android asks. From a computer with
[adb](https://developer.android.com/tools/adb) (USB debugging on in the developer options):

```sh
adb install -r recvx-debug.apk        # -r: an update keeps the app's files
```

An update must be signed with the same key as the installed app; installing a build signed with
another key (a debug build over a release, or a build from another machine) needs the old app
uninstalled first, which deletes its folder (copy `save/` away before, see below).

## First start

1. A note asks for the disc image; then the system's file picker opens. Choose the `.iso`.
2. The app checks that it is the US disc (SLUS-20184). Another file, or a disc image of another
   release, asks again; backing out of the picker closes the app.
3. The game starts. The app remembers the image (and keeps the permission to read it): the next start
   goes straight to the game. If the file is moved or deleted, the picker opens again.

The app reads the image where it is; nothing is copied.

## Where your files are

`Android/data/de.cvxenhanced.recvx/files/` on the shared storage (with a USB cable it is in the phone's
storage under that path; some file managers hide `Android/data`):

| | |
|---|---|
| `save/` | settings (`recvx.ini`) and saves, as in the desktop builds' `save/` folder: copy it to or from a computer to move your saves |
| `mods/` | mods and HD texture packs, as on the desktop ([USER_GUIDE.md](USER_GUIDE.md)) |
| `recvx.log` | the log of the last run (also in logcat: `adb logcat -s recvx`) |
| `recvx-crash.log` | after a crash: attach it to a bug report |

Uninstalling the app deletes this folder.

## Controls

- A gamepad works as on the desktop (SETTINGS > CONTROLS rebinds it).
- The menus also take taps (as mouse clicks).
- **Back** (the system's back button or gesture) presses Select: in a game it opens the PAUSE menu,
  again closes it. A tap in the top right corner of the screen does the same.
- The F1/F2/F3 windows need a keyboard (a Bluetooth or USB keyboard works); everything they set is also
  in the game's own menus.

## Pausing

Switching to another app or turning the screen off pauses the game, the sound and the render until you
come back. Nothing is saved automatically: save at a typewriter as usual. In co-op the game stops for
your partner too; a long pause ends the session.

## Known limits

- No touch controls yet: play with a gamepad.
- The update check names a newer version at the title; install it by downloading the new APK
  (installing over the app keeps your files when it is signed with the same key).
- The BioRand generator does not run on Android (it is a desktop program); a seed made on a computer,
  copied into `mods/biorand/`, plays.
- Imports (EXTRA > IMPORT): single-file images work (Outbreak File 2 `.iso`, Umbrella Chronicles
  `.rvz`, Dreamcast `.chd`); Dreamcast `.gdi`/`.cue` sheets do not (their track files are separate
  files the picker does not give).
- The window settings (display mode, resolution, window size) do nothing: the app is always fullscreen,
  in landscape.
