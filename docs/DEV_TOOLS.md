# Cutscene log (`--dev`)

A developer tool that names the cutscene playing and keeps the last ones, so a report of where a scene's models
need a change ("Cutscene cast", [ACTORS.md](ACTORS.md#cutscene-cast)) can say exactly which scene it is. English only. The other
`--dev` tools are the object placer ([DEV_PLACEMENTS.md](DEV_PLACEMENTS.md)). The BioRand spoiler log screen (F8,
[BIORAND_INGAME.md](BIORAND_INGAME.md) "S13") was one until 2026-11-09; it is open to everyone now. `--dev` also shows native
BioRand's lock randomizer on EXTRA > BIORAND's DOORS page ("Experimental"; [BIORAND_NATIVE.md](BIORAND_NATIVE.md#locks)).

Code: `pc/src/host/devcine.c` (the list, its text, the export; the scene list's reading of a room file; ctest
`devcine`), `pc/glue/devcine_glue.c` (the game's side, game thread; the scene list's PLAY), `teleport.c` (reads the room
files), `overlay.cpp` (`devcine_small`, `devcine_window`, `devcat_tab`; render thread), hooks in `event.c`
(`Event_init`, `bhCamSet`, `bhCineSet`, `bhMovieStart`). Without `--dev` the hooks return at once and nothing is drawn
(`layout_check.sh` byte-identical).

## Use

* Start with `--dev`. The small log sits at the top left, behind the F-windows, and takes no input: the scene playing
  now (amber, with the cast's swaps under it) or "No cutscene", then the last four.
* **F6** (Controls, hotkey row "Cutscene Log (Dev)", shown only with `--dev`) opens the log's window, newest first,
  the scene playing in amber:
  * **Show overlay**: the small log while the window is closed (ini `dev_cutscene_overlay`, default on; only an off
    is written). Off, nothing is drawn until F6 opens the window again; the log records either way.
  * **Copy**: the whole log to the clipboard, one line per scene. A click on a line copies that line.
  * **Export**: appends the log to `<save dir>/dev_cutscenes.txt` under a header line with the date (appended, so an
    earlier export is never lost).
  * **Clear**: the history goes (a scene playing now stays). Numbers count on.
* The log is kept for the session (32 scenes; then the oldest goes). The same scene again right after itself
  (same room, kind and first event or movie) is counted (`x2`), not listed twice. A scene's line also goes to the log
  file when it ends (`devcine: logged #3 ...`).

## Scenes: every cutscene, played on demand

The F6 window's **Scenes** tab lists every cutscene of the game and plays one. The list is read from the player's own
disc (and the mods folder, as the game loads it) at its first use, with the room files the F2 teleport list reads
(`teleport.c`, a few seconds on its thread); nothing of it is in the repository.

* **Search**: every word must be in the line (room file, room name, name, `ev 1:1`, a character, `MV_005`).
  **Hide short shots** leaves out scenes of one or two camera shots with nothing said and no one shown (a door, a
  lever, a look at a room).
* **Play as**: *Auto* plays the character the scene's script tests for (`CmpB ply_id`), else Chris in stages 7..9
  (but Claire where the scene shows her and not him: her part of the Antarctic, 9091, 9280) and Claire before
  (Battle Game rooms: as now); or Claire, Chris, or as now.
* **PLAY** (or a double click): teleports to the scene's room file (its story case), sets the story flags the script
  block that starts it tests (`ev_flg`, `ky_flg`, `ed_flg`, `it_flg`, `mp_flg`: the room is entered as before the
  scene), switches the character played when needed, and once in the room (4 game frames: its entry script ran)
  starts the scene the way the script does: that block's actions run on a copy (its flags, the cinema, the `EvtOn`s;
  the player-position tests around it are not needed). If the room's own script started the scene on entry, it is
  left alone. The status line says what happened; the log records the scene as usual. Afterwards the player stays in
  that room. **Saving afterwards may break the story** (flags of a later or earlier part are set).
* **Export list**: the list as text to `<save dir>/dev_cutscene_list.txt` (overwritten).

A line: `RM_1020 Palace: Main hall | Alfred's first appearance | ev 1:1, 2:2, ... 9:9 | Claire, Alfred | 18 shots, 14
lines, 17 voice`, and `, on entry` (the entry script starts it), `, Steve` (the block tests the character), the first
message with letters in quotes.

* **The scene**: the events one if-block of a room script starts together (its `EvtOn`s) where one of them is a
  cutscene (the log's test: `CineSet` 0/3, an event camera `CamSet 0`, `MovieStart`, the player hidden
  `InitModelSet 0 0 0`); the events those start are part of it (their shots, lines and movies count). Blocks inside a
  scene's events are not listed again; blocks of other events are (started with their events only: an event's
  block may wait, which only a task can). Blocks testing the skip button (`cb_flg` bit 3) are the endings a skip
  plays, not scenes. The same events from another block are listed once. Cutscene events no script starts (105 on
  the US disc, mostly a cinema of `Sleep 100`: left-overs) are counted in the hint, not listed.
* **The name**: our own for the main scenes (`devcine.c titles[]`, by room file and first event), else made from what
  the scene does: `Movie MV_005`, `Scene with` the records its events load or show (`LoadWork`, `InitModelSet`; the
  story characters by `cast_character`, others by the "You appear as" catalogue, zombies as one), `Voiced scene`,
  its first message, `n-shot scene`, `Short shot`. The room's name is the teleport list's. In-engine scenes have no
  subtitles on the disc, so most names come from the scene's cast.
* Shots, lines, voice: the event cameras (`CamSet 0`), the messages (`MessageSet`) and voice lines (`VoiceOn`) of its
  events.

Limits: a scene that needs more than its block's story flags (an item in hand, an enemy killed, a partner walking in
from another room) plays as far as the room as entered allows; the flags of other blocks of the room are as the
save has them, so a scene the room's own script starts on entry may play first. Not in co-op; Battle Game rooms only
from the Battle Game, story rooms not from it.

## A line

```
#3 13:54:27 RM_1020 (stage 1 room 02 case 0) | event ev 1:1 | cinema+event camera+player hidden | 121.7 s | player Claire | cast seed 0 per cutscene (scene 1021): r1 Alfred(94)->Alexia Ashford
#2 13:41:19 RM_0000 (stage 0 room 00 case 0) | movie MV_000.PSS (ev 2:31) | movie+cinema+event camera+player hidden | 1.0 s | player Claire | ...
```

| Field | Meaning |
|---|---|
| `#3` | the scene's number this session |
| `RM_1020 (stage 1 room 02 case 0)` | the room file (`room_file_now`: stage * 1000 + room * 10 + case), as `cast_room` and `kept[]` name rooms |
| `event ev 1:1` | an in-engine scene: the room script's events (task level:event) whose scripts set its camera or cinema mode (`bhCamSet`, `bhCineSet`), in the order they did. `RECVX_TEST_EVENT="frame:1:1"` starts the same event. `?`: no op named it (the player hidden by other means); the event started last on an active task level |
| `movie MV_000.PSS (ev 2:31)` | a pre-rendered movie and the event whose `MovieStart` started it |
| `cinema+event camera+player hidden` | what made it a scene, over its whole run: the movie, the cinema mode (`cb_flg 0x4`), an event camera (`st_flg 0x1000000`), the player hidden by an event (`plp->stflg 0x1000000`) |
| `121.7 s`, `x2` | how long it ran (game frames / 30); `x2`: it played twice in a row |
| `player Claire` | the character played (`sys->ply_id`) |
| `cast seed 0 per cutscene (scene 1021): r1 Alfred(94)->Alexia Ashford` | the cutscene cast: the seed, the Model Assignment, `cast_model`'s scene (0 per character, room file + 1 per cutscene), then each room record given a model: record number, character (type), the model it is drawn as; `(your look)`: Claire or Chris, never cast, drawn as the player's look for that character; `(played: the double)`: Claire or Chris played now, whose double "Character Model" draws; `(played: as itself)`: Steve or Wesker played (or about to be), left to the game or "Character Model". Missing while the cast is off |
| `double -> ...`, `player -> ...` | the "Character Model" shown on the cutscene double of the character played (while one acts) and on the player |

The overlay's short form is `#3 RM_1020 ev 1:1  121.7 s  Claire`.

## When a scene counts

Every game frame (`cheat_frame` -> `devcine_frame`): a movie is set up or playing (`pc_movie_name`), else in a room the
cast's cutscene test holds (cinema mode, event camera or the player hidden by an event; `cast_glue.c cast_scene`).
Half a second without either ends a scene; a new room, a movie starting or ending, starts the next one, so connected
scenes (event, movie, event; a scene going on in the next room) are separate lines in order. Short cinemas count too:
a camera pan as a room is entered, a lever, a close-up (many of the 600 cinema events in the scripts are such).

## Limits

* Only the events whose scripts set the camera or cinema mode are named. A scene the script starts as several events
  at once (1020: events 1..9 on levels 1..9, where only event 1 sets the cinema) shows the first; replaying it needs
  them all (`pc/tools/rdx.py script RM_1020` lists them).
* The room's own scripts (`scd0`, `scd1`) run outside the task levels: an op there names nothing.
* Movies with `RECVX_SKIP_MOVIES` last one second.
* Co-op: the log is ours; ops of an event replayed from the partner (co-op's own replay task, no level) name nothing.

## Test aids

* `RECVX_SHOW_OVERLAY=5`: the window open at start.
* Each scene's line also goes to the log when the scene ends (`devcine: logged #2 ...`), always with `--dev` (the earlier `RECVX_DEVCINE_LOG=1` is no longer needed).
* `RECVX_KEYS="f:F6,..."` and clicks (`f:@x:y`) drive it; Copy and a line's click log what the clipboard reads back
  (`devcine: ... copied to the clipboard, n bytes read back` and the text), Export and Clear log a line too.
* `RECVX_DEVCINE_FIND="text"`: the Scenes tab selected at start, searched for text.
* `RECVX_TEST_SCENE="frame:RM_1020:1:1[:chr],..."`: PLAY of the scene of that room file and first event at that game
  frame (counted from the first with the game running; chr as Play as: 0 Auto, 1 Claire, 2 Chris, 3 as now); the
  status goes to the log (`devcine: RM_1020 ev 1:1: started ...`). `#k` in place of `RM_...`: the list's k-th scene
  (from 0; also the ones whose first event another shares). `+frames:...`: that many frames after the previous scene
  ended, a chain played to the ends (`RECVX_SCENE_TIMEOUT=frames`: the next one anyway that long after the previous
  started, `test: scene timeout`; decide is pressed every 40 frames while a scene runs, for its messages, and
  decide/cancel while a screen it opened is up). `test: the chain is stuck (n frames out of the room)`: once, when a chain
  found no way back to a room for 3600 game frames (a screen its presses do not close, a game over).
* `RECVX_SCENE_LIST=path`: the list written there once read (with the save menu's room names).

# All-scenes sweep (`pc/tools/scene_sweep.py`)

Plays every cutscene of the disc (541, the Scenes tab's list, read at run time) to its end in headless games and says for
each whether it ended, ran too long, got stuck, hung or crashed: the proof for a change to enemies, scenes, the player's
state or models. Linux, Python 3, the disc (`RECVX_ISO`); a new output folder outside the repo (it holds texts of the disc).

```sh
unshare -rn python3 pc/tools/scene_sweep.py /tmp/sweep-new --bin build64/pc/recvx -w 6 --config extra \
    --compare /tmp/sweep-old/result.txt        # exit status 1: a crash, a hang, or a scene whose status changed
```

`--config cast` needs `--ini` (a settings file) and `--mods` (a copy of a mods folder with imports). A worker's settings
(seed, looks, options) depend on its number, so compare runs with the same number of workers. A crash's scene again:
`--scenes 230,237,244 --settings-of 6` (the scenes that worker had played before it, and its number).

By default nothing waits for the clock. `RECVX_AUDIO_DUMP=/dev/null` takes the vblank wait out (one vblank per wait, the
sound driver's clock is the sample count) and `RECVX_DISPLAY_HZ=2000` the render thread's: the 541 scenes take
7 to 10 minutes with 6 workers instead of 83, with the same result for each scene (16 threads, an RTX 4090).
`crash_cases_check.sh`, `identity_check.sh` (but its movie: the decoder goes by the clock), `layout_check.sh`, `screens_check.sh`, `scene_grab_check.sh`, `hands_check.sh`, `retry_check.sh`,
`room_ambience_check.sh`, `push_check.sh`, `recommend_check.sh`, `test_voice_plan_game.py` and the `enemy_bounds`, `_door`, `_floor` and
`_revisit` checks run the same way (`enemy_rates_check.sh` not: its 36 games at once are held up by the machine, not the clock).

What such a run cannot see (`--real-time` can): the sound device's callback thread and its races with the game, underruns,
alarms and fades that go by the wall clock, and what depends on images presented between two game frames. Movies are
skipped in both. Co-op checks stay in real time: two games and a network keep each other's clock.

# Light check (`pc/tools/light_check.py`)

Two questions in one run (Linux, numpy and Pillow, the disc, a new output folder outside the repo: it holds pictures).
Does the lighter light the room, after a new game and after a scene started with `RECVX_TEST_SCENE`? And what does an
optimization of `RECVX_AB_OFF` change in the picture, by default 8192 (8-bit render targets while Dithering is off)? For the
second, two games play the same script and the same frames are compared: all story rooms with the lighter in the hand,
every weapon fired in three rooms, with `--parts scenes` also the cutscenes.

```sh
python3 pc/tools/light_check.py /tmp/light --bin build64/pc/recvx    # lighter, rooms, weapons: about 3 minutes
```

`--ini "tps=1 anti_aliasing=2"` and `--env RECVX_GLES=1` (or `RECVX_NATIVE3D=0`) repeat it with other settings. The worst
frames are in `OUT/worst/` (16F, 8 bits, difference x8): look at them. Known and expected with 8192: where a fade, the
green scope or a flash lies over additive light brighter than white, 8 bits cut the excess after each draw, as the GS does.

# Performance benchmark (`pc/tools/perf_bench.py`)

Measures the same rooms, cameras and settings on one or two builds and compares them, so a version can be checked for
performance regressions (Linux, Python 3 standard library only; needs the disc image and a GPU; not a ctest). It is
the performance catalogue's method made repeatable: one process per room (a new game, `RECVX_TELEPORT` into the room,
`RECVX_WARP` with height and floor to a point inside each camera's area), the per-frame `--profile` CSV
([ARCHITECTURE.md](ARCHITECTURE.md#profiling-and-logging)), benchmark mode (vsync off, `RECVX_DISPLAY_HZ=1000`:
images as fast as the render thread and GPU allow), `unshare -rn` (no network), a fresh save and mods folder per run.
The camera points are read from the player's own disc at run time (`pc/tools/rdx.py`); the plan is kept in the run
folder, nothing of the disc is in the repo.

## A random player

`pc/tools/playtest.py OUT --seeds 1-40 -j 6 --seconds 240` plays headless games with a random player (`RECVX_MONKEY`: buttons
and sticks, teleports, doors, enemies, deaths, saves, weapons, characters) and random settings per seed, also switched while
playing (`RECVX_STRESS_SETTINGS`), with windows resized and GL contexts lost, and sorts them into ok, CRASH and HANG; `--bin` takes
any build, best one with `-fsanitize=address,undefined`; `--coop` plays two at a time over a local connection, one leaving and
coming back (`NETEM="delay 60ms 20ms loss 5%"` for a bad line). Its `--help` has the rest. The game's own memory (`Ps2_malloc_mem`) is one block
to AddressSanitizer: an overflow inside it shows only by what it breaks. What it found so far is kept as short scripted games
in `pc/tools/crash_cases_check.sh` (ctest `crash_cases`).

## Benchmarking two versions

```sh
export RECVX_ISO="$PWD/ISO/SLUS-20184 ROM.iso"
# both builds, interleaved room by room (A B, B A, ...: machine drift cancels), then the comparison:
pc/tools/perf_bench.py bench quick old/recvx build64/pc/recvx --out /tmp/bench-0.8.5
# or one run per version, compared later (a run folder is resumed when the command is given again):
pc/tools/perf_bench.py run quick build64/pc/recvx --out runs/v0.8.5 --configs default,heavy
pc/tools/perf_bench.py run quick build64/pc/recvx --out runs/v0.8.5-again --configs default,heavy
pc/tools/perf_bench.py compare runs/v0.8.4 runs/v0.8.5 --noise runs/v0.8.5-again --confirm 1   # (flagged rooms re-run on both)
```

`compare` (and `bench`) print a markdown report, write `compare.md` and `compare.csv` (into B's folder or the bench
folder) and exit with 1 when something regressed.

* **Suites**: `quick` (about 10 minutes a config: the catalogue's pilot rooms and its worst rooms and cameras; fixed
  cameras of 10 rooms, third person in 3), `full` (every room file: every camera, then third person at 2 points x 8
  facings; hours; resumable), `android` (below). `--modes fixed|ots`, `--rooms RM_6090,...` narrow a suite.
* **Configs** (`--configs`, comma list): `default` (the defaults: Auto resolution, Smoother Motion, no AA), `heavy`
  (4x, SMAA, Smoother Motion, the HD pack from `--hd-pack` or the repo's `mods/textures` if there, read only), `user`
  (a filtered copy of `--user-ini`: no co-op, disc paths, window, fps caps). `name+key=value` sets more ini keys or
  `RECVX_` variables (`default+interpolate=0`, `default+RECVX_NATIVE3D=0`).
* **Device**: `--gpu igpu` (default) uses Mesa's EGL vendor file (on the development machine the AMD iGPU), `--gpu
  default` the EGL default device. `--size` the window (1280x720).
* **Per sample**: fixed cameras 30 settle frames (their worst frame and texture uploads kept as `switch_*`), then 75
  measured game frames; third person 12 + 28 frames a facing. Frames outside play are dropped.
* **Run folder**: `meta.json` (git describe when the binary sits in a checkout, the version line of its log, the
  binary's sha256, the `gl:` line, the EGL vendor file, size, settings, load at start and end), `plan.json`,
  `state.json` (resume; a room that failed twice is skipped), `raw/<config>/<mode>/<room>.r<rep>/` (`prof.csv`,
  `log.txt`, `recvx.ini`, `meta.json` with the load average sampled every 2 s), `segments.csv` (one row per camera or
  facing: frame time p50/p95/p99, game thread mean/p50/p95/p99, render thread mean/p95, GPU ms per executed frame and
  per image, images per second, draws, triangles, texture uploads, load, noisy) and `summary.md` (per room the worst
  camera).

## Thresholds and noise

A metric regresses when B is worse than A by more than `--rel` (10 %) **and** more than its absolute step: `--abs-ms`
(0.5 ms) for the times, 10 draws, 200 triangles, 0.5 MB uploads, 2 MB switch uploads. Images a second are listed but
not judged (they also follow other programs on the GPU; the GPU's own ms do not). Fixed cameras are compared one by
one; third person per room (the mean over its facings: the follow camera eases and enemies move, so a facing never
shows quite the same picture twice).

Each side counts with its best try of a camera (repeats and confirmation runs): background work only ever adds time.
Repeats raise the relative threshold to the measured noise (the 90th percentile of the relative differences between
repeats 0 and 1 of the same camera): `--repeat 2` in a run or bench, or `compare --noise RUN` with a second run of A.
**Confirmation** (`--confirm N`; `bench` 1, `compare` 0): the rooms with a regression run once more on both binaries
(interleaved, as `<room>.r100`, ...; `compare` takes the binaries named in the run folders), then the comparison is
made again. This is what keeps short spikes out: other programs on the GPU are invisible to the load average, and a
single camera of a single run can take twice its GPU time.

## Machine load

The load average is sampled every 2 s. Before each room the tool waits while load1 is above `--max-load` (default
the larger of 4 and a quarter of the CPU threads; at most `--max-wait` s, then it runs anyway); rooms whose mean load
was above it are marked noisy, run again at the end (`--reruns` times, 1 by default), and the quieter try is kept.
Regressions found only on noisy samples are listed but do not fail the comparison. On a shared machine set
`--max-load` to what it idles at (the 16-thread development machine with other agents' builds: 10) rather than letting
every room wait. State the `gl:` line and the load with every number.

## Android (`android` suite, the tablet)

```sh
pc/tools/perf_bench.py run android installed --out runs/tablet-0.8.5 --serial SERIAL [--install recvx-debug.apk] [--dry-run]
```

The debug app's `recvx_env` intent extra ([ANDROID.md](ANDROID.md)) carries the test aids (`RECVX_PROFILE_CSV` into
the app's folder, `RECVX_TPS`); one app start per room, the CSV and the log pulled, the CSV removed. The device keeps
its own settings. The rules are built in: the app's `save/recvx.ini`, `recvx.log` and `recvx-crash.log` are pulled
first and pushed back at the end (a file that was missing is removed again), and the sha256 list of every file in the
app's folder must be identical afterwards (exit 2 otherwise); `adb install -r` only, and only with `--install` (never
an uninstall or a data clear); a lock screen stops the run at once; `adb kill-server` at the end. `adb` needs the
sandbox off. `--dry-run` prints every adb command and touches nothing.

ctest `tools_py` runs `pc/tools/test_perf_bench.py`: the comparison and the segment split on synthetic run folders.

# In-game benchmark and recommended settings

The player's side is [USER_GUIDE.md](USER_GUIDE.md#benchmark-and-recommended-settings). Code: `pc/glue/bench_glue.c`
(the tour, the report, the screens at the title; game thread), `pc/src/host/recommend.c` (the first start's marker rules
and the model, pure: ctest `recommend`), `pc/src/gs/gpu_probe.c` (the GPU probe, the first start's detection, the
report's system lines; render thread), hooks in `config.c` (the marker), `host.c`, `render.c`, `pad.c` (the buttons held
while it runs), `prof.c` (`prof_tap`), `cheat_glue.c`, `coop_glue.c` (`pc_quick_start`), `lobby_glue.c`.

## The benchmark

A new game started the hub's way (no opening movie, no BioRand, Claire, Normal) in the first room of perf_bench's
`quick` suite; then each room: a teleport, 45 frames to enter, the 3 largest fixed cameras (perf_bench's standing point
of each, from the room's camera areas in memory: 20 frames to settle, 55 measured) or over the shoulder (the largest
area, 8 facings: 12 + 24); 10 rooms fixed, 3 over the shoulder, about 3 minutes. Health is kept full, cutscenes are
skipped, the pad goes to the benchmark (a press cancels). Measured with the player's own settings (vsync and frame rate
limit included: the frame times are what the player sees; GPU milliseconds are timestamps at the clock the GPU chose,
so a GPU with time to spare looks slower per frame than in perf_bench's uncapped benchmark mode, and an executed
frame's two timestamps also hold the gaps in which the GPU waits for the render thread: on the 4090 5-9 ms per executed
frame against 0.02-0.1 ms per in-between image with a busy CPU; the per-image number is the GPU's own). Afterwards everything
it changed is put back (third person, the profiler, the GPU timestamps) and `recvx.ini` is not written while it runs
(`config_save` waits on `g_bench_hold`); the game goes back to the title and is gone with the next new game or load.

Report: `<data folder>/benchmark/recvx-benchmark-<date>-<time>.md` and `.csv`. Compare reports (a player's against
ours, or two versions):

```sh
pc/tools/perf_bench.py report their.csv ours.csv      # per room and camera: frame p95, game, render, GPU, FPS, busy; B.. in % of A
```

Headless (the reports in the session's own current directory):

```sh
cd /tmp/bench && __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json SDL_VIDEO_DRIVER=offscreen \
  RECVX_BENCH=2 build64/pc/recvx "$RECVX_ISO" --skip-intro --size 1280x720 --save-dir /tmp/bench/save
```

`RECVX_BENCH=1` starts it at the first title menu without the question (`=2` also exits after the result screen; `=3`
opens Recommended Settings' screen there, `=4` the benchmark's question), `RECVX_BENCH_ROOMS=n` keeps the first n rooms.

Measured (2026-12-13, headless 1280x720, default settings, other programs loading the machine): the AMD iGPU
(radeonsi, Mesa 26.2) 59.9 FPS shown of 60, GPU busy 31 %; the RTX 4090 60.0 FPS, 21 %. Dynamic Resolution on the
iGPU at a handheld's heavy load (1440p window: Auto 3x, SMAA, Display Rate at 144 Hz): off 84 FPS of 144 ("the graphics
card is the limit"), on 142 FPS (3x -> 2x -> 1x within the first seconds): the first start's detection turns it on
for weak GPUs only (a stable resolution is worth more where the GPU keeps up).

## Recommended settings

`gs_gpu_probe`: an off-screen 1920 x 1080 target, a full-screen pass with 8 texture reads per pixel, timed between two
`glFinish` (works on every driver, timer queries or not), batches doubled until one takes 15 ms, the best of five: GPU
ms per million pixels. Reference: the AMD iGPU's 0.51 (the GPU of the performance catalogue's A/B); the RTX 4090 gives
0.007. `rec_decide` (recommend.c) turns it with the display (Auto's scale at the desktop resolution, the refresh, Frame
Rate Limit) into settings through the catalogue's cost model: the GPU share at 30 game frames a second and the image
rate; weak (base above 85 %): Dynamic Resolution and Adaptive Smoother Motion (not even 1x: HD Textures off too);
otherwise SMAA, else FXAA, while at most 55 %; Display Rate on a display above 75 Hz while at most 55 %; Adaptive
Smoother Motion above 45 %. Banding Reduction (`dithering`) is never touched: it is off until the player turns it on, and
Deband turned on is counted in the share. The safety nets and HD Textures off are only ever
added by a recommendation, never taken away.

When: a fresh install only. `config_load` hands every line to `rec_ini_line`: without a file every touched key may be
set; a file with `window_w`, `fixed_cam_version`, `coop_player_id` or `defaults_version` is the game's own (an existing
install, of any version): nothing; otherwise (RecompLauncher's settings page wrote a partial file before the first
start) only the touched keys it left out. Every save writes `defaults_version = 1`, so it never runs again on its own.
The meaning of Auto is unchanged (Dynamic Resolution is its own key). Skipped in test runs (offscreen or dummy video
driver, `RECVX_INPUT`): their fresh save folders keep the built-in defaults, so identity_check and the menu checks are
unaffected; `RECVX_DETECT=1` forces it, `=0` never. `recvx.log`: `recommend:` lines (the probe, the decision, each key
set). SETTINGS' Recommended Settings runs the probe between two frames on the render thread (the GL state it touches
put back) and shows the changes before applying them.
