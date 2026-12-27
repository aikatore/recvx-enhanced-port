# User guide

How to start the game, play it and change its settings, alone or in co-op. Documents named here
(COOP.md, THIRDPERSON.md, ...) are in the project's `docs` folder:
<https://github.com/aikatore/recvx-enhanced-port/tree/main/docs>.

## Requirements

- Your own disc image of *Resident Evil Code: Veronica X*, PS2, US release (**SLUS-20184**), as an
  `.iso` file or a `.chd` (MAME's compressed format, as `chdman createcd` or `createdvd` makes it; about 1.6 GB
  instead of 1.9). Other regions are not supported. The image is read in place, nothing is copied.
- **Windows** 10 or later, or **Linux** with glibc 2.34 or newer and the 32-bit (multilib) OpenGL,
  X11/Wayland and audio libraries (the 64-bit Linux build needs the 64-bit ones; see
  [Which build](#which-build)).
- Or a **Mac** with an Apple chip (M1 or later) and macOS 11 or later (experimental; [On a Mac](#on-a-mac)).
- Or an **iPhone** or **iPad** with iOS 15 or later (experimental; [On an iPhone or iPad](#on-an-iphone-or-ipad)).
- A graphics card with OpenGL 3.3.

### Which build

| Build | For |
|---|---|
| `windows-x86` (32-bit) | Windows; the tested build |
| `linux-i686` (32-bit) | Linux with the 32-bit (multilib) libraries; the tested build |
| `windows-x64`, `linux-x86_64` (64-bit, experimental, where a release has them) | the same game as a 64-bit program; on Linux it needs no 32-bit libraries (a Steam Deck or a distribution without multilib) |
| `linux-arm64` (experimental, where a release has it) | Linux on a 64-bit ARM processor (arm64), OpenGL 3.3; the same game, played so far only under emulation |
| `macos-arm64` (experimental, where a release has it) | Macs with an Apple chip, not Intel Macs |
| `ios-arm64` (experimental, where a release has it) | iPhones and iPads with iOS 15 or later |

All builds play the same game. Saves, memory cards and settings work in any of them (copy the
`save/` folder over). In co-op, 32-bit, 64-bit and arm64 builds of the same
version play together, on Windows, Linux and macOS alike. If a 64-bit build misbehaves where the 32-bit
one does not, please report it with its `recvx.log`.

## First start

1. Unpack the download and run `recvx.exe` (Windows) or `./recvx` (Linux).
2. A file selector asks for the disc image. Pick your `.iso` or `.chd`; the game remembers it.

You can also pass the image on the command line (`recvx game.iso`) or drop it onto `recvx.exe`.
A `.chd` plays the same game; the game unpacks what it reads as it goes, so a room loads a little
later than from an `.iso` (a few hundredths of a second). The BioRand generator (BIORAND, NEW SEED)
reads the disc itself and needs an `.iso`.

**Converting a CHD to an ISO.** Loading from a CHD is slower and can lead to reading issues, so the title screen
offers to convert it once (CONVERT NOW, LATER: asked again at the next start, DON'T ASK AGAIN). SETTINGS > GAMEPLAY >
Convert Disc Image to ISO (shown while the disc is a `.chd`, at the title screen) does it any time. The ISO goes into
the `disc` folder of the game's data folder (next to `save/`; under RecompLauncher its data folder, on Android the
app's folder), named after the `.chd`; it needs about 1.9 GB free there, and the game says so when it does not fit.
It takes about 10 seconds on a desktop PC; CANCEL stops it. Every part is checked against the CHD before the file
gets its name, so a cancel or a crash never leaves a broken ISO (a `.part` file a crash leaves is deleted at the next
start). An ISO of that name made from another `.chd` is kept: the new one is named `Name (2).iso`. The `.chd` stays as it is.
From the next start the game plays from the ISO whenever it is given that `.chd` (picked, `--game`, or by
RecompLauncher, which keeps passing the `.chd`), as long as both files are unchanged; the imports and BioRand use the
ISO too. If the ISO is deleted or moved, the game plays the `.chd` again and offers the conversion again.
On Windows a console window next to the game shows the log.

### Where your files are

Everything lives next to the program. The download comes with empty `mods/` and `mods/textures/`
folders.

| Path | Contents |
|---|---|
| `save/recvx.ini` | settings, key bindings, the disc image path, your co-op name |
| `save/recvx.key` | your co-op and hub identity (two secret keys). Keep it with your saves and never post or share it |
| `save/saves/` | your saves, one file each |
| `save/card0/`, `save/card1/` | the emulated memory cards in slot 1 and slot 2 (Save System: Memory Card only) |
| `mods/` | mods, HD textures (`mods/textures/`) and the game files BioRand makes (`mods/biorand-runs/`, `mods/biorand/`) |
| `recvx.log`, `recvx-crash.log` | logs ([Troubleshooting](#troubleshooting)) |

If the directory you start from has a `save/` folder, that directory is used instead (for `mods/`
and the logs too); `--save-dir` picks another save folder. Two copies of
the game with different save folders keep separate settings and saves. Started from
[RecompLauncher](#recomplauncher), all of it lives in the launcher's data folder instead.

### On a Mac

1. Open the `.dmg` and drag **CVX Enhanced Port** onto the Applications folder next to it.
2. Start it from Applications. The app is not signed with a paid Apple account, so macOS refuses it the first time.
   Close that message, open **System Settings > Privacy & Security**, scroll down to "CVX Enhanced Port was blocked"
   and click **Open Anyway**. This is needed once per version.
3. Pick your disc image, as above. Dropping an `.iso` or `.chd` onto the app's icon works too.

- Your files (`save/`, `mods/`, `recvx.log`) are in `Library/Application Support/CVX Enhanced Port` in your home
  folder. In the Finder: **Go > Go to Folder**, then `~/Library/Application Support/CVX Enhanced Port`. Replacing or deleting the
  app leaves them alone.
- If macOS asks whether the app may read a folder (Downloads, Documents, an external disk) or find devices in your local
  network, the first is needed when your disc image is there, the second for co-op.
- The F keys (F1 settings, F11 fullscreen, ...) need **fn** held on a Mac keyboard, unless "Use F1, F2, etc. keys as standard
  function keys" is on in the keyboard settings.
- New versions are announced on the title screen, but not installed from there: download the new `.dmg` and replace the app.
- **BIORAND LEGACY** can't download its generator on a Mac (there is none for macOS). **BIORAND** itself is built in and works.

### On an iPhone or iPad

The app is not in the App Store. You sign it with your own Apple ID (a free one will do) and install it from a computer with
**AltStore**, **SideStore** or **Sideloadly**:

1. Install one of these tools as its website describes and open the `.ipa` with it. It asks for your Apple ID.
2. On the device, turn on **Settings > Privacy & Security > Developer Mode** (iOS 16 or later; it restarts), and allow your Apple ID under
   **Settings > General > VPN & Device Management**.
3. Copy your disc image to the device (AirDrop, iCloud Drive, a USB stick or cable), start **CVX Enhanced** and choose it. The app
   copies it into its own folder; that can need as much free space as the file (1.9 GB). Then you can delete the original.

- With a free Apple ID Apple allows **three** sideloaded apps on a device, and each runs for **7 days**. Then it has to be signed again: AltStore
  and SideStore renew it when they can, with Sideloadly install the same `.ipa` again. Your saves stay as long as you don't delete the app.
- Your files are in the Files app under **On My iPhone > CVX Enhanced**: `save/` (settings, saves, and `recvx.key`, which you never
  share), `mods/`, `disc/` and `recvx.log`. A disc image put into this folder is found without choosing it. Deleting the app deletes
  them all: copy `save/` away first.
- The touch controls and game controllers work as on Android ([ANDROID.md](ANDROID.md#controls)). To leave the game, swipe up twice; it
  pauses in the background. The silent switch also silences the game.
- Hold it upright: the picture is at the top, your inventory, your health and the controls are below it
  ([ANDROID.md](ANDROID.md#held-upright)). Sideways the picture fills the screen.
- New versions are announced on the title screen: install the new `.ipa` over the app with the same Apple ID.
- **BIORAND** is built in and works. **BIORAND LEGACY** only plays packs made on a PC (Import BioRand Pack).

### Command-line options

| Option | Effect |
|---|---|
| `recvx PATH.iso`, `--game PATH.iso` | use this disc image (`.iso` or `.chd`) |
| `--save-dir DIR` | where saves and `recvx.ini` go |
| `--windowed`, `--borderless`, `--exclusive`, `--fullscreen` | start in that display mode |
| `--size WxH` | window size (default 1280x960) |
| `--hd-textures DIR` | HD texture pack folder (default `mods/textures`) |
| `--log[=FILE]` | write the whole session to `recvx.log` (or FILE) |
| `--version` | print the version and exit |

They override the saved settings for that run. All options: ARCHITECTURE.md, "Command line".

### Title menu

The title menu has **LOAD GAME**, **NEW GAME**, **OPTION**, **EXTRA**, **MULTIPLAYER**
([Co-op quick start](#co-op-quick-start)) and **EXIT**, which closes the game after asking.

- **EXTRA** holds **BIORAND** and **BIORAND LEGACY** (the two randomizers, [BioRand](#biorand)), **BATTLE GAME** and **IMPORT** (models and languages from other discs: characters from Resident Evil Outbreak File #2,
  The Umbrella Chronicles, The Darkside Chronicles and the Dreamcast release; the other editions' languages). BATTLE GAME appears once
  it is unlocked (a cleared game, or **Battle Game Unlocked** in Gameplay).
- Choose with up/down and confirm, or point and click. Cancel or a right click goes back to the
  title menu. Leaving Battle Game returns to EXTRA.
- **WHAT'S NEW** (the button in the corner, or Triangle / Y) shows the changelog of the version you play.

## Controls

Everything can be rebound ([Rebinding](#rebinding)). The tables show the defaults with the game's
KEY CONFIG type A; other types move the game's actions between the PS2 buttons. On Android,
iPhone and iPad an on-screen pad plays without a controller ([ANDROID.md](ANDROID.md#touch-controls)); how visible it
is: SETTINGS > CONTROLS > TOUCH, Opacity and Style (Outline or Filled). There the aim button (and Quick Knife) is a toggle: tap it to aim, tap it again or
press run to stop (Aim: Hold brings back holding it).

### Fixed cameras (the original view)

| Action | Keyboard | Gamepad (Xbox / PlayStation) |
|---|---|---|
| Move | arrow keys | d-pad, left stick |
| Run (hold) | X | B / Circle |
| Action, confirm | Z | A / Cross |
| Cancel | X | B / Circle |
| Aim (Hold) | W | RB / R1 |
| Fire (while aiming) | Z | A / Cross |
| Free Aim (hold) | E | LT / L2 |
| Next target (while aiming) | Q | LB / L1 |
| Turn, aim up / down (while aiming) | arrow keys | d-pad, left or right stick |
| Reload | R | hold RB / R1, press Y / Triangle |
| Quick Knife (Hold) | Space | RT / R2 |
| Quick Turn | back + run | back + run |
| Inventory | Enter | Menu / Start |
| Map | S | Y / Triangle |
| OPTION | Backspace | View / Back |
| Sniper scope zoom (hold) | Q | LB / L1 |
| Trade (Co-op) | T | left stick click |
| Weapon shortcuts ([below](#weapon-shortcuts)) | 1-8; hold C | hold right stick click |

On the keyboard, 9 and 0 are the PS2's L2 and R2. Walking into stairs climbs them (Auto-climb
Stairs). Walking or running into a box (or other pushable object, as the statue in the basement below the
torture chamber) pushes it; on the PS2 only walking did.

### Modern controls (fixed cameras)

**Fixed Camera Controls** (CONTROLS page):

- **Classic**: up walks forward, left / right turn, as on the PS2: the d-pad, the left stick and
  the arrow keys.
- **Modern**: the stick, d-pad or arrow keys point where you walk on screen;
  pushed far, the stick runs. Holding the direction through a camera cut keeps you going the same
  way until you change it or let go.
- **Combined** (default): the left stick and the arrow keys play Modern, the gamepad's d-pad plays
  Classic. Choose Classic for tank controls on the left stick and the keyboard.

Aiming is the same in every scheme. While aiming, the right stick also turns (the further pushed, the
faster) and aims up / down, as the d-pad does. With Modern, bind the **Quick Turn** row (unbound by default).
The schemes do not apply in third person (it has its own Gamepad Controls row), and in co-op change
only your own player.

### Moving while aiming (fixed cameras)

**Move While Aiming (Fixed Cameras)** (CONTROLS page, off by default): with the weapon raised, firing,
slashing or reloading you walk slowly instead of standing still, the arms keep aiming (as Move While
Aiming does in third person). Every weapon, the knife and the quick knife; not in the scope.

- **Classic** (and Combined's d-pad): up / down walk forward / back, left / right still turn.
- **Modern** (and Combined's stick and arrow keys): you walk towards the direction held on screen
  (also sideways and back), facing where you aim; the stick pushed halfway walks at half speed.
- **Hold Run** to turn and aim up / down as before, standing still (Up / Down are aim up / down then).
- **The right stick** turns and aims up / down while you walk, in every scheme.

Auto-aim, Free Aim, the change of target and the quick turn are as without it. In co-op your partner
sees you walk under the aim.

### Scoped weapons aimed normally

**Aim Scoped Weapons Normally** (GAMEPLAY page, off by default): the sniper rifle and the linear
launcher are aimed and fired like the other weapons, from the shoulder, instead of through the scope:
with auto-aim in the fixed cameras (the sniper rifle's shot goes to the enemy the aim locked on), with
the crosshair in third person; they reload into the aim and walk with Move While Aiming.

### Aiming without auto-aim

The aim button turns you to the nearest enemy. **Free Aim** (E, the left trigger) raises
the weapon without that turn: you keep your facing and aim yourself. Fixed cameras only.

### Reload

Reloads the equipped weapon from your inventory without opening it, while aiming or with the weapon
lowered.

| Mode | Keyboard | Gamepad |
|---|---|---|
| Fixed cameras; third person with Classic gamepad controls | R | hold RB / R1, press Y / Triangle |
| Third person, Modern gamepad controls | R | RB / R1 |

Not for the grenade launcher and the knife. The sniper rifle and linear launcher reload only in the
scope. A reload binding may share a button with another action: then it reloads only while you hold
aim (that is how Aim + Triangle works).

### Quick knife

Hold the quick-knife key (Space, the right trigger) to draw the knife without the inventory; let go
to get your weapon back. With the touch controls a tap keeps it out and another puts it away
([ANDROID.md](ANDROID.md#aiming)).

### Weapon shortcuts

Swap weapons without opening the inventory. Each character (Claire, Chris, Steve, Wesker in the Battle
Game) has eight shortcuts, kept in `recvx.ini`, so they stay with every save and a new game.

- **Assign** in the inventory: put the cursor on a weapon and press 1-8 (again: clears it). Or press
  **Weapon Shortcuts** (C, the right stick click) there for their screen: your bag on the left, the
  eight shortcuts on the right. Choose a weapon and then a shortcut, or the other way round (confirm or
  click); cancel or right click on a shortcut clears it. Assigned weapons show their number in the
  inventory.
- **Keyboard**: 1-8 equip the weapon of that shortcut.
- **Gamepad**: hold the right stick click. Shortcuts 1-4 show around the d-pad (up, right, down,
  left); press a direction to equip one. RB (R1) switches to 5-8 and back. Let go without a direction:
  nothing happens. While you hold it the d-pad and RB do not move you or aim (the stick still moves
  you; LB keeps its own use). Holding C on the keyboard does the same with the arrow keys, E switching
  the page (outside the wheel E is still free aim, and action in third person).
- **Touch controls**: tap R3, then a weapon; see [ANDROID.md](ANDROID.md#weapon-wheel).

A shortcut works when you could open the inventory and the weapon is lowered: standing, walking or
running. Aiming, reloading, climbing, doors, events and menus wait; a press up to half a second before
counts. A weapon no longer in your bag shows grey and does nothing. In co-op each player has their own
shortcuts and the partner sees the new weapon. Turn them off with **Weapon Shortcuts** (CONTROLS); the
keys are rebound in CONTROLS like the others.

### Mouse

**Mouse In Menus** (on): point and click in the inventory, item box, map, files, save screens,
OPTION and the game's questions. Right click goes back. When examining an item, drag to rotate and
scroll to zoom.

**Mouse buttons with the fixed cameras** are unbound by default. Bind them in CONTROLS, for example
right button to Aim (R1) and left to Fire / Confirm (Cross), or right to Free Aim. They act
only while you control your character.

### Third person

An over-the-shoulder camera with free aim; or the same controls seen through the character's eyes
(**First Person**: your body without the head, the arms and the weapon in view, the crosshair always
at the screen centre, W/A/S/D walk and strafe where you look, S walks back; left mouse alone fires from the hip,
right mouse aims). **F5** steps Fixed -> Over Shoulder -> First Person;
also SETTINGS > CAMERA AND HUD "Camera Mode" and the pause menu. Events, doors and menus keep the
original camera; a grab or a throw shows you over the shoulder until you are free. Details:
THIRDPERSON.md ("First person").

| Action | Keyboard and mouse | Gamepad, Modern (default) |
|---|---|---|
| Move | W / S / A / D | left stick (pushed far: run); Behind Character: up / down walk, left / right turn |
| Camera | mouse | right stick; Behind Character: left / right turns you |
| Run (hold) | Shift | X / Square |
| Aim (Hold) | right mouse | LT / L2 |
| Fire | left mouse | RT / R2 |
| Action, confirm | E | A / Cross |
| Cancel | Q | B / Circle |
| Reload | R | RB / R1 |
| Quick Knife (Hold) | Space | LB / L1 |
| Quick Turn | S + Shift | d-pad down, or stick back + run |
| Inventory | Tab | Y / Triangle |
| Map | M | View / Back |
| OPTION | Backspace | Menu / Start |
| Camera behind you | | right stick click |
| Scope zoom | Shift (hold) | right stick click |

### Third person with a gamepad

**Gamepad Controls** (THIRD PERSON page):

- **Modern** (default): the table above, as in the Resident Evil 2 and 4 remakes. With
  **Aim Assist** on you get a gentle aim assist instead of the lock-on. **Gamepad Camera Style** picks
  how the sticks move you: **Behind Character** (default; the right stick turns you, the camera stays behind
  you, the left stick walks forward / back and turns you, as far as it is pushed) or **Free Camera** (the right
  stick turns the camera on its own, the left stick walks where it points on screen).
- **Classic**: tank controls with the game's buttons, the camera behind you. Aim with RB / R1; the
  sticks and d-pad then move the crosshair.

Menus and events use the game's buttons. The Modern buttons are bound separately (CONTROLS,
Gamepad, "Third Person: Modern Gamepad").

### Vibration

A rumble gamepad vibrates as the DualShock 2 did. **SETTINGS -> CONTROLS -> Vibration** does both: Off
turns the game's vibration off, a strength turns it on that strong. With Menu Style Legacy it is the game's
**OPTION -> VIBRATION** (greyed out until a rumble gamepad is connected) and **Vibration Strength** (CONTROLS)
for how strong.

### Rebinding

In **OPTION -> SETTINGS -> CONTROLS -> BUTTONS -> Customize Keyboard and Mouse** or **Customize
Controller** (with Menu Style Legacy: **OPTION -> ENHANCED SETTINGS -> CONTROLS**, DEVICE picks keyboard or gamepad)
or **F1 -> Controls** (click a binding, press the key; right click clears). Each action has two slots. While
waiting for a key, Esc cancels and Delete clears. A key another action uses is swapped to it.
`recvx.ini` stores them as `key_...` / `pad_...` lines (ARCHITECTURE.md, "Binding ini format").

### Input source and local co-op

| Setting (CONTROLS) | Default | What it does |
|---|---|---|
| Input Devices | Auto | Auto: keyboard, mouse and gamepad while the window has focus. Keyboard and Mouse. Gamepad Only: keys and mouse do not play; the pad works without focus |
| Gamepad | Any | Any: the first pad. 1-4: the pad with that player number (Xbox slot, PlayStation / Switch light) |

Hotkeys always work, so F1 gets you back. Two windows with Gamepad Only (or one per device) give
local co-op on one PC (COOP.md, "Local co-op on one PC"). With Steam Input on, Steam may send its
pad only to the focused window: turn Steam Input off for the game.

### Hotkeys

| Key | Action |
|---|---|
| F1 | settings overlay |
| F2 | cheats and tools |
| F3 | co-op window |
| F5 | the next camera: Fixed, Over Shoulder, First Person |
| F8 | the BioRand spoiler log (in a BioRand game; with randomized doors its DOOR MAP shows the rooms as a graph you can move and zoom, and the shortest route to a room) |
| F9 | the import window (models and languages from other discs) |
| F11 | windowed / fullscreen |
| Page Up; F or Page Down | fly up / down (noclip cheat) |
| none until you set one | Save Anywhere, Item Box Anywhere, Load Anywhere (the F2 cheats Save Now, Open Item Box, Load Game) |

## Settings

These menus change the same values:

- **OPTION -> SETTINGS** (the default): at the title OPTION opens SETTINGS, categories on the left,
  their settings on the right with a help line; in a game OPTION (Select) opens the PAUSE menu with
  SETTINGS, GAME SETUP and more. See [MENUS.md](MENUS.md).
- **OPTION -> ENHANCED SETTINGS**, with **Menu Style** (GAMEPLAY) Legacy: the previous menus. In the
  game's OPTION screen (title, or Select in game), the row below VIBRATION. Q / W or LB / RB switch
  pages; left / right change a value. The bottom lines explain the selected setting; "(restart
  needed)" means after a restart. Legacy also brings back the old MULTIPLAYER lobby and
  BIORAND screen; it changes once you are back on the title menu (`--legacy-menu` for one run).
- **F1**: the same as an overlay, plus a Performance section.

Changes apply at once and are saved automatically. The defaults favour the PC (smooth frames,
widescreen, no intro or door animations, fast loading); turn them off for a PS2-like experience.

### Display

| Setting | Default | What it does |
|---|---|---|
| Display Mode | Windowed | or Borderless Fullscreen (quick Alt+Tab) or Exclusive Fullscreen. F11 switches |
| Fullscreen Resolution | Desktop | exclusive fullscreen only |
| Window Size | 1280 x 960 | presets up to 3840 x 2160, or resize the window |
| VSync | On | |
| Frame Rate Limit | Display Rate | 30 to 144 frames shown per second; the game runs at 30 anyway |
| Show Frame Rate | On | counter at the top right |
| Aspect Ratio | Widescreen | 3D fills the window, 2D and menus stay 4:3. Or Original (4:3), Stretch |
| Internal Resolution | Auto | Auto follows the window, or 1x to 8x of 640x480. Above the window's size the picture is scaled down smoothly (supersampling) |
| Dynamic Resolution | Off (Android: On) | with Internal Resolution Auto: lowered while the graphics card cannot keep up, raised again when it can |
| Anti-Aliasing | Off | smooths the jagged edges of the 3D scene. SMAA keeps textures sharper, FXAA smooths more (also fine texture detail). Text, menus, the inventory, map and movies are never touched. Needs Hardware 3D Rendering. Costs more the higher the Internal Resolution; well above the window it is hardly needed |
| Dithering | Off | reduces colour banding (visible steps in smooth gradients: dark fog, light falling off on walls, glows), which a CRT hid on the PS2. On keeps the 3D scene finer than the 256 levels a screen shows and spreads the in-between shades as a fine, fixed pattern. Deband also smooths the wider steps baked into some textures, softening faint texture detail a little. Text and other 2D are not dithered; menus, the inventory, map and movies stay exactly as with Off. Needs Hardware 3D Rendering. On costs next to nothing; Deband costs about as much as FXAA (more the higher the Internal Resolution) |
| Smoother Motion | On | smooth in-between frames up to your monitor's rate; gameplay stays at 30 FPS. Off: "vanilla" |
| Smoother Motion Rate | 60 FPS | 60 FPS: a new image about 60 times a second, evenly spaced (every second refresh at 120 Hz: 60 a second; at 144 Hz: 72), for about half the graphics load on fast displays such as 120 Hz tablets. At 60 Hz nothing changes. Display Rate: one every refresh |
| Adaptive Smoother Motion | Off | while the graphics card cannot make the in-between images in time, fewer of them, still evenly spaced (down to none), and more again when it can |
| Smooth Menus | On | menus at the display rate too, quicker to react |
| Motion Trails | Off | the PS2's motion trail. Auto: only in vanilla |
| Cutscene Bars, Camera Vignette, Screen Effects | Full Width | in widescreen: Original (4:3), Full Width or Off |
| Movie Zoom | Off | enlarges movies in widescreen to cut their black bars, never stretched |
| Fog Intensity | 100% | 100% as on the PS2, 50% twice as far away, 0% none (also the black fog of dark rooms) |
| Item Glint | Brighter | items on the floor glint twice as often, and the few with a faint glint glint as brightly as the rest. Original: as on the PS2 (also the Original Look preset). Each player's own |
| Brightness, Contrast, Gamma | 0, 100%, 1.0 | picture calibration; a test pattern shows while one is selected |
| Reset Picture Calibration | | back to neutral |
| Hardware 3D Rendering, Texture Caching | On | faster drawing; leave on |
| Hide Edge Models | On | as on the PS2. Off: models no longer pop in at the screen edges |
| HD Textures | On | use a pack in `mods/textures` (next start), see [HD texture packs](#hd-texture-packs) |
| HD Font | Off | also the pack's font |
| HD Menus | On | also replacements that redesign menus, title and inventory |
| Recommended Settings | | measures the graphics card and shows what it would change (APPLY or CANCEL), see [Benchmark and recommended settings](#benchmark-and-recommended-settings) |
| Run Benchmark | | a 3-minute tour of demanding rooms with your settings and a report, see [Benchmark and recommended settings](#benchmark-and-recommended-settings) |

The defaults above are the built-in ones, which an existing install keeps. A new install picks Anti-Aliasing,
Smoother Motion Rate, Adaptive Smoother Motion, Dynamic Resolution and HD Textures from a short measurement of the
graphics card at its first start, see below.

Calibration: turn Brightness until the left square on the black strip is barely visible, Contrast
until the right square on the white strip is.

### Gameplay

| Setting | Default | What it does |
|---|---|---|
| Skip Intro | On | boot straight to the title (next start). Off: any button skips each logo and movie |
| Check For Updates | Ask to Install | see [Updating](#updating) |
| Menu Style | Standard | Legacy: the previous menus (OPTION with ENHANCED SETTINGS, the old MULTIPLAYER lobby and BIORAND screen). Changes once you are back on the title menu; `--legacy-menu` for one run |
| Skip Door Animations | Instant | Off: played. Instant: a short load screen instead. Skippable: any button ends them |
| Fast Loading | On | room changes without the PS2's disc waits |
| Battle Game Unlocked | On | Battle Game (title menu, EXTRA) from the start, all five characters; saves and records unchanged |
| Difficulty Select | On | Menu Style Legacy only; see [Difficulty select](#difficulty-select) |
| Quick Knife | On | see [Quick knife](#quick-knife) |
| Auto-climb Stairs | On | walk into stairs to climb them. Ledges, doors and items still need the button |
| Aim Scoped Weapons Normally | Off | the sniper rifle and the linear launcher aim and fire like the other weapons instead of through the scope ([Scoped weapons aimed normally](#scoped-weapons-aimed-normally)) |
| Zombie Decapitation | On | a zombie whose head bursts (magnum, close shotgun) loses it |
| Stack Rifle Ammo | **On** | rifle bullets stack in one slot |
| Save System | Separate Files | see [Saves](#saves) |
| Import Memory Card Saves | | copies the card's saves into save files |
| Free Typewriter Saves | Off | typewriters save without an ink ribbon |
| Extra Item Boxes and Herbs | Off | four more item boxes and eight blue herb planters in some rooms (helps with the randomizers); in co-op the host's |
| Show Randomized Item Models | On | in a BioRand game an item on the floor looks like the item you will get, where some room of the game has a floor model of it (most items do; files and a few others keep their old look). A really small one (a key, an ink ribbon, a spray) is drawn up to 1.6 times bigger, standing where the original stood; picking it up is unchanged. From the next room; each player's own (also on GAME SETUP > BIORAND and the BIORAND screen's EXTRA OPTIONS) |
| Extra Enemies | Off | 1..8: each room that has enemies (not boss rooms, save rooms or the Battle Game) gets a random number of extra enemies from none up to this many, on average half of it; a room keeps its number on every visit and in co-op. They stand only where you can walk and the camera shows, never within 3 m of a door or where you come in, nor at items or typewriters. Fewer where a small room has no more room. With the Enemy Randomizer they follow its selection, rates and Types per Room; without it they are more of the room's own enemies. Killed ones stay dead, also in your saves |
| Rearranged Enemies | Off | free-roaming enemies start elsewhere in their room |
| Enemy Randomizer | Off | enemies become other kinds; bosses stay. Enemies a scene needs keep their kind, some only on the first visit (the Bandersnatches that climb into the palace's outer courtyard change on later visits) |
| Enemy Selection | Wild | Wild: any kind that fits. Mild: two common kinds per room. Custom: your rate (Off, 1..10) for each kind, set in Enemy Rates (below); picking Wild or Mild presets them |
| Enemy Rates | | with Custom, right under Enemy Selection: opens the list of rates. The same list is on the BIORAND screen's RANDOMIZER page, in the co-op lobby and in F1 |
| Types per Room | No Limit | Wild and Custom aim for that many different kinds of enemies in a room (1..8) as far as its enemies allow; Mild stays under it |
| Randomize Event Enemies | On | event enemies change too |
| Enemy Seed | 0 | the same seed gives the same enemies (and the same cutscene cast) |
| Break Free Pushes Enemies | Off | breaking free from a grab pushes back every enemy close by as you shake the grabber off (zombies, anatomists, Cerberus, Hunters and Sweepers, Bandersnatches, Black Widows on the floor; not bosses), without damage: most stagger back on their feet, only one pressed right against you goes down. Auto: on while the Enemy Randomizer or Extra Enemies is on. Off: as the original, where only a shaken-off zombie knocks down the zombies it flies into. In co-op the host's |
| Randomize Cutscene Cast | Off | see [Cutscene cast](#cutscene-cast): the story characters as other models in cutscenes |
| Model Selection | Cutscene Models | where the characters' new looks come from |
| Choose Models | | with Custom, right under Model Selection: opens the list of models to check (below) |
| Enemy Models | All Enemies | what the monsters seen only in cutscenes become: All Enemies, Custom (your own list, Choose Enemies), Same as Cast (the Model Selection) or Off (below) |
| Choose Enemies | | with Enemy Models Custom, right under it: opens the list of enemies to check |
| Model Assignment | Per Character | Per Character: the same model in every cutscene. Per Cutscene: each cutscene room picks again |
| Randomize Voice Lines | Off | a character shown as another story character says that character's lines; shown as an enemy, it makes that enemy's sounds (below) |
| Talking Mouths | On | with Randomize Voice Lines: the mouth also moves for new lines in place of lines without mouth movement, when it is clear who speaks (below) |

Enemy options apply from the next room (ENEMIES.md, "Enemy options"). In co-op the host's enemy
options and ink ribbons count for both.

#### Cutscene cast

GAMEPLAY, under CUTSCENE CAST (and in the co-op lobby: GAME RULES, RANDOMIZER, CUTSCENE CAST). In
cutscenes the story characters are shown as other models; nothing else changes: the scenes, the
voices (unless Randomize Voice Lines is on) and what happens stay as they are.

* **Randomize Cutscene Cast**: On swaps the story characters (Alfred, Alexia, Steve, Rodrigo, Wesker)
  in cutscenes; a character who stays in the room afterwards keeps the new look. Claire and Chris are never
  swapped: in every cutscene, also while you play the other one, they show your look for them ("Character
  Model", Claire's or Chris's Model with Per Character, or BioRand's random look for that character).
* **Model Selection**: *Cutscene Models* picks among the characters' cutscene models, Claire's and Chris's
  included (they are never replaced themselves, but others can look like them): their mouths
  move with the lines and their eyes look where the original character's do (the voice stays the
  original character's). *All Models* also uses the creatures and the zombies
  (all zombie looks count as one choice, so zombies do not crowd out the rest); most of those keep a
  still face. Claire, Chris, Steve and Wesker always come as their cutscene models, so they talk;
  Claire's second costume has none and keeps a still face. The new model shows its own hands, not the original
  character's (Wesker's big black gloves are gone when someone else plays his part). Claire's
  and Chris's looks are never given to someone else: how they look is up to "Character Model" (or Claire's and Chris's Model).
  *Custom* uses only the models you check in a list of the *All Models* ones (with SELECT ALL and
  DESELECT ALL): Choose Models right under Model Selection, in F1 under Model Selection, on the BIORAND
  screen (EXTRA OPTIONS, RANDOMIZER) or in the co-op lobby (GAME RULES, RANDOMIZER, CUTSCENE CAST, CHOOSE
  MODELS). It is one list everywhere, and it is saved. With nothing checked, nobody changes. The four cutscene
  models (Claire, Chris, Steve, Wesker) come first. At first only
  the characters with voice lines are checked (Claire, Chris, Steve, Wesker, Alfred, Alexia, Rodrigo; not Claire's
  second costume, whose mouth does not move), so
  with Randomize Voice Lines everyone in a cutscene speaks; check the monsters too if you want the characters to
  become monsters.
* **Enemy Models (the enemies you fight)**: GAME SETUP > CHARACTERS > MONSTERS YOU FIGHT (also in the pause menu, and
  on the old ENHANCED SETTINGS GAMEPLAY page): a model for each enemy type you fight: Zombies (all of them at once),
  Anatomist Zombie, Hunter, Sweeper, Bandersnatch, Tyrant. Original, a random group (each enemy gets one of its models,
  e.g. Random Umbrella Chronicles Zombie) or one model (e.g. Nemesis, Steve, an Outbreak character): with one model all
  zombies look like it. They keep their own moves, hits, grabs and sounds; only how they look changes. Imported models
  need their game turned on in CHARACTERS. From the next room; in co-op the host's. Dogs, spiders, bats and other
  creatures not shaped like a person cannot be changed.
* **Cutscene Monsters** (Enemy Models in the old menus): the monsters that appear only in cutscenes (Nosferatu breaking free, the Tyrant Alfred
  releases, the Hunter Wesker sends out, Steve's father, the zombies around Chris and at the courtyard fence) are
  swapped too, by their own setting. *All Enemies* (the default) makes them other monsters: Alexia's first form,
  Nosferatu, the Tyrant, Monster Steve, the Hunter, the Sweeper, the Bandersnatch, the anatomist or another zombie.
  *Custom* uses only the ones you check in its own list (Choose Enemies, at the same places as Choose Models; none
  checked keeps them as they are). That list also has the characters' models after the monsters (Claire, Chris, Steve,
  Wesker, Alfred, Alexia, Rodrigo and Claire's second costume): at first the monsters are checked and the characters
  are not; check a character and the monsters can become that character. *Same as Cast* takes them from the Model Selection, as
  before this setting (a monster can then become a character). *Off* keeps them as they are. A monster never becomes
  itself, each kind keeps one model with Per Character, and monsters you fight are never swapped. An older settings
  file with Custom chosen keeps its monster choices here; otherwise it starts with All Enemies.
* **Model Assignment**: *Per Character*: e.g. Steve is shown as Alfred in every cutscene, and no two
  characters share a model. *Per Cutscene*: each cutscene room picks again. Both come from
  the enemy seed: the same seed gives the same cast.
* Your own character is not part of it: how you look in cutscenes follows APPEARANCE ("Character
  Model", "Custom Cutscene Model"). Alexia asleep in her capsule keeps her own look.
* In co-op the host's settings and seed count, so both players see the same cast.
* **Randomize Voice Lines** (also on its own, with only your character model changed): a character shown as another
  story character (Steve shown as Wesker) says random lines of that character instead of its own, and its mouth moves
  with the new line where the original line moves it. **Talking Mouths** (on by default, right under it; each co-op
  player decides for their own screen) also moves the mouth with the new line where the original line kept it still
  (about a third of the lines), but only when the game's data makes clear who is speaking and the character is shown
  with a moving mouth (a cutscene model, an imported model; your own character's double only with "Animated Faces").
  Lines can repeat and be longer or shorter than the scene
  expects; the subtitles still show the original text. A character shown as a zombie or a creature (Nosferatu, the
  Tyrant, Monster Steve, a Hunter, ...) makes that enemy's own sounds instead: moans, growls and shrieks strung
  together for as long as the line lasts. The man in the hazmat suit and imported models keep the original line. The
  seed decides the lines and sounds, so a scene sounds the same each time.

### Language

Shown once you have imported another language (title menu, IMPORT, or F9; see LANGUAGES.md).

| Setting | Default | What it does |
|---|---|---|
| Language | English | the game's text, from the next screen; change it on the title screen |
| Subtitles | Off | cutscene subtitles in any installed language that has them |
| Translated Pictures | Off | pictures with writing (menus, maps, labels) in the language. Off: the English ones, which an HD pack can replace |
| Translated Title Call | On | the language's title screen call, where its disc has one |
| Translated Overlay Windows | Off | the F1, F2, F3 and F9 windows in the language. Off: they stay English; the game's own menus are translated either way |

### Controls

Input Devices and Gamepad ([above](#input-source-and-local-co-op)), Vibration Strength (100%), Mouse
In Menus (on), Fixed Camera Controls (Combined, [Modern controls](#modern-controls-fixed-cameras)),
Move While Aiming (Fixed Cameras) (off, [Moving while aiming](#moving-while-aiming-fixed-cameras)),
Weapon Shortcuts (on, [Weapon shortcuts](#weapon-shortcuts)), then the bindings.

### Third person

| Setting | Default | What it does |
|---|---|---|
| Camera Mode | Fixed | Fixed (the original cameras), Over Shoulder or First Person; also F5 and the pause menu |
| First Person Field of View | 85 degrees | the first-person view at 4:3 (aiming zooms in as Aiming Field of View does) |
| First Person HUD | On | the HUD in first person: On (in the HUD Style), Off, or Minimal (the health bar with the counts) |
| First Person Body | On | your body, arms and legs in first person, without the head (look down to see them). Off: only the weapon while it is up |
| Mouse Camera Style | Behind Character | Behind Character: the mouse turns you. Free Camera: the mouse orbits the camera, W/A/S/D walk relative to it |
| Gamepad Camera Style | Behind Character | Modern gamepad controls. Behind Character: the right stick turns you and the camera stays behind you; the left stick walks forward and back and turns you. Free Camera: the right stick orbits the camera, the left stick walks relative to it |
| Lighting and Fog | Smooth | fades when the room's camera cut changes. Original: changes with each camera cut, as the original |
| HUD | Auto | a small display in a bottom corner: the equipped weapon's picture with the rounds loaded, the spare ammo for it in your inventory beside it, and a health gauge around it in the condition's colour (Fine green, Caution yellow, then orange, Danger red, Poison purple). Auto: with the over-the-shoulder camera only. On: also with the fixed cameras. Hidden in cutscenes, doors, menus and messages |
| HUD Position | Follow Shoulder | the side of the camera's shoulder (Left Shoulder: left; fixed cameras: right), or always Left or Right |
| HUD Style | Weapon Circle | Weapon Circle: the weapon in a disc with the health gauge round it. Minimal: a plain health bar with the ammo as loaded/spare (for example 10/15) and a small weapon picture above it |
| Aim Assist | Off | Off: free aim. On: the game's lock-on (gamepad: aim assist) |
| Precise Shots | On | free-aim shots hit only where the crosshair meets the body; head hits do more damage, and the blood comes from where the shot hit (the head, an arm, a leg) |
| Locational Hit Reactions | On | a zombie shot in the head, an arm or a leg flinches there; damage and timing stay the same |
| Headshots & Piercing | On | sniper and assault rifle headshots do more damage; a killing headshot from the magnum, shotgun, Gold Lugers, sniper or assault rifle bursts a zombie's head; sniper rifle shots go through enemies (not walls). In co-op, the host's choice counts (the lobby's GAME RULES show it as HEADSHOTS) |
| Move While Aiming | Off | walk slowly with the weapon raised, firing, slashing or reloading: W/A/S/D or the left stick move you (forward, back, sideways), the arms keep aiming; not with Aim Assist's lock-on (mouse, Classic gamepad) |
| Gamepad Controls | Modern | see [Third person with a gamepad](#third-person-with-a-gamepad) |

Also: field of view, camera distance, height and shoulder, mouse and stick speeds, invert Y,
crosshair and stick dead zones. Defaults: THIRDPERSON.md, "Settings".

### Audio

Music And Voice, Sound Effects: 0-100%, default 100%.

### Appearance

| Setting | Default | What it does |
|---|---|---|
| Character Models | Same for Both | Same for Both: one Character Model for whoever you play. Per Character: Claire's Model and Chris's Model instead, so each has a look of their own, also when one shows up in the other's cutscenes (Steve and Wesker then look like themselves) |
| Character Model | Current Character | play as another character, creature or zombie; your co-op partner sees it too. "Current Character (Cutscene)": the character you play in its cutscene model (follows character switches; also over other costumes) |
| Claire's Model, Chris's Model | the Character Model | with Per Character: the same list, one for each. A BioRand game's random looks come first until you choose a model in game. The BIORAND screen's EXTRA OPTIONS has these rows too |
| Match Model Animations | On | a male model moves like Chris, a female one like Claire |
| Custom Cutscene Model | On | Off: cutscenes show the real Claire or Chris |
| Animated Faces (Experimental) | Off | the swapped model moves its mouth |

### Co-op

On the CO-OP page and in F3. HOST RULES settings count only on the host. F3 also has the other host rules
(Free Typewriter Saves, Extra Item Boxes and Herbs, Headshots & Piercing, Break Free Pushes Enemies) and Character Models. Details:
COOP.md, "Settings".

| Setting | Default | What it does |
|---|---|---|
| Partner Name Tag, Show Ping | On | |
| Hide IP Addresses | Off | for streaming: addresses show as `xxx.xxx.xxx.xxx` (the co-op server's stays visible) |
| Follow Host | On | go through every door the host takes |
| Loot Sharing | Shared | Shared: each item once, split the supplies. Individual: a copy each |
| Duplicate Weapons and Ribbons | On | shared loot: weapons and ink ribbons for each player |
| Skip Cutscenes Together | On | skipped once both pressed skip |
| Game Over Rule | Each Player | Both: one game over is both players' |
| Metal Detector | Skipped | the prison's detector lets you through with weapons |
| Quick Start | Off | start with the manual read and the knife in the bag |
| Pause Enemies During Trades, Remember Partner Items | On | |
| Shared Enemy Control | Off | each enemy runs in the game of the player fighting it, so hits and grabs react at once for both players (new: not yet tested much on Windows and over the internet); the host can change it until the game starts |
| Connection | Automatic | or Direct, Server Relay. Automatic: room codes through the co-op server (direct first, then its relay), addresses directly; without a server, as Direct |
| Co-op Server | US | EU (eu.cvxenhanced.de), US (us.cvxenhanced.de), Custom (then Custom Server: type `host` or `host:port`) or None (Direct Only). Both players need the same server; a change counts from the next session |
| Host Port, Automatic Port Forwarding | 7140, On | |

## Benchmark and recommended settings

**New installs** (no `recvx.ini` yet): at the very first start the game measures the graphics card for a moment (a
test pattern drawn off-screen, under a second) and picks Anti-Aliasing, Smoother Motion Rate, Adaptive
Smoother Motion, Dynamic Resolution and HD Textures to suit it and your display: a strong card gets SMAA (and on a
fast display Display Rate), a weak one Dynamic Resolution and Adaptive Smoother Motion. Dithering (Banding Reduction)
stays off until you turn it on. They are normal
settings: change them as you like. An existing install keeps exactly the settings it has, also after updating. When
RecompLauncher wrote settings before the first start (its settings page), those are kept and only the others are
picked. `recvx.log` says what was picked (`recommend:` lines).

**Recommended Settings** (SETTINGS > GRAPHICS, PERFORMANCE; old menus: OPTION > ENHANCED SETTINGS > DISPLAY) does
the same measurement any time at the title screen and lists what it would change; nothing changes until you choose
APPLY.

**Run Benchmark** (next to it) starts a temporary game at the title and visits ten demanding rooms with their fixed
cameras, then three over the shoulder, with your current settings: about 3 minutes. Any button (or a tap) cancels it.
Your saves and settings are not touched: nothing is saved, the game is thrown away afterwards, and the camera it
switches to is put back. Back at the title it shows the average frame rate, the slowest room, whether the graphics
card or the processor is the limit and what Recommended Settings would change, and where the report is:

- `benchmark/recvx-benchmark-<date>-<time>.md` in the game's data folder (the folder with `save/`; under
  RecompLauncher its data folder; on Android `Android/data/de.cvxenhanced.recvx/files/benchmark/`, reachable over a
  USB cable): the version, system, graphics card, display, every graphics setting, per room the frame times (p50,
  p95, p99), the game and render threads' and the graphics card's milliseconds, draws and triangles, and the summary;
- the same as `.csv` (one row per room) for comparing runs.

**COPY REPORT** puts the report on the clipboard; **OPEN FOLDER** (desktop) opens the folder.

**A bug report about performance**: run the benchmark with the settings that run badly, then attach the `.md` file
(and `recvx.log`) to the issue, or paste the copied report into it. Say what you see (stutter, low frame rate in a
place) and which device it is.

## Difficulty select

NEW GAME's GAME SETUP has **Difficulty** in OVERVIEW (remembered, ini `newgame_difficulty`). With Menu Style
Legacy, **Difficulty Select** on makes NEW GAME ask for it instead, as the European and Japanese releases do:

| Difficulty | What changes |
|---|---|
| Normal | the original game; the only one with the end ranking and its reward |
| Easy | supplies in the item box, more ammo per pickup |
| Very Easy | as Easy, plus twice the health, stronger healing, weaker enemies, an endless ink ribbon and extra weapons |

Saves keep their difficulty (Easy green, Very Easy red in the list). In co-op the host picks it at
START in the lobby.

## Saves

With **Save System: Separate Files** (default) each save is a file in `save/saves/`, such as
`001_Claire_Prison-front.sav`: up to 10,000 saves, no memory card screens. Saving adds a new entry at the end
of the list, or overwrites one. Loading starts on the newest save.

- Renaming the part after the number is fine; deleting a file deletes the save.
- Back up by copying the `save` folder. `system.dat` holds options, unlocks and best times.
- On the first start, memory card saves are copied in; the card keeps them.
- **Memory Card** brings back the game's memory card screens: two cards (MEMORY CARD slot 1 and
  slot 2) with 15 saves each, chosen in the save and load screens. A card is full when its folder
  holds about 8 MB (another game's saves copied in, for example). The two systems do not see each
  other's saves; **Import Memory Card Saves** copies both cards' saves again (slot 2's as saves 16 to 30).

File format: ARCHITECTURE.md, "Save system".

### Back to the title and skipping the ending

- In a game, OPTION has **RETURN TO TITLE**: the bottom row, left of EXIT. It asks first. Unsaved
  progress is lost; in co-op the partner plays on.
- Any button skips the ending movie, another the credits. Results, unlocks and rank stay the same.

## Co-op quick start

Two players, each with their own copy of the same version, play one game over the internet or a
LAN.

1. **Host**: title menu -> **MULTIPLAYER** -> **HOST GAME**. The lobby opens with a **ROOM CODE**;
   **COPY ROOM CODE** and send it. **Edit Game Setup** chooses what starts (Start From: a new game or a save)
   and the rules; your partner can already join.
2. **Partner**: MULTIPLAYER -> **JOIN GAME**, type the code into **Room Code or Address**, **JOIN**, then
   **READY**.
3. Host: **START GAME**.

**Connection** (SETTINGS > CO-OP, also MULTIPLAYER -> Co-op Settings) decides the way: Automatic (the default)
makes the room on the co-op server chosen in **Co-op Server** (US, us.cvxenhanced.de, unless you choose EU,
Custom or None; both players need the same; the game contacts it only when you host or join this way), tries a direct connection and else plays through the server's relay. **Direct** needs no server:
the lobby shows a **JOIN ADDRESS** (`ip:port#CODE`) to copy instead, which the partner pastes into Room Code or
Address; over the internet UDP port 7140 must then reach the host. Automatic Port Forwarding tries this; otherwise
forward it in your router and allow it in the firewall, or use a VPN such as Tailscale or your own co-op server
(COOP.md, "Playing over the internet").

With **Menu Style** Legacy the old screens stay: MULTIPLAYER -> *Via server* or *Direct* -> **HOST A GAME**
(START, GAME RULES, **OPEN THE LOBBY**, COPY ROOM CODE / COPY JOIN ADDRESS) and **JOIN A GAME** (CODE or
ADDRESS, **JOIN**); the host then picks **START THE GAME**.

F3 offers the same in a small window, also during a game. Everything else: COOP.md.

### The co-op hub

A 3D lobby where you meet other players and find or start games without passing codes around (HUB.md). Title menu
-> **MULTIPLAYER** -> **HUB** (the first row; it needs a **Co-op Server**: EU, US or Custom). "Connecting to the
hub..." (CANCEL stops it), then you walk the Antarctic mansion's hall among the other players of your hall. Nothing
here touches your saves: you have no items or weapons, nobody can hurt you, and the others are only drawn.

- **The terminal** (the desk with the computer in the corner by the right-hand door, "Create Game" above it), the
  action button in front of it, or the status button anywhere, or PAUSE -> **HUB**: the **HUB TERMINAL**. **CREATE GAME** (see "Your game in the hub" below), **PUBLIC GAMES** (the games
  other players list for anyone, a page of 12; choose one to ask its host), **INVITES** (invites and join requests to
  you, and your own request with CANCEL), **HALLS** ("Hall 2: 30/32"; a full hall cannot be chosen; the hub opens
  more halls by itself as they fill up; you appear at the entrance), **PLAYERS** (this hall's players: INVITE, MUTE, HIDE), **SETTINGS** (CO-OP,
  Players Drawn, Name Tags, Muted and hidden players; GAME SETUP and BIORAND as in CREATE GAME).
- **The lockers** (the left wall, "Change Character" above them): the 3D look picker, as at the title (the Character Model setting): browse and turn
  the models; confirm puts the look on, cancel keeps yours. The others see it if their game has that look (else Claire).
- **Another player**: the action button facing them opens their page: INVITE, MUTE, HIDE.
- **An invite or a join request** opens a question: ACCEPT, DECLINE (chosen first) or MUTE, with the time left; joining
  asks once more: "Do you really want to join Name#XXXX [1A2B-3C4D]'s lobby?". The part in brackets is longer than the
  tag and much harder to copy: compare it with the one your friend reads out from their hub SETTINGS ("Your ID").
  Muted players never ask; hidden ones are also not drawn. Both lists stay on this device (recvx.ini).
- Names carry a 4-character tag (`Ann#AB12`) that tells two players of one name apart; a player hosting a public game
  has a gold "Game" mark.
- The lobby of HOST GAME has **Listing**: Private (the default) or Public (needs a co-op server, no room password).

**Your game in the hub.** HUB TERMINAL -> **CREATE GAME**: **Listing** (Public: listed under PUBLIC GAMES for anyone to
ask; Private: for the players you invite), **GAME SETUP** and **BIORAND** (the game you host next, as in your lobby's
Edit Game Setup; it starts as you last set it up; a BioRand game is generated later in your lobby, at START GAME),
then **CREATE**: your game is open and you stay in the hub, walking around. When a request comes, you get the
ACCEPT / DECLINE / MUTE question: DECLINE keeps you in the hub and your game listed; ACCEPT takes you to your lobby
(through the title, without a stop there), which opens with that setup, makes the room on the co-op server and hands it
to the player, who joins. An invite you send while your game is open works the same way, and the invited player sees
your game's setup. **CANCEL GAME** on the same page closes your game; leaving the hub closes it too. **OPEN LOBBY** goes
to your lobby at once (to generate BioRand first, start alone or share the room code). If your lobby cannot host (for
example "Port 7141 is in use": a co-op server on the same computer uses your co-op port; change Port in Co-op Settings),
you stay on MULTIPLAYER with the reason: HOST GAME tries again, BACK returns to the hub.

**Joining and inviting.** Ask to join a public game, or invite a player: once the other side accepts, the games pass the
room code and password to each other (sealed: not even the hub can read them) and you join through the co-op server as
with a typed code; the JOIN page shows "From the hub" instead of the code. An invite you sent opens your lobby (Private,
or as your open game is listed) when it is accepted; the guest joins as soon as its room code exists. If the co-op server loses your room meanwhile,
your game hands the new code over by itself.

- **Requests to your game** come in your lobby as a **REQUESTS** row above START GAME (ACCEPT, DECLINE, MUTE), and during
  the game as a note at the top with PAUSE > CO-OP > REQUESTS.
- **Public** games are listed while they have a free place, in the lobby and during the game; a full game, a Private
  one and one with a room password are never listed. Only games of a compatible build are shown.
- **Back to the hub**: after a game that came from the hub ends, after CLOSE LOBBY or LEAVE in its lobby, after a failed
  join (with its reason), and with PAUSE > RETURN TO LOBBY. RETURN TO TITLE leaves the hub for good.
- **Privacy**: the hub never shows anyone's internet address: only the hub server talks to the players in it, and it
  passes on no address. Only after you accepted (or your request was accepted) the two games connect through the
  co-op server as in any co-op game, and then the partner's game knows your address (the hub prompts do not say it
  again; Hide IP Addresses keeps it off your screen as before). The hub sees what any server sees (your address, your
  name and tag, your look and position in the hall, who asked whom) and keeps nothing but the operators' bans.
- **Mute, hide, ban**: **MUTE** a player and their invites and requests never reach you (they get no answer); **HIDE**
  also stops drawing them. Both are kept on your device (HUB TERMINAL > SETTINGS > Muted and hidden players lists and lifts them).
  The server's operators can ban a player from the hub or hide their name for everyone.
- **Which hub**: EU and US are the project's hubs; your game checks their keys, so another server cannot pretend to
  be them. A Custom co-op server's hub is used as it answers (no such check).
- **Android**: the same, by touch ([ANDROID.md](ANDROID.md#the-co-op-hub)).

## HD texture packs

HD texture packs made for the PCSX2 emulator for SLUS-20184 work as they come.

1. Put the pack into `mods/textures/`: PCSX2's folder (`mods/textures/SLUS-20184/replacements/...`),
   only `replacements`, or the files themselves.
2. Start the game. The log says `hd textures: N replacements in <folder>`.

- **Several packs**: one folder each, named `1_...`, `2_...`. On the same texture, the first in name
  order wins.
- **Another folder**: `hd_textures_dir = <path>` in `recvx.ini`, or `--hd-textures <path>`.
- Packs with redesigned menus or translated text change those too. Turn **HD Menus** off to
  keep only replacements of the original picture.
- A room's first visit can take a moment longer while its textures are checked.
- **After changing a pack**, delete `save/hd_textures.txt`.

How it works: HD_PACK.md.

## BioRand

BioRand makes a new game out of the one you know: other items in other places, doors that lead elsewhere, a random start
inventory. It is based on [BioRand](https://github.com/biorand) by IntelOrca. EXTRA has two of them:

| | **BIORAND** | **BIORAND LEGACY** |
|---|---|---|
| What it is | the randomizer built into the game | BioRand's own program, run by the game |
| Works on | Windows, Linux and Android; ISO or CHD | Windows and Linux (64-bit), ISO only; Android plays imported packs |
| Needs | nothing extra, no internet; about 400 MB for each game kept | a 7 MB download once; about 4 GB free while generating |
| Share a game with | a run code | a seed string |

BIORAND is still experimental and will change in future versions; a notice says so when you open it (DON'T SHOW AGAIN
turns it off).

Start with BIORAND. The rest of this section is about it; BIORAND LEGACY is described in modding/README.md,
"Randomizer (BioRand)".

### Make a game

1. **EXTRA > BIORAND**. L1 / R1 (keyboard: Q / W) change the page: RUN, DOORS, ITEMS, STARTING GEAR, ENEMIES, CHARACTERS,
   CHANGES.
2. The options are ready to play as they are. The right side explains the marked row and says what a grey one needs.
3. On RUN: type a **Seed** or take **RANDOM SEED**, choose the **Difficulty**, then **GENERATE** (on every page: START, or
   G). It takes about ten seconds
   on a desktop computer, longer on a tablet; CANCEL stops it. Then the new game starts.

The same seed with the same options gives the same game again. **NEW GAME** with **Game Type: BioRand** in GAME SETUP does
the same with the settings you left here.

The newest generated game stays on your disk, and every older one that a save still needs (about 400 MB each). Games no
save needs are deleted at the next GENERATE. If a save can't be read, nothing is deleted.

### Change the options

| | Gamepad | Keyboard |
|---|---|---|
| change the marked value (hold for faster) | left / right | left / right |
| switch between Min and Max, tick a box | Confirm | Enter |
| back to the default | hold Triangle / Y | Delete |
| show everything, or only the main options | Select | Tab |
| generate | START | G |

With the mouse or a finger, drag the handles. Min cannot be higher than Max.

- **ITEMS** has a row for every item. The number at its end is its share of the pickups: a higher rate means more of
  that item and a little less of the others, 0 means none. The four grenade types share one rate. Ammo is only placed
  for weapons you can find or start with.
- **CHANGES** lists everything that is not at its default. Confirm resets one row, **RESET ALL OPTIONS** all of them.

### Save your options: profiles

1. On RUN: **SAVE OPTIONS AS...**, then take the suggested name or type your own.
2. To use it again, choose its name, then **LOAD**. You see what it changes first; **USE THESE OPTIONS** takes it.

A profile holds the options, not the seed. Its page can also overwrite, rename and delete it. Profiles are files in the save
folder, `biorand/profiles/`. Put a file you got from somebody else there (**OPEN PROFILE FOLDER** opens it) and it shows
in the list.

### Ready-made profiles

RUN also has three profiles to start from. Choose one, look at what it changes, then **USE THESE OPTIONS**. After that
change whatever you like and keep your version with **SAVE OPTIONS AS...**; the ready-made one stays as it is.

- **Relaxed**: more healing and ammo, two weapons to start with, mostly zombies.
- **Survival**: little ammo and weak healing, only a handgun to start with, tougher enemies.
- **Chaos**: all rooms, any enemy anywhere and more of them, random looks and voices, a random start.

### Options worth knowing

- **Randomize Doors** (on): the doors of the game lead to other rooms. **Number of Segments** cuts the game into parts at
  points of the story; a part never needs a key item from an earlier part. **Number of Rooms** is how much of the game
  you see: less is shorter.
- **Randomize Items** (on): ammo, health items, ink ribbons, weapons and key items change places. The game can always be finished; the generator checks it. Randomize Doors
  needs this option on.
- **Starting Weapons** (Random): how many weapons you start with besides the knife. Random: none, one or two; 0, 1 and 2
  exactly that many. They are drawn from the weapons ticked under Can Start With. If too few are ticked, you start with
  fewer, and the screen says so.
- **ENEMIES** (off): random enemies and extra enemies. With **Enemy Selection: Custom** you set how often each enemy
  comes under Enemy Rates. While you play, GAME SETUP shows the enemy, cast and voice settings greyed: this game was made
  with them.
- **CHARACTERS**: **Claire** and **Chris** are who you play as, each Original, Random or a model; their look also shows in
  cutscenes. **Other Characters** decides for everybody else in the cutscenes: **Original**, **Random** (each gets a random model) or
  **Choose Individually**, which shows a row per character. So you can pick your own look and still randomize the others.
  Confirm on a character opens a list with a 3D view; L1 / R1 jump to the next game there. Original is the game's own look, also
  if you set another one in GAME SETUP before. A look you choose there during the game replaces it.
- **Enemy Models** (on ENEMIES): the same for Zombies, Hunters, the Tyrant and others. Only the look changes; dogs, spiders and
  bats cannot be changed. **Monsters** on CHARACTERS does it for the monsters only cutscenes show.
- **Voices Match Used Character** (on): a character shown as somebody else speaks with that one's voice. Off: the original voices.
- **Models to Draw From**: the models Random may take, one list for characters and one for enemies. Tick single models or a whole game
  on its name. The same run gives everybody the same models. Whoever has not imported a model sees the original there.
- **Keep Their Look** can give the story characters a new look in every room. Choosing another look for yourself while you
  play still works.

### Doors and locks while you play

| The door says | It means |
|---|---|
| "It's locked." | it needs a key, one of the game's own door keys |
| "It's locked from the other side." | reach the other side and open it there |
| "The door is locked. I can't open it." | it leads nowhere in this game; forget it |
| "You've unlocked the door." | it stays open from now on |

### Spoiler log and hint sheet

**F8** shows where everything is, room by room, and with randomized doors a **DOOR MAP** with the shortest way to a room. It is
closed in co-op. For a smaller help, **EXPORT HINT SHEET** on the RUN page saves a web page (`biorand-hints-<seed>.html` in
the save folder). It works for the game you generated last with the settings shown.

### Share a game: run codes

**COPY RUN CODE** puts a short text on the clipboard: the seed, the generator's version and your options. A friend chooses
**PASTE RUN CODE**, then GENERATE, and has your game. A code works only with the generator version it was made with, so
both need a game version with the same one; the message names both if they differ.

Share the code, never the generated files: they are made from your game disc.

### With a co-op partner

Both need the same generated game.

1. Host: HOST GAME, Edit Game Setup, Game Type **BioRand**, then START GAME. The game is generated; the lobby stays open while
   your partner does not have it.
2. Host: choose **COPY RUN CODE**, now in the lobby, and send the text to your partner.
3. Partner: copy the text, choose **PASTE RUN CODE** in the lobby. The same game is generated.
4. Host: START GAME again.

Meanwhile the lobby shows "Needs the run code" under the partner's model. You can also do it beforehand: copy the code on
EXTRA > BIORAND's RUN page, and your partner pastes and generates it there. A Windows, a Linux and an Android player can
play together. A game created at the hub's HUB TERMINAL offers only BioRand Legacy for now.

### Saves

A save remembers its BioRand game; load it like any other. Its generated files stay on your disk as long as the save
exists, so it also loads after an update. If you deleted the files yourself, the game offers to make them again. That
works as long as your version still has the same generator; otherwise the message names the version that made the save.

### Known limits

- The disc must be the US release (SLUS-20184), as for the game itself.
- Your list of enemy rates (Enemy Selection Custom) and the models checked in GAME SETUP's lists are not part of the run
  code; the models chosen on the BIORAND screen are.
- At most one of each health item can be in the start inventory.
- With the old menus (Menu Style Legacy), the OPTIONS menu's ENEMIES page shows your own settings during a BioRand game,
  not the game's.

## Mods

Files in `mods/` replace disc files without touching your image. The log names each one. To remove a
mod, delete its files.

| In `mods/` | What it is |
|---|---|
| `RM_xxxx.RDX`, other disc file names | replacement or new rooms, other disc files |
| `ARCHIVE.AFS/N` | entries of the game's AFS archives |
| `enemies.ini` | custom enemies (ENEMIES.md, "Enemy variants") |
| `textures/` | [HD texture packs](#hd-texture-packs) |

Co-op partners need the same `enemies.ini`. Modding guide: modding/README.md.

## Cheats and tools (F2)

PAUSE -> **CHEATS AND TOOLS** (in a game; F2 opens the same as a window; with Menu Style
Legacy the EXTRAS page) is for testing and fun:

- **Infinite Health**, **Heal Now**, **Infinite Ammo**.
- **Pass Through Walls**: Walls, or Walls and Flight (Page Up and F / Page Down, or R2 / L2).
- **Unlock With No Key**: examine a lock to open it as if you had its key. Doors the story keeps shut stay
  shut; some doors notice it only after you re-enter the room.
- **Items**: add any item.
- **Spawn**: any enemy in front of you, custom ones marked "[C]".
- **Teleport**: a location, room and entry. Not every room works in every story state.
- **Save Now**: the typewriter's save screen where you stand; no ink ribbon needed or used. Loading the
  save puts you back on that spot.
- **Open Item Box**: your item box wherever you are, the same box as at every item box.
- **Load Game**: the load screen where you stand, with the save system you play with. A loaded save starts
  as from the title's LOAD GAME; backing out returns to the game as it was. Not in a co-op session.

In CHEATS AND TOOLS (and the EXTRAS page), Heal Now, Save Now, Load Game and Open Item Box run when you leave
the menu; they need a game in progress.

Save Now, Load Game and Open Item Box work while you control your character: not in a cutscene, door, menu,
message, grab, first-person view, with the weapon raised or in the Battle Game. F2 says why when
not. Each can have a key: SETTINGS -> CONTROLS -> BUTTONS (Customize Keyboard and Mouse) or F1 -> Controls, HOTKEYS (Save
Anywhere, Item Box Anywhere, Load Anywhere; none by default; ini `key_cheat_save`, `key_cheat_box`,
`key_cheat_load`).

In co-op only the host can spawn enemies. Both players can save anywhere. With shared loot the item
box opens only while your partner doesn't have it open ("Your partner is using the item box.").

## Updating

**Check For Updates** (GAMEPLAY) has three choices:

- **Ask to Install** (default): at start the game looks for the newest version in the background.
  When a newer one is out, the title screen asks once: **INSTALL**, **LATER** (asked again next
  start) or **SKIP THIS VERSION** (not asked again until an even newer one is out).
- **Notify Only**: no question; "Latest Version" at the title's bottom right shows it, and "Game
  Version" turns red when you are behind.
- **Off**: no network at all outside co-op; the title shows "off". Also `update_check = 0` in
  `recvx.ini`.

**INSTALL** downloads the release for your system from the project's GitHub releases: the same
build you run (Windows or Linux; 32-bit, 64-bit or arm64, e.g. `-linux-x86_64` for the 64-bit
Linux build), with a progress bar you can cancel. It checks the download against the checksum GitHub
lists and refuses it if they differ. Then it replaces the program files in the game's folder: the
executable (under whatever name you gave it), `LICENSE`, `README.md`, `CHANGELOG.md`,
`THIRD_PARTY_NOTICES.md`, `docs/` and the `README.txt` files in `mods/`. **RESTART NOW** starts the
new version with the same options; LATER keeps playing the old one until you quit.

Never touched: your saves and `recvx.ini` (`save/`), everything else in `mods/` (imports, the
BioRand pack, HD textures), the BioRand program and any other file of yours. The old program files
wait in `recvx-update/` next to the game until the next start, which deletes them.

If anything goes wrong (no connection, a bad download, a folder the game cannot write to, a file in
use), the old files are put back and the game offers to open the release page in your browser so you
can download it yourself.

**What is sent**: one request to GitHub's public API for the list of releases (GitHub sees your IP
address, as for any download from GitHub). Only if GitHub does not answer after three tries, one
plain request to the project's own update server for the newest version number (that answer only
updates the title line; the game installs only what GitHub lists). Nothing about you or your game
is sent, nothing is stored apart from a skipped version (`update_skip` in `recvx.ini`).

Started from [RecompLauncher](#recomplauncher), the game never checks for updates or installs one: the
launcher does. The title and **Check For Updates** say "RecompLauncher keeps this up to date".

**BioRand updates** concern BIORAND LEGACY only; BIORAND is part of the game and updates with it. The BioRand program
(downloaded on first use) is checked only when you use it: when GAME SETUP shows Game Type BioRand Legacy (NEW GAME, EXTRA > BIORAND LEGACY, your co-op lobby
as host), on the old BIORAND screen, and when you start a BioRand game. Then, at most once a day, the game asks
GitHub in the background whether a newer BioRand is out; nothing waits for it, and no answer (offline, GitHub's
limit) shows nothing. Only when there is a newer one does the BioRand screen ask: **YES** downloads it (verified,
as **Check for BioRand Updates** does), **LATER** asks again after the next day's check, **SKIP THIS VERSION**
until an even newer one is out (`biorand_skip` in `recvx.ini`; the last check's time is `biorand_check_time`).
A game you start is never held up: an answer that comes later is asked about the next time you open BioRand.
**Check For Updates** Off turns this off too; RecompLauncher does not update BioRand, so it runs there as well.
Not on Android, which imports BioRand packs instead.

## RecompLauncher

[RecompLauncher](https://recomplauncher.com) installs and updates the game from the project's GitHub
releases and starts it with your disc image. Each release carries `recomplauncher.json`, which tells the
launcher what the game needs: your `.iso` of the US release (it checks the serial, SLUS-20184), the
program to start (`recvx.exe` on Windows, `recvx` on Linux; on 64-bit Windows and Linux the launcher
installs the 64-bit build, on arm64 Linux the arm64 one), where the saves are, a few display and camera
settings for the game's page, and a button that opens the mods folder.

Started from the launcher (it sets `RECOMPLAUNCHER=1`), the game:

- keeps everything it writes in the launcher's data folder for the game (`RECOMPLAUNCHER_DATA`, the
  `recompdata` folder inside the game's folder): `save/` (settings, saves, the HD texture and voice caches),
  `mods/` (room mods, HD texture packs in `mods/textures/`, BioRand's pack, imports), the logs
  (`recvx.log`, `recvx-crash.log`) and the BioRand program it downloads. Nothing is written next to the
  program, which the launcher replaces with each update. The `mods/` folder that comes with the download
  (next to the program) is not read there: put mods into the data folder's `mods/` (the launcher's
  **Open Mods Folder** button). An HD texture pack still in `mods/textures/` next to the program is used
  while the data folder's `mods/textures/` has none, but move it: the launcher's next update may remove it. `--save-dir` still picks another save folder;
- never checks for updates and never updates itself;
- writes `recvx.log` (the launcher passes `--log`), which goes with the launcher's crash report.

The launcher backs up `save/` after each session. Without the launcher nothing changes. The Android app,
opened from RecompLauncher on Android, only leaves out its update notice.

## Troubleshooting

| Problem | What to try |
|---|---|
| "cannot open game disc image" | check the path; only SLUS-20184 images work (`.iso`, or a `.chd` of version 5 without a parent image; `recvx.log` says why one is refused) |
| "Cannot reserve game memory" | another program (an overlay or antivirus) takes the game's memory: close it or restart the computer. The log's `scratchpad at ...` line only says the game used another place, which is fine |
| No file selector (Linux) | install the desktop portal or `zenity`, or pass the image on the command line |
| Linux: "GLIBC_2.xx not found" | glibc 2.34 or newer needed, or build it yourself (BUILDING.md) |
| Linux: no window, "cannot open shared object" | install the 32-bit OpenGL and X11/Wayland libraries, or use the 64-bit build |
| Linux: no sound | the game tries PipeWire, ALSA, then PulseAudio and takes the first with an output. The 32-bit build needs the 32-bit sound library: `lib32-libpulse` (Arch, CachyOS), `libpulse0:i386` (Ubuntu, Mint); or use the 64-bit build. Start it with `--log`: the `audio:` lines in `recvx.log` name the output used, or why each one failed. An output is named but nothing is heard: look for the game in the desktop's volume mixer (`pavucontrol`, Playback) while it runs; a mute or a volume of 0 there is remembered for the next start. Sound on the wrong output: pick the game's output in the desktop's sound settings. To choose the sound system by hand: `SDL_AUDIO_DRIVER=pulseaudio ./recvx` (or `pipewire`, `alsa`) |
| Linux: the mouse camera stops at the screen's edge | the log's `mouse: look by` line says how the mouse turns the camera. "No relative mode" on X11 means libXi is missing: install it (32-bit build: the 32-bit one, e.g. `lib32-libxi`, `libxi6:i386`) or use the 64-bit build |
| Low frame rate | SETTINGS > GRAPHICS > Recommended Settings; or lower Internal Resolution, turn on Dynamic Resolution or Adaptive Smoother Motion, set a Frame Rate Limit or turn off Smoother Motion; F1 -> Performance. Run Benchmark makes a report to attach to an issue ([Benchmark and recommended settings](#benchmark-and-recommended-settings)) |
| Too dark | Brightness, Gamma or Fog Intensity |
| No vibration | turn on OPTION -> VIBRATION with the gamepad connected |
| Gamepad dead in the second window | Input Devices: Gamepad Only, pick the pad number; check Steam Input |
| Saves gone after changing the save system | Import Memory Card Saves, or switch back |
| Wrong HD textures after changing a pack | delete `save/hd_textures.txt` |

### Reporting a problem

Every crash writes `recvx-crash.log` into the game's folder: a few KB with the version, the crash
location and the last messages, with IP addresses masked and your home folder written as `~`. Attach it to an issue at
<https://github.com/aikatore/recvx-enhanced-port/issues> and say what you did before. For more
detail, start with `--log` and attach `recvx.log` too (the whole session, with IP addresses and full folder names). For a slow game, attach
the benchmark's report ([Benchmark and recommended settings](#benchmark-and-recommended-settings)).

## Editing recvx.ini

Every setting is in `save/recvx.ini` as `key = value`; edit it while the game is closed. Most are in
the menus. Only in the ini:

| Key | What it does |
|---|---|
| `iso` | the disc image path |
| `hd_textures_dir` | another HD texture folder |
| `borderless_extra` | Windows borderless: the window reaches this many pixels past the screen (default 1) so drivers keep it borderless; 0 for exactly the screen |

All keys: ARCHITECTURE.md, "Settings".
