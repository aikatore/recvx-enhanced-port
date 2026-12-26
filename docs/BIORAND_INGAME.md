# BioRand in game: plan and state

This file plans the in-game BioRand generator (branch `biorand-ui`) and tracks its progress: the developer's and
state document. The player's usage is in docs/modding/README.md "Randomizer (BioRand)".

**STATUS: All steps done (S7: START and BioRand per game, 2026-10-28); open: Windows real-machine test list** (in "S6").
Since 2026-12-19 this screen is **EXTRA > BIORAND LEGACY**; EXTRA > BIORAND is the native generator in preparation
(["Native BioRand"](#native-biorand) below).

The goal: a BIORAND entry on the title menu (since S7 in EXTRA) opens a native generator. It downloads the BioRand CLI
when it is missing, offers BioRand's Code: Veronica options in the game's menu style, and runs the
CLI into `mods/biorand/`, which the port already loads (`pc/src/host/biorand.c`,
docs/modding/README.md "Randomizer (BioRand)"). It was `--dev` only until 2026-10-30; since then BioRand
and the importers are shown to everyone (`g_dev_mode` on; `--dev` now only switches on the developer tools,
[DEV_PLACEMENTS.md](DEV_PLACEMENTS.md)).

The options, the seed string's codec and the menu's row table are `pc/src/host/biorand_opts.c/.h`
(S4a), with no game data. S1's catalogue `biorand_options.json` was folded into it and deleted.

**Android (2026-11-29):** no download, update or generation (the CLI is an x64 desktop program, Android has no
curl or tar, and Android 10+ runs no downloaded program); playing a pack is unchanged. `biorand.h`
`BIORAND_GENERATES` is 0 there: GAME SETUP hides RANDOM SEED, PASTE SEED STRING and Check for BioRand Updates,
shows the pack's options read-only (`setup_glue.c bio()`), says `BIORAND_NO_PACK` ("Generate BioRand packs on a
PC, then import the pack here.") where it would generate (START GAME without a pack, the lobby's START, the
previews), and has **Import BioRand Pack** (BIORAND PACK, at the title): the system file picker (`lobby_io.c`,
`LOBBY_FILE_ZIP`), then `pc/src/host/biorand_zip.c` (built for Android only; ctest `biorand_zip`) checks the ZIP
(the pack at its top or in one folder; the names of "Pack (checked)" below only, written under our own spelling;
`..`/absolute/drive paths refuse it; stored or deflated, CRC-32 checked, no ZIP64/encryption/split; 64 MB a file,
4 GB in all; `log_pl0.txt` with a decodable `Seed:` and at least one room file) and unpacks it on a thread into
`mods/biorand.tmp-import/`, renamed into place (the old pack to `biorand.bak-import/` and deleted after). The
legacy BIORAND screen: IMPORT BIORAND PACK instead of GENERATE, no download question. A co-op guest is not
offered the host's seed (`coop_glue.c biorand_from_host`). Since protocol 63 it sends that it cannot generate
(`PoseExt.caps`, [COOP.md](COOP.md) "BioRand"): at the title it stays in the lobby with COPY THE HOST'S SEED and how
to make the pack on a PC, and the host's START GAME refuses with "Ann plays on Android and cannot generate BioRand
packs. ... seed N." until the guest has the pack; in a game already running it leaves with the reason. Player's steps:
[ANDROID.md "BioRand"](ANDROID.md#biorand).

## The CLI (researched 2026-10-26, nightly = BioRand 3.3.2, commit c8df994)

### Release and download

- Release `nightly` of https://github.com/biorand/classic. It is rebuilt from `master` on each push
  and has no version in its tag or name.
- API: `GET https://api.github.com/repos/biorand/classic/releases/tags/nightly`. Each entry of
  `assets[]` has `name`, `size`, `digest` (`"sha256:<hex>"`), `updated_at` and
  `browser_download_url`. The download URL redirects to `objects.githubusercontent.com`. Send a
  `User-Agent` header; unauthenticated calls are limited to 60 per hour per IP.
- `biorand-cli-linux-x64.tar.gz` (7.7 MB) holds `./biorand-cli` (17.6 MB, mode 755), `./LICENSE`
  and `./README.md`.
- `biorand-cli-win-x64.zip` (7.1 MB) holds `biorand-cli.exe`, LICENSE and README.md (the same
  build, by its README).
- The digest was checked: `sha256sum` of the Linux archive equals the API `digest`.

### Runtime

- Native AOT (`PublishAot`), x64 only, self-contained. It needs no .NET runtime, and BioRand's data
  is embedded.
- Linux: it needs only libc and libm, glibc 2.34 or newer (Ubuntu 22.04+, SteamOS 3).
- Windows: x64 Windows 10+ (the UCRT is part of the OS). Not tested here.
- Our 32-bit game can start it: a 32-bit process may start a 64-bit one on a 64-bit OS, both on
  Windows (CreateProcess from WOW64) and on Linux (execve). SDL 3.4's `SDL_CreateProcessWithProperties`
  is built into our vendored SDL (`HAVE_SDL_PROCESS`). It can pipe stdout/stderr, set the
  environment and wait for the exit code.
- Time: 4 s for a full pack with a warm file cache (16 cores). A cold cache reads the 1.8 GB ISO
  first.
- **Peak memory: 6.0 GB RSS** (measured, `ru_maxrss`). See Risks.

### Command line

```
biorand-cli [-s seed] [-i input] [-o output] [-f]      (--help, --version; no subcommands)
```

| arg | meaning |
|---|---|
| `-s <string>` | **The seed string** `R840-XXXX-....`. It carries the game (CVX = 4), the seed number and **every option**. A plain number instead uses the options of the last seed saved in settings.json. |
| `-i <path>` | For CVX, the PS2 ISO (or a folder holding `recvx.iso`). Our `g_config.iso_path`, made absolute. |
| `-o <path>` | The mod folder to create: our `<mods>/biorand`, absolute. |
| `-f` | Replace an existing output. It refuses (exit 2) a non-empty folder that does not look like BioRand output (`RM_*.RDX` plus `SYSTEM.AFS/` or `ADV.AFS/`). |

There are no per-option flags and no JSON option file. **Options travel only inside the seed
string** (`RandoConfig.ToString`). The layout is `layout[]` in `biorand_opts.c`; ctest
`biorand_opts` holds S1's two golden strings.

### settings.json

The CLI also reads and writes `settings.json`. It is shared with BioRand's GUI and lives in
`%APPDATA%\biorand` or `~/.config/biorand`, unless `BIORAND_CONFIG` names a file or folder.
**`generateCvPcMod: true` is required**: without it, a CVX seed writes a PS2 ISO
(`recvx_biorand.iso`) instead of the mod folder. After a run the CLI writes `seedCv` and
`lastSelectedGame` back.

We use a private file so the user's GUI settings stay untouched:
`BIORAND_CONFIG=<save_dir>/biorand/settings.json` with

```json
{ "lastSelectedGame": 3, "generateCvPcMod": true, "disableCustomContent": true }
```

`disableCustomContent` matters because BioRand's custom-data folder is always the default
config dir, whatever `BIORAND_CONFIG` says. Turning it off makes one seed give one pack on every
machine.

### Output and progress

- Everything goes to **stderr**; stdout stays empty. Lines (`CliProgress.cs`, `BiorandCli.cs`):
  - `Info: Game: CVX`, `Info: Mode: CVX PC mod`, `Info: Input: ..`, `Info: Output: ..`,
    `Info: Seed: <string as parsed>`
  - `Progress: <0-100>% <message>`. The percent comes from the message text: 0 Starting,
    2 Clearing output, 5 Generating seed, 8 Reading ISO file, 10 Creating backgrounds,
    20 Randomizing doors, 35 Randomizing items, 40 Changing player character, 65 Randomizing
    enemies, 75 Replacing enemies, 80 Randomizing enemy skins, 85 Randomizing portraits, 88 Writing
    RDT files, 96 Writing PC port mod, 100 Done. Unknown messages count +1, up to 95.
  - `Warning: <text>` (for example "player models were not found; ...").
  - `Error: <text>`, the last line on failure.
- Exit codes: **0** done; **2** usage or user error (no `-o`, ISO not found, output not empty
  without `-f`, a foreign folder, seed version not 8); **3** any other failure (for example "File is
  not a valid UDF ISO").
- Where it writes:
  - scratch in `<temp>/biorand-cli/<guid>/` (`TMPDIR` / `%TEMP%`), deleted afterwards;
  - the pack in `<out>.tmp-<guid>/`, then renamed to `<out>` (an old `<out>` becomes
    `<out>.bak-<guid>` and is deleted).
  
  A killed run leaves these `biorand.tmp-*` / `.bak-*` folders behind in `mods/`.
- Pack (checked): 209 entries, 1.4 GB:
  - `RM_*.RDX` (205 room files, literal-only PRS);
  - `SYSTEM.AFS/10`, `SYSTEM.AFS/11` (player models);
  - `ADV.AFS/2` (title background);
  - `log_pl0.txt`, `graph_pl0.dgml`.
  
  This is the layout `biorand.c` and `adx.c` expect.
- The same seed string gave a byte-identical `log_pl0.txt` on a rerun.
- The log's `Seed:` line is the config *after* CVX forced its fields off. With our forced values
  (`biorand_opts_rules`) it equals the string we passed, and no `Warning:` lines appear.

### Test runs (job dir `biorand-ui/`, deleted afterwards)

| seed | result |
|---|---|
| `-s 12345`, empty settings | exit 0, 4 s, `R840-T1C0-XXHH4HZZZMEZ9H0007JZZZZZZZ5ZZZ...` (the defaults; 4 warnings) |
| that string again | exit 0, 4.0 s, same log |
| doors on, custom ratios and weapons (golden string 2 of ctest `biorand_opts`) | exit 0, 3.9 s; the CLI echoed our string; the log seed is equal |
| error cases | exit 2 / 2 / 2 / 2 / 3 / 2 as listed above |

## The user's decisions (2026-10-26)

1. The CLI comes from the **nightly** release (`biorand-cli-linux-x64.tar.gz` /
   `biorand-cli-win-x64.zip`), not a tagged one.
2. **Co-op** (S5): the host sends its seed string, and the partner can generate the same pack
   from it.
3. **"Randomize Played as"** (S5) picks once per seed.
4. BioRand's licence stays next to the exe as `biorand-cli.LICENSE`. The other extracted files
   (README.md) and the archive are deleted.

## Options (catalogue summary)

These are the groups as the GUI shows them for CVX (`MainWindow.xaml`; `ReCvRandomiser`
forces some of them off).

| group | what our menu does | options |
|---|---|---|
| Seed | shown | the seed number (0..1048575), with a "random seed" action |
| Change Player Character | **dropped**: our "randomize Played as" replaces it. For CVX it is a no-op anyway, since BioRand ships no CVX player models. | Claire/Chris becomes |
| Randomize Cutscenes | hidden: not for CVX | — |
| Randomize Doors | shown | toggle; Number of Segments 1..4; Segment Size 0..7; Prioritise cutscenes; an estimated completion time |
| Randomize Items | shown | toggle; Alternative routes; Segmented placement; Hidden key items; **Custom item pool** box with Gunpowder, Ammo, Health and Ink ratios (0..31), Ammo quantity (0..7), the **Random inventory** box (Weapon 1/2: None, Random, Sidearm, Primary, Powerful) and 12 weapons on/off. Include documents is hidden, because CVX forces it off. |
| Randomize Enemies | shown | toggle; **Random enemy placements** box (save rooms, enemies per room 1..16, rooms with enemies 0..100%); Difficulty 0..3; 6 enemy ratios 0..7 (Bat, Zombie, Hunter, Bandersnatch, Zombie Dog, Tyrant) with a bar |
| Enemy Skins, Randomize Music | hidden: not for CVX | — |
| Randomize NPCs | **dropped**: our cutscene cast covers it; CVX forces it off anyway | — |

In all, 26 shown controls:

- Doors: 1 toggle and 3 options.
- Items: 1 toggle and 13 options. These include 2 box toggles, 4 ratios, 2 enums and the 12-entry
  weapon list.
- Enemies: 1 toggle and 6 options. These include the 6-entry ratio list.
- Seed: 1.

Dependencies:

- Doors on forces Items on, Segmented on and the custom pool on, and greys Alternative routes
  and Segmented.
- The children of a box toggle are greyed while it is off.

**Item distribution** (`UpdateItemPie`): Keys is a fixed 1/8. The other 7/8 split by the four
ratios. The GUI draws a pie with these colours: Keys light blue, Gunpowder grey, Ammo indian red,
Health spring green, Ink black. We draw one horizontal bar with the same slices (as the GUI's
enemy bar).

Not in the seed string (settings.json only): the PS2 door skip, custom content, and RE1-only and
RE2-only tweaks. None are shown.

## Design per sub-step

### S2: secure downloader (done)

Files: `pc/src/net/biorand_dl.c/.h` (the module; its pure parts, the JSON scan and the URL
allowlist, are `static inline` in the header), `pc/src/net/sha256.c/.h` (our own FIPS 180-4
code, nothing borrowed), the ini key in `pc/src/host/config.c`, and `pc/tests/test_biorand_dl.c`.

**API for S3 and S5** (`biorand_dl.h`):

| call | what |
|---|---|
| `biorand_cli_present()` | `<game folder>/biorand-cli[.exe]` is a regular file |
| `biorand_cli_exe()` | that path (S5 runs it), or NULL if `SDL_GetBasePath` fails |
| `biorand_cli_check_update()` | starts the worker: the API only. Ends `BRDL_CURRENT` (installed, and the digest equals the ini's) or `BRDL_NEWER` (another digest, or no CLI). 0 if a job runs already. |
| `biorand_cli_install()` | starts the worker: API, download, verify, extract, install. Ends `BRDL_INSTALLED`. 0 if a job runs. |
| `biorand_cli_cancel()` | the worker kills curl/wget/tar (or leaves the WinHTTP read loop) and ends `BRDL_CANCELLED` |
| `biorand_cli_status(&s)` | any thread, cheap: `s.state`, `s.done` / `s.total` bytes, `s.error` |
| `g_biorand_cli_digest` | ini `biorand_cli_digest`: the installed archive's `sha256:<hex>` |
| `biorand_auto_start()`, `biorand_auto_state(d)` | the automatic update check's own thread (the API only; ARCHITECTURE.md "BioRand update check"): `BRDL_AUTO_ANSWERED` with the nightly's digest, or `BRDL_AUTO_FAILED` (logged only) |
| `g_biorand_check_time`, `g_biorand_skip` | ini `biorand_check_time` (its last answer, Unix seconds), `biorand_skip` (SKIP THIS VERSION's digest) |

**Polling** (each frame of the progress screen):

- `state` is `BRDL_API`, `BRDL_DOWNLOAD`, `BRDL_VERIFY` or `BRDL_EXTRACT` while busy.
- `total` is known from `BRDL_DOWNLOAD` on (the API's `size`); `done` follows the file.
- Any state from `BRDL_INSTALLED` on is final. The next start is accepted a moment later.
- `error` is filled only in `BRDL_ERROR`. The texts are short sentences for the screen, for example
  "GitHub allows 60 requests per hour; try again later", "the download is damaged (its SHA-256
  differs from GitHub's); nothing was installed", "cannot download: install curl or wget".
- The thread is detached: quitting the game does not wait for it. A killed run's `biorand-dl/` is
  deleted by the next run.

**What it does** (one worker thread, no shell anywhere):

1. `<base>` is `SDL_GetBasePath()`, never the current directory. It writes only
   `<base>/biorand-dl/` (temporary) and the two installed files. A left-over `biorand-dl/` is
   deleted first.
2. API: `GET https://api.github.com/repos/biorand/classic/releases/tags/nightly` with
   `User-Agent: recvx-enhanced-port` and `Accept: application/vnd.github+json`, into
   `biorand-dl/release.json` (at most 256 KB).
3. The scan (`brdl_find_asset`) is a small bounded JSON reader (16 levels; every string and length
   is checked). It takes the `assets[]` element whose top-level `name` is the platform's asset, with
   `size` 1..100 MB, `digest` exactly `sha256:` + 64 lower-case hex, and a `browser_download_url`
   that passes the allowlist. A `name` in the nested `uploader` object or in the release text does
   not count. GitHub's error answer (no `assets`, a `message`) becomes the error text; the rate limit
   gets its own sentence.
4. Download into `biorand-dl/<asset>`, at most the API's `size` bytes; then the size must match.
   - Windows: WinHTTP. `winhttp.dll` is a system DLL; the static mingw build imports it like ws2_32.
     Automatic proxy, TLS 1.2/1.3, it follows the redirect to `*.githubusercontent.com` (never https
     to http), timeouts 20 s connect and 60 s receive.
   - Linux: `curl -fsSL --proto =https --proto-redir =https --tlsv1.2 --max-redirs 5 --max-filesize
     <size> --connect-timeout 20 --speed-time 60 --speed-limit 1 -A .. -o <file> -- <url>`. If curl
     cannot be started: `wget -q --https-only --max-redirect=5 --timeout=60 --tries=2 ...`.
     Progress: the file's size every 100 ms; a file past the limit kills the child.
5. SHA-256 of the archive against `digest`. A mismatch deletes the archive and reports it.
6. Extract into `biorand-dl/x/` with the system tar, fixed argv. It runs in `biorand-dl/` with
   relative arguments (S6):
   - Linux: `tar -xzf biorand-cli-linux-x64.tar.gz -C x` (from PATH).
   - Windows: `%SystemRoot%\System32\tar.exe -xf`, else `Sysnative`, else `SysWOW64`. None: "Windows'
     tar.exe was not found (it comes with Windows 10 1803 and later)". It starts with SDL's
     background flag (CREATE_NO_WINDOW), so no console window flashes.
7. Install: `x/LICENSE` becomes `<base>/biorand-cli.LICENSE` (decision 4). Then
   `x/biorand-cli[.exe]`, which must be a regular file and not a link, is renamed over
   `<base>/biorand-cli[.exe]`, with `chmod 0755` on Linux. Then `g_biorand_cli_digest` is set and
   `settings_save_later()` called.
8. `biorand-dl/` is deleted in every case (error, cancel). The delete never follows a link or a
   junction out of the folder.

**Allowlist** (`brdl_url_ok`): `https://` only. The host is exactly `api.github.com`, `github.com` or
`<name>.githubusercontent.com` (lower case, no port, no user part). The path is printable ASCII
without `\` or `"`. Redirect targets are not host-checked (curl and WinHTTP keep them https); the
digest covers the content.

**Test aids:** `RECVX_BIORAND_API_TEST` replaces the API URL; a `file:///` URL there also allows
`file:///` asset URLs (Linux curl only). `RECVX_BIORAND_CLI_DIR_TEST` replaces the game's folder.
Both are ignored by released builds (`RECVX_TEST_OVERRIDES=OFF`, BUILDING.md "CMake options").

**SDL processes, for S5:** `SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN` is set on Windows only. On
POSIX, SDL implements it as a double fork, and such a child cannot be waited for or killed.

**Tests:**

- ctest `biorand_dl`:
  - SHA-256: the FIPS 180-4 vectors, a million `a`, input fed in pieces across block edges.
  - The JSON scan: valid, pretty-printed, keys in another order; the other platform only; the name
    only in nested objects or strings; missing or bad digest, size and URL; every truncation of a
    valid answer; junk; too deep; the rate-limit and not-found answers.
  - The allowlist: 5 good and 22 bad URLs.
- ctest `biorand_dl_install` (Linux; skipped without curl or tar): a made-up archive laid out as the
  nightly (`./biorand-cli` with mode 644, `./LICENSE`, `./README.md`) and a release JSON, over
  `file://`. It checks:
  - check-update says newer; install; one job at a time; progress done = total; mode 0755;
  - exactly `biorand-cli` and `biorand-cli.LICENSE` are left; the digest is stored and saved once;
  - a left-over `biorand-dl/` with a symlink to an outside folder is removed without following it;
  - check-update then says current, and newer for another digest;
  - a wrong digest is refused and the installed CLI stays; a wrong size; the rate-limit answer; a
    missing API file; an http:// API URL; cancel; a fresh install.
- The same test with the step-1 archive (`test_biorand_dl DIR biorand-cli-linux-x64.tar.gz`): all
  passed. The installed `biorand-cli` and the LICENSE are byte-identical to the archive's.
- **Live run (2026-10-26, Linux):** `test_biorand_dl --live <job dir>`.
  - Check-update said newer.
  - The install took 2.0 s, with download progress, 7 719 279 bytes, digest `sha256:8465e828…6bb63a8c`.
  - The folder held only `biorand-cli` (ELF x86-64, 0755) and `biorand-cli.LICENSE`.
  - A second check said current.
  - curl 8.22 was used. This machine has no wget, so the wget fallback is untested.
- The ini key: a recvx.ini with `biorand_cli_digest` keeps it through the game's rewrite (first
  start).
- Windows: `recvx.exe` and `test_biorand_dl.exe` build and link with mingw; `recvx.exe` imports
  `WINHTTP.dll`. **Not run on Windows yet** (no machine or wine here). To check there: WinHTTP
  (proxy, TLS, redirect, the 403 body), tar.exe from the 32-bit process (System32, Sysnative,
  SysWOW64), the zip layout (`biorand-cli.exe` at the root), replacing the exe, Defender scanning
  the new file. Run `test_biorand_dl --live <dir>` there; the offline test needs curl and is Linux
  only.

### S3: title entry, Yes/No dialogs, progress screen (done)

Files: `pc/glue/biorand_menu.c` (the screen, new) and `pc/glue/lobby_glue.c` (the title row and the
hand-off). No decomp change.

**The title row** (`lobby_glue.c`):

- `pc_title_menu_init` adds BIORAND after MULTIPLAYER when `biorand_shown()` (`--dev`). Without
  `--dev` the menu is as before (the layout check and a title screenshot are byte-identical).
- The row is **not** in `ModeCommandId`: the PC struct has 5 entries, and with BATTLE GAME BIORAND
  is the sixth row. `br_title_row` holds its index instead. `CursorFlag[0][5]` is
  `CursorFlag[1][0]` (5 columns), which mode 0 sets to 1.
- `pc_title_mouse` (it runs at the start of `CheckButton`) takes Start/OK on that row: mode 10, then
  `NextMode` 30, as CheckButton does for MULTIPLAYER, and `br_screen = 1`. `pc_lobby` (mode 30) then
  calls `pc_biorand_menu()` instead of the lobby. Its 1 is "back", and the title menu fades in with
  the cursor still on BIORAND. `pc_lobby_close` (the title ends, a soft reset) calls
  `pc_biorand_menu_close()`, which cancels a running download.
- The word is cut from the plate texture as MULTIPLAYER is (`br_letters`: B of BATTLE, I O N of
  OPTION, R of NORMAL, A of GAME, D of LOAD; measured from the texture's alpha, a pixel of margin
  each side as `mp_letters`). `plate_word()` draws either word; `pc_title_word_br()` is the export
  for the screen's heading.
- 6 rows: `title_row_y` = 232 + 27 i (the letters are rows 6..26 of the 33 px plate, so the last ends
  at y 393, above the copyright). `title_row_h` gives the mouse its pitch.

**The screen** (`biorand_menu.c`), drawn as the lobby: the title picture darkened, the BIORAND plate
word at the top, a panel, the font through `pc_ui_text` / `pc_ui_text_w` / `pc_ui_text_wrap` /
`pc_ui_rect`. One state machine, `bm.state`:

| state | what | keys |
|---|---|---|
| `BS_MENU` | the page: heading RANDOMIZER, rows `R_CHECK` "CHECK FOR A NEW BIORAND CLI" and `R_BACK`, a placeholder line and a help strip | Up/Down, OK; cancel or right click: back to the title |
| `BS_ASK` | a Yes/No box over the page; `bm.ask` is `A_DOWNLOAD` (no CLI: No leaves the screen), `A_CHECK`, `A_NEWER`. NO is selected first | Left/Right/Up/Down toggle, OK; cancel or right click: No |
| `BS_WORK` | the downloader's job (`bm.install`: install, else check): the stage line, for an install a bar and "3.4 / 7.4 MB", CANCEL. `biorand_cli_status()` every frame; `work_end()` takes the final state | OK, cancel, a click on CANCEL or right click: `biorand_cli_cancel()` ("Cancelling...") |
| `BS_RESULT` | a message and OK: "The BioRand CLI is installed.", "You have the newest BioRand CLI.", or the module's error (orange, "BIORAND CLI - ERROR") | any of OK/cancel/click: `to_menu()` |

- Entering: `biorand_cli_present()` (cached in `bm.have`, refreshed after each job) decides `BS_MENU`
  or `BS_ASK`/`A_DOWNLOAD`.
- `to_menu()` returns to the page, or leaves the screen when there is still no CLI (No, cancel, or an
  error on the first download).
- After a check, `BRDL_NEWER` asks `A_NEWER`; Yes installs. `BRDL_CANCELLED` goes straight back.
- A job that cannot start (the previous thread is still ending) shows "The last download is still
  ending. Try again in a moment." or the module's error.
- Each kind of box has its own depth (`Z_ROW`, `Z_BOX`, `Z_BAR`, `Z_FILL`, `Z_BTN`). "Smooth
  menus" hashes the depth into a polygon's look, so a dialog never pairs with a row's highlight
  and slides out of it. In-between images checked (`RECVX_INTERP_T=0.5`, every frame of the whole
  keyboard path): only the Yes/No highlight moves between frames, as the lobby's row cursor.
- The progress bar is drawn at half pixels (228.5..244.5). With integer rows, the renderer put the two
  triangles of a long flat opaque quad a row apart (a step in the yellow fill; the lobby's
  translucent rects hide it). Now at most the last row differs.

**For S4:** put the generator into `BS_MENU`. Extend the `R_*` rows (`rows[]`, `help[]`, `row_at`
and the Up/Down wrap use `R_N`), and replace the placeholder line in `draw_page()`. Generation can
reuse `BS_WORK` and `BS_RESULT`: add a job kind next to `bm.install`, and let `draw_work()` show
the CLI's `Progress:` percent and message on the same bar. `choose()` is where a row's OK goes.

**Test aids** (job dir `biorand-ui/s3/`, not in git): `fake.sh` makes a release in a folder for
`RECVX_BIORAND_API_TEST=file://...`, with the step-1 archive:

- `fifo`: the asset is a FIFO fed at `RATE` bytes/s, so the progress screen can be seen;
- `fast`: the archive itself;
- `bad`: a wrong digest;
- `SLOWAPI=1`: the API answer comes 3 s after the request (the busy state).

`scen.sh` runs `--dev` with an empty `RECVX_BIORAND_CLI_DIR_TEST` (`PRE=1`: a dummy CLI in it).
`inputs.sh` is the scripted keyboard (`RECVX_KEYS`), gamepad (`RECVX_VPAD`) and mouse
(`RECVX_MENU_MOUSE`) paths. `states.sh` covers the error, newer, cancel and busy states. `live.sh`
is the real GitHub download.

**Tests (2026-10-26, Linux):**

- Scripted keyboard, gamepad and mouse, the same path each: BIORAND, the download prompt, No (back
  to the title), BIORAND again, Yes, the download at 1.5 MB/s, "installed", OK, the page, CHECK, Yes,
  "newest", OK, back to the title. All three logged install state 5 and check state 6, and left
  exactly `biorand-cli` and `biorand-cli.LICENSE`.
- Other states, by keyboard:
  - a wrong digest: the module's error, then OK goes back to the title;
  - a CLI with another digest: the page at once, the check says newer, Yes installs;
  - CANCEL mid-download: `cancelled`, back to the title;
  - a slow API: the busy box, then "newest".
- Live: the nightly from GitHub through the menu into a test folder: 7 719 279 bytes, digest
  `sha256:8465e828…`, then the check said newest.
- Without `--dev`, the title screenshot is byte-identical to the build before S3.
  `layout_check.sh` (the 919ab09 build against S3, with the ISO): vanilla 156 and enhanced 311
  frames identical.
- ctest: all pass. Both the Linux and the mingw (`recvx.exe`) builds pass.
- Screenshots: job dir `biorand-ui/s3/shots/` (title with and without `--dev`, the prompts, the
  progress, installed, the page, busy, newest, newer, the error, a live download).
- Not run on Windows (as S2).

### S4: the generator pages

S4a (done) is the model below; S4b (done) is the pages. The plan's first ideas follow; S4b changed
two of them: the pages have their own small renderer in `biorand_menu.c` (options_glue.c stays as
it is), and the pages are SEED, DOORS, ITEMS (with the inventory and weapons), ENEMIES and PORT
EXTRAS ("Randomize Played as" and the cutscene cast).

- `pc/src/host/biorand_opts.c` holds the config struct, the **encoder** and the **decoder** of the
  seed string, and the row table. `biorand_options.json` is deleted: the C table is the one source.
- Persist only **one ini key, the seed string** (`biorand_seed`); it holds every option. Decode
  it when the menu opens. A pasted or typed seed string from BioRand's GUI or a friend works the
  same way (the GUI's text box does the same).
- Rendering: reuse `options_glue.c`'s row renderer (label, value, help line, group headings,
  locked rows) by letting it take a row table other than `g_settings`. Add one row kind, the
  **distribution bar**: coloured slices with names, used twice (items, enemies). The doors group
  shows the GUI's completion-time estimate.
- Pages: SEED (seed, random seed, Generate, "Randomize Played as", "Cutscene cast", "Check for a
  new BioRand CLI"), DOORS, ITEMS, INVENTORY & WEAPONS, ENEMIES.
- Fields the menu does not show are written with their forced values (`biorand_opts_rules`).

#### S4a: the option model and the seed-string codec (done)

Files: `pc/src/host/biorand_opts.c/.h` (pure C, no SDL), the ini key in `config.c`, and
`pc/tests/test_biorand_opts.c`. Nothing in the game calls it yet.

**`BioOpts`** holds every field of the seed string as an `int`, in BioRand's names (`RandomDoors`,
`RatioAmmo`, `EnemyRatios[12]`, ...). A decoded string keeps the hidden fields too, so it re-encodes
byte for byte.

**API for S4b and S5** (`biorand_opts.h`):

| call | what |
|---|---|
| `biorand_opts_default(&o)` | `new RandoConfig { Game = 4 }` (what the CLI uses for `-s <number>`) |
| `biorand_opts_rules(&o)` | the forced fields: Version 8, Game 4, variant 0, no player change, NPCs, cutscenes, events, music or documents; weapon slots 12-14 = 1 and enemy slots 6-11 = 7, as the GUI writes them; doors on: items on, segmented, custom pool. `set()` runs it. |
| `biorand_seed_encode(&o, buf, n)` | the 68-character string; -1 if `n` < 69 |
| `biorand_seed_decode(str, &o)` | NULL, or a sentence for the screen (o untouched): empty, not a seed string, "Seed version 7 is not supported: this game reads version 8.", "This seed string is for RE2, not Code: Veronica.", "... has 17 characters; it needs 68.", "... a wrong character at position 23.". Spaces around it and lower case are accepted. |
| `biorand_opt[]`, `biorand_opt_n` | the rows, in menu order: `key` (BioRand's name, `EnabledWeapons[3]` for an entry), `group` (`BOG_SEED/DOORS/ITEMS/ENEMIES`, names in `biorand_groups[]`), `type` (`BO_BOOL`, `BO_RANGE`, `BO_ENUM` with `names`, `BO_RATIO`), `lo`/`hi`/`def`, `flags`, `parent` (key of the box toggle), `label`, `help` (NULL for Weapon 1/2), `low`/`high` (slider ends) |
| `biorand_opt_find(key)` | the row index, or -1 |
| `biorand_opt_get(&o, i)` / `biorand_opt_set(&o, i, v)` | the shown value (Custom item pool is `!ShuffleItems`, `BOF_INVERT`); set clamps, ignores a locked row, then applies the rules |
| `biorand_opt_active(&o, i)` | every parent box is on. 0: the GUI greys the row; S4b greys or hides it. |
| `biorand_opt_locked(&o, i)` | "Randomize Doors sets this." for the `BOF_DOORS` rows (Randomize Items, Allow alternative routes, Segmented placement, Custom item pool) while doors are on; else NULL |
| `biorand_item_dist(&o, s[5])` | Keys, Gunpowder, Ammo, Health, Ink: `name`, `rgb` (the GUI's colours), `pct` (sums to 100; Keys 12.5, or 100 when all four ratios are 0) |
| `biorand_enemy_dist(&o, s[6])` | the CVX enemies with a ratio above 0, `pct` summing to 100; returns their count (0: every ratio is 0) |
| `biorand_doors_estimate(&o, buf, n)` | "4 to 6 hours per scenario", "15 to 30 minutes per scenario", or "" with doors off |
| `g_biorand_seed`, `biorand_opts_load(&o)`, `biorand_opts_save(&o)` | ini `biorand_seed`. Load: decode and apply the rules; an empty key gives the defaults plus the rules, an invalid one the same and a log line. Save: encode, `settings_save_later()`. |

The 42 rows: Seed; Randomize Doors (box), Number of Segments, Segment Size, Prioritise rooms with
cutscenes; Randomize Items (box), Allow alternative routes, Segmented placement, Hidden Key Items,
Custom item pool (box: the 4 ratios, Ammo average quantity, Random inventory (box: Weapon 1, Weapon
2), the 12 weapons); Randomize Enemies (box), Random enemy placements (box: save rooms, enemies per
room, rooms with enemies), Difficulty, the 6 enemy ratios.

- Labels and help texts are BioRand's. The help of the group toggles, the seed, the weapons and the
  enemy ratios is ours (BioRand has none); the enemy ratios end with the GUI's note "Some rooms can
  only contain certain enemies."
- Rooms with enemies is inside the placements box, so it greys with it, as in the GUI (the
  `CheckGroupBox` template greys its whole content; S1's note said otherwise).
- The seed string has **no checksum**: BioRand's reader takes any character, so the decoder's
  checks are the shape (R, version, game, length, the dashes, the alphabet). Values are exactly
  `FromString`'s: GameVariant capped at 1, the unused bits dropped.

**Tests:**

- ctest `biorand_opts`:
  - both golden strings encode from their options and decode back to them; golden 1 with the rules
    gives the CLI's log seed of S1 (`R840-T1C0-T4HH...`);
  - lower case with spaces, and GameVariant capped;
  - every row at lo, hi and its default, with doors off and on: `get` returns it (unless locked) and
    the struct round-trips byte for byte; out-of-range values are clamped; 2000 random option sets
    round-trip; a string of all ones decodes and its re-encoding decodes to the same;
  - the visibility and lock rules;
  - rejected without a crash and with `o` untouched: every truncation of a golden string, 10 bad
    characters at every position, other games and versions, NULL, too long;
  - the distributions sum to 100 (5000 random sets), the all-zero cases, the estimate's four forms;
  - the ini: no key, an invalid key (one log line), golden 2, save.
- **CLI cross-check** (manual, job dir `biorand-ui/s4a/cli_check.sh N SEED`): `test_biorand_opts
  --random N SEED` prints N random option sets; each runs through the real nightly CLI. 5 sets
  (2 with doors on): each exit 0, the CLI echoed our string, `log_pl0.txt`'s seed equals it, no
  `Warning:` lines.
- The ini key: a recvx.ini with `biorand_seed` keeps it through the game's rewrite (first start).
- ctest: all pass. The Linux and mingw builds (`recvx.exe`, `test_biorand_opts.exe`) pass.
  `layout_check.sh` (the 9c219d8 build against S4a, with the ISO): vanilla 156 and enhanced 311
  frames identical.

#### S4b: the generator pages (done)

Files: `pc/glue/biorand_menu.c` (`BS_MENU`), the clipboard read in `pc/src/host/lobby.h` /
`lobby_io.c`, the ini key `biorand_appear` in `config.c` and `biorand_opts.h`. No decomp change.

**The pages** (`bm.page`; `rows[]` rebuilt every frame by `build_rows()`). Row 0 is the page row, as
in ENHANCED SETTINGS: `< ITEMS >`, the page keys (L1/R1 by name, Q/W on the keyboard) and `3/5`.

| page | rows |
|---|---|
| SEED | Seed (a number: left/right step 1; confirm types it); RANDOM SEED; COPY SEED STRING; PASTE SEED STRING; GENERATE (greyed, `K_GEN`); CHECK FOR A NEW BIORAND CLI; BACK. Below: the seed string. |
| DOORS | the 4 `BOG_DOORS` rows; BACK. Below: "ESTIMATED COMPLETION TIME" (`biorand_doors_estimate`), or "Doors are not randomized." |
| ITEMS | the 23 `BOG_ITEMS` rows (it scrolls); BACK. Below: the item distribution bar, or a note (items off, custom pool off). |
| ENEMIES | the 12 `BOG_ENEMIES` rows; BACK. Below: the enemy distribution bar, or a note (enemies off, every ratio None). |
| PORT EXTRAS | Randomize Played as (`g_biorand_appear`); the cutscene cast's rows of the settings table (`cast_random`, and Character models, Assignment, Include imported models as their `shown()` says); BACK. |

- A `K_OPT` row is drawn by its `type`: On/Off, a number, an enum's name, or a slider (`BO_RATIO`,
  and `BO_RANGE` with `low`/`high`): the end names around a small bar, no number (as the GUI). Rows
  are indented by their box depth (the `parent` chain).
- `row_why()` greys a row and makes it read-only: `biorand_opt_locked` ("Randomize Doors sets
  this."), an inactive box ("Needs "Custom item pool" on."), a locked setting, GENERATE. The help
  strip shows the reason in orange before the row's help text; a change is refused with the buzz.
- Each change: `biorand_opt_set`, then `saved()`: `biorand_opts_save` (ini `biorand_seed`), the string
  shown, and a log line `biorand menu: <key> = <v>, seed string <s>`.
- Seed typing: the lobby's field code (`g_lobby_io.text_on`, digits, Backspace, Delete, Home/End,
  Enter, Esc; the gamepad's up/down change the digit at the caret). At most 7 digits; set clamps to
  1048575.
- COPY: `g_lobby_io.clip` and `clip_req`, a message with the string. PASTE: `g_lobby_io.paste_req = 1`;
  the main thread (`lobby_io_frame`) puts `SDL_GetClipboardText()` into `g_lobby_io.paste` (159
  characters) and sets 2; the menu decodes it then. An error is the decoder's sentence (orange); a
  good one replaces the options (rules applied) and says "Pasted: seed N and its options."
- Messages (`say()`) last 4 s or until the selection or the page changes.
- The bars (`dist()`): one stacked bar (on a grey frame so the black slices show, 1 px gaps) and a
  legend of swatches with `name pct%` (the percent rounded), wrapping to a second line. The colours
  are the GUI's (`biorand_item_dist`, `biorand_enemy_dist`).
- Input: up/down rows (wrapping), left/right values (enums wrap, ranges stop at the ends), confirm
  (bool and enum: next; seed: type; actions), L1/R1 or Q/W pages, cancel or right click back to the
  title. Mouse: hover selects; a click on the label confirms, on the value's `<` steps down and
  elsewhere up, on a slider's track sets the value there, on the page row's halves changes the page;
  the wheel moves the selection a row per notch.
- Layout (640x480, the 4:3 part): page row y 70, 10 rows from y 102 at 21 px (more scroll, with the
  ENHANCED SETTINGS triangles), the info area from y 314, the help strip from y 384. Widescreen is
  pillarboxed as the lobby.
- **Smooth menus**: the title's 2D depth is about 131085 * z, clamped at 65534, so every z is below
  0.5 (from 0.5 on all depths are one, and the tags pair anything). Each box kind has its own depth;
  the slices and swatches one per id (item index, enemy row index); a row's arrows, slider track and
  fill one per row index and scroll parity (`ROW_Z`), so while a row stays they pair with its own,
  and a scroll shows them at once in their new place, as the letters. Checked on every frame of the
  keyboard path (`RECVX_INTERP_T` in-between images): only the selection highlight moves (as in the
  lobby), and a slider's fill when its value changes.
- `MAX_ROWS` is 30 (ROW_Z's room; ITEMS has 27).
- **Randomize Played as**: ini `biorand_appear` (0 Off, 1 Same for Both, 2 Per Character, below), written only
  when not 0 (like `biorand_seed`, so a game that never turns it on writes nothing new). It has no settings table row (the --dev screen only), so it is
  read and written by name in `config.c`, as `biorand_seed`. S5 uses it. Since the menu rework it also gives a random
  look in games without BioRand (seeded by the enemy seed) and to a co-op guest ([ACTORS.md](ACTORS.md) "Random look").
- **The new menu** (the default; [MENUS.md](MENUS.md)): BioRand is GAME SETUP's Game Type; its options are the BIORAND
  category's rows (the same `biorand_opt[]` and `biorand_seed`); START GAME generates (and downloads BioRand first) with
  one question, through this screen's dialogs (`biorand_menu.c pc_biorand_flow`, `A_FLOW`).

**Test aids** (job dir `biorand-ui/s4b/`, not committed): `run.sh` (a `--dev` run with a dummy CLI);
`inputs.py` (keyboard, gamepad and mouse runs); `paste.sh`; `expect` (`expect.c` with
`biorand_opts.c`: the string after given sets, or `-d` a pasted string); `cli_check.sh`; `interp.py`
(in-between images); `shots_run.sh` and `shots.py`. New in the game: `RECVX_CLIPBOARD_TEST="text"`
puts text on the clipboard at the start (`lobby_io.c`).

**Tests (2026-10-26, Linux):**

- Scripted keyboard, gamepad and mouse runs (`inputs.py`), each: the seed (typed 12345 then +1; the
  pad's digit editing to 3 then +1; the mouse's `>` twice), doors on with 3 segments, gunpowder 13
  and ammo 18 (the mouse on the tracks), Linear Launcher off at the bottom of ITEMS (scrolled by
  Down x18, the pad's Up wrapping, the mouse wheel x18), Bat None, Randomize Played as on, the cast
  on, back to the title. All three ini `biorand_seed` equal `expect`'s strings, with
  `biorand_appear = 1` and `cast_random = 1`.
- Copy and paste (`paste.sh`): a 9-character clipboard is refused with "The seed string has 9
  characters; it needs 68."; COPY logs the shown string; PASTE takes it back. Golden string 2 in lower
  case with spaces is pasted; the ini holds its decoding with the rules.
- The real nightly CLI (`cli_check.sh`) generated the keyboard run's string (doors on) and the
  pasted one: exit 0, the string echoed and logged in `log_pl0.txt`, no warnings, 205 rooms.
- An ini with `biorand_appear = 1` and `cast_random = 1`: the PORT EXTRAS page shows both on and the
  cast's sub-rows; the ini keeps them.
- 1280x720: the screen fits in the 4:3 part.
- `layout_check.sh` (the 1e7013c build against S4b, with the ISO): vanilla 156 and enhanced 311
  frames identical.
- ctest: all pass. The Linux and mingw (`recvx.exe`) builds pass.
- Screenshots: `scratch/biorand-s4b/` and the job dir's `s4b/shots/` (each page, the bars at default
  and changed ratios, Bat None, locked and greyed rows, the seed being typed, GENERATE refused, the
  paste error, the copied string, pasted strings).

**For S5:**

- GENERATE: `activate()` `case K_GEN` (now a refusal) starts the job, and `row_why()` `case K_GEN`
  (now "Generating comes in a later version.") returns NULL, or why not now (no ISO path, a co-op
  session, `biorand_locked`). Its help text is in `help_text()`.
- The work state: `BS_WORK` with a job kind next to `bm.install` (`work()` starts it, `work_end()`
  takes its final state, `draw_work()` draws the stage line and the bar: add the CLI's `Progress:`
  percent and message). CANCEL already goes through `choose()`; add the CLI's kill there. `BS_RESULT`
  shows the outcome ("Seed N generated", or the CLI's `Error:` line).
- The string to run is `bm.str` (equal to ini `biorand_seed`). "Randomize Played as" is
  `g_biorand_appear`.

### S5: Generate

S5a (done) is the generation and "Randomize Played as"; S5b (done) is co-op (the host sends its seed string, the
partner generates with one click).

#### S5a: GENERATE and "Randomize Played as" (done)

Files: `pc/src/net/biorand_dl.c/.h` (the CLI run, on the downloader's thread), `pc/src/host/biorand.c/.h` (paths,
settings.json, BioRand on), `pc/glue/biorand_menu.c` (the row, the question, the progress, the result),
`pc/src/host/cast.c/.h` (the pick), `pc/glue/biorand_glue.c` (the save word), `pc/glue/coop_glue.c` and
`pc/src/host/settings.c` (the look used), ctests `biorand_dl` and `cast`. No decomp change.

**GENERATE** (`K_GEN` on the SEED page). `row_why` greys it, with the reason in the help strip, when:

- the CLI is not installed ("The BioRand CLI is not installed.");
- `g_config.iso_path` is empty ("The game's disc image is not known.");
- a game runs (`pc_in_game`: "Only at the title menu.");
- we are a co-op guest (`coop_biorand() >= 0`: "Not as a guest in a co-op session."; S5b lifts it for the host's
  seed only);
- the mods folder has less than `BRDL_GEN_FREE_MB` (4 GB) free: "Needs about 4 GB free in the mods folder; it has
  1.2 GB." The free space is looked at when the screen opens, after each job and on GENERATE's OK
  (`biorand_mods_free_mb`: statvfs / GetDiskFreeSpaceExW; the mods folder is created first).

**Why 4 GB, not 1.5:** measured in S5a, the CLI's scratch (`<temp>/biorand-cli/<guid>/`) peaks at **2.4 GB** while the
new pack (1.4 GB) is being written next to it. The old pack's space does not count (the free space already excludes
it), so 3.8 GB must be free. The scratch goes into `mods/biorand-temp/` (below), so one check covers both, and a RAM
`/tmp` (tmpfs) no longer adds 2.4 GB to the 6 GB memory peak.

OK on the row asks (`A_GEN`, No first): "Generate BioRand seed N into mods/biorand? It replaces the pack there.
BioRand may use several GB of memory (about 6 GB) for a short time. Free space: 261.9 GB."

Yes: `biorand_generate(bm.str)` (biorand.c):

1. writes `<save_dir>/biorand/settings.json` (absolute), every run:
   `{ "lastSelectedGame": 3, "generateCvPcMod": true, "disableCustomContent": true }`;
2. makes the ISO path (`g_config.iso_path`) and the mods folder (`RECVX_MODS`, else `mods`) absolute from the
   current directory;
3. calls `biorand_cli_generate(seed, iso, mods, cfg)` (biorand_dl.c): one job at a time with the download
   (the same `busy` flag); 0 when one runs ("The last download is still ending...").

The thread (`gen()`):

- deletes leftovers first: `mods/biorand.tmp-*`, `mods/biorand.bak-*` (the CLI's, from a killed run) and
  `mods/biorand-temp/` (ours). `rm_tree` never follows a link. Nothing else in mods is touched.
- runs `[cli, -s, <string>, -i, <abs iso>, -o, <abs mods>/biorand, -f]` with `SDL_CreateProcessWithProperties`:
  no shell, stdout piped (`SDL_PROCESS_STDIO_APP`) with stderr into it, stdin null. The environment is ours plus
  `BIORAND_CONFIG=<cfg>` and `TMPDIR`, `TMP`, `TEMP` = `mods/biorand-temp` (.NET's `Path.GetTempPath`: TMPDIR on
  Linux, TMP/TEMP on Windows). SDL's background flag only on Windows (CREATE_NO_WINDOW); on POSIX it double-forks.
- reads the pipe (non-blocking on both systems) into lines: `brdl_line()` (biorand_dl.h, inline, ctest
  `biorand_dl`) gives `'P'` "Progress: N% text" (percent and message for the bar), `'E'` "Error: text" and `'W'`
  "Warning: text" (the last of each kept), 0 the rest (Info: lines, logged).
- exit code: `SDL_WaitProcess`. **Windows:** SDL reports 0 for every background process, so `exit_code()` asks the
  system (`OpenProcess` by the pid while SDL's handle keeps the process object, `GetExitCodeProcess`). S2's `run()`
  (curl, wget, tar) uses it too: on Windows it got 0 for a failed tar before.
- the result: 0 `BRDL_GENERATED`; 2 the CLI's `Error:` line ("CVX ISO not found at '...'. Use -i to point at
  recvx.iso."); 3 "BioRand failed: <Error line>" ("File is not a valid UDF ISO"); an error mentioning the seed version
  gets " Update the game or use an older BioRand CLI." (risk 2); other codes "BioRand ended with exit code N".
- **CANCEL** (`choose()` in `BS_WORK` -> `biorand_cli_cancel`): the thread kills the CLI (`SDL_KillProcess`, forced),
  waits for it, and deletes the leftovers as above; `BRDL_CANCELLED`. A soft reset (`pc_biorand_menu_close`) cancels
  too. Quitting the game does not wait (the thread is detached): the CLI then runs to its end on its own
  (ponytail: no kill at exit; the next run deletes its leftovers).

New states: `BRDL_GENERATE` (busy, before `BRDL_INSTALLED`; the numbers of the later states moved by one) and
`BRDL_GENERATED` (final, last). `BrdlStatus` has `pct`, `msg` and `warn` (a spinlock guards the strings).

The screen: `BS_WORK` with `bm.gen` draws "BIORAND - GENERATING SEED N", the message (a "[P1] " prefix cut), the bar
and the percent, CANCEL. The end (`gen_end`) always rescans (`biorand_scan`); success: "BioRand seed N is ready. Choose START to play
it." (plus " Warning: ..." if a Warning: came; nothing is turned on, see below); an error: "BIORAND - ERROR" and the text; cancelled: back to the page with
"Generating cancelled.". Going straight to NEW GAME was left out: OK goes back to the page, cancel to the title.
The save-seed warning (`pc_biorand_save_differs`) is unchanged: it compares the save's words with the rescanned pack.

Test aid: `RECVX_BIORAND_ISO_TEST=<path>` gives the CLI another image (the game itself needs the real one).

**"Randomize Played as"** (`g_biorand_appear`):

- The value (the row "Randomize Character Model", since S9 on EXTRA OPTIONS' RANDOMIZER page: Off / Same for Both / Per Character): **Same for
  Both** (1) one look for the whole game, whoever is played (as before); **Per Character** (2) one look for Claire,
  another for Chris and a third for Steve's section of Claire's part, all three different (Wesker, played only in
  the Battle Game, takes Chris's). Claire's is the one look Same for Both gives for that seed.
- The pick: `cast_appear_pick(seed, all, imports, off, c)` (cast.c, pure; c 0 Claire, 1 Chris, 2 Steve): a hash of BioRand's seed number indexes
  the pool its Model Selection chooses ("S10"; default All Models: the cutscene cast's "All models" pool with Steve's
  and Wesker's player files, humanoid catalogue looks, never Claire's or Chris's own looks; the zombies one entry, then
  `cast_zombie_look(seed, 0, 7)` picks the zombie). Imports count only with its own Include Imported Models
  (`g_biorand_appear_imports`; until S10 the cast's). The result is a "You appear as"
  chr (player file n: 1 + n; catalogue i: `appear_canon(6 + i)`; import k: `COOP_CHR_IMPORT + k`). Chris's and
  Steve's: the same hash with the character added, then the next entry not taken by an earlier character.
- When: `pc_quick_start` (a new game, coop_glue.c) calls `pc_biorand_appear_new()` after `pc_biorand_stamp()`. It
  picks when "Randomize Played as" is on, BioRand is active, the pack's seed is known and we are not a co-op guest.
  Seed 123456 gives "Zombie: base staff 3", 654321 "Wesker"; per character 123456 gives Claire "Zombie: Base Staff 3",
  Chris "Alfred Ashford", Steve "Alexia (First Form)".
- **Storage: save word `sys->itm[290]` (`BR_APPEAR`)** = `0x41000000 | chr` ('A'), else 0. It is next to BioRand's
  words 288/289 in the unused part of the item region (coop_glue.c's map updated: 290 BioRand's pick, 291..319
  unused). The new game writes it (0 when nothing was picked). It is part of the save region, so every save of that
  game holds it, and **loading a save restores it** (the region is loaded whole; checked: the save file holds
  0x4100003B at the word after BioRand's 0x4201E240). recvx.ini's `coop_char` (the user's choice) is never written.
  Per Character: **`sys->itm[291]` (`BR_APPEAR2`)** = `0x41000000 | Steve's chr << 12 | Chris's chr` (chrs < 4096),
  else 0; 290 holds Claire's. So a game keeps what it was started with whatever the setting says later, and a save of
  a version with one look (no 291) keeps one look for all, as it was. An older build reads 290 alone: Claire's look
  for everyone.
- Use: `pc_biorand_appear(ply)` returns the chr of character ply (-1: the one played now; 291 when set, else 290) while in game, BioRand is active, we are not a co-op guest and the word
  is set (an import no longer listed: -1). coop_glue.c `look_of(c)` takes it before `g_coop.chr`: `my_chr()` for the
  character played (our look, the cutscene doubles, the voice, what the partner is sent; it follows a story switch),
  and the cutscene cast for Claire or Chris when they are not played ([ACTORS.md](ACTORS.md) "Cutscene cast"); so does the `appear_on` test. The F1 "You appear as" row shows it;
  choosing a look there drops this game's pick (`pc_biorand_appear_drop`) and becomes the user's choice as before.
- Co-op: the host's pick is its look, and the partner sees it (as any "You appear as"). A guest's own choice stays
  its own: a guest neither picks nor reads the word (it runs on the host's state, words and all). Ponytail: a guest's
  own saves taken in a session may carry the host's word; it applies only if such a save is later loaded solo.

**Tests (2026-10-26, Linux; job dir `biorand-ui/s5a/`, not committed):**

- `scen.sh gen` (keyboard: the title's BIORAND, Down x5 to GENERATE, OK, Yes) with the real nightly CLI into a test
  folder (`RECVX_MODS`, `RECVX_BIORAND_CLI_DIR_TEST`): the bar went 10, 35, 88, 96 %, then "BioRand seed 123456
  generated". 205 room files; `log_pl0.txt`'s `Seed:` line equals the menu's string; ini `biorand = 1`;
  settings.json as above (the CLI added its fields, `seedCv` the string); nothing but `biorand/` left in mods.
- `scen.sh cancel`: CANCEL at 35 %: `biorand.tmp-<guid>` deleted, `biorand-temp/` gone, no CLI process left, the
  page says "Generating cancelled.", BioRand stays off.
- `scen.sh badiso` (`RECVX_BIORAND_ISO_TEST`): a missing file: exit 2, the result shows the CLI's "CVX ISO not found
  at ..."; a 3 MB file of zeros: exit 3, "BioRand failed: File is not a valid UDF ISO".
- NEW GAME after generating (`played.sh`, item trace): BioRand on, the pack's files served, and the inventory after
  0/0's entry is the pack's (seed 123456: Linear Launcher 5, Combat Knife, Lighter, Magnum 6, Magnum Bullets 4, Red
  Herb, Ink Ribbon, as its log's "Randomizing Inventory 0"; seed 654321 its own list).
- "Randomize Played as": seed 123456 twice gave chr 59 "Zombie: base staff 3" both times; seed 654321 (a second
  pack) "Wesker"; off: Claire. `look.sh` shows the three in 0/2. ini `coop_char` stayed 0.
- ctest `biorand_dl`: `brdl_line` (progress, bounds, error, warning, other lines); ctest `cast`: the pick is
  deterministic, a listed look, never Claire's or Chris's, 40 looks over 2000 seeds, the two seeds differ.
- `layout_check.sh` (the 5ef0ae6 build against S5a, with the ISO): see STATUS. ctest: all pass. Linux and mingw
  (`recvx.exe`, `test_biorand_dl.exe`) build.
- Screenshots: job dir `biorand-ui/s5a/shots/` (the question, the progress at 10/35/88/96 %, generated, the page,
  cancel, both errors, the three looks).
- Not tested: the 4 GB refusal (no small disk here; the reason text is in `row_why`), Windows (as S2), the in-game
  load of the save (the load screen did not take the scripted keys; the word in the save file was checked instead).

#### S5b: co-op, the host's seed (done)

Files: `pc/src/net/coop_proto.c/.h` (`EV_BRSEED`, protocol 30), `pc/glue/coop_glue.c` (send, receive, the offer and
the hold), `pc/glue/biorand_menu.c` (the host's seed: `bm.host`), `pc/glue/lobby_glue.c` (opening the screen),
`pc/src/host/biorand.c/.h` (`biorand_seed_string`), ctest `coop`, docs/COOP.md ("BioRand", "Protocol 30",
"Events"). No decomp change.

**Transport: one reliable event, protocol 30.** `EV_BRSEED` (host only, 80-byte payload): `str[68]`, the pack's
whole seed string, and `dig[12]`, the first 12 hex digits of the host's CLI archive's SHA-256 (ini
`biorand_cli_digest`; 48 bits are plenty to tell two builds apart). All zeros mean unknown. The pose and `PoseExt`
are unchanged (nothing per frame).

- The string is the pack's own: `biorand_scan` keeps `log_pl0.txt`'s `Seed:` value when it is 68 characters and
  `biorand_seed_decode` reads it (`biorand_seed_string()`, "" otherwise). Not the menu's ini string, which may
  differ from the pack (BioRand's GUI, an edit after generating).
- The host: `brseed_sync()` (from `enemy_sync`, as `EV_EOPTS`) queues it while `biorand_active()`, to each new
  partner session and whenever the string or the digest changes. It goes out in the same frame as the
  extension's `br`; a datagram's events are applied before its extension, so the guest has it first.
- Checked on receipt: `coop_check_event` (from the host only; each byte in BioRand's alphabet or `-`, upper
  case, `R` at 0, dashes at 4 and 9; the digest lower-case hex; or all zero), then `apply_event` decodes the
  string with `biorand_seed_decode` (length, version 8, game, alphabet); one it cannot read counts as unknown.
- A build of protocol 29 is refused at the first datagram, both ways: "127.0.0.1:47617 runs co-op protocol 30,
  we 29" (the existing version check).

**The guest** (`biorand_from_host`, every extension): while the host's `br` is 1 and our pack id differs:

1. no seed string yet: wait up to 2 s for `EV_BRSEED` (`br_wait`), then leave as before;
2. a seed string, `--dev` (`biorand_shown`), not in a game: at the title, `br_offer = BR_ASK`; while starting up
   or in the attract demo, wait for the title;
3. otherwise (in a game, no string, without `--dev`, or `BR_DONE`): leave with the old messages.

`BR_ASK` and `BR_GEN` **hold the join**: the guest asks for no game state (`PF_WANT_BLOB` off) and drops a state
that comes meanwhile (`pop_pending = 0`); afterwards it is at the title with `need_blob` and asks again, so it
loads the host's current state, not one from before the generation. The host may start its game meanwhile.

**The screen.** `pc_lobby` (the lobby, mode 30) and `pc_title_mouse` (the title menu at level 0: an F3 join,
`--coop-join`) open the BIORAND screen while `coop_biorand_offer()` returns the host's string. From the lobby,
leaving it returns to the lobby (`pc_lobby` returns 0 while `lb.open`); from the title menu, to the title menu.
On open, `bm.host` = 1, `bm.str` = the host's string as it came, `bm.o` its decode (for the seed number); recvx.ini's
`biorand_seed` is neither read into it nor written. Then:

| step | shown | Yes | No / cancel |
|---|---|---|---|
| `A_HOST` | "The host plays BioRand seed N. Generate it now into mods/biorand? It replaces the pack there. BioRand may use several GB of memory (about 6 GB) for a short time. Free space: X GB." | `host_next()` | leave |
| `A_DOWNLOAD` (no CLI) | S3's download question | install (S3's progress), then `host_next()` | leave |
| `A_DIGEST` (once; the host's digest known and not ours) | "Your BioRand CLI is not the host's build, so your pack may differ from the host's. Download the newest BioRand CLI first? (The host should have the newest too.) No generates with yours." | install the newest, then `host_next()` | `host_next()`: generate with ours |
| GENERATE's checks (`row_why`, the "co-op guest" refusal lifted for `bm.host` only) | the reason as an error (ISO unknown, < 4 GB free) | | OK leaves |
| `BS_WORK` | S5a's generation progress | | CANCEL: leave |

- `gen_start` tells coop `coop_biorand_reply(1)` (`BR_GEN`); success or cancel leaves the screen at once (no OK);
  an error shows S5a's error box, OK leaves. Our own BioRand setting stays as it was (the session follows the
  host's anyway).
- Leaving (`pc_biorand_menu_close`) replies 2 (generated: `BR_DONE`, the pack compared again; the same id joins,
  another one leaves with "The host plays BioRand seed N with other options or another BioRand version; generate
  the same ...") or 0 (`BR_DONE` at once: the next extension leaves with the old message).
- The screen also leaves when the offer goes (the session ended, the host turned BioRand off, the pack matches).

**Keeping the session** (decided: keepalive, no reconnect): the CLI and the download run on the downloader's
thread, and the game's frame loop goes on at the title, so `coop_frame` sends the usual poses every frame on
both sides. Nothing times out (3 s "not responding", 15 s lost). A reconnect would need the join address again
and a new session id; staying is simpler. Ceiling: a machine that swaps for more than 15 s under the CLI's 6 GB
(risk 1) loses the session; the pack is then there for the next join.

**The host's lobby** shows the guest's note (`PoseExt.note`, under its model): "BioRand: asked to generate" while
asked (and downloading), "BioRand: generating..." while the CLI runs (coop_glue.c fills it from `br_offer`).

**Tests (2026-10-26, Linux; job dir `biorand-ui/s5b/`, not committed).** `co.sh` runs a host (pack A, seed 123456,
id ed803757, BioRand on, `--coop-host`) and a guest (`--coop-join`, or the lobby), both `--dev`, ports 476xx
(rerun them with `--coop-conn direct` or a local `recvx-server`: the default co-op server is the public one);
`scen.sh` has the cases; the host teleports into 0/6 so it gets control.

- `nopack` (no pack): the prompt, YES, the real nightly CLI generates seed 123456 (id ed803757 = the host's),
  "compared again", "joined the host's game (stage 0 room 6)", the pack's files served (RM_0060, SYSTEM.AFS/10),
  then the follow to 4/4 with RM_4040 from the pack.
- `packb` (pack B, seed 654321, id 7281350a): the same; pack A replaced B, joined.
- `nocli` (no CLI, a fake release over `file://` at 3 MB/s): YES, the download question, YES, the download, then
  the generation without another question, joined.
- `no`: NO: "session ended: The host plays BioRand seed 123456; generate the same seed (or ask ...)", the host
  "partner left: its BioRand pack is not ours"; nothing written to mods.
- `digest` (the guest's ini digest is another): YES, the warning, NO: generated with its CLI, joined. `digesty`:
  YES on the warning: the fake newest CLI installed (ini digest now the nightly's), generated, joined.
- `differs` (the host's `log_pl0.txt` changed: id 44c8afab): generated, compared, left with "... with other
  options or another BioRand version ...".
- `oldguest` / `oldhost` (the S5a build, protocol 29, on either side): refused, "runs co-op protocol 30, we 29"
  (and the reverse); no BioRand screen.
- `lobby`: both in the lobby (address typed, JOIN), no CLI: the screen over the lobby, download, generation, back
  in the lobby connected; the host's lobby showed "BioRand: asked to generate", then "BioRand: generating...";
  the host started the game, the guest joined from the lobby. `lobbyno`, `lobbydiff`: the lobby's status line
  shows the two messages.
- ctest `coop`: `EV_BRSEED` from the host passes, from the guest refused; a bad letter, lower case, short, no `R`,
  dashes, an upper-case or short digest refused; an unknown string or digest (zeros) passes.
- `layout_check.sh` (the S5a build against S5b, with the ISO): vanilla 156 and enhanced 311 frames identical.
  ctest: all pass. Linux and mingw (`recvx.exe`) build.
- Screenshots: job dir `biorand-ui/s5b/shots/` (the prompt, the download question and progress, the generation,
  back in the lobby, the host's lobby notes, both in game, the digest warning, the NO and still-differs
  messages, `sheet.png`). The generated packs and the frame dumps are deleted.
- Not tested: Windows (as S2), a machine that swaps during the generation.
- "Randomize Played as" in co-op stays as S5a has it (the host's pick is its own look).

### S6: review, `--dev` gating, docs, tests (done)

The player-facing usage is in docs/modding/README.md "Randomizer (BioRand)". USER_GUIDE.md and the
CHANGELOG are untouched: BioRand is held back.

**Review of the whole branch (`git diff main...biorand-ui`).** Fixed:

- **tar.exe and the game folder's name** (`extract`): tar now runs with its working folder set to
  `biorand-dl/` (`SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING`), with the relative, ASCII-only
  arguments `-xf biorand-cli-win-x64.zip -C x`. Windows' bsdtar reads its command line in the ANSI code page. A
  game folder with other characters, such as `C:\Spiele\Ünïcode` on a system with another code page,
  would not have reached it intact. A long path is shorter this way too.
- **Defender and a fresh exe** (`move_file`): installing `biorand-cli.exe` and the LICENSE retries a
  failed rename for up to 5 s on Windows (20 x 250 ms, stopped by CANCEL). A virus scanner may still
  hold the file that tar has just written.
- **The exit code by PID** (`exit_code`): when Windows cannot give it (OpenProcess or
  GetExitCodeProcess fails), it is now -4 with a log line. Before, SDL's 0 for background processes
  stood, so a failure counted as success.
- **A data race** (`biorand_cli_exe`): the path was rewritten into a static buffer on each call, from both the UI
  thread and the worker. It is now set once (the screen's first look, before any job), and the worker
  only reads it.
- **Main's behaviour kept** (coop_glue.c `appear_on`, single player): the S5a change tested `my_chr()`
  instead of `g_coop.chr`. With "As played (cutscene)" and a `ply_id` outside 0..3 that is 0, so
  `self_frame` would have stopped. It is now `g_coop.chr || pc_biorand_appear() > 0`, which is main's
  test plus BioRand's pick.
- Test: ctest `biorand_dl_install` now installs into a game folder named `My Game ü` (a space and a
  non-ASCII letter). tar runs in it.

Checked and left as they are:

- **WinHTTP**:
  - the automatic proxy (8.1+, else the default);
  - TLS 1.2 and 1.3, falling back to 1.2;
  - redirects (never https to http);
  - the API's error body is read for its message, and other HTTP errors are refused;
  - the size is capped while reading;
  - every handle is closed on every path.
  
  CANCEL waits for the current read at most (the 60 s receive timeout).
- **tar.exe from the 32-bit game**: System32 is redirected to SysWOW64, which also holds a
  tar.exe; Sysnative is the 64-bit one. `GetPathInfo` and `CreateProcess` see the same redirection.
- **Spaces and backslashes in argv**:
  - SDL's `join_arguments` quotes an argument with spaces, and doubles the backslashes before a
    quote or before the closing quote. The ISO path `...\SLUS-20184 ROM.iso`, the output and
    `BIORAND_CONFIG` reach the CLI intact (.NET splits the wide command line by the same rules).
  - Mixed separators (`C:\Games\recvx\mods/biorand`) are fine for .NET and for SDL's file
    functions.
  - The game's own paths are UTF-8 (`pc_utf8_argv`, SDL), and SDL converts them to UTF-16 for
    every Windows call and for the environment block.
- **Long paths**: our buffers hold 1024 or more characters. The game has no `longPathAware` manifest,
  so on Windows the whole game, not only BioRand, needs its folder below MAX_PATH. The deepest
  BioRand path is `mods\biorand\SYSTEM.AFS\10`. The CLI (.NET) handles long paths itself.
- **Threads**:
  - one job at a time (`busy`, compare-and-swap);
  - the job's strings are copied before the thread starts;
  - `st_msg`, `st_warn` and the CLI's `Error:` line are under the spinlock;
  - the paste request is handed over between the game and the main thread with acquire/release;
  - a soft reset cancels the job;
  - quitting the game leaves the CLI running (documented in S5a).
- **Leaks**:
  - every `SDL_Process`, environment, property set, glob list, loaded file and IO stream is freed
    on every return;
  - `biorand-dl/` is deleted after every job;
  - the CLI's leftovers are deleted before and after each run.

**`--dev` gating (checked 2026-10-26, Linux).** Without `--dev`:

- **No BIORAND title row.** `pc_title_menu_init` adds it only with `biorand_shown()`. The main
  build and the S6 build ran the same keys: the title, then MULTIPLAYER (the lobby). All 64 dumps
  (frames 100..400 and their in-between images) are byte-identical. The ini held every BioRand key,
  the CLI folder held a CLI, and the mods folder held a pack. Screenshot: job dir
  `biorand-ui/s6/nodev_title_lobby.png`.
- **No BioRand settings.**
  - The settings table's BioRand row has `.shown = biorand_shown`.
  - The new keys (`biorand_seed`, `biorand_appear`, `biorand_cli_digest`) have no rows. They are
    read and kept, and written only once the `--dev` screen has set them. In the run above they came
    back unchanged.
  - NEW GAME's BIORAND row exists only with a pack (`CursorMax[1]`, `biorand_pack()`), and
    `biorand_scan` finds none without `--dev`.
  - `biorand_scan` reads no pack, so `biorand_active()` is 0, and so are Randomize Played as and
    `EV_BRSEED`.
- **No co-op offer.** `biorand_from_host` offers only with `biorand_shown()`. A host (`--dev`, pack
  seed 123457) and a guest without `--dev` ran together. The guest left with the old message ("The
  host plays BioRand seed 123457; generate the same seed ...") and the host logged "partner left:
  its BioRand pack is not ours". No BIORAND screen opened, and nothing was written to the guest's
  mods.
- **No network access.**
  - The only callers of `biorand_cli_check_update`, `biorand_cli_install` and `biorand_generate` are
    the BIORAND screen's (`work`, `gen_start`). That screen is reached only from the title row or the
    co-op offer, and both are gated.
  - On Linux, BioRand's network is curl or wget, both child processes. In the run above, shims of
    curl, wget, tar and the CLI recorded no start.
  - The game's own update check is unrelated (`RECVX_UPDATE_CHECK`).
- **Protocol 30** applies with or without `--dev`. Co-op with a build of protocol 29 is refused, as
  with every protocol bump.

**End to end (2026-10-26, Linux, headless; job dir `biorand-ui/s6/`: `e2e.sh`, `co.sh`, `gate.sh`):**

1. `e2e.sh menu`, `--dev`, an empty CLI folder (`RECVX_BIORAND_CLI_DIR_TEST`) and the real GitHub
   API:
   - the title's BIORAND opened the download question; YES downloaded 7 719 279 bytes
     (`sha256:8465e828…`). The folder held only `biorand-cli` (ELF x86-64, 0755) and
     `biorand-cli.LICENSE`;
   - the page: DOORS, Randomize Doors on; SEED, Seed +1 (123456 to 123457);
   - GENERATE, YES: exit 0, 205 room files, and `log_pl0.txt`'s `Seed:` equals the menu's string
     `R840-1KR3-V4HH…` (the `expect` tool gives the same for Seed=123457 with doors on). Then
     "BioRand on", and ini `biorand = 1`, `biorand_seed` and `biorand_cli_digest` were set.
2. `e2e.sh newgame`: NEW GAME with that pack. The inventory after 0/0's entry was Handgun 18,
   M-100P 0, Combat Knife, Lighter, Handgun Bullets 21, F. Aid Spray, Ink Ribbon 2. That is the log's
   "Randomizing Inventory 0" (HandgunGlock17 x18, M1P x0, CombatKnife, Lighter, HandgunBullets x21,
   FAidSpray, InkRibbon x2).
3. `co.sh coop`: that pack's host and a guest with no pack (the downloaded CLI). The guest got
   `EV_BRSEED` and the offer, and YES generated the same pack (id b4f4e7a3 on both). It then logged
   "compared again", "joined the host's game (stage 0 room 6)".
4. The packs and frame dumps were deleted afterwards.

ctest: all pass. The Linux and mingw builds pass (`recvx.exe`, `test_biorand_dl.exe`).
`layout_check.sh` (a main build, 8d0dc30, against S6, with the ISO): vanilla 156 and enhanced 311
frames identical.

**Merge with main:** main was still 8d0dc30, the branch's base, so there was nothing to merge.

### S7: START, BioRand per game, the disk warning, EXTRA (2026-10-28)

The user's requests: NEW GAME always starts the original game; a **START** on the BIORAND screen asks for the
difficulty and starts a BioRand game; no free-space text, a warning only when space is short; BIORAND moves into a
new title menu entry **EXTRA** (with BATTLE GAME and IMPORT). This replaces parts of S3 (the title row), S4b (NEW
GAME's BIORAND row) and S5a (GENERATE turning BioRand on, the free space in its question).

**BioRand is a state of the game, not a setting** (`biorand.c`: `br.game`, `biorand_game()`):

| what | the game's state |
|---|---|
| each title menu (`pc_title_menu_init`) | off: NEW GAME and BATTLE GAME are plain games, whatever the pack or ini |
| START (BIORAND screen) | on, then the new game as the lobby's (`pc_biorand_menu` returns 2; `pc_lobby` passes it to `Adv_BioCvTitle` mode 30's case 2: `TitleCall` 2, `sys->gm_mode` the difficulty) |
| loading a save (load screen, the lobby's START from a save: `pc_biorand_save_differs`) | the save's words: a plain save off, a save of the pack there on. A BioRand save whose pack is not there asks (load screen message 12, the lobby's line): "Save: BioRand seed N." / "Generated game: seed M." (or "different options", "No BioRand game is generated.") / "Items and doors will differ. Load anyway?" (no pack: "Load it without BioRand?"). Loaded anyway (`pc_biorand_save_accept`): the pack there, or off without one; the words are rewritten. |
| the co-op host's lobby START THE GAME (new game) | the lobby rule **BIORAND** (ini `biorand`, `biorand_setting()`) |
| a co-op guest | the host's choice (`coop_biorand()`), as before |

- `biorand_active()` (the loader, the save words, "Randomize Played as", the start kit) returns the game's state.
- `biorand_next()` is what co-op sends and the lobby shows: in a game `biorand_active()`; at the title the game about
  to start (START's or a loaded save's state, else the host's lobby rule). It replaced `biorand_active()` in the
  extension's `br`, `EV_BRSEED`'s sending, the quick-start rule and the lobby's QUICK START row, so the S5b offer
  still comes in the lobby before the game.
- The GAMEPLAY row "BioRand" is gone; ini `biorand` is only the lobby rule (ctest `settings` lists it). The
  difficulty screen is the game's again (`pc_newgame_plates` returns 0, `CursorMax[1]` stays 3). `biorand_enable`
  is gone: GENERATE no longer turns anything on; its result says "Choose START to play it."

**START** (`K_START`, SEED page after GENERATE, `biorand_menu.c`): greyed without a pack ("Generate a BioRand game
first.") or as a co-op guest. With "Difficulty select" (`pc_difficulty_select()`) it opens `BS_PICK`: the shared box
with four answers, NORMAL, EASY, VERY EASY, CANCEL (`options_glue.c pc_ui_dialog_btns` / `_hit`: n answers spread on
the answer row, smaller when they do not fit). Its heading is the pack's seed; when the pack's seed string
(`biorand_seed_string()`) is not the menu's, it adds "Your option changes are not generated yet: this plays the
generated game. GENERATE first to play them." Decided: a pack is enough (it need not match the options shown),
with that note. Left/right (up/down too) choose, confirm or a click starts, cancel or a right click closes. Without
"Difficulty select" START starts on Normal at once.

**Free space** (`biorand_menu.c`): the question and the help no longer mention it. On GENERATE's OK (and the co-op
guest's `host_next`) the mods folder's free space is looked at: below `BRDL_GEN_FREE_MB` (4 GB) an error box "Not
enough disk space to generate. BioRand needs about 4 GB free in the mods folder while it runs; X GB are free.";
below `GEN_WARN_MB` (5 GB) a Yes/No warning (`A_DISK`, after GENERATE's own question) "Disk space is low: X GB free
in the mods folder. BioRand needs about 4 GB while it runs. Generate anyway?"; unknown (-1): nothing. Test aid:
`RECVX_BIORAND_FREE_MB_TEST=<MB>` (`biorand_mods_free_mb`).

**EXTRA** (`lobby_glue.c`): the title menu is LOAD GAME, NEW GAME, OPTION, EXTRA, MULTIPLAYER, EXIT (since
2026-11-03; six rows 26 px apart from y 234, drawn 7/8 high, to stay above the copyright; EXIT, ModeCommandId 6, asks
"Quit the game?" in RETURN TO TITLE's box as mode 30, `qt_screen`, and YES closes the game as the window's close
button does: `host.c host_quit`). EXTRA
(ModeCommandId 5, which CheckButton ignores) opens a submenu in level 0 itself, laid out as the difficulty screen
(the word EXTRA where MODE SELECT is, rows at 304 + 32 i): BIORAND (`--dev`), BATTLE GAME (`ExtraFlag`: a cleared
game or the setting), IMPORT (`--dev`, docs/IMPORT_OUTBREAK.md "IMPORT screen"). With none of them there is no
EXTRA row. `pc_title_mouse` runs the submenu before CheckButton reads the pad (its own cursor: CheckButton moves
`Cursor[0]` off row 0 while there is no save) and takes the keys it used; the switch fades the menu out and in
(mode 10, then 8). BATTLE GAME does what CheckButton's ModeCommandId 3 does; back from it the title opens in EXTRA
on its row. BIORAND and IMPORT open mode 30 (`br_screen`, `im_screen`); their back returns to EXTRA. The words
EXTRA and IMPORT are cut from the plate texture as MULTIPLAYER (EXTRA from the unused EXTREAM plate at v 384).

**Tests (2026-10-28, Linux; job dir `extramenu/`, not committed):**

- `scen2.sh start`: EXTRA > BIORAND > START > NORMAL with seed 123456's pack: "this game plays BioRand", the start
  inventory Linear Launcher 5, Combat Knife, Lighter, Magnum 6, Magnum Bullets 4, Red Herb, Ink Ribbon (the log's
  "Randomizing Inventory 0"). `scen.sh gen` before EXTRA: GENERATE with the real nightly CLI (205 rooms), then START.
- `scen2.sh newgame`: NEW GAME with the pack and ini `biorand = 1`: the original inventory, no pack file served.
- `scen2.sh nodiff`: "Difficulty select" off: START begins at once (Normal), BioRand.
- `scen2.sh saveload` / `load`: a BioRand game saved (`RECVX_TEST_SAVE`), back to the title (off), LOAD GAME: "this
  game plays BioRand" and the pack's RM_0000 served. Without the pack the load screen asks "Save: BioRand seed
  123456. No BioRand game is generated. Load it without BioRand?". (The test aid's save has a save count of 0, which
  the load screen lists as NO DATA: `patchsave.py` sets 1.)
- `co.sh co_on` / `co_off` (ports 47711/47712): the host's lobby rule BIORAND on: its lobby new game plays BioRand,
  the guest joins with the pack's start kit; off: both plain.
- `scen2.sh disk` / `nodisk` (4.6 / 2 GB): the warning after GENERATE's question; the error box.
- `titles.sh`: without `--dev` and Battle Game locked the title frames are byte-identical to main's (42 of 42);
  the other setups as designed. `pad.sh`: the gamepad (RECVX_VPAD) and the mouse through EXTRA, START's box with the
  note, cancel back.
- `layout_check.sh` (main 17268bf against this branch, with the ISO): vanilla 156 and enhanced 311 frames
  identical. Its script never reaches the title rows that moved (NEW GAME is row 1 in both).
- Screenshots: the worktree's `scratch/extramenu/`.

#### Windows real-machine test list (open)

Nothing of BioRand has run on Windows yet (no machine or wine here). Use a release-like
`recvx.exe` (mingw RelWithDebInfo), started with `--dev --log`, so `recvx.log` is written in the
folder it is started from.

Setup:

- [ ] 64-bit Windows 10 1803+ or 11, with Defender on (the default).
- [ ] Put the game into a folder whose name has a space and a non-ASCII letter, for example
      `C:\Spiele\RE CVX Tést\`. Its ISO path should have a space too (for example
      `D:\ISOs\SLUS-20184 ROM.iso`).

Download and update:

- [ ] Start the game without `--dev`. Expect no BIORAND row, and no `biorand-cli*` files appearing.
- [ ] Start it with `--dev`. Expect EXTRA below OPTION, with BIORAND in it.
- [ ] Open BIORAND and answer YES to the download question. Expect:
  - the bar and "x.x / 7.1 MB", then "The BioRand CLI is installed.";
  - no console window flashing (tar.exe);
  - the game folder holding `biorand-cli.exe` and `biorand-cli.LICENSE`, and no `biorand-dl\`;
  - log lines "biorand-cli: nightly biorand-cli-win-x64.zip ...", "installed ...", and no
    "tar.exe was not found" or "cannot move".
- [ ] CHECK FOR A NEW BIORAND CLI. Expect "You have the newest BioRand CLI."
- [ ] Quit, change one hex digit of `biorand_cli_digest` in recvx.ini, then CHECK again. Expect
      "A newer BioRand CLI is available"; YES replaces the exe, which tests replacing it while
      Defender scans it. Expect "installed", or a "cannot move" line in the log.
- [ ] Unplug the network and CHECK. Expect "no connection to GitHub (WinHTTP error 12007)" or similar,
      in orange.
- [ ] CANCEL during a download. Expect "cancelled", and no `biorand-dl\` left.
- [ ] Optional: behind a system proxy (Settings > Network > Proxy), the download still works
      (WinHTTP's automatic proxy).

Generate:

- [ ] GENERATE (SEED page). Expect:
  - the bar to go to 100 % with BioRand's messages, with no console window;
  - "BioRand seed N generated";
  - `mods\biorand\` to hold 205 `RM_*.RDX`, and its `log_pl0.txt` `Seed:` line to equal the
    string on the SEED page;
  - no `mods\biorand-temp\`, `biorand.tmp-*` or `biorand.bak-*` left;
  - `<save folder>\biorand\settings.json` to be written, and `%APPDATA%\biorand` to be untouched.
- [ ] The exit code read by PID:
  - Start the game with `RECVX_BIORAND_ISO_TEST=C:\nope.iso` and GENERATE. Expect "CVX ISO not found
    at ..." (exit 2).
  - With a 3 MB file of zeros as the test image, expect "BioRand failed: File is not a valid UDF
    ISO" (exit 3).
  - The log must not show "the exit code is unknown".
- [ ] CANCEL during a generation. Expect "Generating cancelled.", no `biorand-cli.exe` in Task
      Manager, and the leftovers deleted.
- [ ] START, NORMAL. Expect the start inventory to equal `log_pl0.txt`'s "Randomizing Inventory 0" (with
      Randomize Played as on, a look picked from the seed). NEW GAME from the title: the original one.
- [ ] Optional: the same from a game folder with Japanese or Cyrillic letters (the ANSI code page
      case of tar.exe).

Co-op and the rest:

- [ ] Two machines (or Windows and Linux), both `--dev --coop-conn direct` (the guest joins by the host's
      address; or run a local `recvx-server` and enter it as the co-op server: a test never goes through the
      public server): the host has a pack, and the guest has none. Expect the guest to be asked at the title or in the lobby, to generate, and to join. The host's
      lobby shows "BioRand: generating...".
- [ ] `test_biorand_dl.exe --live C:\Temp\brtest`: the downloader on its own. Expect "check newer",
      "installed", "current".
- [ ] Optional, an 8 GB machine: the game stays responsive while the CLI runs (about 6 GB), and a
      co-op session survives it.

Report any failure with `recvx.log` (the `biorand-cli:` and `biorand menu:` lines).

### S8: the ENEMIES note, our randomizer on EXTRA OPTIONS (2026-10-30)

The user's request: say on the ENEMIES page that BioRand cannot randomize enemies and that our randomizer should be
used; put our randomizer's options on EXTRA OPTIONS.

**BioRand's enemies do nothing for CVX** (nightly 3.3.2, checked in its source and in a generated pack's
`log_pl0.txt`): `ReCvRandomiser.Generate` leaves `RandomEnemies` alone and the CLI runs "Randomizing enemies" /
"Replacing enemies", but `EnemyRandomiser.RdtCanHaveEnemies` finds no room (CVX's enemies are a table in the room
file, not the `SceEmSet` opcodes it reads), so the log says `ENEMY RDT ORDER:` (empty) and every count 0. Its RNG
is its own (`baseSeed + 3`), so the option changes nothing else in the pack. One side effect: with Randomize Enemies
on and every ratio None the CLI stops with "No enemy ratios set." (as the GUI would).

- **Decided: the ENEMIES rows are read-only, not changed.** `row_why()` greys all 12 `BOG_ENEMIES` rows with
  "BioRand can't randomize enemies in this game yet; this will be added later. For now, use RANDOMIZER on the
  EXTRA OPTIONS page." (in orange
  before the row's help; a change buzzes and says it). Their values stay what the seed string says: the string is not
  rewritten, so a pasted GUI string copies back unchanged and the co-op pack comparison is as before.
  `biorand_opts.c` is unchanged (its codec and ctest too; `biorand_enemy_dist` is now used only by the ctest).
- Below the rows, the distribution bar is gone; the same sentence is shown there (wrapped, yellow).

**RANDOMIZER on EXTRA OPTIONS** (`biorand_menu.c`, `bm.sub`): the page's first row, `K_RANDPG`, "RANDOMIZER" with
an arrow (until S9 also the randomizer's On/Off). Confirm or a click opens its sub-page:
the page row says RANDOMIZER (L1/R1 and left/right on it still change page, closing it); the rows are the lobby's
RANDOMIZER page (step 4) without the co-op-only parts and the cutscene cast (EXTRA OPTIONS has it): Enemy
Randomizer, Randomizer Variety and Randomize Event Enemies (only while the randomizer is on), Enemy Seed, RANDOM
SEED (`K_RSEED`), Extra Enemies, Rearranged Enemies; BACK. They are `K_SET` rows of the settings table
(`settings_of(&g_enemy_opts.x)`, new in `settings.c`, also the lobby's `eset`), so labels, value names, help texts
and the ini (`enemy_*`) are F1's and the lobby's. Enemy Seed is typed as BioRand's seed (`edit_begin(setting)`, 5
digits, 0..99999); RANDOM SEED says "New seed: N". BACK, cancel and a right click go back to EXTRA OPTIONS on the
RANDOMIZER row.

**Extra Item Boxes and Herbs on EXTRA OPTIONS** (2026-10-31): the page's second row, the GAMEPLAY setting
(`K_SET` by its label, `add_label`; F1's row, ini `extra_objects`), since its extra boxes and blue herb planters are
meant for randomized games ([DEV_PLACEMENTS.md](DEV_PLACEMENTS.md#extra-item-boxes-and-herbs)). It works on the
pack's rooms as on the disc's (records added at the room's set-up, the room files unchanged). Quick Start stays
off with BioRand (its own start inventory) and the metal detector rule is co-op's; neither is on this page.

**BioRand games and our randomizer**: nothing turns it off. The randomizer runs at every room load
(`enemyopt_glue.c enemy_room_finished`, `enemy_opts()`), on the pack's room files as on the disc's; Quick Start is a
co-op rule for the start kit and has nothing to do with it. Checked: START with seed 0's pack and the randomizer on
gives "enemies: room 3050: 5 of 5 records randomized" and other zombies than the same START with it off.

**Tests (2026-10-30, Linux; job dir `brenemy/`, not committed):** `t_menu.sh` (keyboard: the ENEMIES note and a
refused row, EXTRA OPTIONS, the sub-page, randomizer on, the seed typed, RANDOM SEED, Extra Enemies, Rearranged
Enemies, cancel back), `t_mp.sh` (from that save: the values after a restart; the gamepad and the mouse through
the same), `t_gen.sh` (GENERATE with the nightly CLI) and `t_start.sh` (START, teleports; `game_3050.png`).

### S9: EXTRA OPTIONS rearranged, the player models on it (2026-11-04)

The user's request: on EXTRA OPTIONS put "Randomize Character Model" and the cutscene cast on the RANDOMIZER page, show
RANDOMIZER without On/Off (it read as a switch), and let the player models be set there, as in ENHANCED SETTINGS, for
whoever wants them fixed rather than random; those are used in cutscenes too, as the random ones are.

- **EXTRA OPTIONS**: RANDOMIZER (`K_RANDPG`: the label and an arrow where the values are); heading APPEARANCE: Character
  Models (Same for Both / Per Character, `g_appear_per`), then Character Model or Claire's Model and Chris's Model (the
  settings table's rows by label, `add_label`, which now honours `shown` as F1 does); heading ITEMS: Extra Item Boxes
  and Herbs; BACK.
- **RANDOMIZER page**: heading ENEMIES: Enemy Randomizer, Randomizer Variety and Randomize Event Enemies (randomizer on),
  Enemy Seed, RANDOM SEED, Extra Enemies, Rearranged Enemies; heading CUTSCENE CAST: Randomize Cutscene Cast, Model
  Selection, Choose Models (Custom), Model Assignment, Include Imported Models (with imports); heading PLAYER MODEL (CHARACTER MODEL until 2026-11-08):
  Randomize Character Model (`K_APPEAR`); BACK. 15 to 18 rows: it scrolls (VISIBLE 10).
- **Headings** (`K_HEAD`, `heads[]`; texts the menus already had, so translated): drawn as ENHANCED SETTINGS' groups
  (0.45, gold, lower in their row's slot for a gap above), text only (no box, so nothing for Smooth Menus to pair
  with a row's). Never selected: `move_sel` steps over them, `row_at` gives -1 for them (no hover, no click),
  `build_rows` moves a cursor that lands on one (the RANDOMIZER page opens on row 1) to the row below, and
  `scroll_to_sel` keeps a row's heading in view with it.
- **The model rows** are `K_SET` rows, so left/right steps through the models as in ENHANCED SETTINGS; confirm (or a
  click on the label) opened the model list (since S10 the lobby's model page with its preview, "S10"): `cast_list.c` in its second mode, `cast_list_open_model(setting, heading,
  ...)`, the "You appear as" entries (`appear_at`, the lobby model page's order and groups) where the cast's Custom list
  is, the heading (CLAIRE'S MODEL, ...) and "n / N" where SELECT ALL is, the current model gold with an arrow, no check
  boxes; confirm sets the row (`settings_set`, saved as from F1) and closes, BACK / cancel / a right click closes
  without a change. No 3D preview (the lobby's needs its scene and buffers); the names and groups are the lobby's.
  Log: `biorand menu: the model list for Claire's Model`, `cast list: Claire's Model = Alfred Ashford`.
- **Precedence** (unchanged code, `coop_glue.c look_of`): BioRand's random pick of the game (`pc_biorand_appear`) first,
  else these settings, for play, the doubles and Claire's and Chris's cutscene records. While Randomize Character Model
  is on, `row_why` greys the three APPEARANCE rows with "Randomize Character Model is on (RANDOMIZER page)." (orange in
  the help strip; a change buzzes), since a BioRand game started now would not use them. ENHANCED SETTINGS and F1 keep
  them editable (normal games use them).
- New texts (10 languages): that reason, RANDOMIZER's help ("Set the enemy randomizer, extra enemies, the cutscene cast
  and random character models."), " Confirm: choose from a list." after a model row's help, the model list's BACK
  ("Back without changing the model."); its rows' help is the lobby model page's.

**Tests (2026-11-04, Linux; job dir `brextra/`, not committed):** `t_menu.sh` (EXTRA OPTIONS before/after, the
RANDOMIZER page and its scrolling), `t_pick.sh` (Per Character, Claire's and Chris's Model from the list, then OPTION >
ENHANCED SETTINGS > APPEARANCE shows them), `t_game.sh` (START with a generated pack: gameplay after a teleport, and
RM_9350's scene with Claire and Chris; with `biorand_appear = 2` the seed's picks replace them), `t_lock.sh` (the greyed
rows and the refusal), `t_lang.sh` (German, Arabic).

### S10: the character model's own model pool, the model page with its preview (2026-11-04)

The user's requests: give "Randomize Character Model" the model selector the cutscene cast has; and let EXTRA OPTIONS'
model rows open the co-op lobby's model page with its 3D preview instead of a text list.

- **RANDOMIZER page, PLAYER MODEL** (rows shown while Randomize Character Model is on, as the cast's while it is
  on): Randomize Character Model (`K_APPEAR` idx 0), **Model Selection** (idx 1: Cutscene Models / All Models / Custom,
  ini `biorand_appear_models`, default 1 All Models), **Choose Models** with Custom (`K_CUSTOM` idx 1, "3 of 16"), and
  **Include Imported Models** while there are imports (idx 2, ini `biorand_appear_imports`). Texts and help: the
  cast's rows' (already translated).
- **The pools** (`cast_appear_pick(seed, all, imports, off, c)`, cast.c `appear_pool`): Cutscene Models the story
  characters' cutscene models but Claire's and Chris's (Steve, Wesker, Alfred, Alexia, Rodrigo: `cast_pool(0)` without them; the cast's own pool has them since 2026-11-08); All
  Models as before (`builtins_of(-1)`: the cast's All Models plus Steve's and Wesker's player files); Custom: those of
  All Models whose bit in `cast_appear_off` is clear; imports after them with Include Imported Models. The rule of
  before stays: never Claire's or Chris's own looks (so not in its Custom list either), Claire, Chris and Steve
  different entries while the pool has three (fewer: repeats). The default gives exactly the picks of before (ctest
  `cast`: a hash over 5000 seeds, with and without imports).
- **Its own Custom list**: `cast_list.c` opened with `appear` 1 (`cast_list_open(1, ...)`): the same check list (SELECT
  ALL, DESELECT ALL, groups, scroll bar) over its All Models entries, editing `cast_appear_off`; recvx.ini
  `appear_custom_off = <key>` lines, the cast's keys (`Steve`, `Tyrant`, `Zombies`, `import:<folder>`), read after the
  imports are listed, unknown keys ignored. The cast's list (`cast_custom_off`) is separate: neither changes the other.
- **Include Imported Models: its own** (`biorand_appear_imports`; a recvx.ini without it takes `cast_imports`, which
  the pick used before): the cast's row is hidden while the cast is off, and the character model does not depend on
  the cutscene cast.
- **Custom with nothing checked**: no pick. `pc_biorand_appear_new` writes no look (`cast_appear_pick` returns 0) and
  logs "custom models, none checked: no pick"; the characters keep the user's looks, as the cast's characters keep
  theirs (the list says "0/16" in amber, its help says so).
- **Existing games**: the picks are in the save words (290, 291) from the game's start; the pool only changes new
  games. Co-op: unchanged (the host's own look; a guest never picks; nothing new is sent).
- **The model page** (EXTRA OPTIONS' Character Model, Claire's Model, Chris's Model): confirm calls
  `pc_lobby_models(setting, chris)` (lobby_glue.c), which shows the lobby's own model page (step 6: `pick_open`,
  `pick_input`, `draw_models`, `draw_previews` with its preview buffers and 3D scene) in mode 30 in place of the BioRand
  screen, with BIORAND at the top and the help line below. The lobby's state is kept (`mp_keep`) and comes back (the
  screen may be up over the lobby for a co-op guest); no co-op names, partner or status on it. Heading PLAYER MODEL /
  CLAIRE'S MODEL / CHRIS'S MODEL; the current one is the row's (`settings_get`); confirm sets it (`settings_set`, as
  before), BACK / cancel / a right click leave it; keys, pad, mouse and wheel as in the lobby. It ends on the next
  frame (`mp_end`), so the press that ended it is not the BioRand screen's; the previews are released then (the lobby
  loads its own again). No new buffers. `cast_list.c`'s model-list mode is gone.

**Tests (2026-11-04, Linux; job dir `brappearpool/`, not committed):** `t_menu.sh` (the rows, the character model's
list: DESELECT ALL, three checked; the cast's list unchanged), `t_again.sh` (a restart: "3 of 16" and the same
checks), `t_game.sh` (START with a generated pack, Custom with three checked: Same for Both Claire as Monster Steve;
Per Character Claire Monster Steve, Chris Rodrigo, Steve Alfred), `t_pick.sh` (the model page for Claire's and Chris's
Model, then ENHANCED SETTINGS > APPEARANCE), `t_cancel.sh` (CHARACTER MODEL, cancel: unchanged), `t_mouse.sh` (wheel,
hover, click).

### S11: Randomize Voice Lines (2026-11-06)

The user's request: as in the classic BioRands, a character whose cutscene model is swapped (the cutscene cast, the
player's random or chosen look) says random lines of the character shown, with that line's mouth movements where it can.

- **RANDOMIZER page**: "Randomize Voice Lines" (`g_enemy_opts.voices`, the settings table's row, `add_set`) under heading
  PLAYER MODEL, after Randomize Character Model's rows: it serves the cast and the character models alike. Also in
  ENHANCED SETTINGS / F1 (GAMEPLAY, CUTSCENE CAST) and the lobby's CUTSCENE CAST page (RANDOMIZE VOICES, the host's).
- How it works, the numbers and the limits: [ACTORS.md](ACTORS.md) "Voice lines". BioRand's own pick of the look
  (`pc_biorand_appear`) is a look like any other: the double shown as it says its character's lines.

**Tests (2026-11-06, Linux; job dir `voicerand/`, not committed):** `run.sh` with `RECVX_TEST_SCENE` (0000, 0030, 1020
with the cast off and a player look, 9350 as Chris, 7220 per cutscene), `batch2.sh` (the same scenes off and on: the
same scene lengths, every inserted line's lips set), `coop.sh` (host and guest in 9350 and 9370: the same lines).

**Enemy sounds (2026-11-06)**: the user's request: "if its an enemy model all voicelines should be replaced with sounds
of that enemy". A speaker shown as a zombie look or a creature makes that enemy's own sounds in place of each line,
chained over the line's time (no lips; the scene's timing stays). Which sounds, where they come from, which kinds keep
the line: [ACTORS.md](ACTORS.md) "Voice lines", "Enemy models". No new setting, no co-op protocol change.

**Tests (2026-11-06, Linux; job dir `voicecreature/`, not committed):** `batch1.sh`, `batch2.sh` (1020, 0030, 0000,
9350 with the played character's double as a zombie, Nosferatu, the Tyrant, Monster Steve, a Bandersnatch, the
anatomist, Alexia's first form, two scripted zombies; the cast with all models: the Hunter, the Tyrant, Monster
Steve): every line of such a speaker replaced by its sounds, the scene lengths as with the option off (122.2, 97.3,
64.3, 125.9 s), the synth trace (`RECVX_TRACE_SND`) playing each from the extra bank and nothing after the scene;
`batch3.sh` (two runs each: the same sounds), `coop.sh` (host and guest in 9350 and 9370 with Wesker as the Hunter: the
same 12 lines, the same sounds).

### S12: Custom enemy rates, Types per Room, more extra enemies (2026-11-06)

The user's request: per-type rates for our enemy randomizer as BioRand's enemy sliders (Mutated Steve included), Wild and
Mild kept as presets, a Custom choice, a limit of enemy types per room with No Limit, a higher Extra Enemies maximum, all in
the co-op lobby too.

- **RANDOMIZER page** (heading ENEMIES): Enemy Randomizer; with it on, **Enemy Selection** (the settings row formerly
  "Randomizer Variety": Mild, Wild, **Custom**), with Custom **Enemy Rates** (`K_RATES`, the label and "9 of 12", the kinds
  with a rate), **Types per Room** (No Limit, 1..8) and Randomize Event Enemies; then Enemy Seed, RANDOM SEED, Extra
  Enemies (now up to 8), Rearranged Enemies. 23 rows at most.
- **Enemy Rates** opens `pc/glue/rate_list.c` (`bm.list` 2, where the cast's list opens): every kind the randomizer
  places (`enemyopt_glue.c enemy_rate_*`: the eleven base kinds (the Hunter and the Sweeper separate since 2026-11-06, and since 2026-11-07 two kinds in Wild and Mild too, so Types per Room counts them as two in every variety; co-op protocol 42), then the variants with a randomizer weight), each with a
  slider Off..10 drawn as BioRand's (the filled part, the rest; arrows), the value and its share of the draws, BACK below.
  Up/down, L1/R1, Page Up/Down, Home/End move; left/right or a click on an arrow steps; a click on the track sets that
  value; confirm steps up and wraps to Off; the wheel moves a row; cancel, a right click or BACK return. Help: BioRand's
  ratio sentence (already translated). The lobby opens the same list as its step 9 (from step 4's **ENEMY RATES**); a
  joining player sees the host's rates, read-only. F1 shows them as sliders under Enemy Selection.
- Picking Wild or Mild presets the rates (`settings.c variety_set`), so Custom starts from the last preset; the rates are
  saved as recvx.ini `enemy_rates` and go to a co-op guest with the other enemy options (`EV_EOPTS`, protocol 39).
- Behaviour: docs/ENEMIES.md "Randomizer" (Custom, Types per Room) and "Extra enemies" (why 8).

**Tests (2026-11-06, Linux; job dir `enemyrates/`, not committed):** `ui/t_br.sh` (the BIORAND page: keyboard into the
list, two rates changed, gamepad down and right twice, a mouse click on a track, the wheel, BACK, Types per Room, Wild
then Custom: the ini has Wild's rates), `ui/t_lobby.sh` (the lobby: the gamepad into ENEMY RATES, a rate stepped, a mouse
click on Mutated Steve's track, a right click back, Types per Room), `pc/tools/enemy_rates_check.sh`,
`pc/tools/enemy_revisit_check.sh` (also with `EXTRA=8` and Custom), and a co-op run (host and guest the same records).

### S13: the spoiler log screen (F8; 2026-11-08, `--dev` only until 2026-11-09)

The user's request: an in-game screen of BioRand's `log_pl0.txt`, each room in order with each item spot's original
item and what replaced it, with the item icons, the door randomizer's segments if they can be read, opened with F8
for now (later from the Select settings menu), `--dev` only, pausing the game like the pause and settings menus, with no
leak however often it opens.

**The log** (BioRand 3.3.2, `ItemRandomiser.cs`, `DoorRandomiser.cs`; parsed by `pc/src/host/spoiler.c`, ctest `spoiler`):

| line | meaning |
|---|---|
| `BioRand 3.3.2 (7955765)`, `Seed: R840-...`, `Player: 0 Claire`, `Scenario: A` | the head |
| `Creating segment from 1000 to 6000:` | the door randomizer's segment (only with Randomize Doors); its rooms are its `Connected` lines' |
| `Connected 40C0:1 [EmblemCard] to 5020:2 (locked #129)` | a door of the segment; `[...]` the keys that door needs |
| `4011:1 -> null` | the dead ends after the last segment (no segment of their own) |
| `Placing key item (EmblemCard x1) in A160:6` | a key item spot; the original item is **not** in the log |
| `------------ checkpoint ------------` | the key items' next part (with doors: the next segment) |
| `Replaced 8170:7 [BlueHerb x1] with 8170:7 [M1P x1]` | any other spot: the original and the new item and counts |
| `Swapped A [..] with B [..]`, `A [..] placed at B` | shuffled spots; linked spots (the same item twice) |
| `Adding CombatKnife x1` (under `Randomizing Inventory 0:`) | the start inventory |
| `1010 shall have Zombie` | an enemy line (CVX logs none today: BioRand does not randomize its enemies) |

A room is BioRand's `RdtId`: stage + 1 and the room in hex, then the variant ("A1A0" = `RM_9260`). A spot is the item's id
in the room's script. Item names are BioRand's `ReCvItemIds` names (= the game's item ids). The originals of key item
spots come from BioRand's own `data/recv/rdt.json` (MIT): `pc/src/host/spoiler_data.inc`, made by
`pc/tools/biorand_spoiler_data.py` from biorand/classic 7955765 (the commit of the user's pack); it matches every spot of
five packs (one spot of an older 3.3.2 pack, 3060:254, is not in it: shown as "?").

**Door segments** can be read: each `Creating segment` lists its doors, so a room belongs to the segment whose
`Connected` lines name it first, except that a segment's start room (the previous one's end) is its own. The locks
of a segment give its keys. Without door randomization there are no segments: the second view then groups the key
items by BioRand's checkpoints ("parts", the order it placed them in).

**The screen** (`pc/glue/spoiler_menu.c`): SPOILER LOG, the seed, the BioRand version and the player; two views,
**BY AREA** (the start inventory, then each area by stage, each room with its name (the teleport list's,
`tp_place_name`), `RM_` file and BioRand code, and its spots: the spot id, the original item's icon and name and count,
an arrow, the new item's) and **BY SEGMENT** (each segment with its start and end rooms, "Locks need:" with the keys'
icons, then its rooms and their spots; rooms of no segment last) or, without doors, **BY PART**; a **KEY ITEMS ONLY**
toggle (key item spots highlighted in either case); the room the player is in is marked "(you are here)" and shown
first on opening; scrolled into a group, its heading stays pinned at the top. Item names are the game's in its language
(`g_cheat.names`), else BioRand's split at its capitals. Full names, not the game's short ones (user request 2026-12-15):
the 18 rooms the save menu names have its short names ("T Facility: DR", "Ant. Base: CR", "Prison: Obs. R"), so the
spoiler log takes ours (`tp_place_full`, `teleport.c` `full[]`: "Military Training Facility: Diorama room", ...; the
teleport lists keep the game's), and the English game's short item names are written out (`spoiler_menu.c`
`full_items`: "F. Aid Spray" First Aid Spray, "M.Gun Bullets", "A.Rifle Bullets", "Sp. Alloy Emblem", "Chem.Storage Key",
"Sq. Valve Handle", and "Clement {" / "Clement |", the inventory font's alpha and sigma, as Clement Alpha / Sigma). Messages instead of the list: no BioRand game, no log in the
pack, a file that is not a BioRand log, no spots.

Input: up/down a row, left/right (L2/R2, Page Up/Down) a page, Home/End, L1/R1 the previous/next group, Triangle the
view, Square the key items, Select the player's room; the mouse wheel (three rows), a click on a view, the toggle, the
scroll bar or CLOSE; F8, Escape, the cancel button, START or a right click close it. Its texts are in the ten languages.

**DOOR MAP** (2026-12-17, a graph since the same day; the third view, only when the log has door segments; `spoiler.c`
`SpDoor`, `spoiler_route`, `spoiler_layout`): the doors of the `Connected` lines. `Connected A:da [keys] to B:db (locked #N)` is room A's door da
to B (arriving at B's door db, the keys are the ones A's side asks for) and the way back, B's door db to A, unless B's side is
`(always)` (a one-way passage, e.g. `6000:255 to 7000:255`, the plane to Antarctica); B's side `(locked #N)`
(BioRand locks it from B's side: it opens from A's) marks the way back "(opens from the other side)" (in the game such a far side is
open; a route takes it only when there is no other way). A door to itself (`Connected 4080:0 to 4080:0`, the dead ends
after `-> null`: BioRand's lock of a door it left unconnected, which CVX does not have) is "(leads back into this
room)" and no route takes it; door 255 is a passage without a door ("Passage"). The rooms the doors name are rooms of
the log too; a name two of them share (a room's story cases, 5000 / 5001, 5010 / 5011; Claire's and Chris's generator
room 7070 / A070) gets its file on the map, "Airport: Hangar (RM_4011)". Only the randomized doors are in the log: a
room's vanilla exits BioRand kept are not shown.

*The graph.* A node is a room in a segment: a box framed in the segment's colour with the room's full name inside
(up to three lines, at the zoom's size, made smaller to fit; hidden when too small to read or not all in the graph's
area; the chosen room's name is always in the panel). Each room is in the segment whose `Connected` lines name it
(`SpDoor.seg`); BioRand uses a room once, except that a segment's end room is the next segment's start room (it holds
the doors of both: its own segment's, then the locked door into the next), so that room is a node in both segments,
each with that segment's doors, and the two are joined by one orange line: the only line between segments. (Until
2026-12-18 such a room was drawn only as the next segment's start, so every door of its first segment to it was drawn
as a line from that segment into the next one's start, several per boundary.) A line joins two rooms a door leads
between (one line for a pair of rooms; an arrow head where it is one-way; the route's in yellow); the keys a door asks
for sit at the line's middle as their icons (from zoom 0.6); a room with doors that lead back into it has an orange mark
at its top right corner. The player's room is framed green (both nodes of a segment's end room; far out also a halo),
the route's target pink, the rooms on the route yellow, the chosen room white. Each segment is a group on a tinted area
with its heading ("SEGMENT 2", rooms whose doors are in no segment "OTHER ROOMS"). Laid out by `spoiler_layout` (pure
C, ctest `spoiler`): per group the columns are the breadth-first door distance from the segment's start room (its
doors both ways; nodes it does not reach start further columns to the right), each column ordered by its neighbours'
places in the column before, then after (barycentres, six sweeps) and centred; nodes 128 x 60 world units, 96 / 40
apart; the groups in the segments' order, left to right in rows about twice as wide as the map is high. Deterministic
(the log's order only, no randomness) and without overlaps (the test checks both, and that each door joins two nodes
of its segment and only a segment's end room has a second node, on a made-up 150-room log and on any log given as its
argument: `test_spoiler log_pl0.txt`; all 475 logs of the BioRand audit pass). The layout is made once per log (a heap
block, `Map`, with the view's state), not per open.

*The view.* It opens on the player's room (any of its story cases with doors), chosen and in the middle at zoom 0.85
(a node about 110 px wide in the game's 640). The graph's area is the whole width (in widescreen the margins too)
between the route line and the panel. Gamepad: the left stick moves the view, the right stick (up / down) and L2 / R2
zoom, the d-pad chooses the nearest room that way (the view follows when it leaves the area), Confirm routes to the
chosen room (again: no route), L1 / R1 step through ALL SEGMENTS, each segment and OTHER ROOMS (each fitted into the
view, the others dimmed, their lines still shown), Select goes back to the player's room, Triangle the next view.
Mouse: a drag moves the view, a click chooses a room, a click on the chosen one routes to it, the wheel zooms about the
pointer, a click on a door row in the panel chooses the room it leads to, a click on the segment chooser (tab row,
right) or its arrows steps it. Touch: the same with a finger (the first finger is the mouse), two fingers pinch
(`touch.c pinch`: `MenuMouse.pinch`, the log of the fingers' distance ratio, only for fingers off the on-screen pad on
a screen with mouse support). Zoom 0.03 .. 3. The view eases to its target (a third of the way a frame).

*The panel* (under the graph): the chosen room's line (name, "(you are here)" or its enemy, `RM_` file and code), then
its doors in up to three columns of four: "Door 3", an arrow, the room it leads to (green the player's, pink the
target), "(one-way)" / "(opens from the other side)" / "(leads back into this room)", the keys' icons. Over the graph
the route line: ROUTE: n doors and the target (or no way, or a hint). The panel lists all of a room's doors (a
segment's end room: both segments'); a click on a door row chooses the node it leads to.

*The route*: the fewest doors from the player's room to the room confirmed (`spoiler_route`, breadth first; a way back
that opens from the other side only when there is no other way); kept while the pack is.

Tests: ctest `spoiler` (the layout's rules), the headless views below (`RECVX_KEYS` / `RECVX_INPUT` with
`RECVX_DUMP_FRAMES`). Seen again (2026-12-18, names in the boxes, one line per segment boundary) with a player's
3-segment seed and two 4-segment audit seeds at 640x480, 1280x720 (Arabic), 1920x1080 (also Japanese) and 3840x2160.
Seen (2026-12-17) with the generated door seeds `MAP1` and `QX7D` at 640x480, 1280x720 (Arabic), 1280x800, 1920x1080,
2560x1600 (the tablet's size, with the touch pad) and 3840x2160: the player's room, the whole seed, each segment, a
route, zoomed in with names, keys, one-way arrows, the self-door marks. The ten languages' texts: ctest
`menu_tr`.

**The pause.** F8 (hotkey row "Spoiler Log", `B_SPOILER`, ini `key_dev_spoiler`; for everyone since 2026-11-09, was `--dev` only; the main thread's
`spoiler_key`) asks for the game's own PAUSE (`system.c bhSysCallEvent`, under its own conditions: in play, no event,
door, menu or movie): `ss_flg 0x80000000`, `sp_flg` 0 (no player, enemy, effect or event step), the pad state kept. The
screen is drawn in PAUSE's place (`bhSysCallScreenSaver` mode 10), over the frozen world dimmed, and when it closes the
pause ends as from START (pad state and `sp_flg` back). The music plays on; the play time (`stv_tm`) is held. Not in
co-op (the partner's game runs on). An F8 that finds no pause within three frames (a cutscene) is dropped.

**Resources.** The log is read once per pack (`biorand_spoiler` in `biorand.c`: again only when `biorand_id` or the
file's size or time changed), into one heap block freed on the next read and at the exit; the text is freed after the
parse. The icons are the trade screen's textures (`pc_item_icons`, user 4: loaded from ITEM AFS file 145 into its
static buffer while the screen is open, released when it closes; the room's textures are never touched). The rows are
one heap array (6 KB, made at the first open and kept: not in the i686 image's 0x40000000 window, where the door map's
code left a few KB; `spoiler_menu.c` and `spoiler.c` are built with `-Os` for the same reason) rebuilt in place; the
door map's layout and view another (`Map`, 5 KB). Nothing else is
allocated per open.

**Tests (2026-11-08, Linux and mingw build; job dir `biorandlog/`, not committed):** `t.sh` (BIORAND > START, a teleport
to 0/11, F8: the list, a scroll, L1/R1, the views, the toggle, Page Down, the mouse on the views, the wheel; Escape,
the cancel button and F8 close; a game without BioRand, a pack without the log, a junk
log: their messages; the play time and the player's pose and motion frame the same at the open and the close, then
counting on), ctest `spoiler`, `lang`. `stress.sh` (`RECVX_SPOILER_STRESS=2000:500`: 500 opens and closes with
scrolls, views and the toggle): RSS 186.2 MB after the 1st, 50th and 200th close, then between 186.2 and 187.5 MB
(open and closed) to the 500th; the game's texture entries 182 at every open; the cached GL textures 1 + 77..84 (a
run with no opens: 1 + 74, RSS 181 MB).

### Weapons the scripts put in the hand (2026-11-08)

The user's report: before the fight with Nosferatu a BioRand game force-equips the sniper rifle though it is not in the
inventory. Cause: RM_6060 (Antarctic base, vehicle bay; the fight is Claire's, in 6100) runs `ArmsItemChange 13` (the
sniper rifle's weapon number) once the item on the sniper rifle's spot is picked up (scd1: `it_flg` 276 set, `rm_flg` 8
clear), then event 34 (`ArmsItemSet 3`: the bag slot holding item 3 into the hand) and event 21 into 6100. BioRand puts
another item on that spot (the pack copy in the job dir: 47 rifle rounds) and keeps both ops. `ArmsItemChange`
(`event.c bhArmsItemChange`) sets `wpnr_no` whatever the bag holds and `ArmsItemSet` finds no sniper rifle, so the
player held a sniper rifle shooting the rounds of the slot in the hand (or none). 6100 itself only checks the weapon
(`ArmsItemCheck` 2 / 13 picks the end scene with the knife, the sniper rifle or any other weapon); the fight takes any
weapon.

With BioRand `bhArmsItemChange` now leaves out a weapon the player's bag (words 1..11: the lighter's slot and the
cells) does not hold (`biorand_glue.c pc_biorand_arms_skip`, the item of each weapon number as `sub1.c WeaponSet`
maps them): the weapon held stays, with its files and sounds (nothing is loaded), and no sniper rifle is added. With
the sniper rifle in the bag, and without BioRand, unchanged. Co-op does not replay `ArmsItemChange`
(`coop_op_replay`); each player's own bag counts, and the partner sees the weapon with the pose as always.

The other weapons the scripts set (all 205 rooms, retail and the pack; `ArmsItemChange` and `Sv 18`, the weapon
number, or `Sv 22`, the slot in the hand), none changed in effect:

| Room | Op | What |
|---|---|---|
| 0000 | `ArmsItemChange 1`, `Sv 22 1` in 0010 | the lighter, after `PlItemCheck` 55 (carried) |
| 0070, 1130, 3060 | `Sv 18 1` | the lighter back in the hand after a scene, only if it was (`ArmsItemCheck 1`) |
| 0030 | `ArmsItemChange 4`, 0 | Steve's scene at the main gate; BioRand takes both out (the cast shot's sound above) |
| 3180 | `Sv 18 8`, `ArmsItemChange 8` | the sub machine gun at the start of Steve's section: his own bag's (game start: item 34, 400 rounds), so it stays |
| 6060 | `ArmsItemChange 13` | the sniper rifle before Nosferatu: the fix |
| 0000, 1050, 1080, 3100, 6100, 7040, 7060, 9260 | `ArmsItemChange 0` | the hand emptied (scenes, Steve's swap, the switch to Chris): always kept |

**Tests (2026-11-08, Linux; job dir `nosfsniper/`, not committed):** `run.sh` (BioRand START with an older pack copy
whose 6060 spot gives rifle rounds, `RECVX_FLAGS=7:276` so 6060's block runs at entry, `RECVX_DROP` on an empty slot
logs the weapon): before the fix weapon 13 with the handgun's slot in the hand (and 13 with nothing in the hand),
in 6100 a sniper rifle on screen; after it the handgun (weapon 3) or nothing, kept into 6100, where the fight started
(`RECVX_TEST_EXAMINE` on trigger 0) and handgun shots hit Nosferatu (`RECVX_TPS_TRACE`: hp 600 down to 573). With a
sniper rifle in the bag (`RECVX_EQUIP` 3:10): weapon 13, its slot in the hand. NEW GAME (no BioRand): weapon 13 as
retail.

### Item models (2026-11-21)

**Show Randomized Item Models** (GAMEPLAY setting, ini `biorand_item_models`, default 1 (on: it only acts in a BioRand game whose items are randomized, and reads its catalogue only then); also GAME SETUP > BIORAND under
ITEMS and the BIORAND screen's EXTRA OPTIONS; each player's own, as it only changes what is drawn): in a BioRand game an
item spot whose pickup BioRand changed (the record's `type`, [ROOM_FORMAT.md](modding/ROOM_FORMAT.md) "Generated
pickups") shows the new item instead of the old one. Picking it up is unchanged (the record keeps id, type and amount).

- **Where the models come from** (`biorand.c` `biorand_item_model`, `parse.c` `pc_room_items`): per item id the MLB of
  its first floor record in the room files as the game loads them, and the texture list `room.c bhSetRoom` uploads for
  that record (its owner index replayed: room model, enemy parts, object ids, item ids). Read once per run on a thread of
  its own while the setting is on (`biorand_frame` asks; ~2.3 s at the start, before a game is started; 111 item ids,
  7.4 MB kept in memory for the run). Nothing derived from the disc is written anywhere.
- **Items no room has on its floor** (gunpowder 35, gunpowder arrows 36, ...): the item's display model (ITEM AFS file of
  its display id, as `coop_glue.c grant_model`), read at the room load and kept for the run. It is the same mesh as the
  floor models (vertex chunk 41 instead of 51, the same positions: checked for item 12), so the same size.
- **At the room load** (`itemmdl_glue.c itemmdl_room`, from `enemy_room_finished` after `bhFinishRoom`): a copy of the
  MLB in the spawn pool (`spawn_pool_alloc`, emptied with the next room set up), realized as `bhSetItmMdl` does, its
  textures uploaded (item textures carry their own CLUT: no palette bank of the room is touched; a texture the room has
  already is shared by its global index) and kept for the room's release (`spawn_keep_texlist`), O_WORKs from the room
  arena for at least the original's node count. The spot is moved up or down so the new model's lowest point is where
  the original's was (`rest_shift`; its nodes' rotations are not counted). A spot whose room effect or light follows a
  node the new model lacks keeps its own model.
- **Small models grow** (2026-12-15, `grow`, always on): a new model whose largest side is under 1.5 units (the
  grenade rounds about 1.7, the handgun bullets 2.3, the green herb pot 5.2; an ink ribbon or magnum bullets 1.0, the
  F. Aid Spray 0.5, keys and mixed herbs 0.3..0.9) is scaled up to 1.5, at most 1.6 times: its vertices, node
  translations and bounding spheres in the spawn-pool copy, once at the room load (no cost per frame; normals as they
  are, so it is lit the same). `rest_shift` then puts the grown model's lowest point where the original's was, so it
  grows up from its floor or shelf. A model with vertex chunks other than 51/41 stays as it is. The pickup's trigger
  and record are untouched; an item at its own spot is never scaled. The log line gives `size <largest side> x<factor>`.
  Mixed herbs (items 24-29: no floor record, their display model, a flat paper packet 0.3 across) always grow 4 times
  (2026-12-20, the user: 2.5 was still overlooked; 3.5 and 4 compared on a bench, a cabinet top and a desk: 4 reads
  clearly and stays on its surface).
- **Resting fixed** (2026-12-20; the user: herbs float): the extent (`extent_node`) restarted its lowest and highest
  point at the first vertex of every child node (a count of its own call), so a model of several nodes was measured
  by its last branch only (the green herb pot as y -2.88..-1.46 of -2.88..2.28), and `rest_shift` picked the side to
  align by the "bulk" of the original (a side above 0: y down), which aligned the tops of a green herb and of what
  replaced it: a mixed herb there hung 1.4 units above the floor (1.58 up, measured from the bugged extent). y is up
  (the player's floor is y 0; a green herb's record at py 3 reaches down to 0.12), so the lowest points meet now
  (moved -2.83 for a mixed herb at a green herb's spot); a spot tilted up to 15 degrees rests too (it was left as it
  was at any tilt; 4 and 8 degree tilts are common), a model with other vertex chunks is not moved. A tour of 72 room
  files of a seed-1 native run: 170 swapped spots, moves -2.83..+2.77, 23 not moved (tilted further, or other chunks).
- **Glint where the record has none** (2026-12-20; the user: replacement models without their glow): the glint is
  objitm.c's light sweep driven by the record's `aspd`, and every green herb's record has aspd 0 (the game's plants do
  not glint), so whatever BioRand put there showed without one (105 of those 170 spots, 62%: green herbs are the
  commonest pickup). Such a spot now gets the game's sweep from `own_glint` (every 80 game frames, Item Glint Brighter
  every 40, 8 frames of a light of 0.1 x 100, each spot at its own phase): `aspd` 100 so `bhDrawObjItm` lights it, its
  counters held in the game's sweep state (ct0 2, ct1 1) so objitm.c never ends a sweep and draws no `rand()` for it
  (as for a spot without a glint), mdflg 0x80 and `ayp` set every frame after the control; `unswap` gives the record's
  values back. Measured: the spot's brightest tenth 35 -> 46-48 for 2 frames every 40 (handgun bullets at a green herb's
  spot in 2/8), none before; the room's own pickups unchanged. Screenshots: `recvx-native-biorand/m6-shots/` (outside
  the repo).
- **A spot a script fades** (2026-12-20; found by M6's all-scenes sweep): a scene fades a pickup's model by the joints
  of the room's own model (`bhSetAlphaFadeObject`: first joint, count; `bhControlAlphaFadeObject` then sets each
  node's material alpha from its polygon list). On a swapped spot that read past the new model's node array: a NULL
  polygon list on x86_64 (all four scenes of RM_7050 with M6's seed 1, whose spot 0 now shows a key), a heap
  corruption on i686 (a crash much later, at RM_5010's load). The decomp asks `pc_itemmdl_fade` first: a swapped spot
  shows its own model again for the rest of the room (logged "faded by a script"). The old binary crashed on the same
  run's files the same way; with the hook both scenes play.
- **Lifetime**: the swapped spots' original `ML_WORK`s are put back before the room's textures are released
  (`spawn_release` from `bhReleaseMainTexture`, and on `njReleaseTextureAll`), so the room's own release is the
  original's and nothing points at the copy any more; every frame `itemmdl_check` makes sure a swapped spot's copy is
  still in the pool and its textures still kept (else it logs and shows the original again; never seen).
- Not in the Battle Game or a game without BioRand. Co-op: each side swaps its own room's records the same way (both
  play the same pack); nothing is sent.

**Tests (2026-11-21, Linux; job dir `itemmodels/`, not committed):** with the user's pack (seed 424710, copied by
symlinks into a temporary mods folder): a tour of 74 room files (70 spots swapped, none crashed), the cost of the swap per
room load: median 0.38 ms, 90th percentile 1.3 ms, at most 7.2 ms (117 loads); 60 room changes 0/11 <-> 0/7 every 25 game
frames with 240 Hz presents (Smoother Motion's in-between images), the status screen opened and closed, a pickup on the
swapped magnum spot (gives Magnum Bullets as with the setting off); a game over and Yes on the retry twice in 0/11; F2
Save Now and Load Game twice into 0/11. Texture entries and heap the same on each visit; no "released while shown". ctest
`parsers` (`pc_room_items` on crafted and cut rooms) also under ASan/UBSan.

## Native BioRand

The generator ported into the port itself (C++, no BioRand program; its plan and requirements are kept outside the
repo; M1, M2, ... are its milestones). The legacy screen above stays as **BIORAND LEGACY**, unchanged
in function, as the fallback.

**M1 (2026-12-19): the menu, the option definition, the configuration.**

- EXTRA: **BIORAND** (the native screen) and **BIORAND LEGACY** (what BIORAND did: the new menu's GAME SETUP with Game
  Type BioRand, or the legacy BIORAND screen). Both words are cut from the title texture's plates as BIORAND was:
  LEGACY's L of LOAD GAME, E G A of GAME, C of MODE SELECT (v 160), Y of EASY (`lobby_glue.c bl_letters`). Four rows
  (with BATTLE GAME) are set as the title menu's five-row layout (`ex_row_y`), above the copyright; three rows as before.
- (Replaced on 2026-12-24 by the tabbed screen, [MENUS.md](MENUS.md).) The native screen (`pc/glue/brn_menu.c`): a row screen of its own (`MS_RANDO`, title mode 30 `nb_screen`, both menu
  styles), RUN (`menu_layout.c`: Seed 0..2^31-1, RANDOM SEED, GENERATE locked "Not ready yet") and up to six categories
  `MC_RANDO_P1..P6` named and filled from the definition at the screen's open (`g_brn_rows`, `ML_RANDO` rows that
  `ui_rows.c` lists after `menu_rows[]`; GAME SETUP's virtual-row calls `setup_get` etc. pass them to `brn_row_*`).
- The definition `pc/biorand/data/cvx_options.json`: common's `RandomizerConfigurationDefinition` (camelCase), a first
  CVX option set (plan §4.3, 21 options on 5 pages), plus `internal.requires` (a row greyed while a switch is off). It
  is embedded at build time (`pc/CMakeLists.txt`: bytes in `gen/brn_options.inc`).
- `pc/biorand/core/brn_json.c` (reader: BOM, comments, trailing commas; numbers kept as text) and `brn_config.c`
  (definition model, values as step indices, fixed point at 1/10000 for percent and fractional ranges, no float;
  canonical writer: keys sorted, every option, `0.25`). Plain C99, so the game and a later C++ module share them.
  ctest `brn_config`.
- Translations: the definition's labels, descriptions and options are English keys in `tr_table.inc`; page and group
  labels are headings shown in capitals, keyed so ("DOOR LOCKS"). ctest `menu_tr` reads the definition.
- Saved in `<save>/biorand-native.json` (`{"seed":n,"config":{...canonical...}}`), written after each change.
- Not in M1 (deviations from the plan's M1): no loadable module `recvx_biorand` yet (nothing to generate: the menu
  links the small C core directly, +17 KB to the i686 image); Game Type in GAME SETUP and the legacy rows keep their
  names. Both come with the generator (M2).

**M2 (2026-12-19): the generator's plumbing.** GENERATE works end to end; every stage is still a stub that keeps the
game as the disc has it, so a run is a **vanilla-equivalent mod** (in preparation: nothing is randomized yet).

- **Where the code lives.** `pc/biorand/CMakeLists.txt` (added from `pc/CMakeLists.txt`, with `routing/`):
  - `biorand_gen` (static, position-independent, C++17, `-fsigned-char`): `core/` - `rng.h` (the route finder's
    `routing/rng.h` re-exported: one RNG, a stream per decision named by its stable name), `gen_log` (the log),
    `mod_builder` (the decisions, a sorted map: run.json lists them in name order whatever order the stages made them),
    `classic_randomizer` (the pipeline), `brn_json`/`brn_config` (M1's C core, compiled again here); `cvx/` - `disc`
    (the disc check) and `mod_writer` (the folder); plus `src/host/parse.c` (`pc_afs_count`/`pc_afs_entry`).
  - `capi.cpp` (`capi.h`): the C entry points; every C++ exception stops there. It holds the generator's only clock
    (the log's timings) and embeds `data/cvx_options.json` and `data/cvx_map.json` (`gen/*.inc`).
  - **`recvx_biorand`**, the module: `librecvx_biorand.so` (Linux, Android), `recvx_biorand.dll` (Windows), next to
    the program (Android: in the APK, Gradle's `targets`). Its C++ runtime is inside it and hidden (`-static-libstdc++`
    / mingw `-static` / NDK `c++_static`; `--exclude-libs,ALL` and a version script exporting only `brn_*`), and the
    game builds it with itself (`add_dependencies`). `package.sh` puts it into every desktop archive (stripped; the
    `-debug` archives unstripped), CI's Android debug archive too.
  - **`recvx-biorand`**, the tool (desktop builds, not packaged): `recvx-biorand --iso IMAGE --seed N [--config FILE]
    --out RUNS_DIR` (an ISO or a CHD through `pc_disc_*`; FILE a JSON options object, comments allowed, default all
    defaults) prints the run's folder. Exit 0 generated or already there, 2 usage, 3 the config, 4 the disc, 5 the
    generation, 6 writing; a failure's log is in `RUNS_DIR/failed-<id>/`.
- **Not in the i686 window.** The game loads the module with `SDL_LoadObject` only for a generation
  (`pc/src/host/brn.c`: at GENERATE, unloaded once its thread has ended), so its 3.9 MB (with debug info) are mapped
  outside the image. The game side (the dialog, Game Type, `brn.c`, the disc reader) grew `_end` by 8.3 KB
  (`0x3fc09c08` -> `0x3fc0bc68` on i686 Linux, of 4.0 MB headroom; the job's buffers are on the heap); the generator
  adds nothing to the image.
- **The C API** (`capi.h`, `BRN_API_VERSION` 2 (1 until `brn_prune_runs` took a list of runs to keep); the game refuses another): `brn_generator_version` ("0.1.0", bumped by
  hand whenever any decision can change: it is part of the run id; the git description is only in the log),
  `brn_config_normalize`, `brn_run_id` (`HashName(0, {"cvx-native", version, seed, canonical config})`, the disc not
  in it), `brn_decisions` (run.json without a disc: the golden test), `brn_generate` (blocking; `BrnProgress` with the
  stage, `cancel` polled between stages and attempts), `brn_prune_runs`. The disc comes through a callback
  `BrnRead(ctx, name, off, buf, n)` (ISO 9660 path; `buf` NULL: the size), so the game's own image is read (ISO, CHD,
  Android's imported one): in the game and the tool it is `pc_disc_file` (`src/import/chd.c`, over `imp_iso_find`,
  moved there from the Outbreak importer `ob2.c` with an ASCII compare in place of `SDL_strncasecmp`).
- **The pipeline** (`ClassicRandomizer::Run`): inventory, doors, locks, keys, items (dependency order), then the seeds.
  Each stage logs a section and its decisions; doors and keys run in `Attempts` (a `StageFailure` is logged as `retry:
  <stage> attempt N failed: <reason>` and retried with the next attempt number, which goes into its streams' names;
  after 20 the run fails). Now every stage records `"vanilla"` and why (off, or "asked for, not implemented yet"); the
  seeds are real: `seeds/{appearance,cast,enemies,voices}` = `Rng(seed, {"seeds", what}).Next64() >> 33`, one stream
  each, so no option moves another's (for M9's `enemy_opts` and the others).
- **The softlock check's limits** (the user's rule): the solver's **2,000,000 steps** per check decide, the same on
  every machine. Out of steps the route finder no longer accepts the route (the C#'s timeout did): `routing/route.h`
  `RouteFinderOptions::AcceptOutOfSteps` (default off; on gives IntelOrca's accept behaviour) makes `Find` throw
  `RouteOutOfSteps`, and the generator's `ClassicRandomizer::FindRoute` turns that into a failed attempt: the key stage
  retries with the next attempt's streams (`keys/a<attempt>`). There is **no time limit** (IntelOrca: steps only), so
  every machine gets the same run and a slow one only takes longer. `RouteFinderOptions::Interrupt` (asked at the
  check's start and every 4096 steps) exists only for cancel. Every check
  logs `keys: softlock check n: S of 2000000 steps, ok|softlock|out of steps` (a cancelled one its steps). The key stage is still a stub in M2: `FindRoute` is tested (ctest `biorand_golden`), used from M6.
- **The run's folder** `<mods>/biorand-runs/<id>/` (16 hex digits): `mod.ini` (`[mod]` name, kind, `disc = SLUS-20184
  <SLUS_201.84's hash>`; `[behaviours]` none; `[run]` generator, seed, id, `config = run.json`, `*_seed`), `run.json`
  (`{"config":...,"decisions":{...},"generator":...,"id":...,"seed":...}`, canonical, no game data: the run to share),
  `generation.log`, and the room files that changed (none yet). Written into `.tmp-<id>/` and renamed into place; a
  folder whose `mod.ini` carries the id is "already generated" (nothing done, its time renewed). A failure keeps its log
  in `failed-<id>/` (the newest failure only); a cancel leaves nothing. The disc check refuses an image without
  `SLUS_201.84` or with a broken `RDX_LNK.AFS` table ("This is not the NTSC-U disc ...").
- **The log** (`generation.log`, also on failure): the generator and port version, seed, run id, the canonical config;
  `== disc ==` (SLUS_201.84's size and hash, RDX_LNK.AFS's size, entries and table hash); `== map ==` (rooms, doors,
  item places, the data's hash); one section per stage with its decisions; `== write ==`; retries; `result: ok` or
  `result: failed: <why>`; timings on `time:` lines only.
- **In the game** (`pc/glue/brn_menu.c`, `pc/src/host/brn.c`): RUN has Seed, RANDOM SEED, **Difficulty** (GAME
  SETUP's, `recvx.ini newgame_difficulty`) and **GENERATE**: the module runs on an `SDL_CreateThread` (never the UI
  thread, so Android too) under a dialog "BIORAND - GENERATING SEED n", "Step k of 9" and a bar, CANCEL stops it at
  the next stage. Done (or already generated): the run becomes this game's mod pack (`brn_play`: `pack_select(<run>,
  NULL, brn_playing)`; `biorand_active()` stays 0, so nothing of the legacy BioRand applies) and a new game starts at
  that difficulty, as the legacy START does. A failure shows why and where its log is. Each title menu ends the run
  (`brn_game(0)`; `biorand_scan` selects the legacy pack again). After a generation succeeds every
  older run is deleted (`BRN_KEEP_RUNS` 1, the user's choice; a failed generation keeps the old run), except, since
  generator updates made old saves unloadable, those a save may still need ([BIORAND_NATIVE.md](BIORAND_NATIVE.md)).
- **GAME SETUP** (the M1 note): Game Type is **Standard / BioRand Legacy / BioRand**; the legacy category is
  **BIORAND LEGACY**. Game Type BioRand's START GAME runs the same dialog with EXTRA > BIORAND's seed and options
  (`<save>/biorand-native.json`) and starts the run. Not in the co-op lobby or the hub yet (their Game Type has two
  values; a native type left over from NEW GAME turns Standard there): co-op is M9. In a game, Game Type shows BioRand
  while a run plays.
- **glibc 2.34** (Linux): the module throws C++ exceptions inside itself, so `cmake/glibc_compat.c`'s
  `_dl_find_object` now finds the caller's object and its `PT_GNU_EH_FRAME` through `dl_iterate_phdr` when the system
  has no `_dl_find_object` (glibc < 2.35; i386 with the GOT as `eh_dbase`, as libgcc's own search), and it defines
  `arc4random` (2.36), which the static libstdc++'s `random_device` names. Checked with the system's lookup switched
  off: an exception thrown and caught inside such a module on i686 and x86_64. The module, the tool and the game stay at
  `GLIBC_2.34`.
- **Tests**: `biorand_golden` (`pc/biorand/tests/test_biorand_gen.cpp`: 5 seeds x 4 configurations -> run.json, one
  digest for all, the same on i686 and x86_64; canonical configs; run ids; retries; `brn_generate` over a made-up disc:
  the folder, "already generated", cancel, a wrong disc, pruning), `biorand_tool` (the tool's exit codes and a
  failure's log; with `RECVX_ISO` a run from the disc), `biorand_lint` (no `float`, `double`, `<random>`, `rand()`,
  unordered containers, `std::hash`, clocks or `time()` in `core/`, `cvx/`, `routing/`; comments and strings left out).
  The RNG's vectors are `biorand_routing`'s.
- **Proofs**: ctest on build (with `RECVX_ISO`) and build64, the network tests under `unshare -rn`; `biorand_golden`'s
  digest also on arm64 (static, under qemu). `identity_check.sh` old (main) vs new **without a pack**: i686 and x86_64,
  each native and `RECVX_NATIVE3D=0`, and i686 vs x86_64 (both renderers) - every frame, stream and sample identical;
  **with a copy of the user's legacy pack** (EXTRA > BIORAND LEGACY > START, then intro, play, door, tour): i686 native
  and x86_64 `RECVX_NATIVE3D=0`, identical. Nothing touches game logic (no decomp change; the native run's only effect
  is the mod pack it selects, which serves nothing yet), so no all-scenes sweep. The tool on the user's disc: a run in
  18 ms. Headless EXTRA > BIORAND > GENERATE and GAME SETUP Game Type BioRand > START GAME: the run made, the game starts
  with it, and its frame stream from the game's start on (1987 and 2037 frames of the opening) equals the old binary's
  vanilla NEW GAME's frame for frame (shifted by the menus' length). A missing module and an unwritable mods folder show
  their dialog and return to the screen. Windows x86/x64 (`recvx.exe`, `recvx_biorand.dll` exporting only `brn_*`,
  relocatable, outside the window) and the Android arm64 debug APK (`lib/arm64-v8a/librecvx_biorand.so`, 16 KB pages)
  build.
- **Deviations from the plan**: the module is `SHARED` (not `MODULE`: Gradle packs shared libraries) and loads at
  GENERATE, not when the screen opens (it is needed only then); the option definition stays linked into the game for
  the menu (M1's small C core) and the module has its own copy; `BrnRead` reads ranges of a disc file instead of
  returning whole files (`RDX_LNK.AFS` is 588 MB); the generator version is hand-bumped, without the git hash (the
  golden digest would change with every commit); no room pass yet (nothing to patch: M5 reads, patches and writes
  rooms one at a time); the solver budget (2,000,000 steps) and the attempt limit (20) are
  constants (`GenInput`, `ClassicRandomizer::MaxAttempts`), not yet `cvx_options.json` "internal";
  no free-space warning yet (a run is a few KB until M5); no `spoiler.txt`/`hints.html` (M9).

**M5 (2026-12-19): the start inventory and the items.** The first playable native run: GENERATE writes the rooms whose
items changed and a start inventory; key items and doors stay as the disc has them (M6, M8).

- **The options** (`pc/biorand/data/cvx_options.json`, staging's ids; 115 options on 5 pages; `tr_table.inc` rows).
  Since 0.7.0 one "Starting Weapons" replaces PRIMARY and SECONDARY WEAPON: `inventory/weapons/count` (Random, 0, 1, 2),
  `inventory/weapons/pool/<kind>` (one tick per weapon), `inventory/weapons/ammo/min|max` (for each of them); Random is
  the old draw with "none" possible in both slots, so the default runs stay the same. `items/hidden/keys` is gone (nothing
  read it). Old profiles are read as the new options (`brn_config.c` `old_value`):
  - INVENTORY: Starting Inventory (Knife Random/Never/Always, Min./Max. Starting Items 0..8), PRIMARY WEAPON and
    SECONDARY WEAPON (None + the 12 CVX weapons, `inventory/<slot>/none`, `inventory/<slot>/weapon/<kind>`), STARTING
    AMMO (`inventory/<slot>/ammo/min|max`, 0..800% of a full load, step 10%, default 100% / 200%), STARTING ITEMS
    (MIN.)/(MAX.) (`inventory/health/<k>/min|max` for the 10 health items, **0..1** (staging 0..10, see below),
    `inventory/ink/min|max` 0..32).
  - ITEMS: Item Randomizer (on, Hidden Key Items), WEAPONS (`items/weapon/enabled/weapon/<kind>`, 12), STACK SIZE
    (MIN.)/(MAX.) (`items/stack/min|max/ammo/<k>` and `/ink`, 1..the item's largest pickup), ITEM DISTRIBUTION
    (`items/distribution/ammo/<k>` for the 7 ammo kinds a weapon of the game fires, `/health/<k>`, `/ink`; 0..1 step
    0.05, default 0.5). M1's four coarse distribution rows (ammo, health, ink, gunpowder) are gone.
  - Not offered: staging's `items/weapon/initial/*` (a CVX weapon keeps the game's own load: classic writes none, and
    the room format's amount is ignored for two-cell weapons), documents (they stay, as classic's CVX controller has
    it), gunpowder (staging distributes `ammo/`, `health/` and `ink` only).
  - A canonical configuration is now about 6 KB: the game's buffers for it are `BRN_CFG_MAX` (16 KB).
- **The stages** (`pc/biorand/core/items.cpp`, from classic staging's `InventoryRandomizer.cs` and `ItemRandomizer.cs`):
  - Every draw is a decision's own stream: `inventory/size`, `inventory/knife`, `inventory/<slot>` (`/ammo`,
    `/ammo-type`), `inventory/pool/<kind>` (the amounts), `inventory/pool/round|take` (the stacks taken in turn);
    `items/weapons` and `items/weapon-slot` (Priority orders in place of staging's shuffles), `items/<place>/<flag>`
    (the item; `/amount` its stack). Integer only (percents permyriad, rounding half up).
  - **Slots** are the map's item entries (doors not randomized: `doorRando` not true), one per it_flg (or classic's
    globalId for a script's item without one). A flag in two places (a room seen again later: 4000 and 80C0, 7010 and
    A010, 22 flags) is one slot, decided once, named by its first place: one bit picked up is gone everywhere. Kept
    as the disc has them: key items (M6), documents, the side pack, entries marked `fixed`.
  - **The start inventory** (staging's): size min..max cells, the knife, a primary and a secondary weapon (not of one
    group) with a share of a full load and the rest as extra ammo of one of its kinds, then health items and ink
    ribbons a stack at a time from a group in turn until the size is reached. CVX's bag: 8 cells, a two-cell weapon
    takes two and goes first; **an item has one word at most** - the start block's PlItemTamaSet gives its count to the
    first word holding the item, so a second word of a health item would keep count 0, and such an item heals and
    stays (`sub1.c` takes an item away only when its count runs out); stackable items (ammo, ink, gunpowder) add up in
    their word (up to 999). Hence the health options 0..1, as classic's CVX inventory (one of each at most).
  - **The items** (staging's): weapons first, one of each enabled group the start inventory lacks, to normal-priority
    slots first (`priority: low` last), with the game's own load; then the distribution over the rest: ammo only of a
    weapon placed or carried, dealt out by the rates (since 0.8.0): a rate is a kind's share, and each slot in turn goes
    to the kind whose rate is highest for what it holds (Sainte-Lague), so a higher rate never gets fewer and the
    four grenade types share one rate. Before, as staging: per item `ceil(w / W * N)`, the fewest first, the last ones
    truncated, which took every rounding up from the item with the highest rate or number. Otherwise the C# as it is; only the random draws are the generator's:
    staging's one shuffle of the slots is a key per slot (`items/order`), and which slots an item gets - staging's
    DequeueAny, a random slot each - is a key per (slot, item) pair walked in key order, a pair winning while its slot
    is free and its item has count left: the same counts and the same chance for every slot, but a slot's item
    depends on its own keys (a shared draw sequence moved 246 of 256 slots for one step of one ratio). The stack is
    min..max of the kind's options (and the item's largest pickup).
  - run.json: `inventory/size`, `/knife`, `/primary`, `/secondary` (`{"extra","extraItem","item","load"}` or
    `"none"`), `/items` (`[[item, count], ...]`, in the bag's order); every slot `items/<place>/<flag>`:
    `{"amount","item"}`, a kept one with `"keep"` (why). The log has each decision with the item names and the room.
- **The room pass** (`pc/biorand/cvx/rooms.cpp`; disc data only at generation, nothing of it in the repo):
  - For every room file of a slot (its `rdts`): the record that gives the item (`record`) gets `type` = the item and
    `wrk_no` = its amount for ammo, ink and gunpowder (0, the game's, otherwise; classic's `GetCvPickupQuantity`); the
    record the room shows for it when another (`model`, the dragonfly wing's case) gets the item as `type` too, so
    "Show Randomized Item Models" swaps the model the player sees; script operands that give or check the item
    (`offsets`: Sv sb_id, CmpB sb_id ==, PlItemCheck, PlItemChangeM, FlrAtariSet2, as classic's `SetCvItemOpcode`) get
    the item; the slot's `nop` instructions become `0xF4` bytes (classic's CV nop). An offset that is no such
    instruction, or a record past the room's, fails the run ("The map data does not fit this disc").
  - The start inventory: a block inserted at the head of room 0/0's entry script (`RM_0000.RDX` scd0): `IfelCk`,
    `Ck ev_flg 1 clear`, `PlItemChangeM 145 X` (the Playing Manual's word) or `0 X`, `PlItemTamaSet X count` (u16),
    `Endif`; padded to a multiple of 64 bytes with a block that never runs (`Ck ev_flg 1` clear and set), so everything
    behind it keeps its alignment. Moved with it: `hed04`, the script table's other entries, and the entries of the
    model, motion and texture tables that lie behind it (the room block's records lie in front in every room: checked).
    The co-op guest's `pc_biorand_start_kit` (mod.ini `start_kit`) runs the same block.
  - Only files that changed are written. A file of the same size keeps the disc's compression: `cvx/lz.cpp LzSplice`
    re-emits the disc's own stream token for token and turns into literals only the tokens whose output or copy source
    holds a changed byte (an unchanged room gives the disc's bytes back exactly). Room 0/0 (its size changed) gets
    `LzCompress` (greedy, hash chains, window 8191; `rdx.py compress`'s format). Every file written is expanded again
    and compared before it is saved. The room archive's names come from the decomp's `rdx_files[]` at build time
    (`gen/rdx_names.inc`).
  - A default run: 120 room files, 316 MB (the disc's own size for them; room 0/0 +4%), about 6 s on the desktop.
  - mod.ini `[behaviours]`: all five (`rifle_ammo_stack`, `nosferatu_cure`, `box_key_items`, `script_weapon_skip`,
    `start_kit`), as the legacy packs (REQUIREMENTS §7).
- **In the game**: "Show Randomized Item Models" (`biorand_item_models_on`) is on in a native run too (`brn_playing`);
  nothing else changed: the room files come through the run's pack folder (M3), the start inventory through room 0/0.
- **The generator version** is 0.2.1 (0.2.0: every decision changed; 0.2.1: the Assault Rifle, SMG and MG bullets have the game's full loads 300/400/600 instead of classic's 255, so 100% is a full load). `BRN_API_VERSION` is unchanged.
- **Tests**: `biorand_golden` (new digest; a config with items off and a random knife; the made-up disc now holds a
  small room 0/0: RM_0000.RDX is written, its block is where it belongs, every offset behind it moved, the co-op scan
  finds its actions); **`biorand_sweep`** (each inventory and item option one step on 40 seeds, 200 for the proof:
  doors, locks, keys and seeds never move, an item option moves no inventory decision, a stack size step moves only
  amounts; a distribution step may move 10% of the randomized slots - since 0.8.0 about 1.4 slots in the
  mean run, 6 at most - and each rate is raised in steps: the item's share must not fall in any run, rate 0 places none,
  and every weapon found or carried has its ammo); **`biorand_disc`** (RECVX_ISO: a run from
  the disc read back - every slot's record, shown record, script operands and nops as run.json says, kept slots and
  records no slot names untouched, every written file expands and its model tables parse as the disc's, the start
  block and the co-op scan; the compression on all 205 rooms: an unchanged splice gives the disc's bytes, LzCompress
  expands back, 104.2% of the disc's size); `biorand_tool` (a disc run now has room files); `menu_tr` (the new rows).
- **Proofs**: ctest on build (with `RECVX_ISO`) and build64, the network ctests under `unshare -rn`; the golden digest
  the same on i686 and x86_64, and a run generated by the i686 and the x86_64 tool byte-identical (all 120 room files,
  run.json, mod.ini). `identity_check.sh` old (main) vs new **without a pack**: i686 and x86_64, each native and
  `RECVX_NATIVE3D=0`, and i686 vs x86_64 (both renderers): identical; **with a copy of the user's legacy pack** (EXTRA >
  BIORAND LEGACY > START; intro, play, door, tour): i686 native and x86_64 `RECVX_NATIVE3D=0`, identical. Co-op on the
  new build (no BioRand): `coop_items_check.sh`, `coop_join_check.sh`, `coop_roomchange_check.sh` pass. Headless in a
  native run (seed 1): the start inventory in the bag at the opening (`RECVX_ITEM_TRACE`); 16 slots in 13 rooms
  teleported to (`RECVX_TELEPORT` + `RECVX_WARP` at the pickup's trigger, the action button): every room shows each
  changed spot's new item ("Show Randomized Item Models", the shown record of 7060's sniper rifle spot and 4050's
  dragonfly-wing spot included), and the 9 pickups the scripted stand reached gave the item and amount run.json says
  (the other 7: the warp spot did not reach the trigger); on the final generator 9 slots in 9 rooms again: 9 of 9. A script-given item (2080's flame rounds) gave the
  game's own amount, as classic (until generator 0.6.1, below). **All-scenes sweep** (crash9370's `sweep.py` with every game a native run of seed 1, its rooms
  from the run's folder; cast swaps + imported looks, and extra enemies; i686 and x86_64; 3 workers each): i686 and
  x86_64 the same per config - cast: ok 451, timeout 40, battle-game 23, not-reached 2, 16 stalls (the harness's 16 of
  every earlier sweep), 7 more ok in a chain that went on after the ending's title (no longer the run), 2 crashes;
  extra: the same with ok 452 / timeout 39. The crashes: scene #3 (RM_0000 ev 0:16) in devcine's `run_block`, which
  runs a scene's script block at the offset devcine read from the disc's room file - the start inventory's block
  moved it by 128 bytes in the run's RM_0000 (the same scene on the run without its RM_0000: ok; RM_0000's six scenes
  started through the room's own script table, `RECVX_TEST_EVENT`, in a native run: no crash; a harness limit:
  devcine's catalogue should read a pack's rooms once a pack plays); and scene #471 (RM_9150 ev 0:10, `pc_patch_key`
  in `bhInitRoomChangePlayer`) in that post-ending chain, outside the run: the same chain crashes the same way in a
  plain game with the main build (`sweep.py` unchanged, old binary), so it is not M5's (a separate, older issue).
  Fixed 2026-12-20 for warps, 2026-12-26 for every door (`player.c` bhInitRoomChangePlayer; `crash_cases_check.sh` held).
  An earlier sweep of an intermediate generator (6 workers) had the same picture: ok 451 + 11, scene #3 only.
- **Deviations from the plan**: one slot per it_flg across places (the plan's per-place names would decide one bit
  twice); the health items' start amounts 0..1 (one word per item) and a start stack of one for items without a
  largest stack in the catalogue (staging's `Math.Min(amount, 0)` would add count-0 words); no `items/weapon/initial/*` options (weapons keep
  the game's load); staging's counting kept as it is, so a ratio step moves ~7% of the slots, not the plan's 3% / 1%;
  the Android memory and time on the tablet are not measured (no
  tablet run in M5).

**M6 (2026-12-20): the key items.** With the item randomizer on, the key items move too (a key stage before the
items, as staging runs KeyRandomizer then ItemRandomizer under `items/random`); doors stay as the disc has them (M8).

- **The stage** (`pc/biorand/core/keys.cpp`, classic staging's `KeyRandomizer.cs` at 9f86215): the map becomes a graph
  of common's route finder (`pc/biorand/routing`, unchanged): a node per room (`<key>|<name>`), START joined to the start
  room, an edge per in-game door (`oneway`, `noreturn`, `unblock`/`unlock` as staging's kinds; `blocked` and `locked`
  sides left out; the other side of an `unblock` without requirements), an item node per slot (labelled by its decision
  `items/<place>/<flag>`, so its random priority is its own), the requirements `item(n)`, `room(k)`, `flag(x)`. The
  route's seed is the stream `keys/a<attempt>`; a failed attempt (no route, a softlock, the solver out of its 2,000,000
  steps, 1000 dead ends as the C#'s limit) retries with the next. Every slot the route fills gives its key (run.json
  `items/<place>/<flag>`: `{"amount":1,"item":k}`); the item stage fills the rest (a vanilla key slot no key went to
  gets an ordinary item). The log has the route finder's own log (each node visited, each key placed and where), the
  segments, every check's steps.
- **Deviations from staging, each forced by CVX or its map** (IntelOrca: port as it is; the rest of the code is
  staging's):
  - **Two inventories.** CVX switches to Chris at the no-return door 7060 -> 70A0 (`segmentOrder` 2); Claire's bag
    never reaches him (only the item box is shared, and no route may depend on the player boxing a key for him). The
    rooms are split into segments at the no-return doors as staging's `GetSegmentTree` does (seed 1: 1000 70 rooms,
    7000 10 (the plane), 70A0 32 (Chris), A090 33); each key exists once per character, a requirement in a room takes
    its segment's character's copy, and a slot takes only its character's keys (group 2 Claire, 4 Chris; the map gives
    slots no group). So a key both need is placed for each: the Eagle Plate twice in all (classic's quantity 2
    without door rando; it routes as Removable, IntelOrca's kind, needing one at a time for Claire), the music box
    plate, the octa valve handle, the three proofs, the extinguisher. A flag in two places (4000 and 80C0) is one slot
    in its first segment's place (two edges made it a passage between Claire's and Chris's rooms).
  - **"Has the key" requirements.** The map's `requires2` lists are classic's (its ItemRandomiser walked them with a
    set of items had): one lock is listed on the door and on every item behind it (the Emblem Card on 8 entries, the
    Octa Valve Handle on 7). Routed as consumable, every entry took a copy of its own and the softlock solver tried
    every order of them: out of its 2,000,000 steps on 17 of 20 attempts of seed 1, the rest "softlock", no run. So
    the keys route as reusable (staging's discard keys: the game takes a key away after its use), the Eagle Plate as
    removable. With no consumable left the softlock check has nothing to order: it runs (as staging's) and proves
    reachability in 75..146 steps.
  - **Copies.** The catalogue's CVX `amount` counts copies (ReCvItemHelper's GetItemQuantity), not a pickup's stack: a
    key only one character needs is required that many times at its use (the Wing Object: the dragonfly takes four,
    so four are placed); one both need, once per character. A key slot gives the game's own amount.
  - A room's own `requires2` (classic's room `requires`: a key used there that opens no door of the map: 1050 the
    Padlock Key, 7050 the Bar Code Sticker, A0E0 the Octa Valve Handle) is one of staging's room flags (an edge to a
    node of its own), so the key is placed.
  - The Shotgun (no key, named by 8060's doors and items and A1A0's) is routed as a reusable key (classic placed it
    as one); the item stage then counts it as a placed weapon.
  - A room's `noItems` are keys its slots never get. Only 1000 has it, for the Hemostatic: its frame script starts
    Rodrigo's scene as soon as the Hemostatic and the Lighter are in the bag, so in the pickup itself, and with door
    rando the scene's `etc_idx = 0` with "at a trigger" still set from the pickup opened the cell block's door under it:
    a crash (generator 0.6.2; runs made before play the scene since: `pc_biorand_arms_skip`). A key needed in the room
    it lies in is fine otherwise: no other room script reacts to an item just by it being in the bag and sets a trigger.
  - A slot marked `fixed` keeps its key (the Airport Key, the Control Lever, the Blue and Red Jewels); a requirement
    of it is that slot reached. The Lighter and the Luger Replica, which nothing requires, keep their slots (the route
    would never place them: the game would lose them). Documents, special and unknown items keep theirs (as M5).
  - The other side of a door locked from one side (1080 -> 1090 `locked`, 1090 -> 1080 plain) opens from there only,
    staging's `unlock` (as a plain two-way edge the locked side was passable: the independent walk below found it).
  - Two doors joining the same rooms the same way (4100 -> 4120 by trigger 1, and by trigger 3 with the Emblem Card)
    are one edge, the one with fewer requirements (the graph has one edge per pair); the back side of a no-return door
    (70A0 -> 7060, no exit on the disc) is none.
- **The Gold Lugers** (the user: let them fire before they open their door). Retail can equip them for Claire
  (sub1.c `WeaponSet`: item 33 -> `wpnr_no` 7, dual-wielded, with model, motion, flash and sound) and fires them while
  they have rounds (RECVX_EQUIP 33 with 10: 10 -> 9 -> 8 -> 7, screenshots `lugers-*.png`); it only loads none: the
  pickup clears Claire's count (`GetItem`: `sb_id == 33 && ply_id == 0`), `getbulletmax[33]` and `itemdata[33].max` are
  0 (no reload, no ammo item). In a native run the pickup now gives 1..15 rounds (the catalogue's max; the slot's
  stream `<slot>/rounds`, run.json's amount of that slot): the generator writes them to mod.ini `[run] gold_lugers`
  (most such slots are given by a script, with no record's `wrk_no` to carry them), `biorand_glue.c pc_pickup_rounds`
  returns them only while a native run plays (`brn_playing()`; 0, retail, in any other game and in legacy BioRand),
  and the decomp's `GetItem` (`TARGET_PC`) sets the count. They stay key item 33: the 2080 door takes them whatever
  their count. Seed 4, headless: picked up in 10E0 as "Gold Lugers(33) 9", as run.json says. A co-op partner picks up
  its own copy the same way (both play the same run); nothing new is sent.
- **The generator version** is 0.3.0 (every key decision new); the golden digest `b394c94fd652e534`, the same on i686
  and x86_64.
- **Tests**: `biorand_keys` (`tests/test_biorand_keys.cpp`): N seeds generate (failures, attempts, every softlock
  check's steps), and an independent walk re-checks each run's decisions (plain code over the map, not the route
  finder: "has the key" requirements, the two inventories, no-return doors crossed when nothing else is left): every
  room the story reaches, the end room and every slot holding a key are reached; ctest runs 60 seeds. The proof:
  **10,000 seeds, 0 failed, 0 retries (every seed's first attempt), all 10,000 re-checked by the walk: 0 not reached;
  softlock checks 499,968, at most 146 steps (seed 9281), mean 107.** `biorand_sweep`: `items/random` may switch the
  key stage; no other item or inventory option moves a slot holding a key (the key route depends on none of them).
  `modpack`: `gold_lugers` parsed (1..255). Headless key pickups in native runs: the Padlock Key (1040), the Sp. Alloy
  Emblem (10E0), the Rusted Sword (1090) given as run.json says; the Gold Lugers loaded (above).
- **Proofs** (the final build): `identity_check.sh` old (main 9a5d6c6, built alongside) vs new **without a pack**, 8
  scenarios (intro play door fx water tour spawn movie): i686 and x86_64, each native and `RECVX_NATIVE3D=0`, and i686
  vs x86_64 (both renderers): every frame, stream and sample identical; **with a read-only copy of the user's legacy
  pack** (EXTRA > BIORAND LEGACY > START, item models off, offline): i686 native and x86_64 `RECVX_NATIVE3D=0`, intro
  play door tour identical. `coop_items/join/roomchange_check.sh` and `coop_lugers_check.sh` (Steve's Luger swap in
  3/10) pass under `unshare -rn`. ctest on build and build64, the network tests under a namespace. The golden digest
  the same on i686 and x86_64; the 10,000-seed `biorand_keys` run the same on both. Windows x86/x64 build.
- **All-scenes sweep** (crash9370's `sweep.py`, every game the native run of seed 1, cast swaps + imported looks +
  extra enemies in one configuration, i686 and x86_64, 3 workers each): the same per scene on both: ok 457, timeout
  40, battle-game 23, not-reached 3, 17 stalls (screens the harness does not close; counted HANG, as this build logs no
  vsync ticks), 1 crash: scene #3 (RM_0000 ev 0:16), the harness limit M5 named (devcine runs the disc's script offset;
  the start block moved it). RM_7050's four scenes crashed before the fade fix (x86_64; i686 corrupted the heap).
- **Found by the sweeps, outside M6**: RM_5010 ev 0:15 (the plane's Tyrant 2 scene) crashes at its room load
  (`SetMtnNormal` <- `bhInitRoomChangePlayer`) after a chain of 59 scenes (one worker's order with 4 workers); the same
  chain crashes the same way with main's binary and its own M5 run, and with the item models off: older than M6, not
  caused by its data. Fixed 2026-12-23, and not BioRand's: the game over's continue began as the runner asked for the
  scene, and the continue's own room used up the warp's motion reset (`cheat_warp_arrive`, since replaced by `player.c` bhInitRoomChangePlayer), so the scene's room posed
  the player from a freed set. Only a warp (F2, F6, test scene) could do it, no door of the game; one asked for while
  the game over ran got stuck. Warps now wait for the game to be back (`pc/tools/retry_check.sh`). RM_7050 ev 0:15
  stalls the harness (a screen it does not close) with main's binary and M5 data too: left open.
- **Not in M6**: door rando's amounts (the Eagle Plate 3, the music box plate 2: M8); a key given by a script slot
  keeps that script's own conditions (as M5).

**M7 (2026-12-20): runtime door locks and the lock randomizer.** Doors a run locks stay shut in the game until their
condition holds, and with **Randomize Locks** (and the item randomizer) more doors need one of the game's door keys,
which the key route then places.

- **The stage** (`pc/biorand/core/locks.cpp`, classic staging's `LockRandomizer.cs` at 9f86215, and the lock part of its
  RE1 controller's `GetMap`): which doors may take a lock (staging's map data `allowedLocks`, see below), keep the box
  route clear (`KeepBoxRouteClear`: a keyless route from the start to a box room; none exists in CVX's map, the cell
  block's exits need keys, so it does nothing), keep the route itemful (`KeepRouteItemful`: from the start and behind
  every no-return door a keyless walk until two item spots; where it gets stuck a lockable door is forced open), then
  `RandomizeLocks`: the pairs in key order (`lock-priority` first) take a lock while the count is under the ratio's share
  of all door pairs, a lock's key one of the keys both sides allow; `SetDoorLocks` writes them. Staging's one "lock"
  stream is a key per entity (`Priority`): the box route by its rooms, a forced door by its start room and door, the
  pairs' order by the pair, a pair's key by the pair and the key. A pair is a decision named by its lower door,
  `locks/<room>:<door>`: `{"doors":[A,B],"flag":F,"id":k,"key":I}`; `locks` is the count (or `"vanilla"` when off).
- **What it hands on**: the key stage routes a locked side with its key as a requirement (`ClassicRandomizer::Requires`);
  the game gets mod.ini `[locks]`, one line per door trigger of every room file of the place (`host/modpack.h`):
  `blocked`, `side F` (locked from this side until ev_flg F), `unlock F` (using this side sets F), `key I F HOLD`. A
  lock id k has the flag `FreeFlag(k - 1)`: the free, saved ev_flg bits 463..699, 701..803, 805..962 in order (no retail
  script and no C code uses them; docs/modding/ROOM_FORMAT.md "Flags"), a generic key's hold flag after the 254 lock ids.
- **Retries** (plan §3.5): when every attempt of the key stage fails, the locks move to their next attempt (their streams
  named `locks/a<n>/...`), up to 20 layouts; the log says `retry: locks attempt n failed: ...`.
- **In the game** (`pc/glue/doorlock_glue.c`; decomp `TARGET_PC` hooks in `hitchk.c bhCheckExmAtari` for a door trigger,
  type 0, and a message trigger a script turns into a door, type 3, and in `event.c bhPlItemLost`): a locked door shows
  the game's own message and does not open: "It's locked." (a key lock without the key, RM_5000's), "It's locked from
  the other side." (RM_3030's), "The door is locked. I can't open it." (blocked, RM_3100's); using the open side of a
  side lock, or a key lock with the key in the bag, sets the flag and says "You've unlocked the door." (RM_3000's); the
  next use opens it. Texts are the room messages in the player's language (the translation's room text, else the
  disc's), shown as a message trigger shows one. The key stays in the bag while one of its locks is shut: a room
  script's `PlItemLost` of it (its own door in the game) is held back and noted in the hold flag, and the last of its
  locks takes it. Every hook is a no-op unless a native run plays (`brn_playing`) and its mod.ini has `[locks]`: no
  other game and no legacy BioRand pack is touched.
- **Saves**: the flags are ev_flg bits, saved with the game: a save made after "You've unlocked the door." holds ev_flg
  600 (headless, `RECVX_CHEAT_SAVE`; the save's ev_flg block read back). A save of a native run loads today without the
  run (each title menu ends it): its locks then do nothing. **M9** must make a loaded save of a native run play that run
  again (pack selected, `brn_playing`), so its `[locks]` apply with the flags the save carries.
- **Co-op**: the lock flags are ordinary ev_flg bits, which co-op's flag diff (`coop_glue.c diff_flags`) sends to the
  partner as any world flag, so both sides would see an unlock. Co-op cannot play a native run yet (the lobby's Game
  Type has no native BioRand; M9), so the locks never act in co-op today; M9 must check it with `coop_*_check.sh`.
- **Deviations from staging, each forced by CVX or its map** (IntelOrca: port as it is):
  - **The generic keys.** Staging's lock keys are the catalogue's `discard` items; classic's CVX helper names none, so
    `cvx_map.json` marks the door keys: Silver Key, Gold Key, Key With Tag, Padlock Key, Mining Room Key, Sterile Room
    Key, Turn Table Key, Chem. Storage Key (`pc/tools/biorand_cvx_map.py DISCARD`). Not the Airport Key (its slot is
    fixed), the Crane Key (no door), the Machine Room Key (no slot in the map), cards, plates, puzzle objects, nor the
    unused Crest Keys (no inventory icon: checked in the game). A CVX room script takes such a key away at its own door,
    which staging's game never does to a discard key; hence the hold above (the route counts the key as reusable, M6).
  - **Which doors may take a lock** (staging: the map's `allowedLocks`): the CVX map has none, so a door may take every
    generic key when it is a plain exit by its trigger (id below 255, no kind, requirement, condition, door-rando filter
    or `randomize: false`, not a segment end) between two rooms not tagged `exclude` (story rooms); 62 of the 166 pairs.
    No area tags: every generic key may lock every such door (staging's door-rando branch, not RE1's areas).
  - **Vanilla locks stay.** CVX's locks are room scripts, which the lock stage cannot take away, so staging's "Keep
    Original Locks" is no option (0.5.1). A pair the game locks itself (an item requirement on a side, or locked/unlock) counts
    towards the ratio, as staging's pairs with a LockId: 44 of the 166 pairs, so the ratio must exceed about 0.27 for
    any new lock. The default ratio is 0.4 (staging's 0.25 would add none); ~22 new locks.
  - **Only with the item randomizer.** Staging locks doors without it too (its keys then where the disc has them, no
    route checked: a key could lie behind its own lock). Here Randomize Locks needs Randomize Items (greyed without it).
  - The lock limit rounds half up (staging: banker's rounding); the lock stage retries with the key stage (above).
  - A key lock opens with the key in the bag at the first use (with "You've unlocked the door."), not through the item
    screen's Use: CVX's own key doors want the key used at a floor trigger the room's script reads, which a generated
    lock has not.
- **Fixed in M6's code on the way**: two doors joining the same two rooms (5010 <-> 5020) are one route edge, the one with
  fewer requirements; with two different locks on them (as many requirements) both directions now pick the same one (the
  lower requirement text), so the graph never gets two inverse edges with different requirements.
- **The independent walk** (`test_biorand_keys ... locks`) needs a lock's key in hand at both of its doors; it now also
  takes a door whose target names a room only (80F0 -> "80E0") as two-way, as staging's `GraphBuilder.Door`: the other
  room is a story room (`exclude`) whose own exit the map does not list (RM_7140's trigger 1 leads to 80F0 on the disc);
  a lock on 80F0's side had made the walk stricter than the route.
- **The generator version** is 0.4.0; the golden digest `61d0059b06392ac8` (the lock case is now ratio 0.5: a ratio of 1
  locks every lockable door, and no layout leaves a route), the same on i686 and x86_64. With the lock randomizer off
  every decision equals 0.3.0's (seed 5 on the disc: 342 of 342).
- **Tests**: `biorand_locks` (`test_biorand_keys 30 1 30 locks`: 30 seeds with locks, each re-checked by the walk);
  `biorand_sweep` sweeps the lock options too: one step of `locks/ratio` each way moves no
  inventory decision, door or seed, and a run whose key slots stayed keeps every other slot (an item decision moves only
  through the keys); `modpack` (`[locks]` lines: the four kinds, hex rooms, 15 malformed lines, the table's limit);
  `biorand_golden`.
- **Proofs**: `identity_check.sh` old (main 5814a3d, built alongside) vs new **without a pack**, 8
  scenarios (intro play door fx water tour spawn movie): i686 and x86_64, each native and `RECVX_NATIVE3D=0`, and i686
  vs x86_64 (both renderers): every frame, stream and sample identical; **with a read-only copy of the user's legacy
  pack** (new menu: EXTRA > BIORAND LEGACY > OVERVIEW > START GAME, item models off, the scenarios' presses 60 frames
  later): i686 native and x86_64 `RECVX_NATIVE3D=0`, intro play door tour identical (the legacy game plays the pack;
  its door scenario does not reach the door with the shifted presses). **10,000 seeds with locks (the
  default ratio 0.4): 0 failed, all 10,000 re-checked by the walk: 0 not reached**; 22 locks per seed; softlock checks
  545,274, at most 183 steps (seed 1968), mean 129; the first lock layout and key attempt held on 8,676 seeds, the
  worst seed took 81 key attempts over 5 lock layouts (5956); i686 and x86_64 the same line for line. Below the
  default: at ratio 0.5 (100 seeds) 0 failed, worst 141 attempts; a ratio of 0.65 or more leaves no layout a route
  (100 of 100 failed before the lock retries; generation then fails after 20 layouts with the key stage's reason).
  `biorand_sweep` (lock part, 10 seeds): +0.05 moves 10 lock decisions per run (32 at most, a run whose layout moved),
  17 key slots and 16 other slots on average (all through the keys); staging's "Keep Original Locks" off moved
  nothing and is no option since 0.5.1.
  **Headless in a native run** (EXTRA > BIORAND > GENERATE, mod.ini `[locks]` lines added by hand): `1060:8 = side 600`
  refuses 0/6's door to 0/7 with "It's locked from the other side." (`doorlock: 1060 trigger 8: locked from the other
  side`); with `1070:0 = unlock 600` the door's other side in 0/7 says "You've unlocked the door.", then opens, and back
  in 0/6 the door opens to 0/7; `1060:8 = key 72 601 602`: without the Key With Tag "It's locked.", with it "You've
  unlocked the door." and through; the key's own use in 3/7 (unlock cheat at its floor trigger, the room script's
  `PlItemLost 72`) is held back while the lock is shut (`item 72 kept`), and opening the lock then takes it from the
  bag (`its last lock opened, the game had used it: taken`). Save: `RECVX_CHEAT_SAVE` after the unlock wrote a save
  whose ev_flg block holds bit 600. The generated seed-1 run's own mod.ini: 22 locks, 58 lines. Co-op on the new build
  (no BioRand): `coop_join/items/roomchange_check.sh` pass under `unshare -rn` (23 checks).
  **All-scenes sweep** (crash9370's `sweep.py`, a copy with config "both": cast swaps + imported looks + extra enemies
  in one, every game the native run of seed 1 with locks; 3 workers each): i686 and x86_64 the same per scene: ok 457,
  timeout 40, battle-game 23, not-reached 3, 17 stalls (screens the harness does not close), 1 crash: scene #3
  (RM_0000 ev 0:16, devcine's run_block at the disc's script offset: the harness limit M5 named) - M6's picture
  exactly. The 2-hour job limit stopped both drivers with 11 scenes left; those ran afterwards in chains of their
  original workers' settings (the counts include them). A key's hold acted in 6 scenes (their scripts' PlItemLost of a
  lock key); one of them stalls (#337, RM_7050 ev 0:11) and stalls the same alone with the run's [locks] removed: not
  the locks'.
  ctest on build (with `RECVX_ISO`) and build64, the network tests under `unshare -rn`: all pass (95 / 96; the CHD
  tests skip without a CHD), the network tests 6 / 6 each. Windows x86/x64
  (`--target recvx`) build.

**M8 (2026-12-20): the door randomizer.** With **Randomize Doors** (now on by default) the doors lead to other rooms:
the game is built in segments that end at the story's no-return transitions, each grown door by door from its start
until it reaches its end, the loose doors then joined back to each other (locked from one side) or sealed. The locks,
the key route and the items then work on that layout; the room files get the new exits.

- **The stage** (`pc/biorand/core/doors.cpp`, classic staging's `DoorRandomizer.cs` at 9f86215; its classes and functions
  by name: Randomize, GetPieces, CreateSegments, Distribute, TakeRoom, RandomizeSegment, ConnectAnotherDoor,
  ConnectBackDoors, FindConnectBackDoors, PickUnconnectedDoorForSegmentEnd, DistributeLocks, Segment, RoomPiece,
  RoomPieceDoor): pieces of rooms joined by doors that never move; the segment-end pieces (the plane, Claire's
  capture, the lift to Antarctica) a pool in random order, `doors/segments` = N using N-1 of them (1: none) and the
  unused ones' rooms removed; the start (1000) and the end (A1E0, the Alexia fight) pieces; the box rooms, the hub rooms
  (the most doors) and `doors/rooms` (a share of the pieces) dealt to the segments; each segment grown from its start
  (ConnectAnotherDoor with a free door kept open), joined to its end piece at one of the deepest loose doors (tagged
  lock-priority), grown on from the end piece's doors, its loose doors connected back to each other (a lock: "unlock"
  on one side, "locked" on the other) and the rest sealed; the rooms a segment does not use go to the next one's
  bucket, the last one's leave the game; with Randomize Locks, DistributeLocks (each segment its own generic key, the
  others shared by 1..3 segments: a door's allowed keys). The random numbers are the generator's: every shuffle and pick
  is an order by a per-entity key named by the attempt, the segment and the step (`doors/a<n>/<seg>/connect/<step>/from`,
  `.../to`, `/end-door`, `/end-target`, `/loop`, `/enders`, `/hubs`, `/rest`, `/distribute/<what>`, `/bag/...`,
  `/locks`): the growth is step by step, so its knock-on effects stay in the door stage and the stages after it
  (REQUIREMENTS §10's exception).
- **What it hands on**: a copy of the map as the stage leaves it (staging edits its map in place): the moved doors'
  targets, door rando's locks (`kind` unlock/locked + `lockId`), the sealed doors (`kind` blocked, `sealed`), the rooms
  no segment uses gone, every used room tagged `segment-<n>`; the lock, key and item stages read that map
  (`ClassicRandomizer::Map()`, the map entries' `doorRando` filter on). run.json: `doors` (the connections),
  `doors/<room>:<id>` = `{"target":"ROOM:id"}` (with `"kind"` and `"lock"` for door rando's own locks) or `"sealed"`,
  `doors/removed` (the rooms out of the game), `doors/segment/<n>` (`start`, `end`, `rooms`). The room writer gets
  `ModBuilder::DoorWrites` (room, the door's index in the map, the target room's key = its case, the entry position).
  mod.ini `[locks]`: a sealed door `blocked` in every room file of its room (doorlock_glue.c: "The door is locked. I
  can't open it."), door rando's locks `unlock F` / `side F` as M7's (lock ids 1..254 from door rando first, the lock
  randomizer's after them).
- **Retries** (plan §3.5): a door layout that fails (a segment that cannot reach its end; a kept room the start cannot
  walk into, below) is tried again with the next attempt's names; when every lock layout (with Randomize Locks) or
  every key attempt fails on a layout, the doors move to their next layout; 20 layouts at most. A key attempt that dead
  ends with no key missing (every stuck door waits for a room the route cannot reach) ends the key stage's attempts at
  once, as no placement of the keys gets further (ours: also without door rando, where it only shortens a failing
  attempt's way to the next lock layout).
- **Deviations from staging, each forced by CVX or its map** (IntelOrca: port as it is; the rest is staging's):
  - **Story rooms stay with their neighbours.** A room tagged exclude (classic's doorRando category "not door-randomized")
    keeps its doors, and the doors of other rooms into it stay too: such a door joins the two rooms into one piece as
    staging's randomize:false does (RE1's map marks both sides; CVX's names the room). Pieces are joined both ways (4080's
    door to "4000" is known on one side only; staging's walk from one side would have made two pieces sharing rooms).
  - **One-sided doors stay.** A door locked from one side (kind locked) and an unblock door, with their other sides,
    are never moved: CVX's one-sided locks are room scripts on both triggers tied to the vanilla pair (RE1's are lock ids
    the map moves with the door). The far side of an unblock door is shut until opened from there (staging's maps mark
    it blocked; CVX's does not).
  - **Script-only doors stay** (id 255 and up: 20C0's ladder, 3040's, A0A0's fall into A0D0, a forced story event): the
    game has no trigger its lock could hold shut, so such a door could be neither locked nor sealed (M7's open point;
    no hook in bhSetDoorCall is needed).
  - **The segment ends are story transitions inside a piece** (6000 -> 7000 the plane, 7060 -> 70A0 Claire's capture,
    8080 -> A090 the lift: randomize false), not doors door rando connects: such a piece is a segment ender, and its
    doors behind the transition (in the rooms its no-return door leads to) are staging's segment-end doors, the next
    segment's way on. They stay two-way: staging makes its segment-end door no-return and its far side blocked, which
    the transition already is.
  - **A piece is not always open inside** (a story transition, a one-sided door kept): a door is a way in only when every
    room of its piece can be walked into from its room (keys aside); a piece whose own fixed doors need a room joins a
    segment only once that room is used there (40D0 -> 40E0 needs 40C0; as staging asks of a door's requirements before
    it connects out); a key the game keeps in its slot (priority fixed: A100's jewels) counts as its room; a finished
    layout in which a kept room cannot be walked into from the start (keys aside) is retried.
  - **Two visits of one place** (7070 and A070, "twin"): no room gets doors into both. A door whose target a story exit
    takes as its own ("as": 20E0's submarine arrival takes 5050:0's and sets no room case) leads to a case-0 room only.
  - **Sealed, not self-looped**: a door left unconnected gets a `blocked` lock (the plan's A1); staging locks it for good
    (lock 255) or makes it a door into its own room.
  - Staging's RE1 map tags connect-out / connect-back and noUnlock doors; CVX's has none, so those branches are ported
    but idle (and, with every unblock door kept, so is ConnectAnotherDoor's shouldLock).
- **The key stage with door rando** (`keys.cpp`): Claire's game all the way (classic's door helper keeps her from
  becoming Chris at 70A0: one inventory, no character split); the catalogue's amounts are the copies in the game
  (classic's GetItemQuantity with RandomDoors: the Eagle Plate 3, the music box plate 2, the octa valve handle 2, the
  wing object 4): a key one entry requires is needed that many at once (the dragonfly's four wings), any other one at
  each use, and the copies the route does not place go into open slots of their own (`keys/a<n>/extra/<item>`); the
  Eagle Plate routes as reusable (common's `RouteFinder.GetRemovableKeyCount` counts the plates a door needs along the
  cheapest way back to the start whatever else that way needs, so door rando's layouts often made a removable key's door
  free before any plate was placed - the independent walk found it, seed 504; reported to IntelOrca; the game's plate is
  still removable); an entry that requires a room the run removed is never reached (staging's `roomNodes[...]` would
  throw); a door whose other side is out of the game (A0F0's story exit to A200) is one way; the far side of an unblock
  door is no edge (opened from the unblock side).
- **The lock stage with door rando** (`locks.cpp`): door rando's locks are read from the map (staging's LockId) and
  their pairs count as locked (restricted: their lock ids are reserved); a door may take only its segment's generic keys
  (the map's allowedLocks from DistributeLocks); door rando's locks have an empty list, so they stay;
  a lock taken away (the box route kept clear) leaves the door's own requirements (its room script's lock: staging
  clears them, in RE1 they are its lock); the sealed doors' `blocked` lines are written with the lock randomizer off too
  (REQUIREMENTS §3: the game enforces door rando's locks whenever door rando is on).
- **The room writer** (`pc/biorand/cvx/doors.cpp`, classic master's `Rdt.SetDoorTarget` CV branch, `OverrideDoor`,
  `PrependOpcodes`/`AppendFrameOpcodes`, `RECV/ReCvDoorHelper.cs` Begin/End, `ScdCondition.GenerateCv`): for every room
  file of a moved door: its trigger record (a native door, type 0) and every EtcAtariSet2 that makes it a door get the
  target's stage, room and entry position; its script exits (offsets: SetDoorCall, RoomCaseNo, RoomSoundCase) the
  target and its case; a door without script exits in a file gets classic's override (in the frame script, "player at
  the trigger: case, SetDoorCall", under the door's condition) and the early block that sets the case once a native door
  transition through it has started; the "as" exit (20E0's submarine arrival) takes 5050:0's target; with door rando
  the rooms' door rando nops. **Generalized mirroring**: a place is one map room with all its room files (1020/1021,
  1030/1031, 5000/5001, 5010/5011/5012, 7050/7051, ...), so every write goes to each file the door is in - classic's End
  (MirrorDoorTargets 1021 -> 1020, 1031 -> 1030) is that. Begin is ported whole with classic's on/off conditions:
  always (with or without door rando) Rodrigo's lighter and gift, the first-visit cutscene rooms (every door leads to
  1021 and 1031, which pass to 1020 / 1030 for the graveyard and Steve cutscenes on the first visit and return), Steve's
  handover given by 1031 (the item of slot `g1000`, retried until taken), the palace hall reload 2021 -> 2020 until the
  ID card door is open, 1070's window, 3050's Steve/Alfred scene, 5000's Steve, the Sq. Valve Handle in A100, 8170's
  gift; without door rando 1010/1050's case choice, 3060's ladder, 4080/40F0's 4011 condition; with door rando the
  flags of 20E0, 5040, 4080, 6000, 8080, 80A0, the Chris switch in 70A0 removed and A1C0's security card gated by
  A1E0's gold dragonfly door. Blocks go to the heads of scd0 (flags) and scd1 (early blocks); the overrides to the end of
  scd1 in front of its End when the room has events, else behind the early blocks (classic's AppendFrameOpcodes),
  each padded to 64 bytes (rooms.h `InsertBlock`; the room's data keep their alignment).
  Deviations: the padding; a native door record is written also for a door with script exits (classic only without:
  7050's trigger 2, 8090's 0 are records the script switches on later, which led to the vanilla room - the leak check);
  altId's record and EtcAtariSet2s too (A070's trigger 1); a door with script exits gets an override when nothing starts
  them any more (no native record and no instruction asking for the trigger once the door rando nops are in: 10B0's
  trigger 11, whose first-visit event and later door the room's nop removes - classic gives it none, so it never opened:
  the door walk found it); no override for a script-only door (it would never fire); Begin's Sq. Valve Handle patch in
  A100 gives way to the run's item when that slot is randomized; Begin's edits are skipped for a file the disc lacks
  (the golden test's made-up disc); `InsnLen` gives an unknown controller sub-command length 1 (as `rdx.py`).
- **The generator version** is 0.5.0 (every decision of a door run new; without door rando only the attempts that dead
  end move); the golden digest `779d6dbf388e7b20`, the same on i686 and x86_64. **Default**: Randomize Doors on
  (`cvx_options.json`), as the plan's default after M8.
  0.5.1 drops the option "Keep Original Locks" (`locks/preserve`): it could change nothing in CVX (above; door rando's
  locks carry an empty `allowedLocks`). Only run.json's configuration text differs, so the digest is `de530c9f5f036de6`
  (both arches); the generation logs of 40 seeds with locks and 40 with doors and locks equal 0.5.0's line for line.
- **Tests**: `biorand_doors` (`test_biorand_keys 100 1 100 doors`) and `biorand_doors_locks` (`... 40 1 40 doors,locks`):
  every seed generates; from run.json alone (a map rebuilt from the door decisions, not the door stage's) the
  independent walk through doors, door rando's locks, the lock randomizer's locks and keys reaches every kept room, the
  end room and every slot holding a key a kept room requires; and the door checks: no stale exit (every in-game door of
  a kept room moved by a decision, sealed, or never moved with its target kept), no door into its own room, no room with
  doors into both visits of one place, every connection named from both sides, no more than 1024 `[locks]` lines.
  `biorand_sweep` sweeps the door options (with door rando on): one step of `doors/rooms` each way and one segment less
  move no inventory decision and no seed. `biorand_golden` (`{"doors/random":false}` is the door-free case now).
  `biorand_disc` (RECVX_ISO, the writer's own test: hand-made door decisions written into the disc's files and read
  back byte by byte, the blocks parse, everything else as the disc). `pc/tests/biorand_leaks.py RUN_DIR` (RECVX_ISO):
  every exit of every room file a run wrote leads where run.json says (or is a door never moved, a kept story exit, a
  reload of its own room). `pc/tools/brn_door_walk.py`: the headless door walk.
- **Proofs** (the final build):
  - **10,000 seeds with door rando** (`test_biorand_keys 10000 1 10000 doors`): 0 failed, all 10,000 re-checked by the
    walk: 0 not reached; 0 stale exits, 0 self-loops, 0 rooms with doors into both visits of a place, every connection
    named from both sides; 0 sealed script-only doors; at most 65 `[locks]` lines; softlock checks 22,463, at most 119
    steps (seed 4507), mean 79; door layouts retried 4,185 times in all (the first key attempt held on 9,610 seeds, the
    worst seed 23 key attempts); i686 and x86_64 the same line for line. **With Randomize Locks** too (2,000 seeds): 0
    failed, 0 not reached, at most 101 lines, worst seed 401 key attempts (seed 33, 20 lock layouts on a door layout).
    About 30 ms a seed without the room files.
  - **Leak check on the disc** (`biorand_leaks.py`, the room files of 20 generated runs, seeds 1..20, defaults): 0
    leaks in about 500 exits each.
  - **Door walks** (`brn_door_walk.py`, seeds 1..20, 11 doors each, 4 games at once): 220 doors walked, 210 landed in
    the room and case run.json says (some of them a door rando lock's open side: "You've unlocked the door." and then
    through), the other 10 led into 1031 and were in its first-visit cutscene room 1030 at once (classic's
    AddFirstVisitCutscenes: as designed); 0 into another room, 0 the harness could not use. Found on the way and fixed:
    10B0's trigger 11 (no override), the native records of doors with script exits (the leak check).
  - **Story rooms through randomized doors** (a game of 6,000 frames after each door): Steve's 1031 (the first visit in
    1030; walking on plays Steve's scene and his handover gives the run's slot `g1000` item, "You've taken the
    Briefcase."), the graveyard 1021 (1020 on the first visit), Alexia's hall A200 (two doors), the end room A1E0, the
    hangar 5010 (the plane's piece), the crash site 7000 (behind the plane), the vehicle bay 7060 (Claire's capture),
    the lift corridor 8080: every game ran to its end, no crash.
  - `identity_check.sh` old (main b97923d, built alongside) vs new **without a pack**, 8 scenarios (intro play door fx
    water tour spawn movie): i686 and x86_64, each native and `RECVX_NATIVE3D=0`, and new i686 vs new x86_64 (both
    renderers): every frame, stream and sample identical; **with a read-only copy of the user's legacy pack** (new menu,
    `--dev`: EXTRA > BIORAND LEGACY > OVERVIEW > START GAME, the pack's seed string in the ini): i686 native and x86_64
    `RECVX_NATIVE3D=0`, intro play door tour identical, the pack's room files served. The game's side of M8 is only the
    test aid `RECVX_BRN_RUN`, the room case on the noclip log line and, after these runs, devcine's scene start (below:
    a `--dev` / `RECVX_TEST_SCENE` path no scenario takes); no decomp change.
  - **devcine reads a pack's room file** (`devcine_glue.c relocate`, dev tools only): the scene list is read from the
    title's room files (the disc's), and run_block ran a scene's block at the disc's offset, which a pack moves (M5's
    start block; now Begin's and the doors' blocks in many rooms): the first sweep's chains crashed in `run_block` ->
    `bhCk` on x86_64. A scene started while a pack plays is now found again in the pack's room file; the old harness
    crash of scene #3 (RM_0000 ev 0:16, M5-M7) is gone with it.
  - ctest on build (with `RECVX_ISO`) and build64: all pass (97 / 98; the CHD tests skip without a CHD), the network
    tests under `unshare -rn` 6 / 6 each. Windows x86 / x64 (`--target recvx`, with `recvx_biorand.dll`) build.
  - Generation on the desktop: about 10 s a run (the door stage 4 ms, the keys 16 ms, the room files the rest: about
    140 files, 396 MB; a run without door rando now 360 MB, Begin's always-on edits); on the tablet 19.9 s (since M10: 3 s and 6.5 s, below).
  - **All-scenes sweep** (crash9370's `sweep.py`, a copy with config "both": cast swaps + imported looks + extra enemies
    in one; every game the native run of seed 1 with door rando (`RECVX_BRN_RUN`); 3 workers each, scenes 0..270 and
    271..540 as two jobs per architecture; the final binaries): i686 and x86_64 the same per scene: ok 455, timeout 39,
    battle-game 23, not-reached 5, 18 stalls (screens the harness does not close: RM_1020, 1090, 2070, 3130, 6080, 7050
    x2, 7180, 7181, 8010 x3, 9040, 9080, 9160 x3, 9310), **0 crashes** (M7: one, the harness's scene #3, gone with the
    devcine fix); the last scene of two chains (RM_6020 ev 0:45, RM_9370 ev 0:2) still ran when its job was stopped
    (no next scene times it out in a split job). Only one run per architecture: three runs per architecture did not fit
    the load rules (about 3 hours per run and architecture).
- **Open**:
  - The kept story exits are settled: 6001's events to 4020 are the story's flight (6001 -> 4020 -> 3/24 -> 6001),
    which brings Claire back to 6001 and on through its door to 6010, the same in door runs and without a run;
    7080's to A0B0 never starts (its room script always sets the flag that blocks it).
  - The prison opening (Begin's always-on edits in 1020/1021/1030/1031 and 2021) was played from NEW GAME with
    teleports between the triggers, in runs with and without door rando and without a run: no crash, no dead end.
    1031's door 2 (its key is item 86) and 2020's item 159: tried in M10. Devcine's scene catalogue
    reads the disc's script offsets, which these rooms' blocks move (as RM_0000's start block, M5).
  - common's `GetRemovableKeyCount` (above) is to be reported to IntelOrca; door rando routes the Eagle Plate as
    reusable meanwhile.
  - (Done in M9: the spoiler's F8 list and door map in a native run.)

**M9: the run in the game** (saves, co-op step 1, the run's own seeds and options, spoiler and hint sheet)

- **Generator 0.6.0**: no decision changed (proofs below); a run has two more files and more `mod.ini [run]` lines, so
  its version, and with it the run id and the run codes, moved on.
- **Generator 0.6.1: a script's item comes in the amount run.json lists** (Steve's handover, 1031/g1000, listed ink
  ribbons x6 and gave the game's 3; so did every item a script gives: 1030, 10B0, 2080, ...). A script names only the
  item (`Sv` sb_id, or `PlItemChangeM` for 3/10's skipped swap); its last byte is unused and 0 on the disc (checked over
  every room by `biorand_disc`). The generator writes the amount there, and the game reads it in a native run only
  (`pc_script_item_rounds`, `pc_script_swap_rounds`); 0 is the game's own amount. No decision changed: with the version
  set back to 0.6.0 the golden digest is the old one. In the game: Steve's item in 5 seeds, i686 and x86_64, comes as
  listed. Runs made by 0.6.0 keep the byte 0 and so the game's amounts.
- **`spoiler.txt` and `hints.html`** (`pc/biorand/cvx/spoiler.cpp`, written with every run): the spoiler in the legacy
  log's syntax with the same room and item names, so F8 (`spoiler_menu.c`), BY AREA and the DOOR MAP (`spoiler.c`)
  read it as they read `log_pl0.txt` (`biorand_spoiler`: which file, by `brn_playing()`). The hint sheet is one HTML
  file without scripts: per area the key items there as hints, the places folded. EXTRA > BIORAND's RUN page:
  **EXPORT HINT SHEET** copies it to `<save folder>/biorand-hints-<seed>.html` and opens it (desktop) or says where it
  is (Android); a seed and options that were not generated yet: "GENERATE this game first.".
- **Run codes** (`brn_config.c brn_code_write/read`): `<seed>-<generator version>-<base32>`: the options that are not
  the default (index, value) and a 16-bit check, in Crockford's base32 (no letters to mistake). The defaults: 4 letters;
  every option changed: 300. RUN page: **COPY RUN CODE** and **PASTE RUN CODE** (the clipboard, `lobby_io.c`). A code of
  another generator version is refused with both versions named: its decisions would differ.
- **Saves** (`biorand_glue.c`): the two BioRand words name the run: `itm[288]` = `'N' << 24` | the low 24 bits of the
  run id, `itm[289]` = the seed (all 32 bits). A loaded save looks for that run in `<mods>/biorand-runs`: there, the
  game plays it. Gone: its files decide what its flags and items mean, so it is never loaded without them:
  "This save belongs to BioRand run 1/84da55. Its files are not here. Generate it again?" with YES / NO; YES runs the
  generator's dialog on the load screen (`pc_biorand_mend`, once per frame) and loads the save when that same run came
  out. The code comes from `<save folder>/biorand/runs.ini`, one line per generated run (`<id> = <run code>`, newest
  last, 64 KB at most). A code of another generator version, or no line: said, only back to the list. The lobby's START
  GAME from such a save says to load it from LOAD GAME first.
- **The run's own seeds and options** (`mod.ini [run]`; `brn_seed`, `brn_opt`): appearance, cast, enemies and voices
  have a seed each (the generator's streams `seeds/*`), and `enemies`, `enemies_selection`, `enemies_extra`, `cast`,
  `voices`, `appearance` come from the run's options. In a native run `enemy_opts()` returns the user's options with the
  run's over them; the lists (types per room) stay the user's; since generator 0.7.0 the looks, the enemy models and
  the Custom rates are the run's too ([BIORAND_NATIVE.md](BIORAND_NATIVE.md) "Looks"). A run's switch that is off is off; Claire and
  Chris on Original leave the user's own look. A co-op guest plays the host's options
  as ever (`EV_EOPTS`, now `enemy_opts()`), without a protocol change. The pause menu's summary shows the run's values.
- **Co-op step 1** (COOP.md "BioRand"): no protocol bump: `PoseExt.br` 1, `br_seed` = `COOP_BR_RUN` (bit 31) | the
  seed, `br_id` = the run id's low 32 bits. The partner takes the run when it is in its `biorand-runs`; else it stays in
  the lobby and the host's COPY RUN CODE / its PASTE RUN CODE make it. The runtime locks need no code of their own:
  their flags are ev_flg bits, which `diff_flags` sends already.
- **Deviations from the plan**, each smaller than what it replaces:
  - The save's three more words (302..319) are not used: 24 bits of the id and the whole seed fit the two words there
    are, which every older build keeps. Two runs of one seed with the same low 24 bits would be taken for each other.
  - The run code is not a zstd of the whole configuration: only what differs from the defaults, so a code stays short
    enough to type and the game needs no decompressor for text a stranger sent.
  - `runs.ini` holds the run code instead of seed + configuration + version: the same thing once.
  - `br_seed`'s high bit marks a native run (the plan told them apart by the ids' chance only). A run seed is 31 bits,
    so one seed, 2147483647, would give 0xFFFFFFFF, the legacy "unknown": it alone is sent without the bit (M10,
    `coop_br_run`; no legacy seed is that large, they have 20 bits).
  - Retention stays as it was (the last run is kept, the user's answer U1); a removed run is made again from its code. Later changed:
    runs that saves need are kept too.
- **Proofs** (the final build; its later rebuild differs in CHANGELOG.md's text only):
  - `identity_check.sh` old (main 686e1f2, built alongside) vs new **without a pack**, 8 scenarios (intro play door fx
    water tour spawn movie): i686 and x86_64, each native and `RECVX_NATIVE3D=0`, and new i686 vs new x86_64 (both
    renderers): every frame, stream and sample identical. **With a copy of the user's legacy pack** (new menu, `--dev`:
    EXTRA > BIORAND LEGACY > OVERVIEW > START GAME): i686 native and x86_64 `RECVX_NATIVE3D=0`, intro play door tour:
    no difference.
  - **Plain and legacy saves** (x86_64, old vs new): the written files differ only in the header's time and its sum; the
    old build's files loaded by both: the same frame stream (the first 80,000 bytes of hashes, about 1,460 frames).
  - **Generator**: 300 runs (3 configurations x 100 seeds) 0.5.0 vs 0.6.0: 0 decisions differ; the golden digest matches
    on i686 and x86_64. `biorand_sweep`, 100 seeds: enemies (random, selection, extra), cast, voices and appearance move
    0 of 100 runs. `spoiler.txt` of seeds 1..9 read by the legacy log's parser and layout check; F8 in a native run: BY
    AREA, BY SEGMENT (4 segments, 227 spots, 102 rooms) and DOOR MAP (97 nodes) by screenshot.
  - **Native saves** (i686 and x86_64, screenshots): the run there: loaded; no files and no code, or generator 0.5.0's
    code: said, back to the list; files gone, code there: asked, generated, loaded, the run's files the same byte for
    byte but `generation.log`.
  - **Seeds** (i686 and x86_64): each part logs its own `[run]` seed; the run with every part off changes nothing.
  - **Co-op, native run** (direct, under `unshare -rn`): on i686: the run on both sides, the guest without it (PASTE RUN
    CODE, START GAME waits), joining a running game, a code of another seed refused, Game Type switched back, the RUN
    page's rows; again with i686 host / x86_64 guest, x86_64 host / i686 guest (a door the guest unlocked: ev_flg 466 in
    the host's save) and x86_64 on both sides. A code of another generator version and an empty clipboard: only the
    codec's unit test.
  - **Co-op, stock checks** (i686 and x86_64): join, items, roomchange pass; enemy_sync (i686), join with the legacy pack
    16 / 16, `coop_crossplay_check.sh` i686 / x86_64 both ways 6 / 6 each; the look check
    (imported looks) 14 / 14 each.
  - ctest on build and build64 (with `RECVX_ISO`; without the fuzzers): all pass but `hub_walk` once on x86_64 (1 of its
    16 walks, while other games ran), then 3 of 3 alone; the CHD tests skip without a CHD; the network tests 6 / 6 each.
    Windows x86 / x64 (`--target recvx`, with `recvx_biorand.dll`) build.
  - **All-scenes sweep**, once per architecture (as M8's: cast swaps + imported looks + extra enemies in one, 3 workers
    each, scenes 0..270 and 271..540; every game the native run of seed 1 with its enemies, cast and voices options on):
    i686 and x86_64 the same per scene: ok 456, timeout 39, battle-game 23, not-reached 5, 18 stalls (the same rooms as
    M8's: screens the harness does not close), **0 crashes**. The first job's last scene (RM_6020 ev 0:45) was stopped by
    hand, as nothing times out a job's last scene; it counts as ok.

**M10: faster generation, leftovers** (the generator's version stays 0.6.1: no file of a run changed)

- **Generation time**: nearly all of it was the room files, one after another on one thread. `WriteRooms`
  (`pc/biorand/cvx/rooms.cpp`) now makes them on up to 4 threads (fewer on a smaller CPU); each holds one room at a time
  and waits for its turn to write, so the files, the log, the progress and the first error are the same whatever the
  number of threads (`biorand_disc` compares 1 and several). Two seeds, before -> after:

  | | time | peak memory |
  |---|---|---|
  | x86_64 desktop, the CLI | 8.8 s -> 3.0 s | 97 -> 158 MB |
  | i686 desktop, the CLI | 10.7 s -> 3.1 s | 71 -> 154 MB |
  | the tablet, the whole game | 19.9 s -> 6.6 and 6.2 s | 354 -> 396 MB |

  On the tablet the first load after it still takes 3.6-4.4 s more on a black screen: the item models read from all the
  room files (`biorand: item models` in the log), not part of the generation.
- **The old OPTIONS menu's ENEMIES page** shows what is in effect in a native run (`opts_now`, `options_glue.c`), its
  rows locked with "Set when the game started."; the user's own values stay in recvx.ini.
- **Seed 2147483647 in co-op**: see M9's deviations. Tried with a guest that has the run and one that has not.
- **On the tablet**: COPY RUN CODE, PASTE RUN CODE (after RANDOM SEED: the seed is back), EXPORT HINT SHEET (before a
  generation: "GENERATE this game first."; after it: the file is in the save folder) and CANCEL.
- **Played** (6 runs, 3 with door rando, on i686 and x86_64): 1031's door 2 opens with item 86 from the bag and leads
  where run.json says; 2020's item 159 is the listed item and amount. The items scripts give, two runs: as listed.
  The harness did not reach RM_6100 event 32, RM_3100 event 3, RM_2060 trigger 13 and RM_9050 trigger 13.
- **Item rates** (measured here, fixed in generator 0.8.0; staging's `ItemRandomizer.cs` has the same flaws): every item's share was
  rounded up, fewest first, and the last ones got what was left, so the item with the highest rate or the highest
  number lost all the roundings; and a rate counted for each of the four grenade types. Default options, 300 seeds,
  ~171 distributed slots a run, share before -> after (runs without the item):

  | item | before | after |
  |---|---|---|
  | Assault Rifle Bullets | 1.15% (189) | 5.56% (0) |
  | Rifle Bullets | 2.95% (52) | 5.53% (0) |
  | grenades, all four types | 20.1% (0) | 5.56% (0) |
  | every other ammo, health item and ink | 5.05% (0) | 5.54-5.58% (0) |
  | Green Herb at rate 0.6 | 1.43% (173) | 6.42% (0) |

  A carried weapon whose "can be found" switch is off now has its ammo placed too. Doors, locks, keys, the weapons'
  places, the starting items and the seeds of enemies, looks and voices are the same as in 0.7.0.
- **Empty weapons** (generator 0.8.1): the map had no full load for the M-100P (142), so a starting pair always came with 0%;
  now 100 rounds (`getbulletmax`) and its bullets (143) as extra ammo. A Sub Machine Gun (34) found by Claire was emptied by
  retail's `GetItem`, as her Gold Lugers: `pc_pickup_rounds` gives the full 400 in a native run.

### The pack as a generic mod pack (2026-12-19, native BioRand milestone M3)

The pack is now a **mod pack** ([modding/README.md "Mod packs"](modding/README.md#mod-packs),
`pc/src/host/modpack.c/.h`), so the loader holds nothing specific to BioRand:

- `biorand_scan` selects `<mods>/biorand` as the pack (`pack_select`, with `biorand_active` as "the game plays it" and
  the legacy defaults below); the loaders ask `pack_dir()` (`adx.c mod_open_path`) and `pack_path()` (`teleport.c
  room_files`/`mod_path`, `hdcensus.c global_path`, `biorand_room0`, `biorand_spoiler`) instead of building
  `<mods>/biorand` themselves. `ADV.AFS/2` is left out through the pack's `ignore` list, not a name in the loader.
- The game patches switch on with the pack's `mod.ini [behaviours]` (`pack_behaviour`), not with `biorand_active()`:

  | behaviour | where |
  |---|---|
  | `rifle_ammo_stack` | `biorand_rifle_stack` (OR the GAMEPLAY setting), the setting's lock (`settings.c rifle_locked`) |
  | `nosferatu_cure` | `biorand_glue.c biorand_frame` |
  | `box_key_items` | `pc_biorand_box_any` (decomp `sub1.c` ItemBoxChange) |
  | `script_weapon_skip` | `pc_biorand_arms_skip` (decomp `event.c` ArmsItemChange) |
  | `start_kit` | `pc_biorand_start_kit` (a co-op guest's start inventory) |

- **Legacy packs** (BioRand Classic writes no `mod.ini`) get `biorand.c legacy_ini`: `ignore = ADV.AFS/2` and all
  five behaviours, so a legacy game is the same as before. The pack's identity (`biorand_id`: the log and the room
  files' names and sizes), the save words, `EV_BRSEED`, the spoiler and the door map are untouched. A `mod.ini` written
  into `mods/biorand/` replaces those defaults whole.
- What stays tied to the BioRand game state (not a pack behaviour): "Show Randomized Item Models" (the legacy pack's
  game, and since M5 a native run's: `biorand_item_models_on`), the random looks' seed, the pause menu's line, the
  spoiler screen's availability, the save words.
- `mod.ini [run]` (generator, seed, id, config) and `[mod]` (name, kind, disc) are parsed into `pack_ini()` for the
  native generator's later milestones; nothing uses them yet (the disc is not checked yet).

**Proofs:** ctest `modpack` (parsing, malformed lines, behaviours only while the pack plays, the legacy defaults, a
hand-made `[behaviours]`-only pack, the ignore list). `identity_check.sh` old vs new without a pack (native and
`RECVX_NATIVE3D=0`) and with a copy of the user's legacy pack (EXTRA > BIORAND > START, then the scenarios): identical.

## Risks and open questions

1. **Memory: the CLI peaked at 6.0 GB RSS** for one CVX pack. With the game running, 8 GB
   machines may swap or fail. Ask IntelOrca whether it can be lowered: it reads the whole ISO
   and keeps every room. S5a: GENERATE's question says so. Its 2.4 GB scratch goes to
   `mods/biorand-temp/`, not a RAM `/tmp`.
2. **Nightly drift.** The nightly is rolling and unversioned. A new seed-string version gives
   exit 2 ("Seed version N is not supported"), and a changed layout makes our encoder wrong.
   - The S5 error should then say "update the game or use an older CLI".
   - Should we pin a tagged release instead of `nightly` once IntelOrca's port changes are in a
     release?
3. **Co-op**: partners need the same pack, which takes the same seed string **and** the same CLI
   build. Different nightlies may differ; the pack id already detects that. Decided: the host sends
   its seed string, and the partner can generate the pack (S5). Done in S5b, with the CLI digest
   compared and the newest CLI offered.
4. **Windows untested here**: tar.exe in SysWOW64 (or Sysnative), WinHTTP redirects, Defender
   scanning a freshly written exe (S6 retries the rename), a game folder outside the ANSI code page
   (S6 runs tar with relative arguments). Downloads made with WinHTTP carry no Mark-of-the-Web, so
   there is no SmartScreen prompt. The test list is in "S6".
5. **The licence**: decided: kept as `biorand-cli.LICENSE`. README and the archive are deleted.
6. Linux without curl or wget: rare; we show an error ("cannot download: install curl or wget"). In-process TLS would be the alternative
   (a new dependency).
7. A cold-cache generation reads 1.8 GB. On an HDD that may take tens of seconds; the progress
   then sits at 8% ("Reading ISO file").
8. "Randomize Played as": decided: once per seed. Open: should it include the imported Outbreak
   models and the event doubles?
9. Keep the menu `--dev` only (planned) until told otherwise.

## STATUS

- **S1 done** (2026-10-26): CLI research, the catalogue `pc/src/host/biorand_options.json` with
  the golden strings, a test generation (4 s, 1.4 GB, the layout matches), this plan.
- **S2 done** (2026-10-26): the secure downloader `pc/src/net/biorand_dl.c/.h` with `sha256.c/.h`,
  the ini key `biorand_cli_digest`, ctests `biorand_dl` and `biorand_dl_install`, and a live install
  from GitHub on Linux. Nothing calls it yet (no UI). A real Windows run is still needed (see "S2",
  Tests).
- **S3 done** (2026-10-26): the BIORAND title row (`--dev`), its screen `pc/glue/biorand_menu.c`
  with the download prompt, the update check, the progress screen and the results. It works by
  keyboard, gamepad and mouse, and was tested headless with a fake release and live (see "S3").
- **S4a done** (2026-10-26): the option model and the seed-string codec `pc/src/host/biorand_opts.c/.h`
  (row table, encoder, decoder, rules, distributions, the doors estimate), the ini key
  `biorand_seed`, ctest `biorand_opts`, and a cross-check with the real CLI (see "S4a"). The JSON
  catalogue is deleted.
- **S4b done** (2026-10-26): the generator pages in `BS_MENU` of `biorand_menu.c`: SEED (seed, random,
  copy, paste, GENERATE greyed, the CLI check), DOORS, ITEMS and ENEMIES with the estimate and the
  two distribution bars, PORT EXTRAS (Randomize Played as, ini `biorand_appear`; the cutscene cast).
  Every change saves the seed string. Tested by keyboard, gamepad and mouse, with copy and paste and
  the real CLI (see "S4b").
- **S5a done** (2026-10-26): GENERATE runs the CLI from the menu (preconditions, the memory note, the progress bar from
  its `Progress:` lines, CANCEL with the leftovers deleted, the CLI's errors, BioRand on afterwards) and "Randomize
  Played as" picks a look per seed for each new game (save word 290). Tested with the real CLI (see "S5a").
- **S5b done** (2026-10-26): co-op seed sharing. The host sends its pack's seed string and CLI digest (`EV_BRSEED`,
  protocol 30); a guest whose pack differs is asked at the title (lobby or title menu) to generate it, with the CLI
  download and the digest warning on the way, and joins once the pack id matches; the session stays meanwhile and the
  host's lobby shows the guest's state. Tested with two instances and the real CLI (see "S5b").
- **S6 done** (2026-10-26): the review of the whole branch, with five fixes (tar's arguments, the Defender retry, an
  unknown exit code, a data race, main's `appear_on`); the `--dev` gating checked (title and lobby byte-identical to
  main, no settings, no co-op offer, no network); the player's docs in docs/modding/README.md; a live end-to-end run
  (download, options, generate, NEW GAME's inventory, a co-op join with the seed share); main merged (nothing new).
  `layout_check.sh` (a main build, 8d0dc30, against S6, with the ISO): vanilla 156 and enhanced 311 frames identical.
  ctest: all pass; Linux and mingw build. See "S6".
- **S7 done** (2026-10-28): BioRand per game (START with the difficulty; NEW GAME always plain; saves keep it; the
  lobby rule for the lobby's new game), the free-space warning only when space is short, BIORAND in the title
  menu's new EXTRA. See "S7".
- **S8 done** (2026-10-30): the ENEMIES rows read-only with a note (BioRand changes no CVX enemy), our randomizer's
  options on EXTRA OPTIONS (RANDOMIZER sub-page). See "S8".
- **S9 done** (2026-11-04): EXTRA OPTIONS rearranged (RANDOMIZER as a page link; the cast and Randomize Character
  Model on its page under headings; the player model rows with a model list on EXTRA OPTIONS). See "S9".
- **S10 done** (2026-11-04): Randomize Character Model's own Model Selection, Custom list and Include Imported
  Models; EXTRA OPTIONS' model rows open the lobby's model page with its preview. See "S10".
- **S11 done** (2026-11-06): Randomize Voice Lines on the RANDOMIZER page (and the lobby, ENHANCED SETTINGS). See "S11".
- **S12 done** (2026-11-06): Custom enemy rates (Enemy Selection Custom, the Enemy Rates list), Types per Room, Extra
  Enemies up to 8; in the lobby too. See "S12".
- **S13 done** (2026-11-08): the `--dev` spoiler log screen (F8): the log by area or door segment with the item icons,
  a pause of the game's own. See "S13".
- **STATUS: All steps done; open: Windows real-machine test list** ("S6", "Windows real-machine test list").
- The job-dir tools (not committed): S5b's `s5b/` (`co.sh`, `scen.sh`, `mkpack.sh`, `build.sh`); S5a's `s5a/` (`run.sh`, `scen.sh`, `played.sh`, `look.sh`, `saveload.sh`); S1's `biorand-ui/enc.py` (it read the deleted JSON; the C
  encoder replaces it), `gen.sh`, `err.sh`; S4a's `s4a/cli_check.sh`; S4b's `s4b/` scripts (see "S4b").
