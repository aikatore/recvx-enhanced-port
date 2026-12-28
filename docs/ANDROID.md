# Android

**Experimental.** The Android app is the game of the desktop builds (the 64-bit
[arm64 build](BUILDING.md#arm64)) with SDL3's Android activity around it. It needs your own disc image,
as every build does. It plays with the on-screen touch controls or a controller. Building it:
[BUILDING.md](BUILDING.md#android).

## Requirements

- Android 10 or newer, a 64-bit ARM phone or tablet (`arm64-v8a`; the released APK holds only that. A build of
  your own also carries `x86_64`, for emulators and x86 Chromebooks: [BUILDING.md](BUILDING.md#android))
- OpenGL ES 3.0 that can draw into 16-bit float textures: OpenGL ES 3.2, or 3.0/3.1 with
  `GL_EXT_color_buffer_half_float` or `GL_EXT_color_buffer_float` (nearly every arm64 device; the game says
  so at start where it is missing)
- your own disc image of Resident Evil Code: Veronica X, the US PS2 release (SLUS-20184), as a `.iso`
  or `.chd` file on the device (internal storage, an SD card, or any app that offers files to the system's file
  picker); about 2 GB free for it, plus room for saves and mods
- optional: a Bluetooth or USB gamepad (Xbox, PlayStation, Switch Pro and most others)

## Installing

The APK is not on an app store. With the APK on the device, open it in a file manager and allow
"Install unknown apps" for that file manager when Android asks. From a computer with
[adb](https://developer.android.com/tools/adb) (USB debugging on in the developer options):

```sh
adb install -r recvx-enhanced-port-VER-android-arm64_experimental.apk   # the release's APK; -r: an update keeps the app's files
```

An update must be signed with the same key as the installed app; installing a build signed with
another key (a debug build over a release, or a build from another machine) needs the old app
uninstalled first, which deletes its folder (copy `save/` away before, see below).

## First start

1. A note asks for the disc image; then the system's file picker opens. Choose the `.iso` (or `.chd`).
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
| `save/` | settings (`recvx.ini`), your co-op and hub identity (`recvx.key`: never share it) and saves, as in the desktop builds' `save/` folder: copy it to or from a computer to move your saves |
| `mods/` | mods and HD texture packs, as on the desktop ([USER_GUIDE.md](USER_GUIDE.md)) |
| `recvx.log` | the log of the last run (also in logcat: `adb logcat -s recvx`) |
| `recvx-crash.log` | after a crash: attach it to a bug report |

Uninstalling the app deletes this folder.

## Controls

### Touch controls

An on-screen pad, laid out for a phone held sideways. It is a DualSense to the game, so it does what a
PlayStation controller does (with the game's KEY CONFIG type A and the default bindings):

| | Where | Does |
|---|---|---|
| Stick | left (the ring), or anywhere on the left half in play | moves; beside a menu also its cursor |
| ✕ ○ □ △ | right | ✕ action / fire / confirm, ○ run / cancel, △ map (fixed cameras) |
| L1 L2 / R1 R2 | left and right edges, above the stick and the buttons | R1 aims (a tap: on, another: off, see [Aiming](#aiming)), L1 changes the target, L2 aims without auto-aim (the same way), R2 the quick knife (the same way) |
| R3 | left of ✕ | the weapon shortcuts: a tap opens them, another closes them, see [Weapon wheel](#weapon-wheel) |
| SELECT / START | top corners | the PAUSE menu / the inventory |
| F | beside START | a list of the F1, F2 and F3 windows (settings, cheats, co-op) and Edit Touch Layout; F again closes the window. F1's last part, Licences, shows the licence texts of the software the app is built with |
| BACK | in every menu that has a step back: beside the menu, or in the free line above it | one step back; closes the inventory, the item box, the files or the map |

- Small words under the shoulder buttons, R3, SELECT and START say what they do now: in Over Shoulder
  and First Person the [third-person controller layout](USER_GUIDE.md#third-person-with-a-gamepad) takes
  over (L2 aim, R2 fire, L1 quick knife, R1 reload, SELECT map, START the PAUSE menu, △ the inventory). A face button has a
  word only where it opens the inventory; with bindings of your own the word is at the button you chose.
- **Look** (Over Shoulder, First Person): drag on the right half of the screen (not on a button). Look
  Sensitivity sets how fast.
- Each finger keeps the control it landed on until it is lifted, so the stick, a shoulder button and a
  face button can be held at once.
- <a id="aiming"></a>**Aiming**: tap the aim button and the character aims and goes on aiming; the button lights up yellow, in both styles.
  Now one thumb aims with the stick (Over Shoulder: also by dragging on the right half), the other one fires: ✕, or R2 in Over Shoulder.
  Tap the button again to stop. It works the same for every button that aims: R1, Free Aim (L2), L2 in Over Shoulder, or
  the one you chose in KEY CONFIG or under bindings. Tapping the other aim button changes over.
  - **To get away fast, press the run button** (○; □ in Over Shoulder): the weapon comes down and you can run. In
    Over Shoulder's rifle scope it zooms instead.
  - START, SELECT and the map button also lower the weapon first and then open their screen.
  - Aiming ends by itself where you could not go on: in a menu, the inventory, the map, a document, a door or another room, a cutscene
    or movie, a grab, at death, without a weapon that aims (the lighter), in an F window, when the app goes to the background, when a
    controller is connected or used, and when the screen is turned or folded. It never starts again by itself. While a message
    shows, a tap does not switch it on.
  - **Quick Knife** (R2; Over Shoulder: L1) works the same way: a tap draws the knife and keeps it up, the stick aims it (down at a
    crawling zombie or a dog, up, turning), ✕ stabs as often as you like, another tap puts it away and your weapon is back. While
    aiming with a gun, the tap goes straight to the knife and the next one back to the aimed gun; R1 with the knife out goes to the
    aimed gun too. Wherever aiming ends by itself, your weapon comes back. A weapon you pick with the knife out (weapon wheel, a tap
    on the bag upright) comes instead of the one before.
  - It goes on through reloading, a new target, a plain hit and a change of weapon (weapon shortcuts, a tap on the bag upright).
  - SETTINGS > CONTROLS > TOUCH > Aim: Hold brings back buttons that only aim (or draw the knife) while you hold them.
- <a id="weapon-wheel"></a>**Weapon wheel**: tap R3 (it lights up yellow) and the wheel with your
  [weapon shortcuts](USER_GUIDE.md#weapon-shortcuts) stays open in the middle of the picture. Tap a weapon, or push the
  stick towards it: your character takes it and the wheel closes. The box in the middle turns to shortcuts 5-8 and back.
  - Tap R3 again, or anywhere beside the wheel, to close it without a change. A button you tap there does its own work too, so run
    gets you away at once.
  - A place with a + is free: tap it and the shortcuts' screen opens. There tap a weapon, then a shortcut.
  - Holding R3, picking with the stick and letting go works too.
  - The character stands still while the wheel is open, but the game goes on. If you were aiming, the weapon comes down and goes up again
    afterwards.
  - It closes by itself where aiming ends by itself.
- **In a menu** no control lies over anything you can tap, and a finger does one thing from the moment it lands until
  it is lifted:
  - a tap (lifted where it landed) presses what is there;
  - a drag up or down scrolls the list, wherever it starts; it never presses a row or changes a value on its way;
  - a drag sideways moves a slider's knob, or turns the page (the files);
  - a finger on a control stays with that control, wherever it slides.

  On a wide screen the stick, ✕, ○, F and BACK stand in the free strips beside the menu. On a squarer one (an unfolded
  phone, a tablet close to 4:3) there is no such room: only BACK shows, in the free line above the menu. The words of a
  button bar at the bottom (Select, Back, Default ...) can be tapped too. With Mouse In Menus off nothing takes taps,
  so the whole pad shows.
- **In play** a tap that misses the pad does nothing. A menu that comes up lets go of what your fingers held.
- On the screens the game drives with the d-pad (a document you read: ◀ ▶ turn the pages, ○ closes it,
  ✕ too after ▶ on the last page; a terminal's keyboard: the passwords, the ID; the temperature dial, the
  crane, the monitor camera, the tanks; the Battle Game's player and view select; the game over's Retry?
  Yes / No; a close-up view that waits for ○ or a direction to go back) the stick becomes a d-pad with
  ✕ ○ □ △ beside it: a tap on an arrow is one press, holding it repeats as a controller's d-pad does, a
  diagonal between two arrows moves both ways. A tap elsewhere does nothing there (no letter typed by
  mistake).
- The pad hides in cutscenes, movies, doors and events; there a tap confirms, and in a cutscene or movie
  skips it.
- A short vibration answers each button press (Vibration on Press). The game's own vibration (OPTION >
  VIBRATION, on by default) also runs the phone's vibrator.
- Playing with a controller makes it the one the game reads and hides the pad (Touch Controls Auto; On
  keeps it drawn); touching the screen makes the pad the one read again and brings it back. In the game's
  menus BACK stays while the pad is hidden (✕ and ○ too where there is room).
- The pad's buttons and stick sit above the HUD of the new HUD styles (a bottom corner) at every size.

**SETTINGS > CONTROLS > TOUCH** (Android, iPhone and iPad): Touch Controls (Off, Auto, On; Off: taps are
clicks everywhere, as without the pad), Size (50-130%), Opacity (5-100%: how much of the picture a
button covers), Style (Outline, the default: only each button's border and symbol; Filled: with a grey
body), Stick (Floating: where the thumb lands on the left half in play; Fixed: its ring), Aim (Toggle, the
default, or Hold: [Aiming](#aiming)), Look Sensitivity, Vibration on Press, Edit Touch Layout.

**Edit Touch Layout** (also in the F list; in play it opens over the PAUSE menu, so the game waits):
drag a control to move it, pinch it or tap - and + to resize the chosen one (50-200% of Size), HIDE /
SHOW, RESET (the default layout), DONE. A layout saved before stays as it is; in a menu a control you
placed over it is moved beside it for that time. The layout is kept in `recvx.ini` (`touch_pos_<control> = <x>
<y> <size> <shown>`, x and y as parts of the screen's width and height, so another resolution or aspect
keeps it). The floating stick works on the side its ring is on; the look area is the other half.

#### Held upright

Turn the phone or tablet upright (Android, iPhone, iPad; with the system's rotation lock on it stays as it is locked) and the picture stands at the top, 4:3 at the full width, and the controls have the part below it to themselves:

- Nothing lies over the picture, so all controls are there all the time, as on a controller in the hand: in menus, in the
  inventory, in cutscenes, doors and movies too. BACK shows where there is a step back.
- **Your inventory** lies below the picture: every slot with its count, the equipped weapon framed, the lighter's slot at the end. A tap
  on a weapon equips it, as a weapon shortcut does (only when you could change weapons right now; the lighter counts as one). A tap on
  anything else opens the inventory with the cursor on it. With Weapon Shortcuts off a weapon opens the inventory too.
- **Your health** is the inventory's heartbeat line with its word. It replaces the HUD in the picture's corner, which only shows sideways;
  HUD Off hides it here too. In co-op your partner's name and connection stand beside it.
- In menus, cutscenes and doors both are dimmed and take no taps. They are hidden at the title and in the co-op hub.
- The stick starts where the thumb lands on the left of the lower part (Stick on Fixed: only its ring). It also moves a menu's cursor.
- The picture takes the same touches as sideways: tap and drag in menus, a tap goes on in a cutscene or skips a movie. In Over Shoulder
  and First Person, drag on the picture or beside the buttons to look.
- 100% (Size) is as large as the space allows, smaller values shrink the controls. Style and Opacity do not apply: no picture lies
  below the controls.
- Edit Touch Layout changes the layout of the way you hold the device now; both are kept (`touch_deck_<control>` in `recvx.ini`: parts
  of the lower half).
- Turn, fold or unfold at any time. What your fingers held is let go then.
- Playing with a controller empties the lower part (Touch Controls Auto). With Touch Controls Off the picture is in the middle, as before.

#### Screens that take input

Every screen where the game waits for the player, with what the touch controls show there (checked on the
desktop with `RECVX_TOUCH_SIM=1`; the room scripts of all 205 room files were searched for the op that
waits for a button, `PadCheck`, with `pc/tools/rdx.py script`). Recheck: `pc/tools/touch_doc_check.sh`
(a document and 1/09's close-up), the `touch: ... mode N` log lines for the others (0 hidden, 1 menu, 2
play, 4 cutscene, 5 the game's menus, 6 d-pad).

| Screen | Touch shows | Result |
|---|---|---|
| Play (also hits, grabs) | the whole pad | ok |
| Inventory, CHECK (the 3D view), COMBINE, item box, MAP, FILE's binders and list | the game's menus: BACK, with room beside the menu also the stick, ✕ ○; taps pick, a drag turns pages and floors | ok (screens_check's run: mode 5 throughout) |
| A document read page by page (a file picked up, opened on FILE, an item read with CHECK) | d-pad, ✕ ○ □ △ | **fixed**: was the menus' set, where only a drag on the stick turned a page; now ◀ ▶ turn, ○ closes (touch_doc_check) |
| "You've filed ..." after a pickup, any message | menus' set / hidden: a tap goes on | ok |
| A question's choices (the typewriter's ink ribbon, a switch panel's) | the game's menus | ok; now also during an event's cinema (there a tap could only confirm the highlighted choice) |
| The typewriter's save screen, LOAD GAME | menu: taps are clicks, a drag scrolls | ok (a save written) |
| Close-ups whose script waits for ○ (1/05's switch panel, 1/09's office, 3/13, 9/18) or a direction (0/15, 1/00 case 1, 2/04 after the music box, 8/00 case 1, 9/11) | d-pad, ✕ ○ □ △, while the script waits | **fixed**: was a cutscene or hidden, a tap only confirmed: no way out (1/09 and 8/00 case 1, the solved oil pressure puzzle (issue 221), reproduced and checked; the others by the same rule) |
| Scripts that wait for any button (2/05, 3/09 case 1, 7/22, 6/08's confirm) | hidden / cutscene: a tap | ok |
| Terminals' keyboards, the temperature dial, the crane, the monitor camera, the tanks, the Battle Game's select, the game over's Retry? | d-pad | ok (since 0.9.0) |
| Piano, portraits, music boxes, Gold Luger, turntable, valve and the other puzzles | no input screen of their own: examine, use an item, a question, then the close-ups above | ok |
| Cutscenes, movies, doors | hidden: a tap confirms / skips | ok |

### Other controls

- A gamepad works as on the desktop (SETTINGS > CONTROLS rebinds it); it hides the touch pad.
- **Back** (the system's back button or gesture) presses Select: in a game it opens the PAUSE menu,
  again closes it. With Touch Controls Off a tap in the top right corner of the screen does the same.
- A Bluetooth or USB keyboard works as on the desktop.

## Pausing

Switching to another app or turning the screen off pauses the game, the sound and the render until you
come back. While the game is in front it takes the audio focus: music another app plays pauses (as
with other games); short sounds such as navigation prompts play over the game's, quieter. Nothing is saved automatically: save at a typewriter as usual. In co-op the game stops for
your partner too; a long pause ends the session.

## Performance

Some first-start defaults differ from the desktop's, for a phone's or tablet's GPU: Internal Resolution
Auto goes up to 2x (1280x1024, about 1080p; a 1600-pixel-high screen would ask 4x), Dynamic Resolution
(`dyn_res` in `recvx.ini`) lowers it while the GPU cannot keep up, and the Frame Rate Limit is 60, so a
90 or 120 Hz screen gets one in-between image of Smoother Motion per game frame instead of three. A
`recvx.ini` from an earlier start keeps its values.

The game thread and the render thread run on the faster cores only (on a phone or tablet with fast and slow cores, at least
four fast ones; `recvx.log`: "game thread on the faster cores (mask 0xf0)"): left to the scheduler, on a Snapdragon 7s Gen 2 tablet the game
thread was on a slow core for about a tenth of the frames, and the render thread for most of its work, so in-between
images were missed (`android.c android_big_cores`, the choice: `bigcores.h`; `RECVX_BIG_CORES=0` turns it off for a
test, `1` leaves it to the game thread). When the system has taken some of those cores away and fewer than four are left, both threads may run on any core.

For a report of a slow game, `perf_log = 5` in `recvx.ini` (off by default: it costs a few percent)
writes two `perf:` lines to `recvx.log` every 5 seconds: the game's frame rate and how long the game
waited for the renderer, the frame rate shown, the renderer's milliseconds per game frame and per
image, the buffer swap, the GPU's time, the internal resolution, and the GL calls that can wait for the
GPU, per game frame. SETTINGS > DISPLAY > Performance Graph shows the frame times on screen.

Debug builds take test aids from the start intent (`RecvxActivity.java`), e.g. a per-frame CSV for a room:
`adb shell am start -n de.cvxenhanced.recvx/.RecvxActivity --es recvx_env "RECVX_PERF_LOG=2;RECVX_PROFILE_CSV=/sdcard/Android/data/de.cvxenhanced.recvx/files/p.csv"`
(the columns: [ARCHITECTURE.md](ARCHITECTURE.md#profiling-and-logging); `RECVX_TPS=1` for third person).

## The co-op hub

MULTIPLAYER > HUB works as on the desktop ([USER_GUIDE.md](USER_GUIDE.md), [HUB.md](HUB.md)): the touch controls walk
the hall, START (Inventory) or the action button at the terminal opens the HUB TERMINAL, and its rows, arrows and
the prompts' ACCEPT / DECLINE take taps. **Players Drawn** starts at 8 on Android (16 on the desktop); raise it under
HUB TERMINAL > SETTINGS when the frame rate allows. The first visit makes the hub's room from your disc and keeps it
as `mods/import/hub/RM_1900.hub` in the app's folder; nothing else is written there, your saves are not touched.

## BioRand

**BIORAND** (EXTRA, or GAME SETUP > Game Type BioRand) generates its games on the device from your disc image, as on a
computer: [USER_GUIDE.md "BioRand"](USER_GUIDE.md#biorand). Nothing below is needed for it.

**BIORAND LEGACY** uses BioRand's own program, a desktop program: the app can neither
download nor run it (an x64 Linux/Windows program; Android 10 and later run no downloaded program). So the app
generates no packs; it plays a pack generated on a computer:

1. On the computer, generate the BioRand game (GAME SETUP > Game Type BioRand Legacy > START GAME, or EXTRA >
   BIORAND). The pack is the folder `mods/biorand/` next to the game (about 1.4 GB: 205 `RM_*.RDX` room
   files, `SYSTEM.AFS/`, `ADV.AFS/`, `log_pl0.txt`, `graph_pl0.dgml`).
2. Zip that folder: Windows: right-click `biorand` > Send to (Compress to) > ZIP file; macOS: Compress
   "biorand"; Linux: `cd mods && zip -r biorand.zip biorand`. A ZIP of the folder's contents works too.
3. Copy the ZIP to the phone or tablet (for example into `Download/`).
4. In the app: EXTRA > BIORAND LEGACY (or NEW GAME with Game Type BioRand Legacy) > BIORAND PACK > **Import BioRand
   Pack**, and choose the ZIP. The app checks it (a `log_pl0.txt` with a BioRand seed and room files;
   stored or deflated entries, no ZIP64, encryption or split archives; nothing outside the pack's own
   file names is written, and a path that leaves the folder refuses the whole ZIP), asks before it
   replaces a pack that is there, and unpacks it into `mods/biorand/` (into `mods/biorand.tmp-import/`
   first, which then takes the old pack's place; a failed or cancelled import keeps the old pack). It
   needs the pack's size free; the ZIP itself can be deleted afterwards.
5. START GAME plays it, as on the desktop: the spoiler log (F8 with a keyboard), co-op's BioRand game
   (the partner needs the same pack: import the same ZIP), Show Randomized Item Models.

Hidden on Android: RANDOM SEED, PASTE SEED STRING, Check for BioRand Updates, and the BioRand options are the
pack's, read-only (the old BIORAND screen of Menu Style Legacy likewise: IMPORT BIORAND PACK instead of
GENERATE). Where the desktop would generate, the app says "Generate BioRand packs on a PC, then import the pack
here." A co-op host's BioRand game that the app does not have: the lobby says so with the host's seed and offers
COPY THE HOST'S SEED (the seed string, for PASTE SEED STRING on the computer); the host sees "... plays on Android and
cannot generate BioRand packs ..." and its START GAME waits. Generate that seed on the computer, import the pack here,
then join again. (The host sees the app as "Name (Android)": co-op protocol 63 sends each side's system.)

Copying the folder by hand into `Android/data/de.cvxenhanced.recvx/files/mods/biorand/` (USB) works as well.

## Known limits

- The touch pad needs the game's 2D at the screen's sides: with Aspect Ratio 4:3 it lies over the
  picture. Its buttons are the controller's: rebinding the controller (CONTROLS > Customize Controller)
  changes what they do.
- At Size 130% L1 touches the top of the stick's ring.
- An F window (F1, F2, F3) scrolls when you drag its free space or its bar; on a slider or a check box the finger is the slider's.
- The update check names a newer version at the title (asked of the project's server); with Check For
  Updates on Ask to Install the title also says where to get it once per start (OPEN RELEASE PAGE:
  github.com/aikatore/recvx-enhanced-port/releases in the browser, LATER, SKIP THIS VERSION). The app
  downloads and installs nothing itself: install the new APK over the app (that keeps your files when
  it is signed with the same key).
- BIORAND LEGACY's generator does not run on Android (BIORAND's does): see [BioRand](#biorand).
- Imports (EXTRA > IMPORT): single-file images work (Outbreak File 2 and the language discs as `.iso` or
  `.chd`, Umbrella Chronicles `.rvz`, Dreamcast `.chd`); Dreamcast `.gdi`/`.cue` sheets do not (their track files are separate
  files the picker does not give).
- What the app shares with the iPhone and iPad app is in `pc/src/host/mobile.c` ([BUILDING.md](BUILDING.md#ios)).
- The window settings (display mode, resolution, window size) do nothing: the app is always fullscreen.
