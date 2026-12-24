# Native BioRand: developer guide

EXTRA > **BIORAND** makes a randomized game inside the port, from the player's own disc image, on every platform. It is
a port of BioRand by Ted John (IntelOrca): the key router of [biorand/common](https://github.com/biorand/common) and the
stages of [biorand/classic](https://github.com/biorand/classic). **BIORAND LEGACY** is something else: the game runs
BioRand's own command-line program and plays its pack ([modding/README.md](modding/README.md#randomizer-biorand)). The
two share the mod pack loader, the spoiler screen and the port's fixes for randomized rooms, nothing else.

This page says how it works and how to change it. What was decided, measured and proven, milestone by milestone, is in
[BIORAND_INGAME.md "Native BioRand"](BIORAND_INGAME.md#native-biorand); how it plays is in
[USER_GUIDE.md](USER_GUIDE.md#biorand).

## Disc in, mod out

One seed and one configuration go in, a mod folder comes out:

```
seed + configuration + the disc image  ->  <mods>/biorand-runs/<id>/
    mod.ini          what the game must do besides reading the room files
    run.json         the canonical configuration and every decision (no game data)
    RM_xxxx.RDX      the changed room files (made from the disc: never share them)
    spoiler.txt      the F8 screen's source, in the legacy log's syntax
    hints.html       the hint sheet
    generation.log   each stage's attempts, the solver's steps, times
```

- `<id>` is 16 hex digits: a hash of the generator version, the seed and the canonical configuration. The same three
  give the same folder name, and byte-identical room files, on every platform.
- The run is written to `.tmp-<id>` and renamed when complete. A failed one leaves only `failed-<id>/generation.log`
  (the newest failure), a cancelled one nothing. After a success the older runs are deleted (`BRN_KEEP_RUNS` in
  `pc/src/host/brn.h`: 1), except those a save may need: a later generator could not make them again. `keep_list` in
  `brn.c` keeps a run that a save of this save folder names (native files and both memory cards), one that
  `<save_dir>/biorand/runs.ini` does not list, one with a `keep.txt` (another save folder played it too), and all of them
  when a save can't be read. A run takes 360 to 400 MB.
- The game plays the folder as a [mod pack](modding/README.md#mod-packs) (`pc/src/host/modpack.h`), before `mods/`.
  `mod.ini` holds `[behaviours]` (all five on), `[run]` (id, seed, the seeds and options of the game's own
  randomizers, the Gold Lugers' rounds, [who looks like whom](#looks)) and `[locks]`.

## Where things are

| Path | What |
|---|---|
| `pc/biorand/routing/` | the key router and its softlock solver, a port of common's `Routing/*.cs`; knows nothing of this game |
| `pc/biorand/core/` | the decisions, without a disc: `brn_config.c` (options, configurations, run codes), `rng.h`, `classic_randomizer.cpp` (the pipeline), `doors`, `locks`, `keys`, `items`, `mod_builder` (the decisions kept), `gen_log` |
| `pc/biorand/cvx/` | this game's files: `disc`, `rooms` and `doors` (the room and door edits), `lz` (compression), `spoiler`, `mod_writer` |
| `pc/biorand/data/` | `cvx_options.json` (the options), `cvx_presets.json` (the ready-made profiles) and `cvx_map.json` (the map), embedded at build time |
| `pc/biorand/capi.h` | the C interface |
| `pc/biorand/tool/main.cpp` | the command-line tool |
| `pc/src/host/brn.c` | the game's side: loads the module, generates on a thread, plays, prunes, `runs.ini` |
| `pc/glue/brn_menu.c` | the EXTRA > BIORAND screen, the generator's dialog, run codes |
| `pc/src/host/brn_ui.c` | the screen's model without a window: tabs, Simple, pairs, item shares, changes, profile files, the lock gate |
| `pc/glue/doorlock_glue.c` | the locks while playing |
| `pc/glue/biorand_glue.c`, `coop_glue.c`, `enemyopt_glue.c` | saves; the co-op check; enemies, cast, voices and looks of a run |

The generator is a module of its own (`librecvx_biorand.so`, `recvx_biorand.dll`; in the APK on Android). The game loads
it only while generating, so it never takes address space in the 32-bit build. It exports only the `brn_*` functions of
`capi.h`. The game refuses a module of another `BRN_API_VERSION`.

**The tool** runs the same code without the game. It is built with the game and not part of the release archives:

```
build/pc/recvx-biorand --iso IMAGE --seed N [--config FILE] --out RUNS_DIR
```

IMAGE is the NTSC-U disc as ISO or CHD, FILE a JSON object of option values (what is missing keeps its default). Exit
codes: 0 done or already there, 2 usage, 3 configuration, 4 disc, 5 generation, 6 writing.

## The pipeline

`ClassicRandomizer::Run` (`core/classic_randomizer.cpp`), in this order:

1. **Start inventory.**
2. **Doors** (with Randomize Doors): the layout.
3. **Locks** (with Randomize Locks): which doors need which key.
4. **Key items**: the router places them so that the game can be finished.
5. **Items**: ammo, health, ink and weapons in the slots left.
6. **Seeds** for the game's own randomizers: enemies, cast, voices, looks. They are played by the port, not written
   into the rooms.
7. The room files, `mod.ini`, the spoiler and the hint sheet.

A stage that fails throws `StageFailure` and is tried again with the next attempt number, up to 20 times. When the key
stage uses up its attempts, the lock layout moves on, and after 20 of those the door layout. Then the run fails with
the last reason, shown to the player and in the log.

### The solver

After the router placed the keys, `RouteSolver` checks that no order of using them can lock the player out. Its limit
is a **number of steps** (`DefaultStepBudget`, 2,000,000 per check), never a time: a slow machine gets the same run,
later. Out of steps is a failed attempt, never an accepted route. The interrupt exists only for CANCEL.

With door rando the Eagle Plates are routed as reusable keys, although the game takes them away: common's count of a
removable key's doors follows the cheapest way back and so missed plates that were still needed
([BIORAND_INGAME.md](BIORAND_INGAME.md) "M8").

### Doors

The game is cut into up to four segments at three story transitions: the plane, the change from Claire to Chris and the
way to Antarctica. Story, one-way and script-only doors stay where they are. Each segment grows on its own from its
entry to its end; a door left over is connected back or sealed (a `blocked` lock). A room file change is a script
operand, a trigger record or a small block at the head of a script (`cvx/doors.cpp`), never a new room.

### Locks

A lock is a line in `mod.ini` `[locks]`, enforced by `doorlock_glue.c`: `blocked`, `side F` (opens from the other side),
`unlock F` (that other side), `key ITEM F HOLD`. The syntax is in [modding/README.md](modding/README.md#mod-packs). `F` is a
free bit of the game's saved event flags, so locks are saved and reach the co-op partner like the game's own. The key
stays in the bag while another of its locks is still shut; the last one takes it. The generic keys are the catalogue's
items with `discard`. The game's own locks are never touched.

**Only with `--dev` for now.** Without it the game hides Randomize Locks and its amount (`bu_gated`) and generates every new
run with `locks/random` false, whatever `biorand-native.json` or a profile says (`bu_gate`, called where the options go to
the generator in `brn_menu.c`). A pasted run code with locks on is refused, because without them it would be another
run. A save's run is made again with its own options, locks included. The generator, its CLI and the definition know nothing of
this.

## Determinism

The same seed, options and generator version must give the same run everywhere: run codes, saves and co-op depend on it.

- Every decision has a **name** (`items/<room>/<slot>`, `doors/<room>:<id>`) and draws from its own random stream,
  seeded by the run's seed and that name (`core/rng.h`). Adding a decision does not shift the others.
- No shared shuffles: a pick is made by a priority per candidate, drawn from the candidate's name. One option moved a
  step moves little ([BIORAND_INGAME.md](BIORAND_INGAME.md) has the measurements).
- Integers only. Option values are fixed point; there is no `float`, `double`, `<random>`, `std::hash`, unordered
  container or clock in `core/`, `cvx/` and `routing/`: ctest `biorand_lint` looks for them. Times are taken in
  `capi.cpp` and only go to the log.
- The random generator and the name hash are fixed forever.

**The version rule:** any change that can move a decision or a byte of a run's files bumps `BRN_GENERATOR_VERSION`
(`capi.h`) and, if the decisions moved, the golden digest `kGolden` (`tests/test_biorand_gen.cpp`; the failing test prints
the new value), in the same commit. Old run codes and saves then say which version made them instead of playing
another game.

## Options

`data/cvx_options.json` is in the format of common's `RandomizerConfigurationDefinition`: pages, groups, items with
`id`, `label`, `description`, `type` (`switch`, `range`, `percent`, `dropdown`, `model`), `min`, `max`, `step`, `options`, `default`.
The menu, the defaults and the checks all come from it. One extension of ours: `internal.requires` names the switch
an option needs; the menu greys the row while it is off. The type `model` is ours too: a text value, see [Looks](#looks).

`brn_config_normalize` turns any configuration into the canonical one: unknown ids dropped, missing ones defaulted,
values clamped and snapped to their step, keys sorted. Only that form reaches the generator and the run id. The player's
last settings are in `<save>/biorand-native.json`.

**Profiles** (`brn_profile_read`, `brn_profile_write`, `core/brn_config.h`): a configuration with a name and a description as
JSON, for exchange with the BioRand website. Read are our own form (`name`, `description`, `config`), any other object
with a `config` member (`profileName`, `profileDescription` are used, the rest skipped) and a bare `{"option": value}`.
The text is untrusted: at most 1 MB, unknown and missing options counted for the menu, bad values defaulted.
`recvx-biorand --export-profile` writes one. The game keeps them in `<save>/biorand/profiles/` (`brn_ui.c`;
[MENUS.md](MENUS.md)).

**Ready-made profiles** are the array in `data/cvx_presets.json`, each a profile in our own form that names only what
differs from the default. To add one, add an entry there and rows for its name and description to `tr_table.inc` (ctest
`menu_tr` asks for them; `brn_ui` checks the entry's options, `biorand_presets` that its runs can be finished).

**Where the screen shows an option** follows from its id and its page (`brn_ui.c`): a new one gets a row on its page's tab by
itself. ctest `brn_ui` fails when an option of the definition is on no tab, or on two.

### Adding an option

1. Add the item to `cvx_options.json`, and its switch to `internal.requires` if it needs one. Limits: 6 pages, 128
   items, 16 choices in a dropdown (`core/brn_config.h`).
2. Add its label, description, choices and any new heading to `pc/src/host/tr_table.inc` in every language (ctest `menu_tr`).
3. Read it in its stage with `Switch("id")`, `Value("id", scale, default)`, and draw any new decision from a stream with
   its own name. An option the game itself plays goes into `[run]` instead (`RunOptions` in `capi.cpp`, `modpack.h`, `brn_opt` in `brn.c`).
4. Bump `BRN_GENERATOR_VERSION`, always: run codes count the options in the definition's order, and the id covers
   every value. Update `kGolden`.
5. Run the tests below. `biorand_sweep` moves each item option by one step and fails when it moves an unrelated decision.

## Looks

The `looks/` options say who looks like whom, by the permanent IDs of the [model catalog](MODEL_CATALOG.md)
(`core/brn_looks.c`, used by the generator and the game).

| Option | Meaning |
|---|---|
| `looks/claire`, `looks/chris` | the look in the whole game, also in cutscenes where the other one is played |
| `looks/steve`, `wesker`, `alfred`, `alexia`, `rodrigo` | the character's look in cutscenes |
| `cast/monsters` | the monsters only cutscenes show: original (off) or drawn from `looks/enemy/pool` |
| `looks/pool` | what the characters on `random` are drawn from; this game's persons unless set |
| `looks/unique` | nobody gets the model or person another role has (on) |
| `looks/change` | `Whole Game`, or `New Each Scene`: Steve to Rodrigo are drawn again in every room |
| `looks/enemy/zombie`, `anatomist`, `hunter`, `sweeper`, `bandersnatch`, `tyrant` | the enemy's model ([ENEMIES.md](ENEMIES.md) "Enemy models"): display only |
| `looks/enemy/pool` | what the enemies on `random` and `cast/monsters` are drawn from; this game's zombies and monsters unless set |

- **A value** is `default`, `original`, `random`, one ID, or a list to draw from: IDs, `@character`, `#human` `#zombie` `#monster`
  `#voice` `#own-motion`, `darkside/*`; `-` in front takes away. Unknown words are left out; a value with nothing known in it
  is `default`. At most 32768 letters.
- **The draw** knows the catalog's numbers and the pool, never what is imported, so everybody gets the same IDs (a model
  that is not imported shows the original; why the default pools hold this game's models only). Each candidate gets a hash of
  seed, role, scene and number, the highest wins. Chosen models are taken first, then the roles
  draw in order. Doubles, hidden, `no-random` and `own-motion` models are never drawn. Steve and Wesker as the character
  played keep today's behaviour, and playable characters keep their look in every scene.
- **`original`** is the default of every character and enemy, and written into the run for the seven characters: the game's own
  look, on every PC, whatever GAME SETUP, the lobby or "Dreamcast Steve" say. A look chosen in game still replaces Claire's and
  Chris's. For these options `default` means the same. A run without `look_*` lines (made earlier) leaves the player's own look.
- **An enemy on `random`** gets one of a few models per room, by seed, room and slot, so a save shows the same ones each time and both
  co-op players see the same. An empty pool (`original`) leaves everybody as they are.
- **Old profiles**: `appearance/random` on is Random for Claire and Chris, `cast/random` on Random for the others and the monsters.
- **In `mod.ini`** `[run]`: `looks_seed`, `looks_unique`, `looks_each`, `look_<role> = <ID> | original` and, with New Each Scene,
  `pool_<role> = <hex, a bit per number>`. The enemies are roles too; `cast_monsters` (0 / 1) says that the
  run decides the enemies' looks at all (a run without it leaves the player's own Enemy Models), and `enemy_rates` holds the rates
  of Enemy Selection: Custom (`enemies/rate/*`), as recvx.ini's.
- **In a run code** a single model is its number, hand-picked models are one bit per permanent number, groups stay groups.
  Every option changed and every role and pool with a full list make a code of 1891 letters (`BRN_CODE_MAX` 4096).
- **In the game** `brn_look(character, room)` (`pc/src/host/brn.c`) is the one answer: `pc_biorand_appear` asks it for the
  player and Claire's and Chris's records, `cast_want` for the others, also with the cast off. A model that is not imported
  is the original look, once in the log. A look chosen in game drops the run's for the player (`BR_APPEAR_DROP` in the save).
- **Co-op**: both sides play the host's run and draw the same IDs. A side without a model sees the original. While the two
  import lists differ, a story character with an imported model keeps the original voice line on both sides, so the
  lines' lengths agree. Nothing new is on the wire.

## The map

`data/cvx_map.json` holds the rooms, doors, item slots, key requirements and the item catalogue. Its `about` text is the
schema's description, `SCHEMA` in `pc/tools/biorand_cvx_map.py` the checked form. That script converted it once from
classic's data; **since then the JSON is the source** and is edited by hand. Do not run the converter over it.

A room's key is BioRand's: stage + 1 and the room in hex, then the case. `1040` is stage 0, room 4 and the file
`RM_0040.RDX`, `A1F0` stage 9, room 31 and `RM_9310.RDX`; `rdts` lists every file of a place, and offsets are given per file.

### Fixing an entry

1. Read the room: `pc/tools/rdx.py script` (offsets, flags), `rdx.py dump` (records, triggers).
2. Edit the entry: a wrong `offsets` or `record` shows as an item that does not change, a wrong `requires2` or a missing
   `kind` as a softlock or an unfair route, a missing exit as a door that still leads to its original room.
3. Run ctest `cvx_map` (schema and cross references) and, with `RECVX_ISO`, `cvx_map_disc` (every entry against the disc's
   rooms) and `biorand_disc`.
4. Bump the generator version, and `kGolden` when the digest moved.

## In the game

- **Which game plays a run** is the game's state, not a setting: GENERATE, START GAME with Game Type BioRand, a loaded
  save or a co-op host. The title menu ends it. Without a run the game reads nothing of all this.
- **Saves** carry the low 24 bits of the run id and the seed in two spare item words (`itm[288]`, `itm[289]`). A save whose
  run is not there offers to make it again from `<save>/biorand/runs.ini` (`id = run code`, one line per run made or
  played), if this version still makes that run. A save is never loaded without its run.
- **A run code** is `<seed>-<generator version>-<letters and digits>` (`brn_code_write`, `brn_config.c`): the options that
  differ from their defaults and 16 check bits. A code of another generator version is refused with both versions named.
- **The hub's** CREATE GAME has no native run yet; the co-op lobby has.

### Co-op

Protocol 64, unchanged. The host announces its run in the existing pose fields (`br` 1, `br_seed` bit 31 | seed, `br_id`
the id's low 32 bits). A partner without the run stays in the lobby and needs the host's run code by clipboard: the host's
row COPY RUN CODE (there once START GAME made the run) and the partner's PASTE RUN CODE. The next protocol change should send the code itself. Details:
[COOP.md "BioRand"](COOP.md#biorand).

## Tests

| ctest | Checks |
|---|---|
| `biorand_routing` | the router: common's own tests ported, golden routes |
| `brn_config` | JSON, options, canonical configurations, run codes, profiles, looks: values, golden draws, round trips |
| `brn_ui` | the screen's model: every option on exactly one tab, Simple, Min and Max, shares, the lock gate, profile names and files (bad names, broken, huge, foreign, round trip) |
| `brn_keep` | which older runs a GENERATE deletes: never one a save needs, none when a save can't be read; an older generator's run still plays |
| `biorand_golden` | the whole pipeline without a disc: one digest, equal on every platform; retries, cancel, folders |
| `biorand_keys`, `biorand_locks`, `biorand_doors`, `biorand_doors_locks` | many seeds each; a second, independent walk must reach every key and the end |
| `biorand_presets` | the same walk over runs of the ready-made profiles in turn |
| `biorand_sweep` | one option one step: what moves, and that nothing unrelated does; a higher item rate never gives fewer; ammo for every weapon |
| `biorand_lint` | the determinism rules in the source |
| `cvx_map`, `cvx_map_disc` | the map, alone and against the disc |
| `biorand_disc` | the written rooms parse and give what `run.json` says |
| `biorand_tool` | the tool's exit codes |
| `modpack`, `menu_tr` | `mod.ini`; the texts in every language |

`cvx_map_disc`, `biorand_disc` and a part of `biorand_tool` need `RECVX_ISO`. By hand, on a generated run:

- `pc/tests/biorand_leaks.py RUN_DIR`: every exit of the written rooms leads where the run says.
- `pc/tools/brn_door_walk.py BIN RUN_DIR OUT [N] [DOOR...]`: a headless game goes through doors of the run.
- `RECVX_BRN_RUN=<run folder>`: the next game from the title plays that run ([ARCHITECTURE.md](ARCHITECTURE.md#environment-variables)).

A change on the game's side must leave the normal game and BIORAND LEGACY untouched: `pc/tools/identity_check.sh`
without a run. Generated runs hold game data; never commit one.
