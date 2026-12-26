> [!IMPORTANT]
> **AI-assisted project.** Most of the code, tools and documentation in this repository were written by AI coding agents (Anthropic's Claude models, plus OpenAI Codex for parts of the map tooling), directed and reviewed by hand by the maintainer, who also tested the results in-game. Treat it like any other early-stage community project: expect bugs, read the code before relying on it, and report problems via issues.
> The underlying decompilation ([AshfordFamily/recvx-decomp](https://github.com/AshfordFamily/recvx-decomp)) is a separate, human-led project. Our changes to it live in a fork and are disclosed as AI-assisted, as that project asks.
> No game data is included. You need your own legally obtained copy of *Resident Evil Code: Veronica X* (PS2, NTSC-U, SLUS-20184).

Community Discordserver, thanks cristinathegamer056 for setting it up!
[https://discord.gg/4zZ4ncjNBH](https://discord.gg/4zZ4ncjNBH)

# recvx-enhanced-port

[![build](https://github.com/aikatore/recvx-enhanced-port/actions/workflows/build.yml/badge.svg)](https://github.com/aikatore/recvx-enhanced-port/actions/workflows/build.yml)

A native port of *Resident Evil Code: Veronica X* (PS2) for Windows, Linux and Android, built from the
community decompilation [recvx-decomp](https://github.com/AshfordFamily/recvx-decomp). It plays the
original game from your own disc image, with modern graphics options, new camera modes, randomizers,
online co-op and much more, most of it optional.

[![Resident Evil Code: Veronica X (PS2) | PC port with online co-op and Third-Person](https://img.youtube.com/vi/0sW1BHgIMXs/maxresdefault.jpg)](https://www.youtube.com/watch?v=0sW1BHgIMXs)

*Click the image to watch the video on YouTube.*

## What you need

- Your own disc image of *Resident Evil Code: Veronica X*, PS2, US release (**SLUS-20184**), as an
  `.iso` file. Other regions don't work as the main game (their languages can be imported, see below).
- **Windows** 10 or later, or **Linux** with glibc 2.34 or newer. The 32-bit builds need the 32-bit
  (multilib) OpenGL, X11/Wayland and audio libraries on Linux; the 64-bit builds (experimental) don't. Linux on
  64-bit ARM (arm64): the arm64 build (experimental).
- A graphics card with **OpenGL 3.3**.
- Or a **Mac** with an Apple chip and macOS 11 or later (experimental); the first start needs a click in the system
  settings, see [docs/USER_GUIDE.md](docs/USER_GUIDE.md#on-a-mac).
- Or an **iPhone** or **iPad** with iOS 15 or later (experimental): you install the app yourself with your own Apple ID, see
  [docs/USER_GUIDE.md](docs/USER_GUIDE.md#on-an-iphone-or-ipad).
- Or **Android** 10 or later (experimental): a 64-bit (arm64) phone or tablet with OpenGL ES 3.0. Touch controls
  or a gamepad; see [docs/ANDROID.md](docs/ANDROID.md).

## Download and install

Get the newest release from the [Releases](https://github.com/aikatore/recvx-enhanced-port/releases) page:

| File | For |
|---|---|
| `recvx-enhanced-port-<version>-windows-x86.zip` | Windows (32-bit, the tested build): unpack anywhere and run `recvx.exe` |
| `recvx-enhanced-port-<version>-linux-i686.tar.gz` | Linux (32-bit, the tested build): unpack and run `./recvx` |
| `recvx-enhanced-port-<version>-windows-x64.zip` | Windows 64-bit (experimental) |
| `recvx-enhanced-port-<version>-linux-x86_64.tar.gz` | Linux 64-bit (experimental): needs no 32-bit libraries, e.g. Steam Deck |
| `recvx-enhanced-port-<version>-linux-arm64.tar.gz` | Linux on 64-bit ARM (arm64, experimental): unpack and run `./recvx` |
| `recvx-enhanced-port-<version>-android-arm64_experimental.apk` | Android (experimental): install the APK, pick your disc image on the first start |
| `recvx-enhanced-port-<version>-macos-arm64.dmg` | Macs with an Apple chip (experimental): drag the app to Applications |
| `recvx-enhanced-port-<version>-ios-arm64.ipa` | iPhone and iPad (experimental): install it with AltStore, SideStore or Sideloadly |
| `recvx-server-<version>-linux-x86_64.tar.gz` | optional: your own co-op server ([docs/SERVER.md](docs/SERVER.md)) |

All builds play the same game: saves work in any of them, and every build plays co-op with every other.
On PC, later versions can be installed from inside the game: the title screen offers them when they are
out (**Check For Updates**; your saves and mods are never touched). On Android, iOS and macOS the title screen tells
you about a new version; install the new APK or app from the Releases page over the old one.

### With RecompLauncher

<a href="https://recomplauncher.com/game/recvx-enhanced-port"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

[RecompLauncher](https://recomplauncher.com) installs the game from these releases, checks your `.iso`
(SLUS-20184), starts it and keeps it up to date; the game's own update check stays off there. Saves, settings,
mods and logs then live in the launcher's data folder for the game (its **Open Mods Folder** button), not next
to the program. See "RecompLauncher" in [docs/USER_GUIDE.md](docs/USER_GUIDE.md#recomplauncher).

## First start

1. Run the game. A file selector asks for your disc image; pick the `.iso`. The game remembers it.
   (You can also drop the `.iso` onto `recvx.exe` or start `recvx game.iso`.)
2. The title menu has **NEW GAME**, **LOAD GAME**, **OPTION** (the settings), **EXTRA** (BioRand,
   Battle Game, imports) and **MULTIPLAYER** (co-op).

Everything is kept next to the program (on Android in `Android/data/de.cvxenhanced.recvx/files/`):

| Folder / file | Contents |
|---|---|
| `save/recvx.ini` | settings and key bindings |
| `save/recvx.key` | your co-op and hub identity: never share it |
| `save/saves/` | your saves, one file each |
| `mods/` | mods, imports, BioRand games, HD texture packs (`mods/textures/`) |
| `recvx-crash.log` | written when the game crashes |

Hotkeys: **F1** settings window, **F2** cheats and tools, **F3** co-op window, **F5** camera
(Fixed, Over Shoulder, First Person), **F8** BioRand spoiler log, **F9** import window, **F11**
fullscreen. All keys and buttons can be changed.

## Features

**Graphics and camera**
- Widescreen (up to ultrawide), internal resolution up to 8x, anti-aliasing, banding reduction.
- Smoother Motion: in-between frames up to your monitor's refresh rate, while the game itself keeps
  its original 30 FPS.
- Three camera modes: the original fixed cameras, **Over Shoulder** (third person with free aim)
  and **First Person**. Optional modern controls for the fixed cameras, and moving while aiming.
- An optional HUD for health and ammo.
- HD texture packs made for PCSX2 work as they come (none included):
  [docs/USER_GUIDE.md](docs/USER_GUIDE.md#hd-texture-packs).

**Gameplay options and randomizers**
- Options such as skipping door animations, fast loading, quick knife, weapon shortcuts, stacking
  rifle ammo, free typewriter saves and extra item boxes and herbs.
- **BioRand**: randomized items, key items, start inventories, doors and locks, generated in the game from a seed
  (EXTRA > BIORAND), with a spoiler log and run codes to share. BioRand's own program works too (BIORAND LEGACY).
- **Enemies**: an enemy randomizer with your own rates, extra enemies, rearranged placements and
  enemies shown as other models.
- **Characters**: play as other characters and creatures, give the cutscenes a random cast, with
  matching voice lines.

**Online co-op** for two players, see [Co-op](#co-op).

**Imports and mods** (from your own discs, nothing is included)
- Characters from *Resident Evil Outbreak File #2* (PS2) and characters and monsters from
  *Resident Evil: The Umbrella Chronicles* and *Resident Evil: The Darkside Chronicles* (Wii, `.rvz`), to play as and
  in the cutscene cast.
- Steve with his Dreamcast hairstyle, from the Dreamcast release of *Code: Veronica*.
- Replacement rooms and other game files from the `mods/` folder.

**Languages**
- Besides English: French, German, Spanish, Japanese, Russian, Turkish, Brazilian Portuguese,
  Arabic, Korean and Italian, imported from your discs of the other releases and fan translations
  (EXTRA > IMPORT or F9). Cutscene subtitles in any imported language. Our own menus are translated
  too (by AI, so some texts may read oddly). Details: [docs/LANGUAGES.md](docs/LANGUAGES.md).

**Quality of life**
- Reworked menus: settings with categories, search and help, GAME SETUP for a new game (presets,
  BioRand, enemies, characters), a pause menu in game. **Menu Style: Legacy** brings back the
  previous menus.
- Full rebinding of keyboard, mouse and gamepad; button icons for Xbox, PlayStation, Switch or
  keyboard.
- Every save its own file, as many as you like (or the classic memory cards).
- Cheats and tools (F2): infinite health and ammo, items, enemy spawner, teleport, save, load or
  open the item box anywhere.

## Co-op

Two players, each with their own copy of the game and the same version of the port, play the
whole game together over the internet or a LAN; Windows, Linux and Android players can play together. The
host picks **MULTIPLAYER > HOST GAME** and sends the room code, the partner picks **JOIN GAME** and
enters it. The game connects directly when it can and otherwise through the co-op server's relay;
no port forwarding is needed in the default **Automatic** connection. Pick the co-op server's region (US or
EU) or your own server under **SETTINGS > CO-OP**. More, including trading,
shared loot and the rules: [docs/COOP.md](docs/COOP.md).

## Troubleshooting

| Problem | What to try |
|---|---|
| "cannot open game disc image" | check the path; only the US release (SLUS-20184) as `.iso` works |
| "Cannot reserve game memory" (older versions) | another program, usually an overlay or antivirus, held memory the game needs; newer versions move around it |
| Linux: "GLIBC_2.xx not found", "cannot open shared object", no file selector | glibc 2.34 or newer is needed, and for the 32-bit build the 32-bit OpenGL, X11/Wayland and audio libraries (or use the 64-bit build); without a desktop portal or `zenity`, pass the `.iso` on the command line |
| No picture, or the game closes at once | the game needs OpenGL 3.3: update the graphics driver |
| Low frame rate | lower Internal Resolution or turn off Smoother Motion; F1 > Performance shows where time goes |

More in [docs/USER_GUIDE.md](docs/USER_GUIDE.md#troubleshooting). If the game crashes, please
attach `recvx-crash.log` to an [issue](https://github.com/aikatore/recvx-enhanced-port/issues) and
say what you did before.

## Documentation

| Document | For |
|---|---|
| [docs/USER_GUIDE.md](docs/USER_GUIDE.md) | everything for players: settings, controls, saves, cheats, mods, updates |
| [docs/ANDROID.md](docs/ANDROID.md) | the Android version: installing, the disc image, touch controls, BioRand packs |
| [docs/MENUS.md](docs/MENUS.md) | the menus: SETTINGS, GAME SETUP, pause menu, Menu Style |
| [docs/COOP.md](docs/COOP.md) | online and local co-op (Part 1 is for players) |
| [docs/SERVER.md](docs/SERVER.md) | running your own co-op server |
| [docs/HUB.md](docs/HUB.md) | the co-op hub: a public 3D lobby to find players and games |
| [docs/THIRDPERSON.md](docs/THIRDPERSON.md) | the Over Shoulder and First Person cameras |
| [docs/modding/README.md](docs/modding/README.md) | BioRand and mods, building custom rooms |
| [docs/IMPORT_OUTBREAK.md](docs/IMPORT_OUTBREAK.md), [IMPORT_UMBRELLA.md](docs/IMPORT_UMBRELLA.md), [IMPORT_DREAMCAST.md](docs/IMPORT_DREAMCAST.md) | the imports from other games |
| [CHANGELOG.md](CHANGELOG.md) | what changed in each version |

For developers: [docs/BUILDING.md](docs/BUILDING.md), [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md),
[docs/ACTORS.md](docs/ACTORS.md), [docs/ENEMIES.md](docs/ENEMIES.md), [docs/HD_PACK.md](docs/HD_PACK.md),
[docs/BIORAND_NATIVE.md](docs/BIORAND_NATIVE.md),
[CONTRIBUTING.md](CONTRIBUTING.md).

## Building from source

The game builds with GCC on Linux, for Windows with mingw-w64 and for macOS with
Apple's clang. Clone with `--recursive` and
follow [docs/BUILDING.md](docs/BUILDING.md).

## Credits

- **[recvx-decomp](https://github.com/AshfordFamily/recvx-decomp)** by AshfordFamily and its
  contributors: the decompilation this port is built on (MIT).
- Libraries: [SDL 3](https://github.com/libsdl-org/SDL) (zlib),
  [Dear ImGui](https://github.com/ocornut/imgui) (MIT),
  [miniupnpc and libnatpmp](https://github.com/miniupnp) (BSD-3-Clause),
  [Monocypher](https://github.com/LoupVaillant/Monocypher) (BSD-2-Clause or CC0),
  [zstd](https://github.com/facebook/zstd) (BSD-3-Clause), [xxHash](https://github.com/Cyan4973/xxHash)
  (BSD-2-Clause), [bcdec](https://github.com/iOrange/bcdec) (MIT or Unlicense). Versions and details:
  [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md); the licence texts are in each download's `licenses/` folder.

## License

The code in this repository is released under the [MIT License](LICENSE). The decompilation in
`decomp/` is MIT-licensed by its authors; third-party components keep their own licenses (see
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)).

## Legal

This is an unofficial fan project, not affiliated with or endorsed by Capcom, Sony Interactive
Entertainment, Sega or CRI Middleware. *Resident Evil* and *Code: Veronica* are trademarks of
Capcom; PlayStation is a trademark of Sony Interactive Entertainment. No game assets are
distributed: you must supply your own legally obtained copy of the game. Files you generate from
your copy (for example modded rooms) contain game-derived data and must not be shared.
