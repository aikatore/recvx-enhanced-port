# Architecture

How the PC port is put together. For building see [BUILDING.md](BUILDING.md); for the
feature-specific internals see [COOP.md](COOP.md), [SERVER.md](SERVER.md), [HUB.md](HUB.md) (the co-op hub's specification),
[ACTORS.md](ACTORS.md), [MODEL_CATALOG.md](MODEL_CATALOG.md) (the permanent model IDs), [ENEMIES.md](ENEMIES.md), [THIRDPERSON.md](THIRDPERSON.md) and
[modding/](modding/README.md).

## Overview

The game code (gameplay, AI, collision, menus) **and** the original PS2 platform layer are
compiled from the [recvx-decomp](https://github.com/AshfordFamily/recvx-decomp) decompilation.
The decomp's `ps2_*.c` files implement Sega's Ninja/Shinobi API on PS2 hardware: they build DMA
chains and VIF/GIF packets and run VU microcode. Instead of rewriting that layer (and risking
behavioural drift), the port keeps it and emulates what lies underneath, at the hardware and
library boundaries:

```
game logic (decomp)  ->  Ninja/Shinobi on PS2 (decomp ps2_*.c)
                           |-- inline EE/VU0 asm  -> translated C (asm2c) on a VU0 model
                           |-- vcallms            -> VU0 microcode (static C)
                           |-- sceDmaSend/CHCR    -> pc/src/ps2/dma.c (chain walker)
                                 |-- VIF1 -> vif.c -> VU1 microcode (static C) -> XGKICK
                                 |-- GIF  -> gs/gs.c (PATH1/2/3) -> gs_gl.c (OpenGL)
                           |-- libcdvd/libpad/libmc -> host implementations
                           |-- sound driver calls (SIF on the PS2) -> audio/snd_iop.c
```

On top of that, native paths replace the hottest parts of the emulated pipeline (see
[Renderer](#renderer)), and the PC features (co-op, third person, model swaps, enemy options,
settings menus) hook into the game through small glue functions.

### Source layout

| Path | Contents |
|---|---|
| `decomp/` | the decomp as a submodule (fork, branch `pc-port`). PC changes are inside `#ifdef TARGET_PC` blocks: asm replacements, PS2-address idioms, hooks into the glue, and fixes of undefined behaviour, with the PS2 original kept under `#else` |
| `pc/include/` | `pc_prelude.h` (force-included into every decomp file: host headers, `long` as 64-bit, declarations of all PC hooks), `pc_rules.h` (pure decisions of the hooks, checked by the ctest `rules`) and replacement SDK headers (`sdk/`) |
| `pc/glue/` | PC code that needs the decomp's types: co-op, lobby, trade screen, third person, model swaps, cheats, enemy options and spawner, native renderer hooks, ENHANCED SETTINGS menu, mouse in menus, quick knife, reload button, native saves |
| `pc/src/ps2/` | EE/IOP layer: kernel, DMA, VIF1, VU0/VU1 (static microcode and interpreter), libcdvd, libpad, libmc, the sound driver's memory (`sif.c`), the address window |
| `pc/src/gs/` | GS emulation (GIF parser, register file, local memory), the OpenGL rasterizer, the frame stream, native textures, in-between frames |
| `pc/src/audio/` | CRI ADX (ADXF/ADXT), SDL audio output, the TSNDDRV sound driver (high-level emulation) and its synthesizer |
| `pc/src/movie/` | PSS demuxer, MPEG-2 decoder, movie player |
| `pc/src/input/` | DualShock 2 emulation (`pad.c`), bindings, third-person input, mouse in menus |
| `pc/src/host/` | entry point (`host.c`), render loop, settings table and `recvx.ini`, native save files (`savestore.c`), F1/F2/F3/F9 overlay (Dear ImGui), logging, profilers, model catalogue |
| `pc/src/net/` | co-op UDP, packet formats, port mapping, rendezvous client and protocol |
| `pc/src/import/` | F9 imports from other games' discs (glTF export, `.cvxm` player models): [IMPORT_OUTBREAK.md](IMPORT_OUTBREAK.md), [IMPORT_UMBRELLA.md](IMPORT_UMBRELLA.md) (Wii RVZ: `rvz.c`, `uc.c`), [IMPORT_DARKSIDE.md](IMPORT_DARKSIDE.md) (the same engine: `dsc.c`, a table), [IMPORT_DREAMCAST.md](IMPORT_DREAMCAST.md) (Dreamcast CUE / GDI / CHD: `gdrom.c`, `dc.c`; models in the game's own format); MAME CHD images (`chd.c`: the game's disc
as a `.chd`, see [Disc images](#disc-images), and the importers' and the Dreamcast's); languages from the European, Japanese and (Russian fan translation) US discs (`lang.c`): [LANGUAGES.md](LANGUAGES.md) |
| `pc/biorand/` | the native BioRand (developer guide: [BIORAND_NATIVE.md](BIORAND_NATIVE.md); proofs: [BIORAND_INGAME.md "Native BioRand"](BIORAND_INGAME.md#native-biorand)): `routing/` (key routes), `core/` (configuration, RNG, log, decisions, the pipeline), `cvx/` (the disc, the run's folder, the room pass and its compression), `data/` (the option definition, the CVX map), `capi.h` (the C interface); built into the module `recvx_biorand` (`librecvx_biorand.so` / `recvx_biorand.dll`), which the game loads at run time only to generate (`src/host/brn.c`), so it is never in the i686 window, and the tool `recvx-biorand` |
| `pc/server/` | `recvx-server` and the `recvx-client` test tool |
| `pc/tests/` | ctest programs |
| `pc/tools/` | code generators (`asm2c.py`, `vsm2inc.py`), room and map tools, test and comparison scripts |

The build (`pc/CMakeLists.txt`) has three parts: `recvx_game` (the decomp's `prog/*.c` minus a
few excluded files, plus `pc/glue`), `recvx_platform` (`pc/src`) and the `recvx` executable.
The decomp is compiled with flags that keep the PS2's arithmetic and layout assumptions:
`-fsigned-char`, `-fwrapv`, `-fno-strict-aliasing`, `-msse2 -mfpmath=sse -ffp-contract=off`
(IEEE single precision, no FMA, PS2 operation order), `-ftrivial-auto-var-init=zero`, and on
Windows `-mno-ms-bitfields`.

### Disc images

The player's disc image (SLUS-20184) is an ISO or a MAME CHD of one, read in place through `import/chd.h`:
`pc_disc_open` gives a `FILE*` that `pc_disc_read` reads by byte offset either way (a CHD's `FILE*` is registered with
its reader), `pc_disc_close` closes both. Everything that reads the disc goes through it: libcdvd (`ps2/cdvd.c`), the
ADX streams and their mouth levels (`audio/audio.c`, on SDL's audio thread), the movie player (its thread), the
teleport list and voice scans (`host/teleport.c`), the HD census (`gs/hdcensus.c`) and the language and Outbreak
imports (`imp_read_at`). Each opener has its own reader (a hunk cache of 8 decoded hunks); readers of the same image
share its decoded hunk map (1.4 MB for the US disc as a CD image, decoding it about 1 ms).

* **CHD** version 5 (`chdman createdvd`: 2048-byte units, the codecs `lzma`, `zlib`, `huff`, `flac` and `zstd`;
  `chdman createcd`, as most PS2 CHD sets are made: frames of a 2352-byte sector and 96 bytes of subcode, the codecs
  `cdlz`, `cdzl`, `cdfl` and `cdzs`). A CD image's first track is the disc: `MODE1` (from an ISO; the user data at 0
  of the frame), `MODE1_RAW` (16), `MODE2_RAW` (24, Redump's PS2 CDs), `MODE2_FORM1` (0), `MODE2` / `MODE2_FORM_MIX`
  (8), its stored pregap (`PGTYPE:V...`) skipped. Refused: parent images, other versions, other codecs. The subcode
  and a stripped sector's sync and ECC are not rebuilt (the user data is whole).
* The decoders are ours (LZMA, deflate, MAME's Huffman, FLAC frames), zstd's is zstd's own (`zstd_dec`). Every input
  is bounds-checked; ctest `chd` reads chdman's images of every codec (synthetic discs, `pc/tests/chd_samples.h`),
  `chddisc_fuzz` mutates them under AddressSanitizer, `chd_disc` compares every sector of `RECVX_CHD` with `RECVX_ISO`.
* Speed (Ryzen 7 9800X3D): decoded on the reading thread, the US disc as a CD image (75 % `cdlz`) reads at about
  38 MB/s (x86_64), a sector of a hunk not in the cache 0.44 ms; as a DVD image (chdman's default codecs) 78 MB/s,
  0.05 ms. A read of 64 sectors or more (a room's files) is split over 4 threads (`cdvd.c`, each part through a reader
  of its own): the i686 game's slowest room change of the identity tour took 40 ms of game logic from the CD image,
  29 ms from the DVD image, 19 ms from the ISO (one thread: 133 and 98 ms). Movies (their own thread) and ADX streams
  (the audio thread) decode where they read; the language import reads a CHD about 9 times slower than an ISO (66 s).
* Not read as a CHD: the BioRand generator (an external program: the menu says it needs an `.iso`).
* **CHD to ISO** (`import/chd_iso.c`, the title's dialog `glue/chd_menu.c`): when the disc open is a CHD
  (`cdvd_is_chd`), the title asks once per run (as the question about older imports; DON'T ASK AGAIN: ini
  `chd_iso_noask`), and SETTINGS > GAMEPLAY "Convert Disc Image to ISO" (title only, not in co-op) sets
  `g_chd_iso.request`, which the title menu turns into the conversion. `chd_iso_begin` runs `chd_to_iso` on a thread of
  its own: the folder's free space first (`pc_disk_free`: statvfs, Windows GetDiskFreeSpaceEx; the ISO's size plus
  16 MB), then 8 MB chunks, each decoded by up to 8 threads (logical cores minus 2, readers of their own) and written to
  `<iso>.part` and hashed (XXH3); then the file is read back and every chunk's hash compared, flushed to the disk and
  renamed to `<data folder>/disc/<chd name>.iso` (`pc_replace_file`; one of that name that is not the remembered ISO,
  i.e. made from another CHD, stays: `<chd name> (2).iso`; a path too long for recvx.ini fails the conversion); a failure
  or a cancel deletes the `.part`, and `chd_iso_sweep` (at startup and before a conversion) the `*.iso.part` a killed
  run left (not one written within the last minute: another instance converting).
  The US CD image: 1.88 GB in 9 s (i686, 14 threads). An ISO made is remembered in recvx.ini (`chd_iso_from = <size>
  <mtime> <chd path>`, `chd_iso_to = <size> <iso path>`); at start (`host.c`, before the disc opens) a disc path that
  is that CHD, with the same size and modification time (a content:// URI: the size), is replaced by the ISO while it
  has its size (`g_chd_iso.active`: recvx.ini's `iso` keeps naming the CHD), so everything that reads
  `g_config.iso_path` (the game, the imports, BioRand) reads the ISO. The data folder is the working directory
  (`home_dir`: the program's folder, `RECOMPLAUNCHER_DATA`, Android's app folder), so nothing is written beside the
  program under RecompLauncher. Test aid `RECVX_CHD_ASK`; ctest `chd` converts the synthetic discs (byte for byte;
  cancelled: no file), `chd_iso_disc` converts `RECVX_CHD` and compares the result with `RECVX_ISO`.

## Data model and memory

- **32-bit build.** Disc data contains 32-bit pointers that are relocated in place, and the
  emulated renderer's DMA chains hold 32-bit addresses. The 64-bit builds (`-DRECVX_64BIT=ON`, released as
  experimental since 0.8.2) keep native pointers in memory and 32-bit layouts only at the byte
  boundaries: [64-bit: pointers in the game's data](#64-bit-pointers-in-the-games-data).
- **EE `long` is 64-bit**: `pc_prelude.h` includes the host headers, then
  `#define long long long`.
- **Address window** (32-bit build; a 64-bit build has none: a relocatable image anywhere, see
  below): the executable is linked at `0x30000000` (Linux `-Ttext-segment`, Windows
  `--image-base` with ASLR off), so the EE's uncached/accelerated aliases (`addr | 0x20000000`,
  `addr | 0x30000000`) are identities and DMA tag addresses fit in 31 bits.
- **The scratchpad** (16 KB) is mapped at its EE address `0x70000000` when that is free. The game
  reaches it through `ps2_spr_base` (`pc/src/ps2/memory.c`): `WORKBASE`, `SPR_ADDR` and the literal
  packet addresses read it. DMA addresses with the SPR bit (`0xF0000000`, `ptr | 0x80000000`) and
  `0x7xxxxxxx` ones resolve to it in `ps2_dma_ptr` by their low 14 bits. A `0x7000000n` written as
  a DMA tag (ID 7, "end", and a count) is not an address and stays. When another program holds
  `0x70000000` (on Windows a DLL an overlay or antivirus injects), the scratchpad goes to the
  first free 64 KB step in `0x70010000..0x7FFF0000`, then `0x40000000..0x6FFFFFFF`, then
  `0x10000000..0x2FFFFFFF`, and the log says where and what holds `0x70000000`. Every such address
  keeps the rules the code relies on: 16 KB aligned (offsets are ORed in, `addr & 0x3FFF` kept),
  not below `0x10000000` (`ps2_dma_ptr` reads that as physical), not in the window `0x3xxxxxxx`, and
  below `0x7FFF0000` so its pointers stay positive 32-bit ints, as the original's (signed `int` casts,
  64-bit `long`). Its SPR-bit alias (`base | 0x80000000`) is reserved, so no `ps2_dma_alloc` block
  can lie there. Only when nothing can be mapped does the game stop ("Cannot reserve game memory").
- **The window is 256 MB**: all static game memory (room arena, texture heap, spawn pool, ...)
  is the image's `.bss` and must end below `0x40000000`; `ps2/memory.c` checks this at start.
  Host allocations (SDL, OpenGL, caches) can live anywhere, and host data built into the executable
  can stay out of it too (our texts' table and the changelog: the Linux section `.trtab` at `0x40000000`,
  Windows resources, which the check leaves out). Host-only buffers belong on the heap, not in `.bss`: the
  image's code grows with every feature and the window's end is the limit (the GS emulation's 4 MB scratch copy,
  `gs_mem.c`, is allocated at its first use for that; i686 Linux had 11.7 KB left before it). The PC raises several PS2 budgets within this window
  (see [ENEMIES.md](ENEMIES.md) and [modding/ROOM_FORMAT.md](modding/ROOM_FORMAT.md#limits-and-budgets)).
- String literals are writable (the game writes into them; the EE has no MMU protection).
- File paths are UTF-8 everywhere (`pc_fopen` in `host/fileio.c` uses `_wfopen` on Windows; the
  Windows build rebuilds `argv` from the UTF-16 command line). Settings are saved by writing a
  temporary file and renaming it over the old one.

### 64-bit: pointers in the game's data

The 64-bit work keeps native pointers in memory and the 32-bit layouts only where bytes leave
the process or come from the disc. Every form below compiles to the same code on i686
(`PC_ILP32`), checked object for object against the build before it.

- **Casts**: pointers go to and from integers as `intptr_t`/`uintptr_t` (the same types as `int`
  and `unsigned int` on i686). The decomp's `long` is 64-bit on every build (`pc_prelude.h`), so
  Win64's 32-bit `long` does not reach it; the host code's `long`s hold file offsets and counts only.
- **Pointers in untyped work areas** (an enemy's `exp0..exp3` work, read by byte offset):
  `PC_SLOT(T, base, off)` is the pointer as an lvalue. On i686 it is the 4-byte slot. On 64-bit
  it is the slot's cell in a side table keyed by the slot's address (`memory.c`
  `pc_slot_cell`), so the area's other bytes, its ints and floats at their offsets, and its co-op
  image keep the 32-bit layout. Every access to a pointer slot goes through `PC_SLOT`, a NULL
  test too, and the allocators of such areas (`bhEne_CallocWork`, `bhGetFreeMemory`) clear the
  cells of what they hand out (`pc_slot_clear`), as the PS2's zeroed work had NULL pointers.
  A slot the original read as an int stays one: `PC_SLOT(intptr_t, base, off)` (a pointer-typed
  read can change GCC's code on i686). A copy of a whole area (`memcpy`) does not carry the
  cells. The same accessor holds the other 4-byte pointer slots of the game's data:
  `NJS_TEXNAME.texaddr` (`PC_SLOT(NJS_TEXMEMLIST*, &tn->texaddr, 0)`) and the sound driver's
  `SDS_MEMBLK.m_Member[1]`.
- **The scratchpad base** `ps2_spr_base` is a `uintptr_t`; the scratchpad stays below 2 GB on
  every build but macOS arm64, which has no memory below 4 GB: there it is a 16 KB aligned block
  anywhere (`memory.c` `spr_high`), and `0x70000000` stays its DMA address. `RECVX_SPR_FORCE=high`
  does the same on 64-bit Linux, to test it.
- **The emulated renderer's DMA addresses**: a DMA tag holds 32 bits. `PS2_DMA_ADDR(p)` turns a
  host pointer into one and `ps2_dma_ptr` back. On i686 it is the pointer (the window). On 64-bit
  it is a handle into the regions registered with `ps2_dma_region` (handle ranges from
  `0x10000000` up, quadword offsets kept): the executable's segments (its static game memory:
  the room arena, the heaps, the packet buffers) and the game thread's stack. The scratchpad
  is `0x70000000`, the four `ps2_dma_alloc` blocks (anywhere in memory) have the handles
  `0x30000000 + k * 64 MB`, and EE addresses given as constants (`0x70000000`, the SPR bit) are
  DMA addresses already. So "Hardware 3D Rendering" off stays a choice on 64-bit. The emulated
  renderer's inline-asm translations that carried addresses in 32-bit registers
  (`ps2_NinjaCnk.c`, `ps2_Vu1Strip.c`, `ps2_Vu1Scissor2.c`, the water of `objitm.c` bhObj005)
  have 64-bit variants with host pointers.
- **Frame stream tags** that pair a mesh with itself between frames are `PC_PTR_ID(p)`: the
  pointer on i686, its halves folded on 64-bit. An effect's tag (`view_glue.c pc_effect_tag`)
  starts a new life when its slot's `lkono`/`lkwkp` change; where the slot holds an `OR_WORK`
  (effects 307-30C, 349), the 32-bit build reads those words out of the effect's own work (vertex
  data: such an effect is never interpolated), and the 64-bit build reads the same words of it
  (`fx_link`; the offsets pinned in `layout32.c`).
- **Layout the 32-bit build reads past an object**: what the original reads beyond a variable is
  given explicitly, as the i686 build's data has it, so every build reads the same:
  `Ps2SetFogColor` (64-bit reads of the 32-bit fog colours: the next colour in FOGCOL's upper
  bits), `Get3DSoundParameter`'s pan and volume tables (indices up to 71 and 510: zeros),
  `njCnkCvVnPs2`'s lights 1-3 of a one-light lighting (the ambient colours or `NaCnkLightEm`
  after it). `lq` ignores the low 4 address bits: the 32-bit builds have `NaCnkConstantMaterial`
  and `NaCnkDefaultOne` 4 bytes past a boundary, so `vu1SetDiffuseMaterial` reads the float
  before each as red (the MAP's constant-material rooms and marks); the 64-bit build builds that
  quadword. A motion with more objects than its model (en88 in 3/21) sets objects past the
  model's array: the 32-bit build in the model file's bytes after it (the next model's centre,
  radius and vertex chunk), the 64-bit build there too (`disc64.c pc_obj_past`, `Motion.c
  MTN_POS`/`MTN_ANG`), with the centre and radius passed on to the converted models. The
  retail reads past static tables found by a long ASan/UBSan session are given the same way
  ([Determinism](#determinism), the table of retail reads).
- **Co-op**: a `BH_PWORK` goes over the wire (`EV_ESTATE`, a grab) in the 32-bit layout
  (`PW32_SIZE`, 1408 bytes), written and read run by run (`coop_own.c` `pw32_pack`/`pw32_unpack`):
  the fields the receiver takes, each run pointer-free, at its 32-bit offset; zeros elsewhere.
  The runs' lengths are pinned on every build and their offsets on i686, where the image is the
  same bytes as before. An enemy's `exp0` image is its bytes as they are (the slot layout is the
  32-bit one); its pointer slots go as zeros or as encoded table indices (`own_types`). The
  Tyrant's work is a typed struct (`FW_WORK`) and goes by its plain runs the same way (`fw_runs`).
- **Saves** are pointer-free and the same bytes on every build (`layout32.c` pins them).
- **Disc formats**: their 32-bit layouts are `pc/include/pc_disc32.h`, pinned on every build by
  `layout32.c`; the 32-bit build relocates them in place. A 64-bit build converts them on load
  (`pc/glue/disc64.c`):
  - Ninja models, texture lists and motions (`bhMlbBinRealize`, `bhMnbBinRealize`, which every
    disc and import path goes through): the objects, models, meshsets, the texture list and
    names, and a motion's key pointer table become one native block; vertex, polygon and key
    data stay in the disc's bytes. A block lives as long as the bytes it was made from: a later
    realize whose source overlaps them frees it, and one from the same address with the same
    size (the same file read there again) writes over it, so pointers into it stay valid as
    relocated bytes did. A texture name's `texaddr` keeps the disc's word until the texture is
    loaded (`PC_SLOT` then). Motion.c's guard for reads one key past an array looks at the
    disc's key table (`pc_mnb_md2`), where those reads land.
  - The room file's header (`ROM_WORK`): its offsets become pointers, its cut table a native
    one (`CUT_WORK.cuttp`). `EVT_WORK`'s words stay offsets. The light and event camera tables
    (`LGT_WORK`, `CAM_KEYF_WORK`) are read in place: their pointer fields are never used and are
    32-bit integers on 64-bit.
  - A texture's TIM2 header carries the texture heap's list (`ADMIN`, 24 bytes): on 64-bit its
    pointers are 32-bit offsets from an anchor in the executable's data
    (`ps2_NaTextureFunction.c` `ADM`/`ADM_SET`).
  - In-place pointer tables of the disc's data keep their indices on 64-bit and the reader adds
    the base: a face's vertex table (`face_bh.c`), the water's height per vertex (`objitm.c`).
- **The `PC_SLOT` side table** removes the cells of what `pc_slot_clear` clears (tombstones, so
  no cell moves while an allocator runs inside a `PC_SLOT` assignment) and is rebuilt at each
  room change (`pc_slot_compact`) and at a frame start once tombstones and fresh cells pass a quarter of it
  (`pc_slot_tidy`); a rebuild drops the NULL cells.
- **No fixed address on 64-bit**: the Linux build is a PIE, the Windows build relocatable. The
  string literals and the data the loader makes read-only after relocating it (RELRO) are made
  writable at start, as the decomp writes into them.
- **Floating point across builds**: the decomp's float math is the same on i686 and x86-64
  (SSE, no contraction), and so are glibc's float functions; its one double function, `atan2`
  (`ps2_NaMatrix.c` njAtan2b), uses the x87 `fpatan` as glibc's i386 build does on every build
  (inline on x86-64 and 32-bit Windows; `fpatan` does not depend on the x87 precision control,
  which Windows threads start at 53 bits). Windows' float functions (`atan2f`, `asinf`, `sinf`,
  ... from mingw-w64 over UCRT's doubles) are not glibc's: Windows builds can differ from Linux
  builds in the last bit there.

## Threads and shared state

| Thread | Owns |
|---|---|
| main (`main()`, `render_loop`) | SDL window and events, OpenGL, GS emulation and presentation, the F1/F2/F3 overlay, binding capture, lobby text input and clipboard, the setting appliers (window, vsync, volumes) and **every `recvx.ini` write** |
| game (`game_thread`) | the decomp and `pc/glue` (ENHANCED SETTINGS menu, lobby, co-op incl. its UDP socket polled once per frame, cheats applied at the frame hand-off), disc reads, memory card, creating and destroying audio streams |
| SDL audio | ADX decoding in the stream callbacks (own file handle per voice), the sound driver's 240 Hz tick, its queued commands and the synth mix |
| portmap | UPnP/NAT-PMP while hosting (`net/portmap.c`) |
| update | the update check: once per start, up to three GitHub API requests, then up to three to our server, detached (`net/update.c`) |
| update-install | the update's download, check and install, when asked (`net/update.c`); the download helpers are the BioRand downloader's (`net/biorand_dl.c`, one `BrdlJob` each) |
| co-op arrival times (Windows) | waits on the co-op socket and notes when data arrived (`net_rx_us`) |
| log (Linux, `--log`) | copies stdout/stderr into the log file |

The game runs single-threaded as on the PS2: interrupts are delivered synchronously at platform
entry points (vblank waits, sync calls), and timing follows NTSC rates.

How state crosses threads:

- **Settings** (`g_config`, `g_tps`, `g_coop` options, cheat toggles, bindings) are aligned
  ints written by both menus; a reader sees the old or the new value. A change is handed over
  with `settings_set`/`settings_save_later` (release store of a dirty flag); `settings_poll` on
  the main thread takes it with acquire, runs the applier and writes `recvx.ini` 500 ms after
  the last change and at exit. Nobody else calls `config_save`.
- **Commands** from the overlay to the game are request words (`g_cheat.request`,
  `g_coop.request`, `g_coop.trade_req`), taken by the game thread at its frame.
- **Audio**: one lock in `audio.c` covers a stream's publication, gain and removal. The sound
  driver (`snd_iop.c`, `snd_synth.c`) has its own lock over the driver state, the banks and the
  command queue the game thread fills and the mixer empties.
- **Co-op status** strings are written by the game thread and read by the overlay without a
  lock; every string keeps a terminating 0, so a read may show a half-updated line but stays
  bounded.
- **Memory order** (arm64 is not x86's TSO: a store can become visible before an earlier one, a
  load can pass an earlier store): whatever publishes data to another thread does it with a mutex,
  an SDL atomic (sequentially consistent) or a release store that the other side's acquire load
  pairs with: the frame stream and the movie ring (mutexes), the lobby's key ring (head and tail),
  its clipboard, paste and file requests, the background scans' results, the import's result, the
  binding capture, a newly imported language. On x86 these are the same plain moves. Plain or
  `volatile` aligned words are left where they publish nothing (input flags, the HUD's values, the
  mouse counters): arm64, like x86, reads an aligned word whole. ThreadSanitizer (x86-64) over the
  scenarios and a co-op pair finds only those.

## Renderer

### Frame stream

The game thread runs the decomp's main loop, the VU code and the GIF parser, and only
**records** each frame's GS command stream (register writes, image uploads, display buffer
changes; `gs/stream.c`). At the buffer swap the frame is queued for the main thread, which
executes it against the GS emulation and OpenGL and presents it in step with the display
(`host/render.c`). At most one frame is in flight. A GS readback (`StoreImage`) is a sync
point: the partial frame is executed and the game waits for the pixels.

### GS emulation

- GS local memory is exact: all pixel-storage swizzles, CLUT buffer and CLD semantics,
  transfers.
- Rasterization is OpenGL 3.3 (or OpenGL ES 3.0, [below](#opengl-es)) at `scale` times the native resolution, with one render target
  per framebuffer address. Colours are stored as rgb = C/255, a = A/128: RGBA8 while Dithering is off
  (`gs_gl.c rt8`: half the bytes of every draw, copy and filter; a source alpha above 128 blends as 128, except in
  additive draws, where the shader multiplies), RGBA16F with it (fractions of a level, factors up to ~2.0).
  A texture whose base is a render target samples that target, so render-to-texture effects (for example `PS2_swap`'s frame blend) work
  unchanged.
- Textures are decoded from GS memory and cached per TEX0/CLUT, invalidated by page write
  generations.
- The GS fragment shader is compiled at start in variants (`gs_gl.c` `V_ATEST`, `V_TEX`,
  `V_REGION`, `V_FOG`), and each draw takes the one holding only the branches it runs: the same
  arithmetic, without the work and registers of the others. Above all, a draw whose alpha test is
  off or ALWAYS gets a shader without `discard`, so the GPU tests depth before shading and hidden
  pixels cost nothing. On the Ryzen 9800X3D's integrated GPU (RM_0060, 2x, at its top clock) an
  in-between image went from 3.15 to 2.68 ms, an executed frame from 2.92 to 2.62 ms;
  `layout_check.sh` stays identical.
- Clears: a batch that is one opaque black sprite over the whole scissor box (the draw buffer's
  clear after the swap, Ps2ShadowStart's of the shadow target) is a `glClear`, and of the whole
  target where everything outside the box is already 0 (`gs_gl.c fast_clear`): each target and
  depth texture knows from which GS row down it is 0 (`zrow`, kept by every writer), a few rows
  that hold something are copied aside and back. Only a whole-surface clear resets the GPU's
  compression metadata; radeonsi draws a partial one like the sprite. Ryzen iGPU, RM_0060, 4x: an
  executed frame 9.81 -> 8.53 ms, an in-between image 9.34 -> 7.97 ms (`RECVX_AB=1`). With AA or
  Deband the draw buffer keeps the box clear (the filters reach 16 rows into the zeros).
- A room's background colour (the same sprite, not black) is a `glClear` where it covers the whole target; the rows below
  the box are cleared to 0 again.
- `PS2_swap`'s copy of the finished picture into the display buffer (frame blend off: one opaque sprite, texel for
  pixel) exchanges the two targets' textures (`swap_copy`), and the final image takes the display buffer's the same way.
  `RenderTarget.lazy` names the framebuffer a target's picture is in until something needs it in its own
  (`rt_src` to read it, `rt_settle` before a draw over it, `rt_settle_from` before that framebuffer changes). The picture
  lies half a GS pixel further right and down than the copy put it.
- A native strip wholly on one side of the drawn area is skipped (`gs_native_offscreen`); the executed frame keeps a
  point of it, so its texture is loaded if an in-between image shows it.
- Opaque textured draws whose texels all pass the alpha test (`all_pass`) take the shader without it.
- The present pass takes one bilinear tap per window pixel up to 1.5 texels per pixel, above that a grid of taps.
- StoreRenderTex captures (`gs_capture_rt`) reuse up to 8 textures (a free one unused for 120 frames,
  or at a new scale or margin, is deleted): RM_4030 made and freed one of
  the target's size every frame (at 4x 4.8 ms of GPU time a frame, now 1.35).
- The render thread's CPU side: CLUT loads read GS memory through a per-format offset table, the
  common texture formats (PSMT8/T4 block by block) and render-target reloads address GS memory
  directly, and `gs_gl.c`, `stream.c`, `gs_mem.c`, `textures.c` build at `-O3` (IEEE kept:
  `-ffp-contract=off`, no fast-math). `ctest gsmem` checks each fast path against
  `gs_read_pixel`. Render thread -16 to -18 % CPU, its worst room-entry frame about -50 %.
  An alpha test whose failing pixels still write (AFAIL not KEEP) takes two draws per group of the
  batch (the passing pixels, then the failing ones). Where no pixel can pass (GEQUAL/GREATER, the
  largest alpha the shader can compute from the vertices' and the texture's largest, kept per decoded
  texture, a whole level below the reference: the translucent strips drawn with AREF 0x80), the first
  draws would write nothing and the batch is one draw of the second pass.
  Each batch sets its whole render state, so most state calls set what is already set (third person
  in the spider room, RM_6090: ~4,900 a frame, ~430 of them a change); `render/gl_loader.c` keeps the
  state its wrappers set (program, vertex array and buffer, texture bindings and filters/wraps per
  texture, enables, blend, depth, colour mask, scissor, viewport, framebuffer) and passes only changes
  to the driver. NVIDIA's driver spent ~1.5 ms of the render thread on them per executed frame and
  per in-between image.

### Widescreen (hor+)

Render targets get GS-pixel margins on both sides. The game's clip matrix
(`_Make_ClipMatrix`) and CPU culling cone (`Ps2CalcScreenCone`) are widened by `pc_hor_scale()`
while the projection is untouched, so 3D fills the margins and 2D drawn at x 0..639 stays 4:3 in
the middle. Full-screen 2D layers are stretched to the widened view as the DISPLAY settings say
(`host.c pc_overlay_begin`, `pc_overlay_x`): cutscene bars `PC_OVL_CINEMA`, fades `PC_OVL_FADE`
(always), screen effects `PC_OVL_EFFECT`, which also covers the B.O.W. gas round's green tint (`effect.c
bhDrawNtxEffect2D`) and the scope's lens tint (`screen.c bhDrawScope`; the scope's view is hor+ as any other, its reticle stays 4:3 in the middle). Model culling is widened the same way (`fNaViwHalfW`, the joint window of
`bhCheckClipModel`/`bhCheckClipPoint`). The bounding-sphere test of every chunk model
(`njCnkDrawModelLocal`: room parts, objects, effects) is replaced in widescreen and in third
person (`view_glue.c pc_model_clip`): the original compares the sphere's on-axis screen radius
(`r * dist / z`) with the screen edge, which falls short away from the axis by
`sqrt(1 + tan^2)` of the angle, so at 21:9 and 32:9 large parts near the camera vanished at the
edges while they still reached into the picture. The sphere is tested against the view's
planes instead, widened by `PC_CULL_MARGIN` (1.5) of the half width and height, the same share
of the view in every aspect; the margin also covers models whose sphere does not hold all of
them (effects near the camera) and parts turning into view. A part only this test draws with a
fixed camera is cut to the margins as below, so the 4:3 picture stays the original (without
the native 3D renderer it stays culled); 4:3 with a fixed camera keeps the original test. Room cameras hide room parts they cannot see (`hidobj`
lists, authored for 4:3). In widescreen such a part is drawn anyway, but only in the margins
(`ps2_NinjaCnk.c pc_show_hidden` -> `view_glue.c pc_margin_part` -> `pc_margin_next`): its
triangles carry `NativeVertex.cull` bit 2 and `stream.c native_draw` cuts them to the parts
left and right of the 4:3 screen (GS x 1728..2368), so the 4:3 picture stays exactly the
original, also for parts that reach across its edge. Parts that would cover the player or end
in a straight edge at the 4:3 border are left out (`native_glue.c pc_margin_reaches_43`, checked
on the model's vertices after its vertex chunk): a part whose bounding sphere reaches the camera
or the line from the camera to the player (a wall the cut looks through, or one running past
the camera) unless all its vertices lie on one side of the 4:3 view widened to take in the
player, so that their hull misses it at every depth (the courtyard walls running from the
camera's corner, 0/3 and 0/10, were missing at 32:9), and other parts nearer than the player
with a vertex inside the 4:3 view. A part next to the camera can so cover some of a margin, as
a wider lens would show it. A part left out takes along the hidden parts below it in the room's
tree whose bounding sphere lies inside its box (of its vertices in view space; `ps2_NinjaCnk.c`
`njCnkEasy*DrawObject` -> `view_glue.c pc_margin_children`, `pc_rules.h pc_margin_inside`): what
it holds, so the dolls on the shelves of Alexia's cabinet (2/5, second cut) no longer stand in
the margin in front of an empty frame. The sphere may reach out of the box by a quarter of its
radius, as spheres are loose around their models: the ship in the niche of the Gold Luger
room's corner wall (1/5, first cut, the camera turned right) floated in the margin, as did a
painting over the void in 2/1 and a shelf piece in 1/8. Trees also group parts that only stand
beside each other (a flower pot under a terrace part in 1/0, pillars along a wall in 1/7); those
stay. Some margins show no room at all: the Gold Luger room's main camera (1/5, cut 1) stands
outside the room behind its back wall, so the widened view looks past the room's back corners
into space the artists never modelled (every room part drawn, the third person way, still leaves
it empty) and the room's back colour (`rom->bak_col`) fills it. Without the native 3D renderer a hidden part is
only drawn when its bounding sphere lies entirely outside the 4:3 view and away from the
camera. "Hide Edge Models" (`model_cull`) is unrelated: it only skips actors and objects
whose test points are off the (widened) screen. Full-width scissors, fills and render-target
copies are extended into the margins. So 2D drawn outside x 0..639, which the PS2's display never showed, would appear there:
while the Itemselect and Map tasks run (status screen, item box, files, map; `main.c
njUserMain` -> `pc_menu_clip`), their 2D is clipped to the 4:3 screen (`native_glue.c`:
triangles by their clip distances, sprites on the CPU), except stretched overlays and full-width
fills. The OPTION screen's scroll plates are drawn again 1344 pixels to either side
(`adv.c DisplayOptionBg`) so the band reaches the edges.

### Native paths

The emulated pipeline (VU1 microprograms -> GIF -> GS -> OpenGL) is replaced by native paths
where it pays off. Each is switchable at run time (F1 -> Display, `RECVX_NATIVE3D`,
`RECVX_NATIVE_TEX`, `RECVX_NATIVE_RTEX`), and `pc/tools/compare_native.sh` diffs the paths
headless.

- **Native 3D** (`pc/glue/native_glue.c`, `gs/stream.c`, `gs_gl.c`): chunk-model strips
  (`njCnkCsUvh/Uvn`) no longer go to VU1. The per-vertex results of the VU1 programs (colour,
  ST/Q, fog, back-face culling of single-sided strips) are computed on the CPU; the position is
  passed homogeneously, exact to the VU0 `CALCPOINT` formulas, and the GPU projects. Triangles
  are clipped against near/far on the render thread, as the VU1 `SCISSOR` program does.
- **Ordering-table primitives**: the CPU strip functions (`ps2_Vu1Strip.c`) and the general
  builder `Ps2AddPrim` (2D polygons, effects, particles) produce native records too. Each record
  goes into the frame stream (`native_emit`) exactly where the GS would have drawn its packet in
  the sorted order: at once after the packet's TEST write, or from its ordering-table entry
  (which keeps the record's number) after the entry's texture and ALPHA writes. The packets keep
  their size (the vertices' place holds placeholder writes to `NATIVE_MARKER_REG`, never sent), so
  the ordering table fills as before.
- **The original's GS packet primitives**: `Ps2AddPrim3D` (the Ninja 3D lines, points, polygons
  and particles: `njDrawLine3D`, `njDrawPolygon3D`, `ps2_NinjaPtcl.c`) and `Ps2AddPrim3DMod` (the
  shadow's triangles) run their VU0 code as before and hand its vertices (the PACKED ST, RGBA and
  XYZF2 qwords the GS takes) to `pc_native_prim_gs` as a native record instead of a packet; the
  packet stays in the scratchpad, so an ordering-table entry fills the table as before. The record
  (`NATIVE_RAW_GS`) goes into the stream as the register writes the GIF made of the packet (PRIM,
  then ST, RGBAQ, XYZF2/XYZF3 per vertex; an effect polygon's tag after it), because the render
  thread groups those writes into primitive groups and the in-between images blend them per
  vertex in homogeneous space; a raw record (`EV_RAW`) is blended in screen space, which would
  change the in-between images of moving particles. So the stream is the same bytes as through
  the GIF, without the DMA chain and the GIF parser.
- **Render state and full-screen operations**: the scratchpad packets of `ps2_dummy.c` and
  `ps2_NaSystem.c` (blending and texture state, fog colour, Z on/off, the clears, the frame-blend
  copy of `PS2_swap`, the Palace monitor's copy, the 16-bit shadow's start, sprite and end) and the
  ordering table's texture and ALPHA writes are lists of GS register writes (PACKED A+D, the
  shadow's sprite XYZF2). With native 3D they go into the stream as those writes
  (`ps2_loadtim2.c pc_gif_regs`, `pc_send_regs`: `loadImage(0xF0000000)` and `pc_send_end` take
  that path), not through the DMA chain and the GIF; the render state they set (render targets by
  FBP, TEST, ALPHA, TEX0) is the renderer's GS state as before.
- **Native textures** (`pc/glue/texture_glue.c`, `gs/textures.c`): the game re-uploads the
  whole TIM2 to its single GS texture slot on every switch. Each TIM2 content is recorded once as
  a definition and bound on switches. CLUT uploads are executed for real; image uploads are
  deferred and written into GS memory only before something reads or overwrites them (CLUT
  loads, transfers, downloads, non-native TEX0s, render target loads, HD pack keys), earlier
  queued uploads overlapping them first. A queued upload is dropped when a later bind covers it:
  to the same slot and not larger, or anywhere within the whole pages the later image overwrites
  (an upload from (0, 0) as wide as its buffer to a page-aligned slot, not a 24-bit or high-bits
  format). Nothing read it in between, so uploads queued in between that overlap it end up under
  the later one either way. The queue stays short (about ten entries), the game's switches write
  nothing, and a forgotten definition writes only its own upload if it is still queued. Replays
  never write GS memory. Memory is
  capped (definitions 96 MB, decoded textures 256 MB). Texture identities are kept in an 8-way
  set-associative table.
- **Render textures on the GPU**: the game's only GS readback is `StoreRenderTex` (full-screen
  distortion, the stage-7 small screen, `Ps2TextureMalloc` textures). The game thread records a
  capture event instead; the render thread blits the render-target area into a texture that
  becomes a native texture definition, and the TIM2 only receives a 16-byte marker. A stale marker
  falls back to a plain upload. In widescreen the full-screen distortion captures the widened view
  (`pc_rtex_wide`) and draws it back over the whole view. The other small screen (the Palace
  monitor, `PS2_Render_Tex_Sub`) is a GS copy into FBP 476 sampled as a texture; a target's drawn
  area is its scissor cut to the vertices of 2D batches, so a CLUT upload in the pages below that
  copy does not make it stale.
- **HD texture packs** (`gs/hdpack.c`, [HD_PACK.md](HD_PACK.md)): every texture decode computes
  PCSX2's replacement key (XXH3 of the texture's GS memory and palette); a file of that name in
  `mods/textures` is checked against the original once and then bound in its place, in the same
  UV space. Three loader threads read and check the files; the render thread uploads a few ms of
  them per frame, and waits for them only under a screen fade (`Frame.fade`, a room's fade-in).
- Still emulated: the GS register/state model on the render thread (the render state the stream's
  register writes set, the GS vertex kick and drawing rules), GS memory (render-to-texture, CLUTs,
  non-native textures), render targets, and the GIF for image uploads (textures, CLUTs, the movie
  frame). With native 3D the game thread builds no GS packet that the DMA chain walker or the GIF
  parser decodes for drawing (counted over the identity scenarios and a session of 134 rooms).

### Enhanced mode: in-between frames

Game logic, physics, animation and audio stay at the original 30 Hz: they are frame-stepped
throughout the game code, so running them faster would change gameplay. Instead, the renderer
shows in-between images at the display rate:

- The engine tags every 3D mesh it draws (`njCnkDrawModelLocal[Mod]` -> `pc_mesh_begin/end` ->
  `stream_tag`) and every strip (`pc_mesh_strip`), which gives exact vertex correspondence
  between consecutive frames. Of several instances of one mesh, the one that moved least is
  matched. TEX0 is not part of the key (textures stream through rotating GS memory). Only the
  previous frame's instances that share a (strip, order) with one can pair with it: an index of
  them (`stream.c idx_build` / `cand_of`) lists those, which gives the same choice as judging all
  (a scratch build ran both on every match of 11 scenes and two co-op pairs: 0 of 8.8 million choices
  differed). It keeps a crowd linear: an imported model's see-through strips are drawn one by one,
  each an instance of its tag (ten UC zombies: ~800 of one mesh), and each was judged against all
  the others (EZ01 x 10: 37 fps, the render thread 22 ms a frame; now 60 fps, 7 ms).
- The game's clip volume reaches into the GS guard band (`pc_clip_guard`), so geometry crossing a
  screen edge is not re-cut differently every frame.
- At each display refresh the executed frame's whole GS stream is **replayed** with matched
  vertices blended in homogeneous space (x*w, y*w, w = 1/Q; S/T/Q rescaled so textures keep their
  perspective). For a display rate n times the game's (60/120/240 Hz) t = k/n; otherwise
  t = time since arrival / frame period. Untagged output (2D, screen filters) is shown as is. A
  mesh is blended if at least half its vertices moved less than 128 px; single vertices moving
  more than 512 px are not. A native 3D mesh needs only some of its strips in both frames (half
  of those paired within 1024 px): one coming into view beside the third-person camera has most of
  its strips only in the newer frame, and left unblended it jumped against its neighbours and
  opened a crack along their shared edges for one image (the elevator door of 9/10).
- **Cuts**: a frame that changed scene or camera is shown at once, without in-between images
  (the previous frame's images end at that frame itself), so no image mixes two cameras. The
  frame's scene is taken when its first mesh is drawn (`view_glue.c pc_frame_view`), because
  `bhCheckCut` changes the cut after drawing: stage, room and, unless the third-person camera is
  on, the cut (`ncut`, `camver`), the event/fixed camera mode with its event camera, and first
  person. In addition the eye and view direction of `cam.mtx` are compared (`stream.c view_cut`):
  a move of more than 10 units or a turn of more than 30 degrees in one game frame is a cut (event
  cameras can switch a frame before their number does; the game's own smooth pans between cuts
  stay below 5 units and 6 degrees). The third-person camera is not compared: it turns fast under
  the mouse but never jumps.
- **Effects** (`effect.c` 3D lists: fire, the lighter flame, muzzle flashes, smoke, sparks, blood)
  are tagged per effect (`pc_effect_tag`): the tag is the effect's `eff[]` slot and that slot's
  life (it starts again when the slot holds another effect or was not drawn in the previous
  frame), and its polygons are numbered. Effect polygons drawn later from the ordering table get
  the tag after their vertices (`Ps2AddOT` writes it to GS register 0x7E, `STREAM_TAG_REG`). So an
  effect pairs only with itself; its position (and size on screen) is blended like a mesh's,
  its animation frame (texture coordinates) and colour are the current frame's. Effects use the
  128 px limit and do not count towards the "most meshes matched" test. Effects with their own
  draw function (`ef_fnc`: Alexia's fires 263/269/274/275, the fire manager 262, the Spotter's
  searchlight 261, Alfred's laser sight 270, muzzle flashes, sparks, the particle system 302, rain,
  snow, blood drops) are tagged too; untagged they were drawn as in the newer frame, so in a
  camera turn or with Smoother Motion's in-between images they moved at 30 FPS against the
  scene. Their sprites, lines and points (`EV_RAW`) form groups of their own and their positions
  are blended like a menu's. Effects drawing a list of their own number each part from it
  (`pc_effect_part`: particle stages, trail and splash slots, blood streaks and drops), and the
  fire manager tags each fire as its own effect: numbered in draw order, a part coming or going
  paired every later one with its neighbour. An effect polygon fewer than half of whose
  vertices stayed within 128 px (a rain drop or snow flake starting again at the top) stays as in
  the new frame. The full-screen 2D effect lists (`ef_ntx2d`, `ef_trs2d`) stay as they are.
- **New meshes move with the camera**: a mesh none of whose instances was drawn in the previous
  frame is placed in the previous frame's view as if it stood still in the world and blended
  from there (`stream.c cam_move`/`nv_camera`, with each frame's `cam.mtx` and projection from
  `view_glue.c take_cam`). Drawn as in the new frame, it stood still on screen while everything
  around it moved, so with a moving camera it jumped against the scene and sank into the wall or
  floor it lies on. Enemies that animate by switching models are such meshes in every switch
  frame: the bugs of 9/17 cycle four models (`en10.c`, `en71.c`) and all switch every third game
  frame. Strips new in a matched mesh move with the camera too when the rest of the mesh did
  (`inst_still`: within a pixel), so a wall's strips coming into view stay joined to it. Effects,
  new strips of moving meshes and meshes whose instances all moved too far to pair stay as in the
  new frame; so does everything when the camera did not change.
- **Menus** ("Smooth Menus", `smooth_menus`; `view_glue.c pc_menu_smooth`: on, display-rate
  frames on, and the Firstmovie (title menu), Title, Itemselect (status screen, files, item box),
  Map, Typewriter or Option task running, no movie open): the menus are 2D, which was never tagged,
  so they were shown at 30 FPS. Each 2D polygon or sprite drawn outside a mesh is tagged by its
  look (`pc_menu_tag`, from `native_glue.c pc_native_prim` / `pc_native_prim_raw`): primitive,
  depth, texture and texture coordinates, not position or colour. Tags end in binary 10 (meshes
  are aligned pointers, effects odd). The matcher pairs it with the least-moved polygon of the
  same look in the previous frame (as instances of one mesh, `NATIVE_JUMP`); sprites, lines and
  points (`EV_RAW`) under such a tag become groups too (`RAW_KEY`) and their positions are blended
  in the replay. An untextured piece also carries which way each corner lies from the first (left
  and right arrows, horizontal and vertical lines differ), not its colour: a cursor recolours a
  row's arrows, and with the colour in the look the old row's highlighted arrows paired with the
  new row's and slid across between frames. A letter of the font
  (`sys->ef_tlist`) carries the letters before it on its line and the steps between them, so a
  changed text never slides letters from one string to another. Looks repeat (both OPTION picture
  bands show the same pictures 368 px apart and scroll round; every row of a list says "On"), so
  two more rules: a pair further apart than `MENU_JUMP` (336 px; the furthest a menu moves a
  piece in a game frame is 320 px, the status screen's panels) is two pieces, and when two
  candidates are about as near (within `AMBIG`, 4 px: a list scrolled a row) the one that moved
  as the menu piece matched before it did is taken, or none. Colours, texture coordinates and new
  or changed parts are the current frame's, so a cursor highlight or a new text shows at once.
  Executed frames are unchanged (the tags only add stream events). Our own boxes in a menu give
  each kind of box its own depth (`biorand_menu.c`, `weapon_glue.c`: cells, rows, each edge of a
  frame, each slot's mark, the cursor per side), as the look is otherwise the same for any
  untextured rectangle: a cursor's top edge paired with a cell frame's side and grew into a box
  between frames. The depth must stay below the clamp (in the status screen's projection 2D z 1 and
  more is depth 65534 for all; 0.99 is 64875). The item icons get a depth below our cursor and marks
  drawn over them (`pc_item_icon` takes one); the game's letters stay at 65534, over our frames.
  A screen that knows how its pieces move says so instead (`pc_menu_moves`, `pc_menu_moved`): in a list whose rows all have
  the same track, boxes and values, looks alone paired pieces with the neighbouring row's, so after a scroll the names stood
  in their new place while icons and tracks slid elsewhere. Its rows move as one (the rows that just left are drawn once
  more, cut at the list's edges), its light bar goes from row to row, everything else changes at once with the new frame.
  Used by the Case File screen (`ui_case.c draw_list`) and the model list (`lobby_glue.c draw_models`);
  `pc/tools/menu_motion_check.sh BIN OUTDIR` checks it.
- **Frame blend**: `PS2_swap` mixes each new frame 75% over the previous display image (a
  motion trail). Replays start from the display image as the frame found it, so the trail stays
  correct. With frame blend off the swap copies the frame instead (as during movies).
- **Replay targets**: a replay draws into a second set of render targets swapped in for its
  duration, so the executed frame's targets are never drawn over. Only the parts a frame reads
  before overwriting are copied in. The display target's start image is the previous final
  image (the two swap roles instead of being copied).
- **Render textures in replays**: a replay takes its own `StoreRenderTex` capture where the
  executed frame took one (`gs_gl.c gs_replay_capture`, one kept texture, a blit) and its draws
  bind it in place of the executed frame's. The full-screen distortion (effect 110: the
  under-water views of the submarine dock 4/3 and 8/5, the type 0 wave) draws the whole picture
  back from that capture, so bound to the executed frame's every in-between image was a copy of
  the executed frame: 0 of 1050 in-between images in 4/3's under-water cuts showed motion of
  their own, 30 FPS motion with the fixed camera (third person turns the distortion off). The
  ripple grid is the executed frame's. Also redrawn: the command room's monitor (7/3, effect 111).
- **Static strips**: a matched native strip whose blended fields are bitwise identical in both
  frames is drawn unblended from a per-frame vertex buffer instead of being clipped, converted and
  uploaded again. A batch of only such strips draws from that buffer; one that also holds blended
  strips gets the static vertices copied in and stays one draw.
- Replays load no CLUT, skip unchanged batch state, set uniforms only when they change, and
  same-value register writes do not end a batch (except inside a two-pass alpha-test batch).
- A two-pass alpha-test batch (a fail mode that still writes) is drawn group by group (a group: the
  strips between two same-value rewrites), the passing fragments and then the failing ones. Consecutive
  groups share their two draws where no group's fail pass can land on a later group's pixels: the two
  are apart on screen, or the earlier group cannot fail (its vertices' alpha and the smallest alpha of
  the 8x8 texel blocks its texture coordinates reach, from an alpha map kept per decoded texture, pass
  the test; a texture the HD pack replaces, a render target or a capture has no map, its groups keep
  their own passes); a run without a group that can fail has no fail draw. The pipe corridor 9/10's pipes are
  ~330 such groups of one atlas with a few clear texels: ~1,080 -> ~150 GL draws a frame
  (`RECVX_BATCH_CENSUS` counts why batches end; `RECVX_AB` bit 256 turns this off).

### Presentation and frame rate limit

With vsync on but a swap that returns at once (offscreen drivers, some compositors), the render
loop paces itself to the refresh: it measures the swap duration (averaged over 8 presents; below
1/8 of a refresh means the swap does not wait) and then presents on a fixed grid one refresh
apart. An in-between replay is skipped when the next game frame is already queued, and when the
GPU is still two executed frames or images behind most of a refresh later (`gs_gpu_ready`, a
fence after each): replays queued up behind each other would hold up the next game frame's execution,
and with one frame in flight the game thread would wait for it and drop below 30 updates a second
(Alexia's burning hall at 3x and 32:9 on an integrated GPU: 27.6 updates a second, frames up to
330 ms). Under GPU overload the in-between images thin out instead; the game frames are executed
and shown as before. A refresh whose in-between image cannot be made shows the frame's own image
(t = 1, a copy: no replay) instead, once per frame, and nothing older of that frame after it
(`render.c render_loop`): with the next frame queued, when nothing was presented for 1.5 game
frames (a GPU below 30 executed frames a second otherwise showed nothing for seconds); with the
GPU behind and presenting by time (VSync off, a refresh that is not a multiple of 30, the 144
limit), on the last refresh before the next frame is due (by time, t reaches 1 only when the
next frame is late, so a third of the frames were never shown). Stepped by refreshes the last
one is t = 1 anyway. The game and render threads run at normal priority on every platform (0.7.7 to 0.8.3 raised
them to `THREAD_PRIORITY_HIGHEST` on Windows, which can starve the graphics driver's own worker threads). The frame
rate limit (`fps_limit`: 30/60/90/120/144) caps presents per second below the display refresh
(`render.c present_hz`); the game itself stays at 30.

**Smoother Motion Rate and Adaptive Smoother Motion** (`interpolate_rate`, `interpolate_adaptive`; `render.c smo_*`).
Each in-between image costs about as much GPU as an executed frame (perf catalogue: 2.4 ms at 2x, 9.4 ms at 4x with
SMAA on the Ryzen iGPU), so at 120/144 Hz Smoother Motion made 4-5 of them per game frame. The renderer now makes a
new image every k-th refresh (the image step) and shows the one before again on the refreshes between
(`gs_gl.c gs_present_again`: the present shader's pass from the texture the last image was drawn from, and the
overlay's last ImGui draw data, `overlay_render_again`: no replay, no new overlay frame). Swapping every refresh keeps
every image on the display's own beat: each is shown for exactly k refreshes. (Skipping refreshes by time instead, as
the Frame Rate Limit does, can land a swap a vblank early or late.) t counts the new images: stepped by them when
hz / k is a whole multiple of 30, otherwise by time. A held image is not fenced for `gs_gpu_ready` (with it in the
pair the check waited for the executed frame before it: a quarter of the in-between images refused at 120 Hz).
- 60 FPS (the default; also for an ini without the key): k = round(refresh / 60). 60 and 75 Hz: 1 (as before);
  90 Hz 2 (45 a second); 120 Hz 2 (60); 144 Hz 2 (72: as near the cap as 48, smoother, and even; a steady 60 on
  144 Hz holds images for 2 and 3 refreshes in turn); 165 Hz 3 (55); 240 Hz 4 (60). Display Rate: k = 1.
- Adaptive (off by default): k goes up by one after two seconds in a row in which `gs_gpu_ready` refused at least
  10 % of the in-between images, and down again after 5 calm seconds when the GPU timestamps (`gs_gpu_times`: an
  executed frame 30 times a second, the in-between images hz / k - 30 times, the other images the rest) say the
  smaller step needs under 80 % of the GPU (without timer queries: after the calm seconds alone). A step down within
  10 s of a step up doubles the calm seconds needed (up to 80, until the setting is turned off and on), so a GPU on the edge does not flip every few seconds.
  Below 31 images a second (60 Hz: k = 2) no in-between images are made: each frame's own image, as Smoother Motion
  off. Without adaptive, an overloaded GPU thins the in-between images out unevenly as before (`gs_gpu_ready`).
- Not affected: frames without in-between images (cuts, menus without Smooth Menus, movies, Smoother Motion off) are
  presented every refresh as before; `RECVX_INTERP_T` runs (identity_check) keep k = 1; a 60 Hz display is k = 1.

The game reads the pad at the start of its frame and draws the frame at once, but
`ps2_NaSystem.c Ps2SwapDBuff` hands it over (`PS2_swap`, `sceGsSwapDBuffDc` -> `stream_submit`)
only after waiting for the second VBLANK since the last swap, as the PS2 did: a picture appeared a
whole game frame after the pad read that made it. With "Smooth Menus" in a menu
(`pc_menu_smooth`) the hand-over comes first and the wait after it; the game's pace and the order
of its work are the same, only the frame reaches the render thread about 30 ms sooner. Measured
headless in the inventory (press to the first image showing it, 40 presses at random times):
60 Hz 67 -> 34 ms, 120 Hz 60 -> 26 ms on average. Gameplay keeps the original order.

Picture calibration (`brightness`, `contrast`, `gamma`) is applied in the present shader
(`gs_gl.c draw_display`, uniform `u_pic`), so executed frames, in-between images and movies get it
and the overlay drawn afterwards does not. At the neutral values the shader skips it and the
output is bit-identical; `gs_picture` is the same formula on the CPU (F1's test pattern).

The present shader also does the scaling to the window: enlarging, one bilinear tap per window
pixel (as before); reducing (an Internal Resolution above the window), an even grid of
`ceil(texels per pixel)` bilinear taps per axis (at most 8) over the pixel's footprint, averaged.
A single bilinear tap at 3x and more read only the texels next to each sample point and skipped
the rest, so 6x on a 1280x960 window looked hardly smoother than 2x; now every texel counts
(supersampling). At 1x per pixel or below the output is unchanged.

**Anti-aliasing** (`anti_aliasing`: Off, FXAA, SMAA; `gs/aa.c`) filters the 3D scene only, not the
finished picture: text, menus and other 2D stay as drawn. It runs mid-frame on the scene's render
target at internal resolution (well above the window: at the window's, see below), before the
picture is scaled to the window: the filters find the
steps where they are one pixel wide (after bilinear enlarging they are soft ramps the edge
detection misses or smears; after reducing they are partly blended already), and the result is
then supersampled with the rest. Where it runs is found in the frame's GS stream
(`stream.c aa_split`, once per executed frame): after the last 3D draw before the first 2D draw on
the target the first native 3D strip draws to. 3D: native strips with a depth (w != 1), particles
(points/lines/sprites from 3D `Ps2AddPrim`, `NATIVE_RAW_3D`), and GS-path draws under a mesh or
effect tag. 2D: native strips with w = 1 and 2D sprites (`Ps2AddPrim2D`: the font, messages,
menus, letterbox, our boxes), except those covering the whole screen (fades, the camera vignette,
the under-water distortion: layers of the scene, drawn over the filtered 3D). Untagged GS-path
draws (clears, the shadow composite, the display copy, movies) count as neither. The game draws
its opaque 3D, then the ordering table: translucent 3D and effects by depth, its 2D at the front
priorities, so the split is clean; in the rooms, cutscenes, third person, the under-water view and
with the weapon shortcut screen open measured with `RECVX_AA_TRACE=1` (one line per executed
frame: the split, and how many 3D draws came after the first 2D, which stay unfiltered) none was
left out. No 3D (title, menus, inventory, files, map, movies): no filter, the picture is
bit-identical to Off. 2D drawn before the scene's 3D (under it): no filter rather than blurring
it (the inventory's CHECK view: the item's 3D model over the 2D panels). Without Hardware 3D Rendering the game's 2D is GS-path drawing like the rest, so there is no
anti-aliasing. The filter writes into a spare texture of the target's size that then becomes the
target (`gs_gl.c gs_scene_aa`, swapped as the replay targets are), so nothing is copied; pixels
it leaves alone, and alpha everywhere, are copied exactly. In-between images run it at the same
stream event (`RECVX_REPLAY_CHECK` stays exact), so real and in-between images match; frame
dumps include it. FXAA is our own implementation of the published FXAA 3.11 quality algorithm
(edge threshold 0.125, minimum 0.0312, sub-pixel 0.75); SMAA is SMAA 1x (luma edges, ULTRA
preset: threshold 0.05 for the dark rooms, 32 search steps, diagonals and corners), its area and
search textures computed at start by a C port of SMAA's generator scripts (`gs/smaa_tables.h`,
the 160x80 slice SMAA 1x reads; `ctest aa_tables` checks them against SMAA's own) instead of
shipped as data. Off costs nothing (no stream scan, no pass). At the target's resolution the cost
grows with the internal resolution, not the window (Ryzen 9800X3D iGPU, main hall, GPU time per
executed frame / in-between image): 2x +0.3 / +1.1 ms FXAA, +0.8 / +1.8 ms SMAA; 4x +3 / +2 ms,
+6 / +5 ms; 6x +7 / +9 ms, +15 ms (in-between images then no longer fit).

**At window resolution.** With an Internal Resolution well above the window (from 3 target pixels
per window pixel, 1.73 across and down: 3x and 4x on a 720p window, 4x on 1080p; `gs_gl.c
AA_WIN_MIN`) the filters, Deband too, run on the picture as the window shows it, at the same split:
`aa.c lo_fs` reduces the scene's display area to the window's pixels with the present pass's own
taps, the filter runs on that as on a game drawn at the window's size, and `back_vs`/`back_fs`
write the window pixels it changed back into the target, in place: one point per window pixel, the
unchanged ones culled in the vertex shader, each changed one filling its target pixels with the
filtered colour (rgb; alpha stays). The present pass averages those target pixels again, so the
window shows the filtered window-resolution picture, while the target keeps its full resolution away
from the edges and for the 2D drawn on top (text and menus stay as drawn, as before). FXAA runs there
without its sub-pixel blend (0 instead of 0.75): at window resolution it softened thin texture lines
a window pixel or two wide (planks, grates) that at 4x it never sees as edges. Why not on the
finished picture: the 2D is drawn into the same target after the split. Cost (same iGPU, prison
0/6, `RECVX_GPU_TIME=2`, GPU ms per executed frame / in-between image, before -> after): 720p 4x
SMAA 6.8 / 6.3 -> 2.5 / 2.9, FXAA 3.6 / 4.6 -> 2.2 / 2.5, Deband 5.2 / 6.2 -> 3.0 / 3.9; 720p 3x SMAA
4.0 / 4.9 -> 2.1 / 2.6, FXAA 2.2 / 2.6 -> 1.7 / 2.0, Deband 2.9 / 3.6 -> 2.5 / 3.1; 1080p 4x SMAA
6.5 / 9.4 -> 3.8 / 4.6, FXAA 3.6 / 4.2 -> 3.0 / 3.5, Deband 5.1 / 6.7 -> 4.2 / 5.4; `perf_bench.py`
quick suite, heavy config (4x, SMAA, Smoother Motion, HD pack, 720p): GPU per executed frame 16.5 ->
10.9 ms, images shown +30 %. Below the
threshold the reduction, the filter and the write-back cost as much as the filter at the target's
resolution or more (720p 2x, 1.8 target pixels per window pixel: SMAA 1.9 -> 1.8, FXAA 1.3 -> 1.4,
Deband 1.4 -> 1.8 ms; 3440x1440 4x: SMAA 8.6 / 5.6 -> 8.2 / 7.8-9.8), so it stays there. The look,
measured against the same scenes drawn at 8x without anti-aliasing (`identity_check.sh` runs of the
tour, fx and play scenarios, old against new): at 720p 4x 0.002-0.05 % of the pixels differ by more
than 16 levels, the mean by 0.02-0.08 levels; SMAA's edges come out 2-3 % softer (mean gradient on
the reference's edges), FXAA's within -6 to +1 %, Deband's the same (0.2 levels mean; its 4x4 tile
of tap directions is now per window pixel, a slightly coarser grain that only a contrast stretch
shows). Side by side at 6x zoom no difference is visible. A test aid forces the choice:
`RECVX_AA_WIN=0` never, `1` whenever the picture is reduced.

**Dithering** (`dithering`: Off, On, Deband) against colour banding, which a CRT hid on the PS2.
Where the steps come from (measured in the graveyard 0/2, the prison yard 0/3, the lamp-lit room 1/3
and the Antarctic corridor 6/3, float dumps of the 16F targets): every GS draw ends with the GS's
truncation to whole 8-bit levels (`floor` in the fragment shader), so lighting and fog gradients
come out as plateaus a level apart, also where the inputs (interpolated vertex colours and fog,
texels times colour / 128) vary smoothly; the 16F targets then hold only whole levels and their
extra precision never shows. Without the truncation 61-77 % of the scene's channel values lie
between two levels. On top, some textures carry their own steps (gradients in 16-colour palettes,
plateaus 2-3 levels apart, e.g. the graveyard's fogged wall), which no output precision removes.
On: a frame with a 3D scene (the split of `stream.c aa_split`, now also found for Dithering) draws
its 3D without the truncation (`gs_gl.c` variant `V_SMOOTH`: a value between
two levels keeps its fraction, half a level lower, so the gradient runs through the middle of the
GS's steps and the average brightness stays; whole values, alpha and the alpha test stay as the GS
computes them). The 2D after the split is truncated as before. Draws that read a render target
(the display copy into the display buffer at the end of the frame, effects) take the texel's
fraction across: the GS results of its two neighbouring levels, blended by it (variant `V_RTMIX`). The
present pass then rounds the kept fraction up or down by a threshold per window pixel (interleaved
gradient noise; `present_fs` with `DITH`), after the supersampling and the picture calibration: the pattern is fixed
on the screen, so it does not crawl or flicker, and in-between images get the same one. A pixel on a
whole level before the calibration (text, menus, flat colours) is written as without it, so frames
without a 3D scene (title, menus, inventory, map, movies) are bit-identical to Off. Deband: after the
anti-aliasing at the split, `aa.c deband_fs` takes four taps on a circle of 12 game pixels (radius and
angle from the pixel's place in a 4x4 tile), read from a copy of the scene at the game's resolution so
that neighbouring pixels' reads stay together in the texture cache, and where all four are within
3.5 levels of the pixel replaces it with their average; edges and stronger texture detail stay, faint texture detail is softened a
little. A quirk of the 16F targets: a whole level k/255 is stored a little below k on GPUs that
round to half precision towards zero (radeonsi: every value measured), so with the truncation a
render-target copy loses one level (Off's display copy darkened the picture by about one level until
its targets became RGBA8, which hold k/255 exactly; with `RECVX_AB_OFF=10240` it still does);
On's copy snaps whole texels back to their level and is exact, as the GS's. Off compiles and runs exactly the shaders it had
(`layout_check.sh` identical) and costs nothing (no stream scan, no pass). Cost (Ryzen 9800X3D iGPU,
graveyard 0/2, GPU time, another program loading the GPU at the same time, so the smallest of the
2-second samples): On's dither in the present pass +0.02 ms at 1080p, +0.1-0.4 ms at 4K; its
3D-scene shaders below the noise (about 1 ms between samples). Deband per executed frame and
in-between image: about +1 ms at 2x, +5 ms at 4x (the game-resolution copy and five reads per pixel;
full-resolution taps cost 15-20 ms at 4x); well above the window it runs at the window's resolution
(see Anti-aliasing above: 4x on 720p 5.2 / 6.2 -> 3.0 / 3.9 ms).

`glGetError` is read only every 64th executed frame (reading it after every flush made the
render thread wait for the driver's GL thread).

### OpenGL ES

The renderer also runs on OpenGL ES 3.0 (Android, milestone M7). The host asks SDL for an ES 3.0
context instead of a 3.3 core one when `gs_gl_es_wanted()` says so (`--gles`, `RECVX_GLES=1`, or the
CMake option `RECVX_GLES`, on for Android); `gs_renderer_init` then goes by the context it finds
(`GL_VERSION` "OpenGL ES ...": `g_gles`), so any context the host makes works the
same. There is one renderer: every ES difference is a branch on `g_gles` or a rewrite of the
shaders, and the desktop path compiles and runs exactly the shaders and calls it had (identity below).

- Shaders are written once, for GLSL 3.30. On ES, `gs_gl.c compile` hands them through `es_source`:
  the `#version 330 core` line becomes `#version 300 es` with `precision highp` for float, int and
  sampler2D (the GS arithmetic works on 0..255 with fractions of 0.0001: mediump has 11 bits, and a
  texture read has the precision of its sampler); `gl_PointSize = 1.0` goes before `gl_Position`
  (ES leaves an unwritten point size undefined, desktop GL draws 1 pixel); `gl_ClipDistance` stays with
  `GL_EXT_clip_cull_distance` and is blanked without it. That costs nothing visible: `stream.c
  native_draw` clips native triangles to the near and far planes on the CPU already, so the GPU's
  clip distances only trim rounding (with the extension masked on the RTX 4090: 4 of 181 `fx` frames
  differ, at most 14 pixels by 1 level, on the ground at the camera's near plane; `play`, `water`,
  `tour` identical). ImGui's backend gets `#version 300 es` (on Linux its loader finds the ES context at run
  time; the Android build compiles it with `IMGUI_IMPL_OPENGL_ES3` and links libGLESv3).
- Calls ES lacks: `glClearDepth` is `glClearDepthf` (`es_init` puts it into the loader); the test aids'
  readbacks of the 16F targets read floats and convert them as the GL driver does (`read_rgba8`: the
  same bytes on the RTX 4090); `RECVX_ZROW_CHECK` skips depth (ES cannot read it); GPU timestamps
  (`RECVX_GPU_TIME`, Dynamic Resolution) need `GL_EXT_disjoint_timer_query`, without it Dynamic
  Resolution holds still; `RECVX_GPU_TIME=2`'s samples-passed counts are off (no `GL_SAMPLES_PASSED`
  in ES). HD packs: BGRA DDS files by texture swizzle (no `GL_BGRA` upload in ES); BC1-3 and BC7
  where the GPU has no S3TC or BPTC (most Android GPUs) are decoded on the CPU with bcdec by the pack's
  loader threads after the file's check, so the render thread only uploads (RGBA8, 4 or 8 times the memory,
  counted in the pack's budget, 512 MB on ES, `RECVX_HD_CACHE_MB`; the decode time is in the summary line's
  checks). After a lost context the replacements it held are read again at once and their draws wait for
  them (as under a fade), so the originals do not show meanwhile. The internal
  resolution is capped so that the widest target fits `GL_MAX_TEXTURE_SIZE` (ES 3.0 promises 2048,
  older Android GPUs have 4096: 4x widescreen would not fit).
- Not used anywhere, so nothing to port: `glPolygonMode`, `GL_CLAMP_TO_BORDER`, 1D and rectangle
  textures, `glMapBuffer` (`glMapBufferRange` only to map ES's vertex stream once), `glDrawBuffer`/`glReadBuffer`, `glCopyImageSubData`, dual-source blending,
  `gl_FragDepth`, BGRA or `8_8_8_8_REV` readbacks, `glGetTexImage`, PBOs, integer textures. ES 3.0 has
  everything else the renderer uses: `glBlitFramebuffer` (colour and depth), `texelFetch`, sync
  objects, `DEPTH_COMPONENT32F`, `GL_R8`/`GL_RG8`, texture swizzle, `glInvalidateFramebuffer`.
- **RGBA16F targets** are needed with Dithering (RGBA8 without it, see [GS emulation](#gs-emulation)), so ES needs
  float16 colour buffers: core in ES 3.2, and `GL_EXT_color_buffer_half_float` or `GL_EXT_color_buffer_float` on ES
  3.0/3.1. `es_init` asks the driver itself (a small 16F target, complete or not) and stops with a message where it
  cannot. Coverage: ES 3.2 is the rule on current Android GPUs; on gpuinfo.org (all ES reports,
  2.0 ones included) `GL_EXT_color_buffer_float` 66 %, `_half_float` 63 %; for comparison
  `GL_EXT_clip_cull_distance` 24 %, `GL_EXT_disjoint_timer_query` 62 %, S3TC 6 %, BPTC 4 %.
- Bandwidth on tiled (mobile) GPUs: `glInvalidateFramebuffer` (ES only) on the colour of a target
  about to be overwritten whole (the final and start image copies, the replay targets' copies:
  `blit_color`; the AA and Deband passes, `aa.c pass`) so it is not loaded first, and on the window's
  depth and stencil before the swap so they are not stored. A 16F target is 8 bytes a pixel: at 2x
  (1280 x 1024 for the 640-wide draw buffer, more with widescreen margins) 10.5 MB, twice an RGBA8
  one (used while Dithering is off); with Smoother Motion each in-between image adds a few whole-target copies.
- Per draw, nothing that may wait for the GPU (ES only, desktop GL unchanged). The vertex stream: with
  `GL_EXT_buffer_storage` (Adreno, Mali, Mesa, NVIDIA) it is mapped once for good (persistent, coherent) and each
  batch is a `memcpy` into it (`gs_gl.c es_ring_take`): a ring of 4 sections, a fence put behind a section's draws
  when the stream leaves it and waited for before it is written again (the GPU would have to be several frames
  behind). Before, each batch was a `glBufferData` with its vertices (a fresh store; a mapped range per batch,
  tried first, cost an Adreno 710 ~0.75 ms each): 200-430 a frame in the heavy rooms, 30-140 us each on the Adreno
  (the driver waited for the GPU to rename the buffer: 12-48 ms of the render thread, 85-95 % of its GL time;
  Mesa: < 1 ms in all). Without the extension (or `RECVX_GLES_NOEXT=GL_EXT_buffer_storage`) that fresh store per
  batch is still the path; the log's `gl: OpenGL ES: vertex stream` line says which. And `gs_flush` binds its target
  only when it is not bound already (a tiled GPU's driver may end its render pass at a bind). Both once per batch:
  the title menu has ~250 a frame, SETTINGS ~1,000 (each letter of the game's font loads its CLUT through a PSMT8
  `TEX0` and draws with PSMT4, two `TEX0` changes a letter). The perf log (`RECVX_PERF_LOG` or the ini's
  `perf_log`) counts and times the calls that can wait (vertex uploads, fence waits, ...) per executed frame.
- **iOS** (Apple's OpenGL ES 3.0, `gl_loader.c`): SDL draws into a framebuffer of its own, so framebuffer 0 is mapped to it
  when bound; vertices go through the macOS path (`vbo_put`: a new store per batch), there is no `GL_EXT_buffer_storage`.
- **A lost context** (Android may drop the GL context while the app is in the background; SDL then
  makes a new one current and sends `SDL_EVENT_RENDER_DEVICE_RESET`): `gs_gl_context_lost()` forgets
  every GL name without a GL call (the objects are gone, and the new context may already be current;
  ImGui's backend is shut down with no context current, so its deletes reach nothing), and
  `gs_gl_context_restored()`, with the new context current, loads the functions, compiles the
  programs and makes the vertex arrays again. The rest comes back when next used, as at the start:
  render targets reload from GS memory (it is on the CPU), textures decode again from their
  definitions, HD pack replacements are read again (the originals' GL names that found them are
  forgotten), the AA, movie, clear and capture-pool objects are made again, and render-texture
  captures, whose pixels were only on the GPU, are transparent black until the game captures again.
  The shown image is black until the next executed frame. `RECVX_TEST_CONTEXT_LOSS=n` destroys the
  context and makes a new one every n executed frames (the order SDL uses on Android, where
  `host/android.c` calls `gs_context_reset()`, both in one). Every 150 frames over `play`, `fx`,
  `movie` (ES and GL) and over an HD pack's `play`: all frames identical to the run without losses.
  With SMAA and Deband the bottom rows differ a little from the first loss on (`play`: up to 30
  pixels a frame in rows 468-479, up to 14 levels): the rows under the picture (480-511) held what
  only the GPU had drawn, are reloaded from GS memory, and the filters reach into them.

Proof (RTX 4090, NVIDIA 620.70, and Mesa llvmpipe; `pc/tools/identity_check.sh`, whose `ENV` can
carry `RECVX_GLES=1` and `INI` extra settings):

- Desktop GL unchanged: main against this renderer, both on OpenGL 3.3, x86_64 and i686, all seven
  scenarios: frames, stream and audio identical.
- OpenGL ES 3.2 (NVIDIA's ES context) against OpenGL 3.3, the same binary on the RTX 4090: all seven
  scenarios identical (stream and audio as well: they do not depend on GL), and so with SMAA, Deband
  and widescreen (856 x 480) over `play`, `fx`, `water`; FXAA and Dithering; 4x; the emulated
  renderer (`RECVX_NATIVE3D=0`) over `play`, `door`, `fx`; an HD pack over `play` and `tour` (as
  between two GL runs: the replacements load in the background, so a frame may catch one a frame
  earlier or later). The HD pack's S3TC and BPTC decoded by bcdec instead of the GPU
  (`RECVX_GLES_NOEXT`) give the same pixels once loaded (the slower decode shows a few replacements
  some frames later). The F1 overlay: 28 pixels 1 level off (ImGui's own ES shaders).
- Mesa llvmpipe, OpenGL 4.6 core against ES forced to 3.0 (`MESA_GLES_VERSION_OVERRIDE=3.0`): six
  scenarios identical; `fx` 32 of 181 frames differ by 2-9 pixels each, the ends of the rain's 1-pixel
  lines, which llvmpipe draws differently in an ES context (two GL runs and two ES runs are each
  identical).
- Cost on the RTX 4090 (the `play` walk at 4x and 2x, and with SMAA and Deband): the render thread's
  CPU time and the GPU time per executed frame and per in-between image the same within 5 % (about
  1.1 / 4 ms and 0.56 / 1.6 ms).

## What is still emulated

The PS2 plumbing is being replaced by plain calls step by step (the 64-bit plan's milestone M1), each
step checked against the build before it: `pc/tools/identity_check.sh` (stream hash per frame, audio
sample for sample, frames; [Determinism](#determinism)), `layout_check.sh` (legacy and new menus,
native and emulated renderer), `screens_check.sh`, the ctests and the co-op checks. "Hardware 3D
Rendering" off (`RECVX_NATIVE3D=0`) keeps the fully emulated renderer, the original's look and the
`compare_native.sh` oracle; its path stays as it is.

| Part | Today |
|---|---|
| Ninja/Shinobi PS2 layer (`ps2_*.c`) | chunk strips, CPU strips, 2D prims, `Ps2AddPrim3D`'s primitives, textures and StoreRenderTex are native records, handed to the frame stream directly (`native_emit`) in the ordering table's order; the render state around them (texture, ALPHA, TEST, render targets) is GS register writes, handed to the stream as such (no packet decoding with native 3D) |
| `Ps2AddPrim3D`, `3DMod`, particles | with native 3D: native records of the vertices (`NATIVE_RAW_GS`), into the stream as the GS register writes the packet made (the in-between images blend those); the asm2c projection stays (game logic: its VU0 state); "Hardware 3D Rendering" off: GS packets |
| DMA chain walker (`dma.c`), VIF1 (`vif.c`) | the ordering table no longer goes through it: its chain holds entry numbers instead of addresses and `ps2_dummy.c` (`pc_ot_send`) hands it to the GIF in the DMA's order; so are the texture and CLUT uploads (`LoadToVram`, `Send_1024_Clut_data`: no image address in a tag) and the one-tag chains of the shadow and the movie frame (`pc_send_end`). Still walked by it: the VU microcode uploads at start and, with "Hardware 3D Rendering" off, the scratchpad packets (EE address `0xF0000000`; with native 3D they are register writes, `pc_send_regs`) and the emulated renderer's VIF1 packets. With native 3D nothing goes to VIF1 (the per-mesh VU1 constants upload is skipped, `ps2_NinjaCnk.c`) |
| VU1 microcode | runs only with "Hardware 3D Rendering" off |
| VU0 programs | CALCPOINT, CALCPOINT_INIT, CALCPOINT_END, INIT_CALC_COLOR, CALC_COLOR, CLIP_VIEW_VOLUME_ALL, WAVE_INIT and WAVE_CALC (water rooms) are native C (`vu.c`; no stall in them changes a value). The others run as static C generated from the microcode (`vu_static.inc`, with the pipeline's timing): the scissor programs of the emulated renderer. `RECVX_VU_CHECK` / ctest `vu` check the native programs against the interpreter, `RECVX_VU_NATIVE=0` turns them off |
| asm2c output | 165 sites in 16 files run translated EE/VU0 asm on `g_vu0`. Operand registers that are only base addresses are C pointers (`pc/tools/asm2c_ptr.py`, which `asm2c.py` applies too), and so are, by hand, the registers copied or combined from them in the game logic and the native 3D paths (`face_bh.c`, `njplus.c`, `ps2_NaMath.c`, `ps2_NaMatrix.c`, `njCnkCvVnPs2`, the CPU strips and scissor set-up of `ps2_Vu1Strip.c`); integer operands are plain casts. Of the code's 758 32-bit address idioms (`EE_PTR`, `(int32_t)(uintptr_t)`) 46 are left, all on the emulated renderer's paths (the VU1 packet loops of `njCnkCsUvh`/`njCnkCsUvn`, `DrawScissorPolygon*`), plus 20 loads and stores at 32-bit addresses: those paths and `bhObj005` (water), which keeps a pointer in a vertex's x (a data layout for the 64-bit work) |
| GS register file and local memory | kept by design: the texture and CLUT formats, render targets by FBP, the HD-pack keys |
| sprites, lines, points, full-screen operations (fades, copies, the 16-bit shadow) | with native 3D handed to the stream directly: `Ps2AddPrim`'s as raw records, `Ps2AddPrim3D`'s as `NATIVE_RAW_GS` records, the state packets and full-screen sprites as their register writes; drawn by the GS rules of `gs.c`/`gs_gl.c` (the renderer's state model, kept with GS memory) |
| SIF | gone: the decomp calls the sound driver directly (`iop_rpc_dispatch`, `iop_write` from host addresses, `iop_read`; `pc/src/ps2/sif.c`). The driver's memory keeps its IOP addresses (offsets its protocol passes back and forth) |
| sound driver (`snd_iop.c`), synthesizer and sequencer (`snd_synth.c`), ADX (`adx.c`) | high-level emulation; the synth and ADX stay (they are the formats' decoders) |
| libcdvd, libpad, kernel/vblank, libmc | kept: disc reads, the DS2 report as the bindings' format, the frame clock, Memory Card mode |

## VU emulation

VU microcode is not rewritten by hand: the decomp's `vsm/*.vsm` listings are converted to
decoded tables (`pc/tools/vsm2inc.py`). The execution model handles FMAC latency, delayed
MAC/clip flags, Q latency and branch/[E] delay slots, because the original programs are
hand-scheduled around them. The programs are compiled statically: `vu_step()` (one instruction
pair) is inlined into a switch with one case per micro address (`vu_static.inc`), so the C
compiler folds every decoded field into straight-line code. Both paths share `vu_step()`.

Inline EE/VU0 assembly in the decomp is translated to C by `pc/tools/asm2c.py`.

The VU0 time is almost all `VU0_CALCPOINT` (one vertex of a chunk model per call, 97-99% of
the microcode time in every scene) and the macro-mode ops of the translated asm (skinning,
matrices, `Ps2AddPrim3DMod`). These run as native code with the same operations in the same
order, the same clamping (`vu_clampf`: Inf/NaN -> +-FLT_MAX, denormals -> +-0), flags and
resulting VU state:

- `VU0_CALCPOINT` (`vu.c calcpoint_fast`): every light setup, directional and point lights. The
  program has no loops and its stalls only delay, so its timing is resolved statically: which
  DIV/RSQRT result each `MULq` reads (and Q at the end), which FMAC's MAC flags each `FMAND`
  reads, the CLIP flags at `FCGET`. Work whose result the program overwrites is skipped.
- Whole vertex runs (`vu0_calcpoint_n`, called by `njCnkCvVnPs2` through a `TARGET_PC` hook in
  the decomp): four vertices per vector, one per lane, with the same operations per vertex;
  only the last vertex runs through `calcpoint_fast`, which leaves the VU state of the
  per-vertex calls (vi11 and the clip flags are folded over the run). On x86 this kernel is
  also compiled for AVX and chosen at run time (`RECVX_VU_AVX=0`: SSE2).
- Macro mode: `vu_upper` (`vu0.h`) is inline; at the asm2c call sites all its arguments are
  constants, so each COP2 op folds to a few vector instructions. The strip clip test of
  `njCnkCsUvh/Uvn` (`vu_strip_clip`) is the same ops in one loop.
- The four-lane layer (`vu_simd.h`) is SSE2 (x86), NEON (arm64), or plain C with the same
  results (`RECVX_VU_PORTABLE`, any other build). arm64's vector unit follows the FPCR as its
  scalar one does (Linux and Android start threads with neither flush-to-zero nor default
  NaN; AArch32's NEON had both), so each lane is the C operation; where an instruction's own
  rule differs, the C one is built: MAX/MINI compare and select (`fmax`/`fmin` return NaN and
  order -0 below +0), FTOI gives `INT32_MIN` out of range as `cvttps2dq` does (`fcvtzs`
  saturates), the clamp tests the bits.

`CALCPOINT_INIT`, `CALCPOINT_END` and `INIT_CALC_COLOR` are native too (`calcpoint_init_fast`,
`calcpoint_end_fast`, `init_calc_color_fast`: stores, loads and constants, and one and three
FMAC ops whose results nothing waits for; the MAC flags are the last op's; ctest `vu` runs them
on random states against the interpreter).

`CALC_COLOR` and `CLIP_VIEW_VOLUME_ALL` (`calc_color_fast`): the per-vertex VU0 work of the
see-through strips (`vu1DrawTriangleStripTransDouble`, the only caller: hair, lashes and other
alpha parts: 100-400 calls a frame in most retail rooms, up to ~2200 in the Antarctic Base,
~4400 with an imported Umbrella Chronicles model; 160-185 ns a call static, 12-21 native). The
transform, the CLIPs, one of the eleven colour routines that `INIT_CALC_COLOR` put at VU memory
187 (JALR: `cc_routine`, all of them, the Spe3 ones' 17-step MUL loop included) and the six FCOR
tests. The routine runs with the transform's results still in flight, but VF reads interlock (a
stall only delays), and the FCORs come at least five cycles after the last CLIP (the shortest
routine is two pairs), so they see all three: the timing changes no value. (The FCOR masks also
ask for flags that exclude each other, y+ and y- of one CLIP: none fires in the game.) Any other
address at 187 (the game never writes one) runs the microcode.

`WAVE_INIT` and `WAVE_CALC` (`wave_init_fast`, `wave_calc_fast`): the water surface (`objitm.c`
bhObj005, rooms 0/14, 1/13, 3/6, 3/21, 4/0, 5/71, 7/6, 7/10, 8/0, 9/11, 9/13): one WAVE_INIT a
frame, then one WAVE_CALC per two vertices (their roles alternate by frame), 480-2600 a frame by
room (70-90 ns a call static, 26-27 native). Straight line: a vertex's normal from its neighbours'
heights, ABS and the sum for the DIV, whose Q the caller's `VMULq` reads after `VWAITQ` (the run
ends with it done).

The other VU0 programs (the emulated renderer's scissor programs) stay on the static path, as do
the VU1 programs (unused while the native 3D paths are on).

Exactness: `RECVX_VU_CHECK=1` runs every microprogram call and every CALCPOINT run both ways
and compares the whole VU state (and the run's outputs); `RECVX_VU_INTERP=1` runs all
microprograms (CALCPOINT runs too) through the interpreter, `RECVX_VU_NATIVE=0` the ones with a
native version through the static code (A/B). `pc/tests/test_vu.c` (ctest `vu`,
`vu_portable`) compares CALCPOINT, the runs, CALC_COLOR/CLIP_VIEW_VOLUME_ALL in every colour
mode, WAVE_INIT/WAVE_CALC and every macro op (op, field mask, broadcast, overlapping registers) against the interpreter on random states with overflow, denormal,
zero, -0, Inf and NaN inputs, in SSE2, AVX, NEON and plain C. With two NaN operands of ADD or MUL,
which NaN (and so which clamped sign) survives depends on the compiler's operand order, in the
interpreter too; the PS2 has no NaN, and the tests use negative NaNs.

### Cost per frame

Game-thread time per game frame (`--profile`: logic + VU0 + VU1 + GIF recording, mean of game
frames 400-1500 of a headless run; the two builds alternately on an otherwise idle Ryzen 7
9800X3D, Linux, 32-bit build; run to run within about 20%). Before: the build without the
native VU0 paths (CALCPOINT native only without point lights).

| Scene | Before | After |
|---|---|---|
| `RM_0000`, new game, cutscene skipped | 6.0 ms (VU0 4.9) | 1.1 ms |
| `RM_0000`, the opening cutscene | 2.7 ms (VU0 1.9) | 0.6 ms |
| `RM_0060`, walking and shooting zombies (as `layout_check.sh`) | 4.5 ms (VU0 3.2) | 1.0 ms |
| `RM_0060`, standing while a zombie comes | 7.6 ms (VU0 5.9) | 1.3 ms |
| `RM_0030` (outdoors, rain) | 5.8 ms (VU0 4.3) | 1.1 ms |
| Title menu | 0.06 ms (no VU0) | 0.06 ms |
| RE4 village, whole map (`RM_1310` mod, ~200k vertices a frame) | 23.3 ms | 9.6 ms |

Retail rooms have point lights, so CALCPOINT ran through the static interpreter (~0.8 us a
vertex); every macro op was a call with register copies. The village has none: its CALCPOINT
was already native, at ~75 ns a vertex, now ~16 ns. The largest game-thread costs now: CALCPOINT
runs, `pc_native_strip`, `vu_strip_clip`, the other VU0 programs (~0.1 ms) and, in the
village, collision. The render thread (GS emulation, replays: `r_exec`, `r_interp`) is separate:
1.5 ms a game frame in a retail room, 7.7 ms in the village.

## Audio and movies

- **ADX** (`audio/adx.c`, `audio/audio.c`): CRI's ADXF file system (AFS partitions and plain
  files read from the disc image) and the ADXT stream player with the original status and time
  behaviour (the game waits on `ADXT_STAT_PLAYEND` for voice lines). Each stream is an
  `SDL_AudioStream` decoded on demand on SDL's audio thread.
- **Sound effects and MIDI** (`audio/snd_iop.c`, `audio/snd_synth.c`): Capcom's TSNDDRV IOP
  driver is emulated at the SIF RPC level. The TQ request layer follows the retail
  `TSNDDRV.IRX`; HD/BD banks are played on a model of Sony's hardware synthesizer on SPU2 voices,
  with SPU2 reverb presets read from the disc. SQ MIDI sequences (ambient, door, event sounds)
  run on a sequencer with the loop conventions of `MODMIDI.IRX`, on the EE's 10 MIDI ports
  (ports 0 and 1 carry the room's background ambience; the system sounds - typewriter, item box,
  computers, doors - rotate over ports 2, 8 and 9). MIDI bank 1 is the door's (`DOOR_xxx.SPQ`,
  loaded only with the door animation), 2 the common system sequences, 3 the room's ambience.
  - **Timing**: on the PS2 the driver runs on the IOP beside the game; the EE sends one command
    batch per frame (`sdSysServer`) and the IOP's 240 Hz timer ticks the TQ slots and the MIDI
    ports in between. Here the tick runs in the SDL audio callback, every 200 output samples, and
    the RPC handler queues the sound commands in order, stamped with the time they were sent. A
    mixed buffer stands for the time since the previous one, so each command runs at its share of
    the buffer: commands keep their spacing (one game frame) and the ticks fall between them, as
    on the PS2. Bank data commands (HD/BD/SQ uploads) run at once on the game thread, after what
    was queued before them, since the EE reuses the staging buffer and polls the checksum. The
    status block (`se_info`, `midi_info`) is filled from the driver state when the EE reads it
    (`sceSifGetOtherData`). Without an audio device the commands run at once and the ticks follow
    the vblank count.
  - Why: the computers print a letter per frame, each a system MIDI sound that the next letter's
    `sdMidiPlay` stops (`SdrBgmStop` of the previous port). When the ticks ran only at the next
    RPC, a sequence's first note was keyed on and stopped in the same instant and never sounded;
    short notes of other sequences were lost the same way.
  - **Room ambience across a door**: a room that stops its background SE when a door starts
    (`BGSeOff2`) fades it out over 60 VBLANKs (`Com_ExecRoomFadeOut`). On the PS2 the disc load
    outlasted that fade; here the next room's sound pack is read before it ends, and the retail
    `StopThePsgSound` (`CheckSpecialBank`, bank 3) stopped the still-sounding port with
    `StopBackGroundSeEx`, which also cleared the BG SE the new room had just asked for: Chris's
    airport rooms and the residence's front garden (by the passage's stairs) stayed silent.
    `sdfunc.c PcStopFadingBgSe` stops such a fading port as the fade's end would and keeps the
    request (`room_ambience_check`).
- **Movies** (`movie/`, `pc/glue/movie_glue.c`): the disc's FMVs are PSS files (MPEG-2 program
  stream: MPEG-2 video, 320 pixels wide, progressive 29.97 fps, and 16-bit PCM in private
  stream 1), decoded by our own demuxer and MPEG-2 decoder (`pss.c`, `mpeg2.c`). The game's own
  movie code (Sofdec wrapper `mwwrap.c`, `ps2_sfd_mw.c`) runs unchanged: status PREP -> PLAYING
  -> PLAYEND, skip, pause, fades.
  - A **movie thread** (`player.c`) reads the file through its own handle, keeps half a second
    of sound queued on the output device ahead of what plays, and decodes into a ring of 8 YUV
    frames. Neither the game thread nor the render thread decodes.
  - The **game thread** (`readMpeg`) picks the frame for each game frame: one per two vblanks
    (the game runs at 29.97 Hz during movies, the movies' own rate), so the cadence is even; when
    the sound's position (samples handed to the device minus those still queued) is a whole
    frame or more away, the frame number follows it. The movie ends with its last video frame,
    as on the PS2.
  - **Sound level**: the game sets the SPU2's input volume (`changeInputVolume`, 0..0x7FFF
    full), the stream's gain; a skip with a fade (the start-up intro) lowers it to 0, and each
    movie starts at full as the PS2's `audioDecResume` does. The room's sound is the game's:
    `PlayStartMovieEx` stops the BGM and voice streams, and room scripts that want the background
    SE (MIDI) gone stop it themselves before the movie (`BGSeOff`); the graveyard's rain plays on
    under its movie, as on the PS2.
  - **Ending skip**: room 9/36's last event plays the ending (`MV_021`) and the credits (`MV_015`,
    a 4:3 movie), then `RankingCall`; both have no cancel bit in `MovieTypeDef`. `sdfunc.c
    PlayStartMovieEx` gives them cancel with a fade (the intro's), and a press counted by
    `pc_intro_pressed` since the movie began (not the pad's edge) is their cancel button. The fade
    starts from the picture (the room's black screen fade behind it is cleared first), and the play
    time, which counts on through these movies, gets the vblanks the movie had left
    (`pc_movie_vblanks_left`), so the results are those of the movie watched to its end.
  - The game's sprite (`vbrank_draw`, as on the PS2) draws the frame, so size, position and
    the screen fades drawn over it are the game's. Before it, `stream_movie` puts the frame
    number into the GS stream; the **render thread** (`gs_gl.c gs_movie_bind`) uploads the
    three planes once per new frame and converts them on the GPU (BT.601 video range, MPEG-2
    chroma siting, interpolated chroma) into the texture the sprite samples. The PS2 path's
    upload of the IPU's macroblock output into GS memory (`setImageTag`) is gone.
  - The streams have no letterbox bars of their own: the game draws them 640 x 320 (2:1) at
    Y 64 (`sdfunc.c MovieDef`), the 4:3 credits 640 x 448. **Movie Zoom** (`movie_zoom`)
    scales that sprite evenly about the screen centre until it reaches the widened view's width
    or the 480 displayed lines, whichever comes first, so only black leaves the screen; at 4:3
    the factor is 1 and the sprite is the game's.
  - Movie frames have no tagged 3D, so the in-between path never blends or replays them: each
    display refresh shows the latest executed frame.

## Input

- `input/pad.c` emulates a DualShock 2 in pressure-sensitive mode on port 0, fed by the
  keyboard, mouse buttons and an SDL gamepad, with rumble through SDL.
- **Rumble**: the game finds a DualShock's motors (`ps2_sg_pdvib.c pdVibMxIsReady`: the pad's
  `InfoModeCurExID` is 7) only while the open gamepad has rumble (`SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN`);
  then OPTION's VIBRATION can be chosen, else the game greys it out and turns it off, as a PS2 pad
  without motors. `vibman.c` starts nothing while VIBRATION is off. Every pad read the game's
  `Ps2_pad_actuater` sends both motors (`scePadSetActDirect`: small on/off, large 0-255; this game only
  drives the large one, 170-255 for 4-9 frames); `pad.c` passes them to `SDL_RumbleGamepad` (large ->
  low frequency, small -> high frequency) at "Vibration Strength" (`rumble_strength`), each for 100 ms,
  so a stalled or closed game stops by itself; zero without window focus (unless Gamepad Only) and at
  exit. Game logic that reads it back: the OPTION row, the saved option, and the room load's wait for
  a running rumble to end (`system.c`, `Pad_act`), as on the PS2 with a DualShock. Without a gamepad
  with rumble (headless runs) nothing changes. Co-op: an enemy's step on the partner (host) undoes
  the rumbles it started (`coop_glue.c`, `vib_save`), and a hit from the host's enemy starts the
  enemies' hit rumble in the joiner's game.
- **Bindings** (`input/bindings.c`) work at the layer that builds the DS2 pad report: a
  binding row is a **DS2 button**, and the game's own key type (OPTION -> KEY CONFIG) turns
  buttons into actions in `bhSetPad` as before, so nothing in the game is patched per action.
  The menus name each row by what the button does under the current key type. Keyboard/mouse and
  gamepad have one binding set each, two slots per row; extra rows are the quick turn, quick knife,
  trade request, reload, the third-person keys and the hotkeys. The ini format: [Binding ini format](#binding-ini-format); the
  menus: [USER_GUIDE.md](USER_GUIDE.md#rebinding). Game and third-person rows may share keys (third
  person takes over the keys it uses while `g_tps.kb_play`: in a game, no OPTION screen up; the
  title menus and OPTION read the DS2 buttons, so there Q/W/A/S are L1/R1/Square/Triangle); hotkeys
  share with neither. The gamepad set has its own
  third-person rows (modern scheme, [THIRDPERSON.md](THIRDPERSON.md#gamepad)): they read only
  while `g_tps.pad_play` (third-person play, the game not frozen) and then take their buttons over
  from the game rows; an input held when that changes counts for neither set until let go
  (`pad_row_reads`).
  Mouse buttons (`tps_input.c`, main thread, read by `pad.c` as `tps_mouse_buttons`): in third
  person while the mouse is captured; with the fixed cameras a press counts only when made while
  the player has control (`g_menu_mouse.play`), no menu screen (`g_menu_mouse.active`) or overlay is
  up, the window has focus and not within 300 ms of getting it (the focusing click), and the input
  source is not Gamepad Only. It holds until released; a menu screen, an overlay or focus loss
  drops it, so the click that closes a menu is never a game press.
- **Input Devices** (`input_source`, `input_pad`): Gamepad Only sets
  `SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS` at run time (`bind_apply_source`), so the pad keeps
  working without focus; an environment variable `SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS=1` wins
  over it. There is no pause or mute on focus loss. Pad numbers come from
  `SDL_GetGamepadPlayerIndexForID` (XInput slot, PlayStation player LEDs, else the lowest free
  number).
- **Quick Knife** (`pc/glue/knife_glue.c`, hooked in `bhSetPad` after the third-person input):
  while its key is held the Combat Knife is equipped through the inventory's own `WeaponSet` and
  raised (ready bit 0x10), so ammo, hit checks, aiming and the co-op partner's view are the game's
  own. It waits until the player is back to a neutral state (not aiming, reloading, grabbed, in a
  menu, event or door; the idle animation after ten seconds of standing counts, as the game's own
  aim breaks it), and on release restores the previous weapon (or the same item in another slot)
  once the knife is lowered. Nothing is restored if the weapon was changed meanwhile, or if the
  game ended (`bhExitGame` -> `knife_game_exit`). A player who dies, or gives way to another character, with the knife
  out has the former weapon as the one in hand in the bag at once (`lost`), which a co-op partner who comes back and the
  next character's saves read. `knife_next`: a weapon chosen with the knife out comes as the knife goes.
- **Weapon shortcuts** (`pc/glue/weapon_glue.c`; slots and their ini lines `input/weapons.c`, ctest
  `bindings`): eight slots per character (`sys->ply_id`) holding an item id (`w >> 16 & 0xFF`, the ammo
  kind left out), so they follow a weapon wherever the bag puts it; stored in `recvx.ini`
  (`weapon_slots_claire = 9 2 8 0 0 0 0 0`, also `chris`, `steve`, `wesker`), not in the save: they are
  controls, as the bindings, and survive any save, load or new game. Rows `weapon1`-`weapon8` (keyboard
  1-8), `weapons` (hold: C, the right stick click) and `weapon_page` (the wheel's other page: E, RB). The equip is the quick knife's: `WeaponSet(slot, slot)`
  with `swork.pip` on the bag, so equipped slot, weapon number, weapon file and model, `mode3` reset and the
  co-op partner's view (it gets `wpnr_no` with the player state each frame) are the inventory's; the sniper
  rifle's scope flag (`ev_flg` 74, which `WeaponSet` takes from the command list's sprite) is kept. Only at
  rest (`pc_weapon_at_rest`, the quick knife's: in play, weapon down, standing to running or idle) and not
  while the quick knife has the hand; a press waits up to 15 game frames for that, else it is dropped. Not
  in the bag or already in the hand: nothing. **The wheel**: each pad report (`pad.c build_report`) sets
  `g_wpn_overlay` while the hold row is held and `wpn_hold_ok` (shortcuts on, our player in play with the
  weapon down, no quick knife, trade screen or noclip flight; it stays up while a weapon it equipped
  loads); while it is set `code_down` reads the codes of the hold row, the d-pad rows and the page row as up
  for every other row (game and third-person rows, keyboard and gamepad), so the d-pad neither moves nor
  quick-turns, R3 does not centre the third-person camera and E / RB neither aim nor act / reload;
  `bind_held_through` reads them for the wheel (also third-person ones, and on the keyboard keys third
  person has taken over: Q / W, L1 / R1's, paged the wheel until the page row, but in third person they are
  Cancel / Forward and never reached it). The page row may share its codes with any game or third-person
  row (`may_share`). The hold row reads on a third-person button too (`pad_row_reads`). Once up, the quick
  knife's button does not take the wheel down and `knife_pad` draws no knife meanwhile (`knife_drawn`): in
  modern third person LB is the knife, and `wpn_hold_ok`, which runs before the wheel takes its buttons,
  saw it held and hid the wheel while LB paged it.
  `wpn_pad` (`bhSetPad`, after `trade_pad`) takes presses of the directions (the page row flips to slots 5-8)
  and of the shortcut rows; `wpn_draw` (`bhMainSequence`, after `trade_draw`) draws the four slots of the
  page with the status screen's icons (`trade_glue.c pc_item_icons` / `pc_item_icon`, loaded while the
  wheel or the screen is up). **Assigning**: in the inventory's item list (`swork` subscreen 2, mode 1,
  testmode 1, not busy) a shortcut key assigns the item under the cursor (`pip[listcsr_0]`, weapons only:
  `itemdata` type bit 0, the EQUIP command's test); the hold row opens the screen. While it is up
  `bhSysCallItemselect` skips `StatusMain` (the inventory waits, undrawn) and `wpn_menu_draw` draws it;
  its input is all of the pad (`trade_pad`'s pattern: buttons held when it closes stay off until let
  go) and the mouse (`menu_pad` leaves it to it). Assigning a weapon clears its old slot; changes are
  written with `settings_save_later`. Battle Game: allowed (its characters as `ply_id`). Default keys:
  1 and 2 were L2 / R2's (now 9 and 0, no game action in key types A-C, OPTION in D), the right stick
  click R3's (a second inventory button in A-C, Start is the first; nothing in D); no gamepad button
  is free in every scheme, and R3 is the one whose loss costs nothing. In modern third person R3 is
  also Center Camera, which the wheel then takes. `RECVX_ITEM_TRACE` shows the bag, the log
  `weapons:` lines each request, swap and assignment.
- **Reload** (`pc/glue/reload_glue.c`, hooked in `bhControlPlayer` after the mode handler, where
  the game's own trigger-pull reload switches to it): on a press of a reload row (`pad_reload`: the
  game row, or in third person `tps_reload`) with the magazine not full, the game's
  `bhSearchBullet` combines the matching ammo into the weapon (`Combi_99`, as the inventory) and
  the player goes to mode 70 (`bhCPM2_act_rld`: motion 116, sounds). Raised (aim pose or scope) as
  the game does it; lowered, the weapon is first put up as `bhCPM0_action` raises it (straight aim),
  so after the motion the game's own lowering follows. `reload_at_rest` keeps the third-person
  camera out of its aim view for that. A press while the weapon is still coming up waits for it.
  **Aim + button**: a reload slot may share its code with another row of its group (`bind_combo`;
  `bind_set` shares instead of swapping, `bind_conflict` ignores it). `bind_combo_frame`, first in
  each pad report, latches each such press: with aim held (the DS2 rows of the key type's aim bit,
  or third-person aim) and `reload_combo_ok` (our player in play) it belongs to the reload until
  released, else to the other row; `bind_held` then gives the press to that one only, so the game
  never sees a frame of the other action, and letting go of aim first changes nothing. The
  gamepad's default `pad_reload` is such a combination (Triangle, which does nothing with the
  weapon raised: `system.c` opens map, inventory and options only without `st_flg` 0x4).
- **Modern controls for the fixed cameras** (`fixed_cam_controls`; `pc/glue/modern_glue.c`, the
  math in `input/modern.c`, ctest `modern`): `pad.c` keeps the frame's screen direction (left
  stick past a 25% dead zone, else the d-pad rows). `modern_pad` (`bhSetPad`, before the quick
  knife) replaces the direction bits by forward (`0x1`, plus run `0x400` when the stick is pushed
  70%) or, more than 100 degrees off, a turn bit; `modern_player` (`bhControlPlayer`, after the
  mode handler) turns `plp->ay` towards the target, 40% of the way per game frame, at most 30
  degrees. The target is the direction on the ground of the view matrix's right axis (`cam.mtx`
  column 0, so cameras with roll work) combined with the stick. While the direction is held across
  a cut (`cam.ncut`, `cam.camver`) the old cut's axis stays until the direction turns by more than
  35 degrees or is let go; not across a cut during a special move (below) or within 10 game frames
  after one (the stairs of 1/0 cut on the frame control returns): then the current camera. Untouched: aiming (`mode1` 1), the quick-turn row (back only), the game's
  own turns (`flg 0x100000`), third person, menus, events and doors; special moves (`mode2` 12 and
  above 13: stairs, steps, pushing) only get forward, when the direction is within 90 degrees of
  the facing. Only `plp == &ply`, so in co-op only the local player; nothing is sent. Combined
  (`fixed_cam_controls = 2`, the default): `pad.c` also tells whether a digital direction came
  from the gamepad's d-pad rows (or `RECVX_INPUT`) and not the keyboard; `modern_pad` leaves
  those bits to the game (tank controls), the stick past its dead zone wins over them. recvx.ini
  carries `fixed_cam_version = 1`; in a file without it a Modern `1` (the default then, always
  written) becomes Combined, a Classic `0` stays.
  Boxes are pushed from the walk and, on PC, from the run (`bhCPM2_act_run`); the turning statue of 0/15 (`bhObj007`)
  turns only from the walk, while a full stick runs: `push_pad` (`bhSetPad`, after `modern_pad`, any controls) takes the
  run bit away while `bhObj007` reports the player against the statue (`push_touch`), and 4 frames longer. Check:
  `pc/tools/push_check.sh` (ctest `push_check`).
  With "Move While Aiming (Fixed Cameras)" (`fixed_aim_walk`) `modern_pad` hands the aim to
  `aim_walk_pad` instead ([THIRDPERSON.md](THIRDPERSON.md#moving-while-aiming) "Fixed cameras").
- **Mouse In Menus** (`pc/glue/menu_glue.c`, hook at the end of `bhSetPad`;
  `input/menu_mouse.c` on the main thread): the mouse drives the screens' own cursor state, so
  keyboard and gamepad work unchanged. Window positions map to the game's 640x480 2D space through
  the display rectangle (pillarbox, stretch and hor+ margins included). Covered: inventory, item
  commands, combine, examine (drag rotates, wheel zooms), item box, files, map, title menu, co-op
  lobby, OPTION and ENHANCED SETTINGS, the trade screen, a message's choices (`mes_sel`, e.g. the
  typewriter's ink ribbon question), the save and load screens (`pc_save_mouse` in
  `pc/glue/save_glue.c`, called by `ExecuteSaveScreen` / `ExecuteLoadScreen` before their state
  runs, for both save systems: hover sets the list's rows, YES / NO or the card, clicks, the wheel
  and the list's arrows become that frame's `sys->pad_ps` / `pad_on` bits; `menu_pad` leaves the
  mouse to it while the screen runs). The OS cursor is hidden unless such a screen or
  an overlay is open; third person releases the captured mouse while a screen is open.
- **Quick presses in menus** ("Smooth Menus", `bindings.c bind_latch_frame`): the pad report is
  built once a game frame from the devices' current state, so a key tapped between two reports, or
  let go and pressed again between them, was lost (headless, 20 ms taps: 17 of 40). The main
  thread queues every key and gamepad button change (`bind_latch_event`); in a menu each report
  takes at most one queued change per key or button and holds that state for the report, the rest
  wait for the next one, so every press and release is seen at least once, in order. Outside menus
  the queue is dropped.
- **Touch controls** (`input/touch.c`, `pc/glue/touch_glue.c`, `host/touch.h`; Android, or the desktop with
  `RECVX_TOUCH_SIM=1`; for players [ANDROID.md](ANDROID.md#touch-controls)): the on-screen pad is a virtual
  SDL gamepad (`SDL_AttachVirtualJoystick`, a DualSense's ids so the menus' icons are PlayStation's), so
  every gamepad path (DS2 rows, the modern third-person rows, free aim, quick knife, the wheel, the menus'
  button bar) works unchanged. `bind_pick_pad` and `pad.c ensure_gamepad` read it (with every input
  source: it is the screen, not a chosen controller) until a real gamepad's press (`touch.c` opens the
  real ones to see it; a stick past half or a trigger, not a pad's first values in its first 1.5 s) makes
  that one the gamepad read; a touch makes the pad the one read again. Auto also hides the pad meanwhile,
  On keeps it drawn. Each finger owns the control it landed on until lifted (hit order:
  the F list, BACK, the buttons, the stick's ring or, in play with Floating, 45% of the width on the
  stick's side below the top row, then the look area: the other half with the third-person camera). The
  game's own menus (`menu_glue.c pc_game_menu`: the status screen with the item box and files, the map,
  a message's choices) are their own mode (BACK also while Auto hides the pad).
  **Over a screen that takes taps** (`tap_menu`: `TM_MENU`, `TM_GMENU` with the menu mouse on) no control lies:
  `touch_layout_for` puts the stick, ✕, ○, F and BACK in the free strips beside the 640 wide menu where each is at least
  `STRIP_MIN` (56) units wide, else only BACK into the line above it (y < `TOUCH_MENU_TOP`; Arabic: at the left). A
  finger there is a control's or the menu's until it is lifted (`gest_*`): lifted within `SLOP` a click, up or down
  `MenuMouse.scroll` (lists read `MouseTake.rows`), sideways a held button where the screen has knobs (`hdrag`), else
  `swipe`; in `grab` (a scroll bar, a map, CHECK's 3D view) it is the held button from the start. A menu that comes up
  or goes lets go of the held controls (`mode_change`). `test_touch_menus` drives all of it on fifteen screen shapes. The screens the game reads with the d-pad and
  nothing else (`touch_glue.c dpad_screen`: a terminal's keyboard `sp_evt.c` with `com_flg` 0x10, the
  effects `bhEff133` dial, `134` crane, `137` monitor camera, `138` tanks, the Battle Game's select in
  RM_5500 while `sp_flg` 0x4000000, the game over's Retry? question) are `TM_DPAD`: the stick, fixed, is a
  d-pad (its 8-way direction past a third of the travel goes out as the virtual gamepad's d-pad buttons, no
  axes, a quick tap held as a button's: the game's own repeat), ✕ ○ □ △ and F; a tap elsewhere does
  nothing. Before, they were play (the dial: a floating stick, only a drag turned it), a cutscene (the
  monitor camera, the Battle Game's select; the crane's and the tanks' scripts set the cinema too: a tap
  confirmed and skipped) or hidden (the keyboard: a tap only confirmed, typing the letter under the
  cursor). Also `TM_DPAD`: a document read page by page (`touch_glue.c file_reading`: `fileview.c`
  FileViewMain, `fvwork.mode_00` 2 with the status screen's `statusflg` 0x800; a file picked up, opened on
  FILE, an item read with CHECK; the page turns with the d-pad's left / right, before only a drag on the
  stick did), and an event or cutscene whose room script waits for a button a tap does not give
  (`pad_check` wraps `bhScenarioJmpT[0x5d]`, `bhPadCheck`, while the touch controls are on and records the
  bits its modes 0-2 ask for this game frame and the last; any but the key type's confirm 0xB00: the
  close-ups that wait for cancel or a direction to go back, e.g. 1/09's event 13, before a cutscene where a
  tap only confirmed: no way out). The game's own menus come before the cutscene mode (a question in an
  event's cinema). `pc/tools/touch_doc_check.sh` checks the reader, 1/09's close-up and 8/00's solved oil puzzle in the simulation
  (`touch:` lines `mode N` with every mode change, `document page N`); the screens checked are listed in
  [ANDROID.md](ANDROID.md#screens-that-take-input). BACK (`TC_CLOSE`) is a right click (the item grid closes,
  other states step back; without the menu mouse the key type's cancel bits). The layout: the default
  (`touch_layout`) keeps the stick and the face buttons above y 362 of the 2D screen and the face buttons
  in from the edge, clear of the HUD's corner (`overlay.cpp hud_draw`); the editor (`touch_edit_*`,
  drawn by `touch_glue.c draw_editor`, the game's input off meanwhile; from the F list in play it first
  opens the PAUSE menu) keeps per control a position as parts of the screen, a size and hidden
  (`touch_pos_<control>` in `recvx.ini`, written only when changed). A button tap is held at least 70 ms
  and until the game has read the pad twice (`touch_pad_read`; at most a second more: with slow pictures the time alone was over first),
  so a game frame sees it. The look area's drag goes into the mouse look (`tps_take_mouse`), but does not
  switch the third-person camera to the keyboard/mouse style (`tps_glue.c pad_cam`). SDL turns the
  first finger into mouse events (`SDL_TOUCH_MOUSEID`) before the finger event: `touch_event`, first in
  `host_pump_events`, swallows such a twin in every play state and over every tap menu (the finger's own events
  do it all: no third-person fire, no click through); `menu_mouse.c` takes the pointer from `touch_mouse`.
  Drawing (`touch_glue.c body`, `face`): the layers of a control never overlap (`pc_ui_ring`, `pc_ui_rring`: real
  rings), so "Opacity" is the share of the picture a button covers (stacked discs made 20% cover 26%); beside a menu
  at least 50%. The
  game thread tells the input side its state each frame (`touch_glue.c game_mode`: a screen with mouse
  support, play, third-person play, a cutscene, neither) and draws the pad with the game's 2D layer
  (`njDrawPolygon`, the game's font, the new menu's shapes) from `main.c njUserMain`, after every task
  (`pc_frame_2d`); it puts the texture state back afterwards (the OPTION screen's title is drawn in
  the next frame without setting its texture). Where the pad is hidden a tap holds the key type's
  confirm bits, in a cutscene or movie also skip, for 100 ms (`touch_pad_bits`, `pad.c`). Vibration:
  SDL's haptic device "VIBRATOR_SERVICE" (the phone), a short pulse per button press and the game's
  rumble through the virtual gamepad's rumble callback. With the pad unavailable (the desktop default)
  none of it runs: no virtual gamepad, `pc_frame_2d` returns at once.
  **Aim as a toggle** (`g_touch.aim`, `touch_aim` 1, the default): `aim_ctl` is the control a tap left on; `apply` holds its button on the
  virtual gamepad, so the game and the reload combination see a held button. Which controls aim comes from the bindings each frame
  (`touch_glue.c aim_state`, `bind_pad_aims`), and so does the end: no play, `mode0` other than 1 (control) and 2 (a plain hit),
  nothing in the hand that aims (`flg` 0x20000). `touch.c` ends it with `let_go`, `release_all`, an F window, a movie and a real gamepad.
  `touch_aim_pad` (the last step of `bhSetPad`, from `wpn_pad`): a press of run ends it (not in Over Shoulder's scope), one of
  the inventory, map or options too, kept back until the weapon is down (`st_flg` 0x4; the game ignores them before).
  `touch_aim_pause` lifts it while a weapon shortcut waits, the wheel's button is held or the weapon's file loads.
  The quick knife's button is one of these controls too (`aim_knives`, `bind_pad_knife`; only with a knife in the bag): `knife_glue.c`
  sees it held. `aim_was` is the aim it took over from: `touch_knife_off` (its second tap, a weapon chosen meanwhile) goes back to it,
  `touch_aim_off` ends both. The aim waits (`touch_aim_pause`) until the former weapon is back, a menu's button until the knife is away. Checks:
  `test_touch_menus` (`aim_checks`), `pc/tools/touch_aim_check.sh`.
  **The weapon wheel by touch**: a short tap (`WHEEL_TAP`) on the control bound to `weapons` leaves it held (`wheel_ctl`), so
  `weapon_glue.c` sees its button held as from a controller. While `g_wpn_overlay` is up by a control of ours (`wheel_stick`) the
  stick goes out as d-pad buttons, which the wheel reads, and not as axes; what it held as the wheel came up counts only after it was in
  the middle, and as the wheel goes its finger is spent. `touch_wheel` places the wheel for fingers (drawing and hits alike) between
  the stick and the face buttons; a tap on a part reaches `play_frame` as a press of that direction or the page row
  (`touch_take_wheel`), one on an empty place opens the inventory and there the shortcuts' screen (`assign_t`). A pick, a tap
  beside it, `toggles_off` (where the aim ends too) and `touch_glue.c wheel_state` (not in play, grabbed, dead, or not up within two
  seconds) close it. Checks: `wheel_checks` and the same script.
  **Upright** (`touch_upright`: taller than wide, at least `UPRIGHT_MIN_DECK` 2D units left below a 4:3 picture of the safe
  area's width, Touch Controls not Off; the window's shape decides, not the device): `gs_gl.c display_rect` puts the picture at
  the safe area's top, and the 2D space goes on below y 480 to the safe area's end, so layout and hits stay in 2D units. That
  rectangle is the deck (`touch_deck`): `touch.c deck_layout` is its list of places (one line per control), `overlay.cpp
  deck_draw` draws it with ImGui at the window's own resolution, also where the game draws no 2D layer (movies, doors). A new
  part of the deck is a place in the first and its look in the second. Every control is live in every mode (`live_as`), a finger on the
  deck is never the menu's (`hit_as`, `finger_down`). `shape_change` (each `touch_pump`) switches and lets go of what the
  fingers held. The editor's places are apart (`pos_of[2]`, `touch_deck_<control>`: parts of the deck). The F windows open below
  the picture's top and end above the F key (`win_place`). Auto resolution counts the picture's lines only (`auto_scale`).
  The bag and the health meter: place `TC_BAG` (above the controls on a deck tall enough, else between the shoulder buttons), its
  cells `touch_bag`, look `overlay.cpp deck_panel`. What it shows is copied each game frame into `g_hud` (`hud_glue.c
  deck_frame`), which goes with the frame's stream as the HUD's values do: the drawing never reads the player or the room. Icons, heartbeat lines
  and words are the disc's (`ITEM?.AFS` file 145), read at run time; the line runs as `sub1.c PulseAnim` moves it. A
  tapped cell (`touch_take_bag`) goes to `weapon_glue.c bag_tap` on the game thread: a weapon is a shortcut's request, anything else
  presses the inventory's button on the virtual pad, so the game's own rules decide, and sets the cursor once the list is up.
  Safe area: iOS always, Android only upright (`RecvxActivity`: the camera's cut-out alone, not the system's gesture strips).
  iOS: an unsafe edge at the left or right alone is not kept free (`safe_use`): the iPhone Duo's outer screen, a small camera in a corner.
- **Idle dimming**: the game's screen saver (`bhSysCallScreenSaver`, 50% black after 10800
  frames without pad input) only reads the PS2 pad. `pc_input_active` (`tps_glue.c`) also counts
  third-person mouse motion and PC-only input, so it no longer dims during mouse/keyboard play.

### Binding ini format

Bindings are saved in `recvx.ini` as `key_<row>` and `pad_<row>` (second slot `<row>_2`):

```ini
key_cross = Z
key_tps_run = Left Shift
key_tps_run_2 = Right Shift
key_tps_aim = Mouse Right
pad_cross = south
pad_freeaim = +lefttrigger
pad_quickturn = -lefty
```

Keys use SDL key names (`Z`, `Return`, `Left Shift`, `PageUp`), mouse buttons
`Mouse Left/Middle/Right/X1/X2`. Gamepad inputs are positional (`south` = Xbox A = PlayStation
Cross, `east`, `west`, `north`, `back`, `start`, `guide`, `leftshoulder`, `rightshoulder`,
`leftstick`, `rightstick`, `dpup`, `dpdown`, `dpleft`, `dpright`, `misc1`, `paddle1`-`paddle4`,
`touchpad`) or an axis half (`+lefttrigger`, `-leftx`, `+lefty`, ...). `none` unbinds. Rows beyond
the DS2 buttons: `freeaim` ("Free Aim"), `quickturn` (unbound: back, then run),
`quickknife`, `trade`, `reload`, `weapons`, `weapon_page` and `weapon1`-`weapon8` (weapon shortcuts), the third-person keys (`key_tps_*`,
[THIRDPERSON.md](THIRDPERSON.md#usage)), the third-person gamepad set (`pad_tps_*`,
[THIRDPERSON.md](THIRDPERSON.md#gamepad)) and the hotkeys (`tps_toggle`, `settings`, `cheats`,
`coop`, `import`, `fullscreen`, `noclip_up`, `noclip_down`).

Older files are migrated by `bindings_version`:

- No `bindings_version` line (from before the reload rows) whose reload rows are still `none`,
  their default then: they get the current defaults (R; Aim + Triangle on the gamepad; RB in third
  person). A file that still has the third-person quick turn on RB gets the new default (d-pad down).
- `bindings_version` below 3 (from before free aim): the left trigger sat on the L2 row, the
  default then. That line is dropped, so the left trigger becomes free aim's; a key such a file gave
  another game row (E) stays there, leaving free aim's keyboard slot empty.
- `bindings_version` below 4 (from before the weapon shortcuts): `key_l2 = 1`, `key_r2 = 2` and
  `pad_r3 = rightstick`, the defaults then, are dropped (L2 / R2 get 9 / 0, the shortcuts 1-8 and the
  right stick click); a key such a file gave another row (say 5) stays there, leaving that shortcut's
  slot empty.
- `bindings_version` below 5 (from before the wheel's page row, when L1 / R1 paged it): the page row
  gets E / RB, unless such a file gave a hotkey that key (then it stays unbound).

### Control details

What the player sees, beyond [USER_GUIDE.md](USER_GUIDE.md#controls):

- **Free aim** ("Free Aim", fixed cameras): aims as the aim button, without its turn to the
  nearest enemy and without Change Aim's turn to the next one. The game's hit check follows the
  facing and the aim height, so an enemy in front is hit as with auto-aim and a shot past it misses.
  The dual weapons (Gold Lugers, sub machine gun) keep both arms straight ahead; the knife aims
  without the turn. Holding both aim rows means no auto-aim. Aim + Triangle reloads with it too.
  While noclip flying the left trigger flies down instead. In third person it does nothing. In
  co-op the partner sees the turn and shots as usual.
- **Reload**: the game's own motion, sound and magazine size, taking the first matching ammo in the
  inventory as combining would (a stack used up leaves it). Nothing happens without matching ammo,
  with a full magazine or unlimited ammo, during events, menus, doors or when grabbed. The bow gun
  reloads the kind of arrows it holds; the sub machine gun has no reload motion (the ammo goes in
  at once); the grenade launcher (rounds combined in the inventory) and the knife are left alone;
  the sniper rifle and linear launcher reload only through the scope (their reload ends in it). The
  gamepad has no free button, so its reload shares Triangle, which does nothing while the weapon is
  raised in any key type (map, or options in type D). CONTROLS shows such a binding as "Aim +
  Triangle"; aim and the button pressed together count as Aim + button. A reload binding no other
  row uses works alone, also lowered; bound to the aim button itself it reloads on every aim. In
  menus, events and the inventory the shared button always does its own action. In co-op the
  partner sees the reload and the ammo stays in your inventory.
- **Modern / Combined**: the keyboard and d-pad (no half push) run with the run button. With
  Combined, while the stick is past its dead zone it wins and the d-pad waits until it is let go;
  the arrow keys stay Modern. While climbing or pushing a box the direction counts as forward only
  when it points roughly where the character faces.
- **Menus**: menus, messages, the inventory's screens and events use the game's buttons with every
  scheme (L1 / R1, Q / W, also zoom the map). With the keyboard in third person the third-person
  keys (W/A/S/D, E, Q, Tab, M) also work in the inventory, map, item box and messages; the title
  menus and OPTION take the game's keys only. In OPTION the keyboard's Start key (Enter) confirms
  too (every row, ENHANCED SETTINGS, RETURN TO TITLE's question); a rebound Start key takes this
  over, the gamepad's Start keeps its PS2 roles. In third person with the Modern gamepad, the
  buttons that open the inventory (Y), map (View) and OPTION (Start) also close them.
- **Mouse buttons with the fixed cameras**: any keyboard/mouse row takes one (left, right, middle,
  the two side buttons). A button held when a menu opens, or pressed to close one, does nothing
  until released; the click that focuses the window is no press. In third person a game row's
  mouse button counts only if no third-person row uses it.
- **Rumble** stops while the window has no focus (unless Gamepad Only), and each window rumbles only
  its own gamepad; with a rumble gamepad connected at the first start VIBRATION is on.

## Settings

One table, `g_settings[]` in `pc/src/host/settings.c`, drives both the F1 overlay and the
in-game ENHANCED SETTINGS pages. Each entry has a page, label, variable (or get/set), range and
step, value names or a printf format, flags, help text, an applier, a `locked()` reason, an
optional `shown()` (the row is left out of both menus while it returns 0, e.g. Fullscreen
resolution outside exclusive fullscreen) and an optional `.group` heading. Rows are in menu order; the pages (`SP_*`, `settings_pages[]`) are
DISPLAY, GAMEPLAY, LANGUAGE (only with an imported language: `settings_page_shown`), CONTROLS, THIRD PERSON, AUDIO,
APPEARANCE, CO-OP, EXTRAS. `recvx.ini` keys live in `keys[]`
in `pc/src/host/config.c`.

ENHANCED SETTINGS is option level 4 of the game's OPTION screen (`pc/glue/options_glue.c`; hooks in
`adv.c`: `OptionDef[9]`, `DisplayOptionPlate` and the fades treat it like KEY CONFIG). Its entry
takes DEFAULT's place below VIBRATION (DEFAULT, `ResetOptionMenuParam(2)`, is not offered), lettered
from the option texture's own glyphs, a little narrower to fit a label's 288 px. In a game
(`tk_flg & 0x80`) a ninth item, RETURN TO TITLE, takes EXIT's place, lettered the same way; EXIT
(its texture piece cut to the word) sits at the bottom right, right-aligned with the values, at the
title too, where the bottom row's left stays empty (EXIT and ENHANCED SETTINGS stay where they are
in a game). Up/down go along the labels and wrap; at the title EXIT is the last; in a game left/right
go between RETURN TO TITLE and EXIT, and from EXIT up goes to ENHANCED SETTINGS, down to the top
(`options_glue.c pc_options_move`, `pc_options_mouse0` for the mouse). Confirming RETURN TO TITLE opens a YES / NO question
over the screen (`pc_options_quit`, NO preselected, cancel = NO); YES leaves the option screen as
EXIT does (system data saved if changed), then `system.c bhSysCallOption` resumes the game as
usual and returns to the title as the soft reset does (`PlayStopMovieEx`, `RequestAllStopSoundEx`,
`bhReturnTitle`, the path of game over "No"). Co-op ends the session there ("back at the title"). The pages use the game's font, cursor sounds and highlight;
labels and value names must be plain ASCII the font has (no `&`, `*`, `#`, `@`).

**Adding a setting**: add the variable's ini key to `keys[]` in `config.c` and one entry to
`g_settings[]`, for example

```c
{ SP_GAMEPLAY, "Enemy difficulty", V(g_config.enemy_level), 0, 2, 1, levels,
  .help = "...", .locked = in_session },
```

ENHANCED SETTINGS shows every shown row of its page; F1 shows the same rows, except on the CO-OP and
EXTRAS pages (their own windows are F3 and F2), where only `SET_F1` rows appear. ctest `settings`
(`pc/tests/check_settings.cmake`) fails when an ini key in `config.c` has no row (by its variable),
unless the key is listed there with where it is set instead (the lobby's per-session choices, the
third-person key binding).

The new menus (the default, [MENUS.md](MENUS.md)) show the same rows from a layout table
(`pc/src/host/menu_layout.c`): a new row also needs one home there, or ctest `menu_layout` fails.

With Enemy Selection or the cutscene cast's Model Selection at Custom, ENHANCED SETTINGS adds a row under it (Enemy
Rates, Choose Models) that opens the shared list (`rate_list.c`, `cast_list.c`, as the lobby and the BIORAND screen do)
in place of the page's rows; F1 draws both inline. F3 draws some table rows itself (`overlay.cpp setting_row`: the
host rules it has no widget of its own for, Character Models).

| Flag | Meaning |
|---|---|
| `SET_F1` | a CO-OP or EXTRAS entry that F1 shows too (those pages otherwise live in F3/F2) |
| `SET_RESTART` | takes effect at the next start; both menus add "(restart needed)" |
| `SET_GAME_ONLY` | only while a game runs |
| `SET_ACTION` (+ `.apply`) | a command, not a value; the native menu runs it when it closes |
| `SET_NOW` | an action the native menu runs at once |
| `SET_CALIB` | picture calibration: while the row is chosen, both menus show the grey-step test pattern (`settings_calib`) |

### ini keys

The settings' `recvx.ini` keys (on / off = 1 / 0; choices count from 0 in menu order). Third
person: [THIRDPERSON.md](THIRDPERSON.md#settings); co-op: [COOP.md](COOP.md#settings); enemy
options: [ENEMIES.md](ENEMIES.md#enemy-options); bindings: [Binding ini format](#binding-ini-format).

| Setting | ini key |
|---|---|
| Display Mode | `fullscreen` (0 windowed, 1 fullscreen), `fullscreen_exclusive` (0 borderless, 1 exclusive) |
| Fullscreen Resolution | `fullscreen_w`, `fullscreen_h`, `fullscreen_hz` (all 0: the desktop's) |
| Window Size | `window_w`, `window_h` |
| (no row) Windows borderless margin | `borderless_extra` (1; see Option details) |
| VSync, Frame Rate Limit, Show Frame Rate | `vsync`, `fps_limit` (0 off, then 30, 60, 90, 120, 144), `show_fps` |
| Dynamic Resolution | `dyn_res` (with `scale` 0: lowered in half steps while images go missing, `gs_gl.c drs_update`; Android's first start: 1) |
| (no row) the file is the game's own | `defaults_version` (1, written with every save: the first start's recommended settings never run again, `recommend.h`) |
| Aspect Ratio, Internal Resolution | `aspect` (0 4:3, 1 stretch, 2 widescreen), `scale` (0 Auto, 1-8) |
| Smoother Motion, Smooth Menus, Motion Trails | `interpolate`, `smooth_menus`, `frame_blend` (-1 Auto, 0 Off, 1 On) |
| Smoother Motion Rate, Adaptive Smoother Motion | `interpolate_rate` (0 60 FPS, the default also without the key; 1 Display Rate), `interpolate_adaptive` (0 Off, the default; 1 On); see "Smoother Motion Rate and Adaptive" |
| Cutscene Bars, Camera Vignette, Screen Effects | `cinema_bars`, `screen_filter`, `screen_effects` (0 Original, 1 Stretch, 2 Off) |
| Movie Zoom, Fog Intensity | `movie_zoom`, `fog_intensity` (0-100) |
| Item Glint | `item_glint` (0 Original, 1 Brighter: twice as often, faint ones at full strength; `pc/glue/itemmdl_glue.c itemmdl_glint`) |
| Brightness, Contrast, Gamma | `brightness` (-50-50), `contrast` (50-150), `gamma` (tenths, 5-20) |
| Hardware 3D Rendering, Texture Caching, Hide Edge Models | `native_3d`, `native_tex`, `model_cull` |
| HD Textures, HD Font, HD Menus; (no row) pack folder | `hd_textures`, `hd_textures_font`, `hd_textures_ui`, `hd_textures_dir` |
| (no row) disc image | `iso` |
| Skip Intro, Check For Updates, Skip Door Animations | `skip_intro`, `update_check` (0 Off, 1 Ask to Install, 2 Notify Only; the old 1 "On" is Ask), `skip_doors` (0 Off, 1 Instant, 2 Skippable) |
| Fast Loading, Battle Game Unlocked, Difficulty Select | `fast_loading`, `battle_unlocked`, `difficulty_select` |
| Quick Knife, Auto-climb Stairs, Zombie Decapitation, Stack Rifle Ammo | `quick_knife`, `auto_stairs`, `head_blowoff`, `rifle_stack` |
| Aim Scoped Weapons Normally | `scope_normal` ([THIRDPERSON.md](THIRDPERSON.md#scoped-weapons-aimed-normally)) |
| (lobby GAME RULES) BIORAND, Save System, Free Typewriter Saves | `biorand`, `save_system` (0 Separate Files, 1 Memory Card), `no_ink_ribbon` |
| Extra Item Boxes and Herbs | `extra_objects` ([DEV_PLACEMENTS.md](DEV_PLACEMENTS.md#extra-item-boxes-and-herbs)) |
| Show Randomized Item Models | `biorand_item_models` ([BIORAND_INGAME.md](BIORAND_INGAME.md#item-models-2026-11-21)) |
| Input Devices, Gamepad | `input_source` (0 Auto, 1 Keyboard and Mouse, 2 Gamepad Only), `input_pad` (0 Any, 1-4) |
| Vibration Strength, Mouse In Menus, Fixed Camera Controls | `rumble_strength`, `menu_mouse`, `fixed_cam_controls` (0 Classic, 1 Modern, 2 Combined) |
| Touch Controls, Size, Opacity, Style, Stick, Aim, Look Sensitivity, Vibration on Press (Android) | `touch_controls` (0 Off, 1 Auto, 2 On), `touch_size`, `touch_opacity` (percent), `touch_style` (0 Filled, 1 Outline; a file without it: `touch_opacity` 60, the old default, becomes the new default look, any other value stays, Filled), `touch_stick` (0 Floating, 1 Fixed), `touch_aim` (0 Hold, 1 Toggle), `touch_look` (percent), `touch_vibration`; Edit Touch Layout: `touch_pos_<control> = <x> <y> <size%> <shown>` (touch.c) |
| Move While Aiming (Fixed Cameras) | `fixed_aim_walk` ([THIRDPERSON.md](THIRDPERSON.md#moving-while-aiming)) |
| Weapon Shortcuts; (no row) their slots | `weapon_shortcuts`; `weapon_slots_claire`, `_chris`, `_steve`, `_wesker` (eight item ids, 0 none; assigned in the inventory) |
| Music And Voice, Sound Effects | `music_volume`, `sfx_volume` |
| APPEARANCE | `coop_char`, `appear_gender_anim`, `appear_in_cutscenes`, `appear_cutscene_face` |
| (no row) EXTRA > BIORAND's "experimental" notice | `biorand_notice_off` (1: DON'T SHOW AGAIN) |
| (no row) the title's question about older imports | `import_noask` (DON'T ASK AGAIN at that sum of the import versions; [Import versions](#import-versions)) |

### Option details

What the options do in detail, beyond [USER_GUIDE.md](USER_GUIDE.md#settings):

- **Display Mode**: Borderless is a window covering the screen the game is on, at the desktop's
  resolution; Alt+Tab is instant and popups (volume, notifications, overlays) show over it. Under
  Windows it is a borderless window `borderless_extra` pixels (default 1) taller or wider than the
  screen, as drivers switch an exactly screen-sized one to exclusive mode (0: exactly the screen).
  Exclusive switches the screen to the Fullscreen Resolution and minimises on Alt+Tab, giving the
  desktop its resolution back (under Wayland the screen keeps its mode and the game is scaled to it,
  without minimising). A mode the screen lacks becomes the closest one. Leaving fullscreen puts the
  window back where it was, at its size.
- **Widescreen**: with the fixed cameras, room parts the original hides for a camera angle
  are drawn in the side margins (except walls the camera looks through); the 4:3 middle is exactly
  the original. The OPTION screen's picture strips reach the window's edges; what the inventory,
  item box, files and map keep off-screen stays hidden. Screen Effects also covers the B.O.W. gas round's green flash and the tint of the
  sniper rifle's and linear launcher's scope (its reticle stays round in the middle) and the screen
  of Chris's oil pressure puzzle, which Off shows 4:3 instead of hiding. Movie Zoom never cuts the
  picture: on 16:9 thin bars stay (the movies are wider than 16:9), on ultrawide the movie fills
  the height; no effect at 4:3.
- **Smooth Menus**: the title menu, inventory (files, map, item box), typewriter and OPTION get
  display-rate frames (panels slide, windows open, the cursor glides); each picture reaches the
  screen a game frame sooner after a press, and a key tapped quicker than a game frame is no
  longer missed ([Input](#input)). The menus' own timing is unchanged.
- **Fog Intensity**: the fog everywhere becomes that of something the value's % as far away; 50%
  equals the fog density x 2.00 of fmil95's PS2 patch. Lower values also let the unlit cell at the
  start show more of the room outside. Applies at once.
- **Picture calibration**: brightness, contrast and gamma change the game's picture (menus and
  movies included), not the F1 overlay; at the neutral values the picture is exactly the original.
  F1 shows the test pattern in the setting's tooltip.
- **Hide Edge Models** does not affect the room itself (walls, floors, props); third person
  never culls.
- **Skip Intro off**: the warning screen, logos and intro movie play; any key, mouse button or
  gamepad button skips the one on screen (a press during the Capcom logo's fade-out skips the
  movie, as Start does on the PS2); a held button does not skip the next one. At PRESS START any
  key, click or gamepad button opens the menu.
- **Skip Door Animations**: doors, stairs, ladders and lifts. Instant shows the game's load screen
  (no animation, so no door sounds). Skippable: the press that opened the door does not count; a
  press while the next room still loads ends the animation as soon as the room is ready. In co-op
  each player's own choice counts for their own doors; following the host always uses the load
  screen.
- **Fast Loading**: the load screen ends almost as soon as the screen is black (without the "Now
  Loading..." text); with Skippable doors a press ends the animation that much sooner. The room's
  rain, smoke and sparks still get their usual head start. In co-op it need not match the
  partner's. Mechanism: [Fidelity notes](#fidelity-notes).
- **Battle Game Unlocked**: its character select offers Claire, Claire in her other costume,
  Chris, Steve and Wesker at once. Characters and records you earn are still saved as in the
  original, and the Linear Launcher still needs an A rank with all five.
- **Difficulty Select** (MODE SELECT of the European and Japanese versions; its pictures are on the
  US disc too): NORMAL is preselected, so confirming twice starts the original game; Cancel goes
  back to the title menu. Easy: the item box starts with handgun bullets, bow gun arrows and
  powder, first aid sprays and ink ribbons, and ammo pickups hold more (handgun bullets 30 instead
  of 15, for example); health and most enemies as on Normal. Very Easy: twice the health, healing
  items heal twice as much, enemies with fewer hit points (zombies about half), ammo pickups as
  Easy, an ink ribbon in the bag that is never used up, and an item box with the bow gun, grenade
  launcher, shotgun, magnum and assault rifle, their ammo and first aid sprays. Only Normal has the
  ranking at the end and its A-rank reward. The save list's colours (Easy green, Very Easy red,
  Normal white) apply with either save system.
- **Auto-climb Stairs**: with every control scheme, in third person and for the co-op character.
  It starts only while walking towards the stairs (facing the way they go, within 45 degrees), not
  while standing in front of them or walking past along their edge. Where a press would answer a
  door, item or examine spot first, that spot still needs the button; so do the steps onto or off
  a ledge, so you never drop off one by accident. Some stairs with an event (such as one in the
  Palace) need the button the first time.
- **Zombie Decapitation**: on every zombie look and for the co-op partner too
  ([ENEMIES.md](ENEMIES.md#head-blow-offs)).
- **Stack Rifle Ammo**: rifle and assault rifle bullets; forced on while BioRand is on (its item
  amounts count on it).
- **Precise Shots** (third person): a head hit does half again the damage (zombies, Cerberus,
  Bandersnatch, Tyrant, Alexia's first form, Steve), a zombie's head bursts (magnum, shotgun,
  sniper rifle) only from a hit on the head, and the blood comes from the point hit. The shotgun keeps a narrow spread; grenades, the bow
  gun, the rocket and linear launchers and the knife hit as in the game. Not with "Aim Assist"
  on the mouse or with the fixed cameras ([THIRDPERSON.md](THIRDPERSON.md#precise-hits)).
- **Headshots & Piercing** (third person; co-op: the host's): sniper rifle head hits do 300 %, assault
  rifle 200 % (not on the bosses); a killing head hit bursts a zombie's head with the magnum, Gold Lugers,
  shotgun, sniper and assault rifle in any state the game's walking-only rule misses; the sniper rifle's
  shot pierces enemies up to the wall ([THIRDPERSON.md](THIRDPERSON.md#headshots-and-piercing)).
- **Save list** (native files): the heading reads "Load Game" or "Save Game" instead of "MEMORY
  CARD slot 1"; the list scrolls through all saves. The first native start also copies the system
  data and co-op partner files from the card; the log says how many saves. A changed save system
  applies from the next save or load screen.
- **Return to title**: asks "Return to the title screen?" with NO preselected; works in the Battle
  Game too; changed options are kept; cancel or a right click answers NO. The title menu's OPTION
  screen does not have it.
- **Update check** (`net/update.c`, `update.h`): once per start on its own thread, never waited for.
  First GitHub's API, `releases?per_page=5` (one HTTPS GET per attempt: WinHTTP on Windows, curl
  else wget on Linux, as the BioRand download; pre-releases count, drafts never): the highest tag that
  is a version, and that release's archive for this build's OS and architecture (`UPD_PLATFORM`),
  `recvx-enhanced-port-<v>-windows-x86.zip` / `-windows-x64.zip` / `-windows-arm64.zip` or `-linux-i686.tar.gz` /
  `-linux-x86_64.tar.gz` / `-linux-arm64.tar.gz` (exact names: the `-debug` archives and the server's never match;
  an unknown architecture does not compile; `test_update` checks them against `package.sh`), with its
  size and `sha256:` digest. Three attempts 0, 5 and 30 s apart (no answer, an HTTP error, the rate
  limit's 403/429 JSON, anything that is not a release list); then the same with our server
  (`RECVX_UPDATE_URL`, a plain HTTP GET with `User-Agent: recvx-enhanced-port/<version>`), whose
  answer is only a version: the title line shows it, nothing is offered. The log says which source
  answered. Nothing is cached; Off sends nothing. Started by RecompLauncher (`RECOMPLAUNCHER=1`,
  `update_launcher`; Android: the intent's extra of that name, `RecvxActivity`) nothing of this runs, not even the
  start's clean-up of `recvx-update/`: the title and the locked setting say the launcher keeps the game up to date.
- **Update install** (`pc/glue/update_menu.c`, `update_install`): Ask to Install, a newer release
  with an archive and not `update_skip` open a dialog once per run at the title menu (mode 30, as the
  BIORAND screen; not during a co-op session). INSTALL starts a thread: everything happens in
  `<exe folder>/recvx-update/` (the folder must be writable, else it stops at once): the archive (at
  most the listed size), its SHA-256 against the listed digest (a mismatch: deleted, nothing
  installed), `tar` into `x/`, then the archive folder's files that `upd_installable` allows (files at
  its top except `recvx.ini`, `docs/`, `README.txt` below `mods/`; never `save/`, other `mods/`
  content, links). The executable goes to the running one's path (`GetModuleFileNameW`,
  `/proc/self/exe`: a renamed one keeps its name). Each old file first goes to `recvx-update/old/`:
  Linux hard-links it there and renames the new file over the old path (atomic; the running process
  keeps its inode), Windows moves it there (a running .exe can be renamed, not overwritten), then the
  new file moves in. Any failure puts every old file back and the dialog offers the release page
  (`SDL_OpenURL` on the main thread). The next start deletes `recvx-update/` (on Windows the old
  .exe is free by then); an old file whose place is empty (a crash half-way) is put back first.
  RESTART NOW: `SDL_EVENT_QUIT`, and at quit `recvx.ini` is written and the executable started again
  with the same arguments in the starting directory.
  Test aids: [Environment variables](#environment-variables).
- **BioRand update check** (`biorand.c` `biorand_auto_check` / `_offer` / `_skip`, the thread `biorand_dl.c`
  `biorand_auto_start`): only where BioRand is used: GAME SETUP with Game Type BioRand Legacy (NEW GAME, EXTRA > BIORAND LEGACY,
  the co-op host's lobby; `setup_glue.c` `bio_auto`, START GAME), the legacy BIORAND screen's open. Once a run at
  most, and only with the CLI installed, ini `biorand_check_time` (Unix seconds of the last answered check) a day old,
  `update_check` not Off and no `RECVX_UPDATE_CHECK=0` (RecompLauncher does not stop it: the launcher does not manage
  BioRand; Android: never). Its own thread (one API GET into the system's temporary folder, `brdl_temp_file`), so the
  download/generate jobs never wait for it; errors are logged only, and only an answer sets `biorand_check_time`. A
  nightly digest other than `biorand_cli_digest` and ini `biorand_skip` is offered once that run, where no other
  dialog is up: GAME SETUP's flow 6 / the BIORAND screen's `A_AUTO` (YES = the verified install, LATER, SKIP THIS
  VERSION = `biorand_skip`). Pure decisions `brdl_auto_due` / `brdl_auto_newer`: `test_biorand_dl`.
- **Unlock With No Key** (F2): locks act as if you carried their key, without it entering your inventory;
  switching it counts at once, also in the current room. Examining a locked door, a card reader or
  the spot for an emblem, plate or jewel uses the key there as the item screen's Use would (or the
  game asks "Will you use ...?" as it does when you carry the key); a spot already done is examined
  as usual. Turned on inside a room, some doors notice it only once you enter the room again. If the
  game then asks whether to discard the key, nothing is removed. Doors the story keeps shut (locked
  from the other side, opened by a cutscene) stay shut, and the prison's metal detector room is
  left out: every other item check (the detector, the typewriters' ink ribbon, weapons and ammo,
  the item box) uses what you really carry. In co-op it works for whoever turns it on, and a lock
  opened so opens for the partner as usual.
- **Teleport** (F2): through the game's door transition. Locations are areas of the game (Claire's
  and Chris's halves separately, Chris's the last three). Rooms carry the save menu's name where
  the game has one (read from the disc, e.g. "Prison: front"), every other room a name of ours
  ("Prison: Graveyard"; rooms that only play a cutscene start with "Cutscene:"); the EXTRAS page
  leaves out the area where the location already says it. Each entry names the room whose door
  leads there ("Entry 1: from Prison: Metal detector room"; "+1" when there are more, F2 lists them
  on hover). Mod rooms show as "Custom room RM_xxxx", or by the name tag in their file header. The
  list is read from the disc the first time F2 or EXTRAS opens (a few seconds; plain numbers until
  then). In F2, typing in the open Room list searches every location, and **Show Room Numbers** brings back
  the stage/room/position numbers. A room may not work in every story state; an unlisted number may
  crash. The spawner's custom enemies ("[C] ") are Mutated Steve and those of `mods/enemies.ini`
  ([ENEMIES.md](ENEMIES.md#enemy-variants-custom-enemies)). Actions chosen in ENHANCED SETTINGS run
  when the menu closes.

## Save system

Two save systems, chosen by `save_system` (F1 / ENHANCED SETTINGS GAMEPLAY "Save System"):

- **Separate Files** (0, default): `<save dir>/saves/NNN_<label>.sav`, one file per save, up to `SAVESTORE_MAX` (10,000) listed
  (`pc/src/host/savestore.c`, tested by `pc/tests/test_savestore.c`).
- **Memory Card** (1): the PS2 cards as before, `pc/src/ps2/mc.c` (libmc on a folder per card:
  port 0 = MEMORY CARD slot 1 `<save dir>/card0`, port 1 = slot 2 `<save dir>/card1`; 15 save slots
  each plus the system file). Both cards are always in, formatted (`sceMcInit` makes both folders);
  free space is 8000 KB less what the card's folder holds (1 KB clusters, one per folder), so a
  folder over 8 MB is a full card and the game's own "not enough memory space" path shows. The
  current directory and the "card inserted" result are per card. The game reads its system file
  from slot 1 only (`ps2_SystemLoadScreen.c`), as on the PS2.

**File format.** A 64-byte header followed by the game's save exactly as the card holds it
(`SAVEFILE`, 0x838 bytes: `sys->version .. save_end` and the game's byte-sum checksum), so a native
save and a card save convert into each other by adding or dropping the header. Header
(little-endian): `"RECVXSAV"`, version 1, data size 0x838, `"SLUS-20184"`, a reserved word, the
time written (64-bit seconds since 1970), play time, save count and difficulty (32-bit each),
character, stage and room (bytes), padding and the header's byte sum. A file counts as a save
only if the header, its sum, the size, the game's checksum and the header's copies of the data's
fields all agree; anything else in the folder is skipped (and logged). The **number** `NNN` is the
save's identity: three digits, more past 999 (`1000_...`), a new save takes the highest number in
the folder plus one (invalid files included, so nothing is ever overwritten by a new save). The
**label** (`Claire_Prison-front`: character and the save menu's room name, made safe for any file
system, UTF-8 kept, at most 64 bytes) is for people and never parsed. Writes go through
`pc_save_file` (temporary file, flush, rename); overwriting a save in another room writes the new
name first and then removes the old file. The system file (`CONFIGFILE`: options, clear flags, best
times; the card's `BASLUS-20184`) is `saves/system.dat`, byte for byte.

**The game's screens.** The typewriter's save screen and LOAD GAME (`ps2_SaveScreen.c`,
`ps2_LoadScreen.c`) keep their states, drawing and messages; `pc/glue/save_glue.c` changes only
where the rows come from and who does the I/O:

| Hook (decomp, `TARGET_PC`) | Native files |
|---|---|
| `ExecuteSaveScreen` / `ExecuteLoadScreen`: `ExecuteMemoryCard` | `pc_saves_native(state)` takes the setting while the screen is in its first state; then `pc_save_card` replaces `ExecuteMemoryCard`: no card polling, and a read or write the screen queued on `McState` (by `ReadMemoryCard` / `WriteMemoryCard` from `mcReadStartSaveFile` / `mcWriteStartSaveFile`, which keep the game's own save logic: save count, ink ribbon, checksum) is done on the chosen row's file, ending in the card's end states (9 read, 10 written) or its error codes |
| `ExecuteState*AwarenessCard` | `pc_save_list` fills the file window (`SELECTFILEWINDOW.pRecordTop`, `lRecordMax`) with the saves in number order, plus an empty row with the next number when saving; straight to the list (no card check, card selection or "checking memory card") |
| `ExecuteState*SelectFile` | `pc_save_move`: up/down through any number of rows, wrapping as the card's 15 do; cancel leaves the screen instead of going back to the card selection |
| `ExecuteState*Save` / `*Load` | the row index can be past the card's 15 file names: file name 0 is passed and `pc_save_card` uses the row |
| `mcDispFileNumber` | numbers past 99 are drawn narrower, ending where two digits end |
| `ExecuteSysLoadScreen` / `ExecuteSysSaveScreen` | `pc_sysload_native` / `pc_syssave_native`: `system.dat` read at boot, merged (`SysSaveHikaku`) and written by OPTION and the ranking, in one frame without the card screens |

**BioRand** (`pc/glue/biorand_glue.c`): two save-region words no game code uses, `sys->itm[288]`
(`'B' << 24 | seed`, 0xFFFFF unknown; 0 without BioRand) and `[289]` (the pack's id), set at a new game and
when a co-op guest starts; older builds keep them and their saves have 0. BioRand is a state of the game
(`biorand_game`): a loaded save's words set it (`pc_biorand_save_differs`, both save systems, after the read): a
plain save plays plain, a save of the pack there with BioRand. A BioRand save whose pack is not there goes to
state 35, the question with the game's YES / NO; YES plays the pack there (or plain without one), writes its
words into the read save (and its checksum) and loads it, NO goes back to the list. The lobby's START asks the
same. A **native run's** save has `'N' << 24 | the low 24 bits of the run id` and the seed there instead: its run is
taken from `<mods>/biorand-runs`, or made again from its run code in `<save_dir>/biorand/runs.ini` (asked first), and
the save is never loaded without it ([BIORAND_INGAME.md](BIORAND_INGAME.md) "M9").

**Sounds**: the native screens keep the card screens' own sound calls (cursor, confirm, cancel,
the typed-in row's keys and bell after a save); the card-only steps they skip (slot choice, card
check, the system file's "save?" question) have no screen and play nothing, as no button is
pressed there.

With the memory card these hooks call the original code; `pc/tools/layout_check.sh` with
`INI="save_system = 1"` and a scripted card save and load give byte-identical frames to the build
before the native system.

**Rows and cursor.** Saving: the cursor starts on the new row (last); loading: on the save written
last. An empty row looks like the card's empty slot ("NO_DATA"); loading with no saves shows one.

**Migration.** The first time native files are used (`save_native_dir()` finds no `saves` folder)
the cards' saves are copied in (`savestore_import_card`): slot nn becomes save number nn + 1 when
free (card 2's slot nn is slot 15 + nn: saves 16..30), with `coop-partners-nn.bin` as
`saves/NNN.coop-partners.bin`, and card 1's system file as
`system.dat`; the card is never changed. "Import Memory Card Saves" does the same later (saves
whose bytes are already there are skipped).

**Other readers** go through `pc/src/host/lobby.h`, which follows the active system: save "slots"
are the cards' 0..14 (slot 1) and 15..29 (slot 2) or the native number - 1 (so a migrated slot keeps its meaning in `coop_start`
and `coop_items`); native numbers can be sparse, so lists come from `lobby_save_list()` (the saves
there are, by slot), never from a count. The co-op lobby's START list, the joiner's
ITEMS choice, `RECVX_TEST_SAVE`, the host's partner records (`coop-partners-nn.bin` /
`saves/NNN.coop-partners.bin`, written after each save by `coop_save_written`) use it. Game over
"continue" and the retry points live in memory and never touch a save.

## Import versions

Imports from other discs (EXTRA > IMPORT, F9; [IMPORT_OUTBREAK.md](IMPORT_OUTBREAK.md), [IMPORT_UMBRELLA.md](IMPORT_UMBRELLA.md),
[IMPORT_DARKSIDE.md](IMPORT_DARKSIDE.md), [IMPORT_DREAMCAST.md](IMPORT_DREAMCAST.md), [LANGUAGES.md](LANGUAGES.md)) are made once
and kept; an update that changes an importer can leave them without what it now writes. One table says what each source's
import must be: `import_versions[]` in `pc/src/import/import.c` (`{ ver, why }` per source, by `IMPORT_*`).

**The rule:** whoever changes an importer so that an import made before lacks something or has it wrong (a new file, a fixed
decode, a format the game now reads differently) raises that source's `ver` by one and writes in `why` what an import again
brings, in a few lowercase words for the question below ("hair, voice lines and monster sounds"; a new text needs its row in
`tr_table.inc`). A change that needs no import again (the game reads the old files as they are) leaves it.

* Every import writes the version it was made with into its folder: `<import dir>/<source>/version.txt`, one line `recvx import
  version <n>` (`import_run`, also for the language sources; DELETE removes it with the folder).
* `import_old(src)`: an import is there (a character source's `manifest.txt`; a language source's `<code>/lang.txt`) and its
  `version.txt` says less than the table, or there is none: every import made before the table (version 1) counts as older,
  so every existing import is asked about once with the update that brought it. The older per-file checks (the manifest's
  version 4, Umbrella Chronicles' `voices.txt` 2) are folded into it; `lang.txt`'s version still steers how a language is
  read (`lang_glue.c lang_old_import`).
* At the title menu, once per run (as the update dialog, `lobby_glue.c pc_title_mouse`; not in co-op or EXTRA), when
  `import_ask()`: one question (`import_menu.c pc_import_update`, OLDER IMPORTS) lists the older imports with their `why`
  (the ones whose `why` is only the version mark on one line, the languages counted); IMPORT NOW opens the IMPORT screen on the
  first one's game list (its row chosen, every older game marked: "Older import" in the new menu's list, the title in amber
  and "An older import: import again." in the legacy one's help line and on each game's page); LATER (preselected) asks again
  at the next start; DON'T ASK AGAIN stores `import_noask = <the sum of all ver>` in `recvx.ini`, so the next raise of any
  source asks again. Pad, keyboard (Esc: LATER), mouse and touch as the update dialog; both menu styles; Arabic right to left.
* A scripted run (`RECVX_INPUT`) is not asked (its presses are the title's), unless `RECVX_IMPORT_ASK=1`; `RECVX_IMPORT_ASK=0`
  never asks.

## Fidelity notes

- Game logic is compiled unchanged. Where the decomp relied on MWCC behaviour standard C does
  not have, the C was rewritten under `TARGET_PC` to the evidently intended semantics:
  `*mkaP->key++` read several times in one expression (`en03.c`, `en23.c`) becomes `key[0]`,
  `key[1]`, `key[2]`; implicit returns of asm functions through `v0`/`$f0` (`njSin`, `njCos`,
  `Ps2BitCount`, ...); functions without a `return` on some path were checked against the retail
  code and fixed where the value is used ([dev/missing-returns.txt](dev/missing-returns.txt)).
- PS2 FPU/VU arithmetic is not IEEE (no denormals, Inf or NaN; truncating rounding). Results
  are clamped like the VU (`vu_clampf`) and the build uses SSE single precision without FMA
  contraction, but bit-exactness with the EE FPU is not guaranteed.
- Uninitialized locals are zero (`-ftrivial-auto-var-init=zero`), a deterministic stand-in for
  MWCC's stale registers ([dev/uninitialized-locals.txt](dev/uninitialized-locals.txt)).
- MWCC compiles a signed division by a power of two as an arithmetic shift (rounding down; C
  rounds toward zero). Where it matters this is written as the shift under `TARGET_PC`:
  `sdfunc.c SE_BANK_NO`, the bank of a sound number (negative numbers are the system MIDI
  sounds: typewriter, item box, computers).
- Functions that were empty in the retail build stay empty (for example `ADXT_Pause`).
- `ps2_sg_sd.c Volume_Control`: retail's MIDI fade up writes the current volume into the fade's
  target and returns a stale register; the PC returns the current volume and leaves the target
  alone (otherwise a MIDI fade up ended silent).
- `sub1.c bhSearchBullet` (the ammo search of the game's reload and the Reload button, not byte-matched) read the bag size
  from `st_flg` (the typewriter's bit) where the retail ELF reads `gm_flg` (the side pack); the PC
  reads `gm_flg`, so ammo in the side pack's two slots reloads as on the PS2.
- The reload state (`player.c bhCPM2_act_rld`) plays player motion 116 from the weapon file; the
  files of the knife, Gold Lugers, SMG, M-100P, linear and rocket launcher have none, and
  `dread.c bhReadWeaponData` skips an empty entry, so retail reads the previous weapon's motion out
  of the overwritten buffer. Of these only the SMG reloads (its ammo combines by itself); on the PC
  it crashed. The PC empties entry 116 before a weapon file's motions are set, and the reload
  state with an empty entry goes straight back to the aim (the ammo is already combined).
- `player.c bhCPM0_damage`: a damage level above 2 (possible when another enemy's hit takes over
  a grab) is clamped to 2; there are three levels.
- The Windows build gives the game glibc's `rand()` (`pc/src/ps2/stubs.c`): the game assumes
  `RAND_MAX` 0x7fffffff, UCRT's is 0x7fff. Both platforms get the same random sequence.
- Every function the decomp calls is declared on the PC: the original sources call 74
  functions without a prototype (harmless for MWCC on the EE), so `TARGET_PC` blocks include the
  headers (`ps2sdk_shim.h` for the SDK calls). Undeclared, i686 GCC passes a `float` argument as
  a `double` (`njSetScreenProjection`: the Palace monitor of Steve; `bhDispFontEx`) and reads a
  `char` result as the whole register: `bhCheckRoute`/`bhCheckRouteID` return 0xFF as -1 on some
  paths, so `en17.c bhEne17_Brain`'s `!= 255` took the route branch (it only sets Monster Steve's
  route target, which nothing reads; `en09`/`en30` mask with 0xFF, `en19` stores into an
  `unsigned char`). Enforced by the build (CONTRIBUTING.md).
- Translated from the retail ELF instead of the decomp's asm blocks (hand-written asm in the
  original): `bhObj005` (`objitm.c`), `njMirror`, `_ClipInter`, `ScissorTriangle`, `KazuSet`.
- **Fast Loading** (`fast_loading`, default on): a room load (`bhSysCallMonitor` mode 4) sets one
  texture list per frame and the sound monitor (`bhSysCallSndMonitor`) uploads each sound pack in
  48 KB packets, one per VBLANK, with a checksum round trip per bank: the pace of the PS2's SIF DMA
  to the sound chip, about 30-60 frames of an Instant door. With the setting on, the texture lists
  are set in one frame and the sound monitor's steps run in one frame, each pack loaded on the game
  task at once (`sdfunc.c pc_load_sound_pack_now`: `LoadSoundPackFile` looped, its read completed
  by the file manager, each download done by `ps2_sg_sd.c pc_snd_download_now` as `sdDrvInit` does,
  re-reading the IOP status after each step so the checksum compares the new bank's sum). A VBLANK
  delivered inside (the disc read polls interrupts) leaves the downloads and the file manager to it.
  The room's effects run in every frame of the load (`ef_flg` bit 0, steps 10-16) and take random
  numbers; with the shorter load they are topped up to 30 frames at step 16, the shortest original
  load, so rain and smoke look settled. The load screen's "Now Loading..." (`bhSysCallMonitor`,
  message 491 while `NowLoadDisp` is set) is not drawn; only the text, the load's steps are
  unchanged. Not in the attract demo (it replays recorded input from
  `srand(1)` at the load). Off, frames are identical to a build without the setting; on, every load
  is shorter and the frames after it (and the random sequence) differ. The log line `room: RM_xxxx ready N frames after
  the door` (or `the game start`) gives the length of each load.

## Determinism

The same build run twice with the same input, and two builds of the same code with a different
binary layout, must give byte-identical frames, in vanilla and in enhanced mode. Game logic is
stepped per game frame, so wall-clock timing does not enter it. What can break it is retail code
reading memory it never wrote (stale stack, bytes past an array): on the PC such bytes are often
addresses, which change with the layout, with ASLR or with what ran before on the stack.

**Check**: `pc/tools/layout_check.sh BIN_A BIN_B OUT [ISO]` runs both binaries headless with the
same scripted input (new game, teleport to room 0/6 with the handgun, walking, shooting, idling
while zombies change motions) in vanilla and enhanced mode (in-between images at
`RECVX_INTERP_T=0.5`), dumps every 10th frame up to 1800 and compares them byte for byte; exit
status 1 on any difference. For a second layout configure another build tree with
`-DRECVX_LAYOUT_PAD=20500` (unused bytes before all code, data and bss). Run to run: pass the same
binary twice. `INI="key = value"` adds lines to the runs' `recvx.ini` (e.g. `save_system = 1`).
It needs the disc image and a GPU, so it is not a ctest.

**Identity of two builds** (the de-emulation steps, [What is still emulated](#what-is-still-emulated)):
`pc/tools/identity_check.sh BIN_A BIN_B OUT [ISO]` runs scripted scenarios in both binaries (the new
game's opening cutscene with its voices and music; layout_check's run in 0/6 with shots and zombies;
the door from 0/6 to 0/7; the rain and fire of the courtyard 0/3 with a full-screen distortion; on request
(`SCENARIOS`) also the opening movie played, the water room 1/13 (VU0 `WAVE`), the pipe corridor 9/10 (`pipes`: its
four cameras, alpha-tested blended pipes drawn in runs of groups), a tour of rooms and
`spawn`, enemies of four types spawned in 0/6 across six room changes, whose room arrivals' texture
entries and heap free are compared too) and compares three records per scenario: the frame stream's hash per game frame (`RECVX_STREAM_HASH`, all
the render thread gets: events, pool, camera; mesh and strip tags by order of appearance, so it does
not depend on the layout), the audio mix sample for sample (`RECVX_AUDIO_DUMP`) and every 10th frame
as a BMP. The audio dump makes the mix in step with the game: the streams are not bound to the output
device but pulled at each vblank (48000 / 59.94 samples), vblanks come one per wait instead of by the
clock, and the sound driver's clock is the sample clock; run to run and between layouts (`-DRECVX_LAYOUT_PAD`)
all three are identical. `ENV="RECVX_NATIVE3D=0"` runs the emulated renderer. A stream difference names
the first game frame; `RECVX_STREAM_HASH_DUMP=n,...` writes those frames' normalized events to
`<file>.n` for a diff.

**Across architectures**: the i686 build is the reference. A Linux x86-64 build gives the same frame
stream, sound and pictures (in-between images too) in all seven scenarios of `identity_check.sh`
with either renderer, the same `layout_check.sh` and `screens_check.sh` dumps, and saves written by
one load and play on identically in the other (native files and Memory Card mode); so does a long
session (150 teleports through every stage but the Battle Game, extra enemies, Enemy Models from
imports: stream and pictures). Windows builds are not run here.

### Determinism across architectures

The x86 builds compute floats the same way: SSE single and double precision, each operation rounded
once (the i686 build too: `-msse2 -mfpmath=sse`, so `FLT_EVAL_METHOD` 0 and no x87 extended
intermediates). No build uses its C library's float functions: every one, x86 and arm64, Linux and
Windows, computes them with `pc_math.c` (below), which gives the Linux i686 build's results (glibc
i386's). Windows builds before that took the UCRT's (and x86-64 glibc builds some of x86-64 glibc's):
their game results now match the Linux builds' where those functions differed. An arm64 (or any
non-x86) build has no x87, a libm of its own (glibc's aarch64 variants, Android's, Apple's) and other
defaults. What can differ and what the port does about it:

| Hazard | Can a non-x86 build differ? | Handling |
|---|---|---|
| libm float functions (`sinf`, `cosf`, `sincosf`, `tanf`, `asinf`, `acosf`, `atanf`, `atan2f`, `powf`) | yes: glibc's aarch64 `sinf`/`cosf` reduce with `round()` and fused multiply-adds, other C libraries have other algorithms (even x86-64 glibc's FMA variants give other `sinf` bits for 12 inputs, `cosf` for 22) | `pc/src/host/pc_math.c` (below), on every build: `pc_math.h` (included by `pc_prelude.h` and the platform layer's game-side files) sends the names there |
| njAtan2b (`ps2_NaMatrix.c`): the x87 `fpatan`, rounded to double, then float | yes: no x87 (and x86-64 glibc's and the UCRT's `atan2` round otherwise) | `pm_atan2_x87` on every build: the double-double value rounded to 64 bits, to double, to float |
| the sound code's doubles: `pow(2, x)` (`snd_synth.c` pitches; glibc i386's is the x87's `f2xm1`, not correctly rounded), `cos` (`audio.c` ADX filter, `mpeg2.c` IDCT) | yes | `pm_exp2` (the x87 sequence: `f2xm1` to 64 bits, + 1 to 64 bits, scale, to double) and `pm_cos`: `PM_POW2`, `PM_COS` |
| fused multiply-add | yes: GCC (`-ffp-contract=fast`, its GNU C default) and Clang fuse `a * b + c` where the target has FMA (every arm64) | `-ffp-contract=off` for the game, the platform layer, the tests and Dear ImGui (`RECVX_FP_FLAGS`); `pc_math.c` also has Clang's `STDC FP_CONTRACT OFF` |
| x87 extended precision (i686) | (only i686 has it) | i686 compiles with `-msse2 -mfpmath=sse`; what is left of the x87 is inside the libm (above) and the ABI's float returns in `st(0)` (exact; a signalling NaN returned becomes quiet on i686 only) |
| `char` signedness | yes: arm64's `char` is unsigned | `-fsigned-char` everywhere (`RECVX_FP_FLAGS`; x86's default) |
| float -> int out of range or NaN | yes: x86's `cvttss2si` gives `INT32_MIN`, ARM's `fcvtzs` saturates (C leaves it undefined) | the VU's `FTOI` (`PM_FTOI`, `pm_ftoi`: x86's result). The game's 1104 conversions to `int`: UBSan's `float-cast-overflow` over the seven identity scenarios and the long session found none out of range, nor did the trap test below |
| float -> unsigned of a negative value | yes: x86 wraps (`-2.0` -> `0xFFFFFFFE`), ARM's `fcvtzu` gives 0 | the title menus' flash (`FlushCount2` goes to -2), fades, effect alphas and fog colours: `PM_FTOU` / `PM_FTON` (the i686 build's results) at every float -> unsigned conversion of the game whose value is not non-negative by construction (all 129 listed from GCC's GIMPLE dumps); the render thread's (`stream.c`, `native.h`) convert non-negative values |
| NaN results | yes: x86's default NaN is negative (`0xFFC00000`), ARM's positive; with two NaN operands the rules differ | `pc_math.c` returns x86's NaN bits. The game thread makes no NaN (the trap test below); the NaNs it meets come from memory (the eyes' data of `face_bh.c _fmCnkCalcEye`) and keep their own sign on both |
| denormals, rounding | no: neither x86 (MXCSR) nor arm64 Linux/Android/iOS (FPCR) flushes denormals by default; round to nearest | nothing sets the FP environment |
| shift counts out of range | no: x86 and ARM both take a variable count mod 32 (mod 64); UBSan finds five such shifts (`ps2_sg_sd.c`, `ps2_NaFog.c`, `mpeg2.c`), the same on both | none needed |
| integer division by zero, `INT_MIN / -1` | only where x86 would trap (SIGFPE); ARM gives 0 / `INT_MIN` | none (x86 does not survive them) |
| signed overflow | no | `-fwrapv` |
| SDL's sample format conversions | yes: its NEON float -> 16-bit conversion truncates, its SSE2 and plain C ones round to nearest (a third of the music's samples 1 off) | `SDL_CPU_FEATURE_MASK=-neon` on ARM (`host.c`): the plain C ones |
| `rand()` | yes: Android's and Apple's C libraries have other generators | `recvx_rand` (glibc's generator, `stubs.c`) on every non-glibc C library, as on Windows |
| `qsort` of equal elements | glibc 2.44's is a stable merge sort (also on arm64); Windows', Android's and Apple's are not | `pc_sort` (`pc_stable_sort`, glibc's order) where a comparator has ties: the median cut of imported textures, the voice plan, the voice list. The others order totally |
| `fminf`/`fmaxf` | only for signalling NaNs: glibc i686's are IEEE `minNum`/`maxNum` (`-0 < +0`, a quiet NaN loses), as arm64's `fminnm`/`fmaxnm` | none |
| `long`, `lroundf`, `lrintf` out of range | (as x86-64: 64-bit `long`) | the call sites clamp or are bounded |
| arrays' alignment | yes: x86 GCC aligns arrays of 32 bytes and more to 32 (x86-64's ABI arrays of 16 to 16), arm64 GCC to 8, clang to their element's alignment; the game's `lq`/`sq` (`ee_lqp`/`ee_sqp`) ignore an address's low 4 bits as the EE does | every compiler-placed buffer an `lq`/`sq` reaches is declared `aligned(32)` (the decomp: the strip and prim buffers, the matrices `njInvertMatrix` reads); found by tracing every unaligned `lq`/`sq` in the scenarios (an i686 build: all seven, a clang arm64 one: five). Before, clang arm64 sorted a new game's first room otherwise (frames 269 to 301) |
| struct layouts, padding, `memcmp` | no for the pinned layouts (AAPCS64 lays out these types as x86-64's SysV ABI) | `layout32.c` and the wire layouts' static asserts; `memcmp` of padding only decides whether to resend |

**pc_math.c** has only IEEE double operations (each rounded once), integer arithmetic and tables, so every
architecture computes the same bits:
* `sinf`, `cosf`, `sincosf`, `powf`: glibc's algorithms (Arm's optimized-routines) operation for operation,
  with their tables, in the variant glibc's x86 builds compile (no `TOINT_INTRINSICS`, no FMA). Their results
  are not correctly rounded (`sinf` misses in 29.4 million of the 2^32 floats), so only the same operations
  give them.
* `tanf`, `asinf`, `acosf`, `atanf`, `atan2f`: glibc's are correctly rounded (CORE-MATH; i686's for every
  float, `atan2f` with the exception below), so these compute the value in double-double (reduction by
  2/pi's bits for `tanf`, tables of atan(k/64) and tan(j/64), series), relative error under 2^-100, and
  round it once.
* `pm_atan2_x87` rounds the same double-double atan2 as the x87 does.

Proofs (job folder, not in the repository; the tools need MPFR):
* every one-argument function over all 2^32 float bit patterns against the i686 libm (and MPFR): `sinf`,
  `cosf`, both halves of `sincosf`, `tanf`, `asinf`, `acosf`, `atanf` give the i686 bits for all of them,
  NaN bits included;
* `atan2f`, `pm_atan2_x87`, `powf`: 1.6e9 pseudo-random pairs (random bits, the game's magnitudes, small
  integers, nearly equal pairs, `powf`'s (frame, n) and (x, 2)) and the edge values crossed: `powf` and
  `pm_atan2_x87` 0 differ, `atan2f` 1 (below; 0 of 1.6 million against MPFR). Beyond the samples:
  `pm_atan2f` is correctly rounded unless atan2(y, x) lies within its double-double error (2^-100) of a
  float's rounding boundary, which one expects of about 2^-11 of all 2^64 pairs together, i.e. of none;
  `powf` is glibc's operation sequence, so it gives glibc's bits for any input;
  `pm_atan2_x87` assumes that `fpatan` rounds correctly to 64 bits, which can matter only within 2^-63 of
  a double midpoint next to a float midpoint (about 2^-38 of the inputs; njAtan2b is only `njMirror`'s);
* `pm_exp2` over all of the sound driver's note pitches (n / 128 semitones, 116000) gives the i686 bits
  (a correctly rounded 2^x would miss 35 of them: the x87 rounds twice); of all its pitch bends (bend times
  range, 1.07e9) 2687 differ in the last bit, where the x87's `f2xm1` itself is not correctly rounded (a
  pitch step changes only if `base * 2^x * 4096` lies within 2^-38 of an integer); `pm_cos` gives the same
  ADX coefficients for all 65536 cutoffs at 12 rates and the same IDCT table.
* ctest `pc_math` checks the functions against hashes of the i686 libm's results over 1.5 million inputs
  each (1 million pairs), on any build; under a cross build's `CMAKE_CROSSCOMPILING_EMULATOR` too.

**Test on x86**: `-DRECVX_VU_PORTABLE=ON` builds the x86-64 (or i686) game with the VU's plain C paths
(the float functions are `pc_math.c`'s on every build). Measured before `pc_math.c` was every build's,
with it and the plain C VU on x86-64 against the i686 build with its libm: identity_check's seven scenarios
with either renderer, layout_check (legacy, new menu, emulated renderer) and screens_check (new, legacy,
Memory Card mode) give 0 differences in stream, sound and pictures; ctest passes. With IEEE invalid
operations trapping on its game thread from the first frame, it runs all seven scenarios and the long
session (134 rooms) without one: no NaN made, no float -> int out of range, no ordered comparison of a
NaN. (The default x86 build traps in `face_bh.c`'s VU code at once: the SSE clamp's `minps` signals on a NaN
the eyes' data holds; the portable clamp tests bits.)

Left over: glibc i686 compiles CORE-MATH's `atan2f` for the x87 (its code has x87 arithmetic, no SSE), and
there its result is not always correctly rounded; one of 1.6e9 random pairs (`atan2f(-0x1.83c804p-1, 0x1.da1542p+1)`, 2^-54 from
a float midpoint) gave i686's libm one bit off, where x86-64's glibc and `pm_atan2f` agree on the correct one;
since every build takes `pm_atan2f`, all builds (i686 too) give the correctly rounded one there (the game's
angles are `(int)(10430.381f * atan2f(...))`: a one-bit change moves one only when it lies on an integer
boundary). The other residual: `pm_exp2` differs from the x87 in 2687 of the 1.07e9 possible pitch bends
(above), now on every build alike.

Retail bugs fixed because they made frames depend on the layout:

| Where | What retail reads | Fix |
|---|---|---|
| `Motion.c` (`bhSetMotion`, `bhGetObjMotion`) | a motion change at `bhGetFrameNum(...) * 65536` starts one past the last key, so the blend reads one key past each array, and after the last array the motion's table of key pointers (heap addresses) | an array whose past-the-end read would hit the pointer table is swapped for the duration of the read for a copy ending in its first key; every other read stays as retail |
| `ps2_NaGraphics3D.c Ps2SetPlane` | copies a pointer parameter plus 12 stale stack bytes as the plane's point; the near-plane cone of `njDrawLine3D` (particle lines, search light, laser sight) went through stack addresses read as floats | the point is the camera point (0, 0, -dist) the planes are meant to pass through |

Retail reads past static data, made explicit with the value the i686 build reads (its layout
then no longer matters, and the 64-bit build reads the same). Found by a long ASan/UBSan run of
the 64-bit build (150 rooms of every stage, extra enemies) and traced on i686 for the indices
reached:

| Where | What retail reads | Pinned |
|---|---|---|
| `adxwrap.c SetVolumeAdx2` | `AdxVolTbl[-Volume]`: an ADX fade that overshoots above 0 (the voice slot entering 2/3: +2 to +30 in 15 frames) reads before the table | the bytes before it in i686 `.data`: 0 (full volume) for 1-12, then `ADX_STREAM_BUFF_OFFSET`, padding and the end of `SaveLoadMessage` (live: a language's messages are what is read; +27-30 are -25.5 dB and -0.1 dB for a few frames). Below -127, i686 reads `cf_prm`'s string pointers: the table's last value (silent) |
| `effsub1.c bhEff122` | its UV table by `mode1`; 3 in 4/2 (one past the 3 entries) | the table has the 10 entries after it in i686 `.data` (padding: a zero UV rectangle, then `bhEff121`'s table) |
| `effsub5.c bhDrawWeaponEffect2` | its UV table `[2][6]` as rows of 9: the third animation frame reads 3 entries past its row (of row 0 row 1's first: the courtyard 0/3) | read as one row; past row 1 the bytes i686 has after it (`akpal`, then pointers of `pEff225UvInfoTop`), with their bits |
| `en05.c bhEne05_WaterEffect` (Hunter, Sweeper in water) | `WaterEffectTbl`'s counts exceed 5 of its splash tables by 1 or 2 entries | the tables have the entries i686 has after each (the next table's first entries, or padding: a splash at frame 0) |
| `en06.c bhEne06_Init` (Moth) | 14 children, `BrokenParts` has 12: children 12 and 13 read the 2 bytes after it, the low bytes of a switch table's code address in i686 `.rodata` (-96 and 109 there; other builds and code changes read others) | the two values, so the children's matrix pointers are `owP[-96]` and `owP[109]` of the moth's model as in i686 (outside its object array; never read or written in the long run: a guard page there stayed untouched) |
| `njplus.c npCalcMorphing` | `np.mxp[128][1]`, `[2]` | the members after the array: `np.buff2`, `np.bp2` (the same on every build) |
| `ps2_sg_sd.c sdBankDownload` (shot bank) | `se_info[port_num]` of every shot work: port 6 reads `midi_info`, a free work's port 255 510 bytes past the status (other variables); only a work of the bank being loaded counts | the bank tested first, so only those ports are read, as halfwords of the status |
| `en01.c` (fire) | the address of `en01_fire_tbl[-1]`, never read | taken after the test |

**Real time by design** (as on the PS2, which runs these off the display and sound hardware):
movies play by vblank count, pulled to the sound's position (`RECVX_SKIP_MOVIES` counts game
frames instead, so test runs repeat), ADX streams report their position from the audio stream, the play time counts vblanks,
and an in-between image's t follows the clock unless `RECVX_INTERP_T` fixes it. A run that waits
on these can shift by frames. The sound driver ticks with the audio output, so the sound status
the EE reads (which sounds still play) follows it too: from run to run a sound trace can differ in
the channel an enemy sound gets and in how many volume/pan updates are sent; the frames do not.

Not covered: other stale or out-of-range reads that the scenarios do not reach. `rand()` is only
called by the game thread.

## Command line

| Option | Effect |
|---|---|
| `PATH.iso`, `--game PATH.iso`, `--game=PATH.iso` (also `RECVX_ISO`, or the ISO dropped onto the exe) | the disc image; wins over `iso` in `recvx.ini` |
| `--save-dir DIR` | where saves and `recvx.ini` go (default `save/` in the current directory if it exists, else next to the program; with `RECOMPLAUNCHER_DATA` set, RecompLauncher's data folder holds `save/`, `mods/` and the logs: USER_GUIDE.md "RecompLauncher") |
| `--size WxH` | window size (default 1280x960) |
| `--fullscreen` | start in fullscreen, of the kind chosen in Display Mode (borderless unless exclusive was chosen) |
| `--borderless`, `--exclusive`, `--windowed` | start in that display mode |
| `--enhanced` / `--vanilla` | display-rate frames on / off |
| `--skip-doors` | room transitions without door, stairs and ladder animations (Instant) |
| `--skip-intro` | boot straight into the title menu |
| `--hd-textures DIR` | HD texture pack folder (default `mods/textures`) |
| `--third-person` | start with the over-the-shoulder camera ([THIRDPERSON.md](THIRDPERSON.md)) |
| `--gles` | render with OpenGL ES 3.0 instead of OpenGL 3.3 (as `RECVX_GLES=1`; [OpenGL ES](#opengl-es)) |
| `--dev` | developer tools: the object placer in the F2 window ([DEV_PLACEMENTS.md](DEV_PLACEMENTS.md)) and the cutscene log at the top left, F6 its window ([DEV_TOOLS.md](DEV_TOOLS.md)); nothing else changes (BioRand and the importers are shown without it) |
| `--spoof-version V` | the running build counts as version V for the update check (as `RECVX_UPDATE_FAKE_VERSION`): the title shows it and a newer release is offered; the restart after an install drops it |
| `--coop-host PORT`, `--coop-join HOST:PORT#CODE` or `ROOM`, `--coop-server ADDR`, `--coop-conn auto\|direct\|server`, `--coop-pw PASSWORD` | online co-op ([COOP.md](COOP.md#command-line)) |
| `--hub [HOST:PORT]` | enter the co-op hub at the title (default: the Co-op Server's host on UDP 48400; [HUB.md](HUB.md) 5.1). M2's entry until MULTIPLAYER > HUB (M3) |
| `--log[=FILE]` | copy all output to a log file (default `recvx.log`), with a backtrace on a crash |
| `--profile[=FILE]`, `--profile-samples=FILE` | performance measurements ([Profiling and logging](#profiling-and-logging)) |
| `--quiet` | less console output |
| `--version` | print the version and exit (also the first line of the log and the F1 window title) |

Command-line options override the saved settings for that run.

## Profiling and logging

- `--log[=file]` copies all output (the game's own diagnostics and the port's messages) to a log
  file with a timestamp per line; a crash appends a backtrace (Windows: exception address and
  frame chain).
- Every crash, with or without `--log`, writes `recvx-crash.log` to the current directory (where
  `--log` puts `recvx.log`; the game's folder for the release builds): the version, the signal or
  exception with the backtrace or frame chain, and the last 48 `host_log` messages (kept in memory,
  IPv4 addresses masked, the home folder as `~`) - a few KB for bug reports (`host/log.c`). Linux backtrace lines name
  the file without its folders (`recvx(+0x1234) [0x...]`). Addresses resolve with
  `addr2line -f -e recvx` (Windows: `i686-w64-mingw32-addr2line -f -e recvx.exe`): the 32-bit builds' image base
  is fixed. The 64-bit builds are relocatable: the report's first line names the image's address and what to
  subtract (Linux: an address minus it, or the backtrace's `+0x` offsets; Windows x64: minus it plus `0x140000000`).
  Linux: the signal, fault address, instruction pointer and thread go out first with `write()` alone,
  then the backtrace (primed at start) and the messages; the main, game, HD loader, update and movie
  threads each have an alternate signal stack (`crash_thread_init`), so a stack overflow is reported too.
- `--profile[=file]` writes one CSV line per game frame: total frame time and exclusive time in
  game logic, VU0, VU1, GS emulation + GL submission, interpolation, presentation and idle wait.
  F1 -> Performance shows the same live. Appended columns (the CSV only): on Linux and Android the game's per-frame steps, wrapped
  at link time (`pc/glue/game_prof.c`, `-Wl,--wrap`): `scene` (`bhMainSequence`; what its steps leave is the room's
  and the player's draw), `enemy`, `player`, `effect`, `objitm`, `camera`, `cutchk`, `light`, `event` (AI and
  scripts) and `d_enemy`, `d_eneobj`, `d_effect`, `d_objitm`, `d_water` (draws), each without the VU0/VU1/GIF time
  inside it (`logic` is what they leave); then the last executed frame's render side (`r_draws`, GS-path
  `r_sprites` and `r_prims`, native `r_tris`, `r_cpu_ms`, `gpu_ms`, `texup`, `texup_mb`, the last image's
  `gpu_img_ms`, `images` presented since the previous game frame: GPU times and uploads need `RECVX_PERF_LOG`) and
  the game's state (`room` file, fixed camera `cut`, `tps` camera, player position, running enemy slots and those
  within 6 m, live effects, the room's lights, enemy objects). A per-room / per-camera catalogue is built from them
  (benchmark: vsync off, `RECVX_DISPLAY_HZ=1000`). The native VU0 programs (`CALCPOINT` single calls and
  runs, `CALC_COLOR`, `CLIP_VIEW_VOLUME_ALL`, ...) are not timed separately (two clock reads cost
  as much as the program) and count as game logic; VU0 is the other microprograms.
- `--profile-samples=file` (Linux, same as `RECVX_PROFILE=file`) samples each thread at 1 kHz of
  its own CPU time; `pc/tools/profile.py build/pc/recvx file [top] [r|g]` summarises by function,
  optionally for the render (`r`) or game (`g`) thread only. `file.maps` lets it name libraries.
- Render-thread wall time in `r_exec`/`r_interp` with low CPU use is time spent waiting for the GL
  driver or GPU.
- `room: RM_xxxx texture table has N list(s) more/fewer than the room reads`: a mod room whose
  texture lists do not match what `bhSetRoom` takes in table order (every later effect would use
  its neighbour's atlas). `pc/tools/assets.py dependencies` applies the same rule.

## Environment variables

Test aids and diagnostics, read at start. Frame numbers are presented frames for input scripts
and game frames for game-state aids, as noted. Co-op test aids (`RECVX_COOP_*`,
`RECVX_LOBBY_KEYS`, `RECVX_TEST_*`, `RECVX_TRADE_TRACE`) are listed in
[COOP.md](COOP.md#test-aids).

### General

| Variable | Effect |
|---|---|
| `RECVX_ISO=path` | the disc image (as on the command line) |
| `RECVX_MODS=dir` | mods folder (default `./mods`) |
| `SDL_VIDEO_DRIVER=offscreen` | headless run |
| `RECVX_SHOW_OVERLAY=1` / `=2` / `=3` / `=4` / `=5` | open the F1 overlay / the cheats window (F2) / the co-op window / the import window (F9) / the `--dev` cutscene log (F6) at start |
| `RECVX_IMPORT=outbreak2` / `=umbrella` / `=darkside` / `=dreamcast` / `=sles50306` / `=slus20184ru` / `=slpm65022`, `RECVX_IMPORT_ISO`, `RECVX_IMPORT_WHAT` | headless import, then exit ([IMPORT_OUTBREAK.md](IMPORT_OUTBREAK.md), [IMPORT_UMBRELLA.md](IMPORT_UMBRELLA.md), [IMPORT_DARKSIDE.md](IMPORT_DARKSIDE.md), [IMPORT_DREAMCAST.md](IMPORT_DREAMCAST.md), [LANGUAGES.md](LANGUAGES.md)); `RECVX_IMPORT_MESHES=1`: per Umbrella / Darkside Chronicles model `<KEY>.meshes.txt` (what became of each object) |
| `RECVX_EXIT_FRAME=n` | exit at presented frame n |
| `RECVX_DETECT=1` / `=0` | the first start's recommended settings ([DEV_TOOLS.md](DEV_TOOLS.md#in-game-benchmark-and-recommended-settings)) also in a test run (offscreen or dummy video driver, `RECVX_INPUT`: skipped there) / never |
| `RECVX_BENCH=1` / `=2` / `=3` / `=4`, `RECVX_BENCH_ROOMS=n` | the in-game benchmark at the first title menu without its question (2: exit after its result); 3 Recommended Settings' screen there, 4 the benchmark's question; only its first n rooms |
| `RECVX_TEST_CRASH=stack\|null\|heap\|exit[:n]` | crash the game thread at frame hand-off n (default 100) with a stack overflow or a null write (the crash report); `heap`: a write past a heap block, which only a sanitizer build reports; `exit`: the game thread ends the game while the main thread draws (`crash_cases_check.sh` exit: no crash in the graphics driver) |
| `RECVX_WATCHDOG=sec` | Linux: print a backtrace after sec seconds and exit |
| `RECVX_SPR_FORCE=any` / `=address` / `=high` | the scratchpad not at `0x70000000`: where a taken one would go / exactly there (stops if the address breaks a rule or is taken) / above 4 GB as on macOS (64-bit builds) |
| `RECVX_SPR_BLOCK=1` / `=bytes` | take `0x70000000` (64 KB, or that many bytes) before the scratchpad is mapped, as an injected DLL would |
| `RECVX_FAST_DEMO=1` | start the attract demo right away |
| `RECVX_SKIP_MOVIES=1` | movies end after 30 game frames without decoding (repeatable test runs) |
| `RECVX_SKIP_CINE=n` | skip every cutscene after n game frames, as its skip button |
| `RECVX_MOVIE=n` | play `MV_n.PSS` in place of every movie (e.g. the intro at start-up with `skip_intro = 0`) |
| `RECVX_UPDATE_CHECK=0` | no update check (no network; nor BioRand's automatic check) and the title's newest version reads "off", as with the setting Off; the headless scripts (`layout_check.sh`, `room_test.sh`, `compare_native.sh`) set it |
| `RECVX_UPDATE_FAKE=v0.7.0` | the title shows this as the newest version, without asking anyone (screenshots; not with `RECVX_UPDATE_CHECK=0` or under RecompLauncher) |
| `RECVX_UPDATE_FAKE_VERSION=v0.7.0` | the running build counts as this version (the update dialog against real or test releases) |
| `RECVX_UPDATE_GITHUB_TEST=url` | GitHub's release list from here instead (`RECVX_UPDATE_GITHUB`); a `file:///…` JSON also allows `file://` archives (Linux, curl): a made-up release for the whole install, a missing file for GitHub failing (then the server), a `{"message":…}` file for the rate limit. Not in released builds (`RECVX_TEST_OVERRIDES=OFF`, [BUILDING.md](BUILDING.md#cmake-options)). |
| `RECVX_UPDATE_URL_TEST=http://host[:port]/path` | ask this server instead of the built-in one (`RECVX_UPDATE_URL` in `pc/src/net/update.h`): unreachable servers and junk answers. Not in released builds (`RECVX_TEST_OVERRIDES=OFF`, [BUILDING.md](BUILDING.md#cmake-options)). |

### Scripted input

| Variable | Effect |
|---|---|
| `RECVX_INPUT="frame:buttons,..."` | scripted pad input by presented frame, e.g. `200:start,205:-` |
| `RECVX_KEYS="f:key+key,f:-,f:@x:y"` | hold keyboard keys (SDL names, `_` for a space; `Mouse_Left` .. `Mouse_X2` a mouse button) from presented frame f, sent as key and button events; `@x:y` left-clicks at a window pixel, `@x:y:r` right-clicks |
| `RECVX_VPAD="f:input+input,..."`, `RECVX_VPAD_TYPE=xbox\|ps5\|switch\|generic`, `RECVX_VPAD_RUMBLE=0` | a virtual SDL gamepad holding inputs (ini spelling) from frame f; `axis=value` holds an axis at -1..1 (`leftx=0.5+lefty=-0.5`: the left stick half up-right); `unplug` / `plug` disconnect and reconnect it (hotplug); `RECVX_VPAD_RUMBLE=0`: a gamepad without motors |
| `RECVX_MENU_MOUSE="f:x:y[:act],..."` | scripted mouse in menus (window pixels; act `l`/`r` click, `L`/`U` left down/up, `w`/`s` wheel) |
| `RECVX_TPS_MOUSE="frame:dx:dy,..."` | scripted third-person mouse motion |
| `RECVX_TPS_STICKS="frame:lx:ly:rx:ry,..."` | the gamepad's sticks in third person (-1..1, y up) from that presented frame, read on the game thread (reproducible, unlike `RECVX_VPAD`'s axes); needs a gamepad (`RECVX_VPAD="1:leftx=0"`) |
| `RECVX_IMPORT_ASK=0\|1` | the title's question about older imports ([Import versions](#import-versions)): 0 never, 1 also in a scripted run (`RECVX_INPUT` skips it otherwise) |
| `RECVX_BIORAND_NOTICE=0\|1` | EXTRA > BIORAND's "experimental" notice ([MENUS.md](MENUS.md)): 0 never, 1 also in a scripted run (`RECVX_INPUT` skips it otherwise) |
| `RECVX_CHD_ASK=0\|1` | the title's question about converting a CHD disc image to an ISO ([Disc images](#disc-images)): 0 never, 1 also in a scripted run (`RECVX_INPUT` skips it otherwise) |
| `RECVX_UNFOCUS="f:1,f:0"` | hide the window at frame f (focus loss), `0` shows it again |
| `RECVX_TOUCH_SIM=1`, `RECVX_TOUCH_SCRIPT="f:down:id:x:y,f:move:id:x:y,f:up:id,..."` | the Android touch controls on the desktop (and their settings rows); the script sends finger events at presented frames (x, y 0..1 of the window), with SDL's mouse twin for the first finger; `f:size:0:w:h` in it sets the window's size (turn, fold); `RECVX_TOUCH_SAFE="l,t,r,b"` the window's unsafe edges in pixels, as iOS gives them; `touch:` log lines say what the pad did (controls, stick, twins, taps, vibration) |

### Game state

| Variable | Effect |
|---|---|
| `RECVX_TELEPORT="f:stg:rom:pos[:case],..."` | teleport at game frame f (into that room case; else ours as it is) |
| `RECVX_TP_NAME="f:entry:room name,..."` | the teleport lists' room of that name (as the menus show it, e.g. `60:1:Prison: Obs. R`), then their Teleport; frames as `RECVX_TELEPORT`. `RECVX_TP_LIST=1` logs every listed room with its entries (`pc/src/host/teleport.c`) |
| `RECVX_PLAYER=n`, `RECVX_PLAYER=n:k` | the first (the k-th) teleport switches the played character to `ply_id` n (as the script op `bhPlayerChangeSet`) |
| `RECVX_WARP="stg:rom:f:x:z:angle[:y:floor],..."` | move the player to x/z f frames after entering that room; with y and floor also to that height and floor number (`flr_no`: a camera area on another floor) |
| `RECVX_HUB_ROOM=1` | serve the co-op hub's room RM_1900 (made from the disc's RM_5820 when the game first asks for it; [HUB.md](HUB.md#6-the-hub-room)) outside the hub mode, so a teleport `1:1:90:0` (entries 0..4, RM_5820's) reaches it; its terminal and locker log their use (`hub:`) |
| `RECVX_EQUIP="f:item:count[;f:item:count]"` | equip a weapon at game frame f (again later after `;`), once the player is in play with the weapon down (as the inventory) |
| `RECVX_BAG="f:eq:item:count,item:count,..."` | at game frame f, the bag from slot 2 on as given and the equipped slot `eq` (after `RECVX_EQUIP` put the weapon in the hand: e.g. the manual glitch's manual, card, bow gun, arrows); after a `;` another `f:eq:...` bag later; `pN` for f: presented frame N (the first game frame after it: one bag per inventory screen) |
| `RECVX_DROP="f:slot,..."` | at game frame f, the F2 inventory's X on that slot (`CHEAT_DROP`; slot 2 = the first bag slot): the item removed, the weapon in hand put away first |
| `RECVX_HP="f:hp,..."`, `RECVX_RETRY="f,..."` | set health / set a retry point (Continue resumes in that room) at game frame f |
| `RECVX_CHEAT_SAVE="f,..."`, `RECVX_CHEAT_BOX="f,..."`, `RECVX_CHEAT_LOAD="f,..."` | the F2 Save Now / Open Item Box / Load Game (`CHEAT_SAVE`, `CHEAT_BOX`, `CHEAT_LOAD`, hotkey rows `B_CHEAT_SAVE` / `B_CHEAT_BOX` / `B_CHEAT_LOAD`) at game frame f; every use logs `cheat: save anywhere in S/R at (x y z): <result> (...)` with the state flags it was decided on (`pc/glue/cheat_glue.c` `anywhere_refused`) |
| `RECVX_TEST_TYPEWRITER="f,..."` | open the typewriter's save screen at game frame f (as its ink ribbon question's "yes"; no ribbon needed) |
| `RECVX_TEST_COMPUTER="f:n,..."` | open computer terminal n at game frame f, as the room scripts' `EvtComSet n` (1 self-destruct lock, 2 security lock, 3 Albinoid file, 4-6 3D scanner, 7 password; rooms 9/31, 1/2, 3/12, 0/9, 1/9) |
| `RECVX_TEST_EXAMINE="f:etc,..."` | the action button on room trigger `etc` at game frame f, wherever the player stands: the scripts' "at trigger" test and the trigger's message, as `bhCheckExmAtari` takes a type 3 trigger (co-op: refused while the partner uses it), e.g. `600:13` the main hall's terminal (1/2), `600:7` the office computer (1/9) |
| `RECVX_TEST_ROOMFLAGS="f:mask,..."` | `rm_flg \|= mask` (hex; script bit n is `0x80000000 >> n`) at game frame f: a room puzzle's local step without its input, e.g. `600:14800000` in 1/5 with `ev_flg` 146 set: the switch panel answered C, E, decide (solved) |
| `RECVX_FLAGS="set:bit,..."` | set story flags at the first game frame (1 `ev_flg`, 2 `ky_flg`, 3 `ed_flg`, 7 `it_flg`, 8 `mp_flg`) |
| `RECVX_TEST_READ_HOLD=n` | each room file takes n more frames to read (`system.c`, as from the disc or the PS2's wait for a pad's vibration): the room data stay cleared that long (`pc/tools/coop_roomchange_check.sh`) |
| `RECVX_INF_AMMO=1`, `RECVX_INF_HEALTH=1`, `RECVX_UNLOCK=1` | infinite ammo / health / unlock all cheats on (unlock all logs each key it uses: `unlock: item N used in S/R, taken` or `nothing reacts`). `RECVX_UNLOCK="f:0/1,..."` switches unlock all at game frame f; a switch in a room logs each lock the entry script set up by the key: `unlock: S/R entry script block X now takes its then/else part` |
| `RECVX_NOCLIP="f:mode,..."` | noclip mode 0/1/2 from game frame f, logs position (with the room's case) every 15 frames |
| `RECVX_BRN_RUN=dir` | the next game from the title plays that native BioRand run folder (`<mods>/biorand-runs/<id>`), as GENERATE does (`lobby_glue.c`; the door walks of docs/BIORAND_INGAME.md "M8") |
| `RECVX_BIORAND_API_TEST=url`, `RECVX_BIORAND_CLI_DIR_TEST=dir`, `RECVX_BIORAND_ISO_TEST=path`, `RECVX_BIORAND_FREE_MB_TEST=n` | BIORAND LEGACY: another release list than GitHub's (Linux: also `file:///`), another folder for the CLI, another image for the CLI to read, n MB of free space assumed ([BIORAND_INGAME.md](BIORAND_INGAME.md)). The first two: not in released builds (`RECVX_TEST_OVERRIDES=OFF`). |
| `RECVX_APPEAR="f:chr,..."` | set "Character Model" (`coop_char` value) at game frame f |
| `RECVX_EFFECT="f:effno:type:mode1"` | spawn effect effno at the player (e.g. `60:110:0:1`: full-screen distortion) |
| `RECVX_EFF_MODE1="f:id:type:mode1,..."` | set mode1 of every live effect of that id and type at game frame f (`40:263:0:1` in 5/82: the fires laid out in Alexia's hall burn, as in her fight) |
| `RECVX_SPAWN="f:id[.mdlver][@dist],..."` | the F2 enemy spawner at game frame f, with traces ([ENEMIES.md](ENEMIES.md)) |
| `RECVX_PLACE="f:op[:args],..."`, `RECVX_PLACE_DRAG="f:handle:dx:dy,..."` | `--dev` object placer: add, move, turn, snap entries; drag a gizmo handle with a scripted mouse ([DEV_PLACEMENTS.md](DEV_PLACEMENTS.md#test-aids)) |
| `RECVX_EXTRAS="f:op[:arg],..."` | "Extra Item Boxes and Herbs": stand at a placement, poison the player, press pad bits, confirm messages, log ([DEV_PLACEMENTS.md](DEV_PLACEMENTS.md#extra-item-boxes-and-herbs)) |
| `RECVX_SPOILER_STRESS="f:n"` | `--dev` spoiler log screen (F8, [BIORAND_INGAME.md](BIORAND_INGAME.md) "S13"): from presented frame f, n opens and closes (an F8 every 6 frames, a scroll, the views and the key items toggle now and then); with `RECVX_DUMP_FRAMES` the frame log counts the cached GL textures (`frame N: ... A + B cached GL textures`) |
| `RECVX_SPAWN_SURVEY="stg:rom,..."`, `RECVX_SPAWN_SURVEY_ALL=1` | try every spawner entry in each room, log results and budgets, exit |
| `RECVX_ENEMY_EXTRA=0..8`, `RECVX_ENEMY_PLACE=0/1`, `RECVX_ENEMY_RANDOM=0/1`, `RECVX_ENEMY_SEED=n`, `RECVX_ENEMY_VARIETY=0/1/2`, `RECVX_ENEMY_EVENTS=0/1`, `RECVX_ENEMY_TYPES=0..8`, `RECVX_ENEMY_RATES="1:5 4:4 ... v1:1"` | enemy options over the settings |
| `RECVX_CAST=0\|1[:all\|:custom][:random][:imports]`, `RECVX_CAST_TRACE=1` | the cutscene cast's options over the settings; log the game's state at each room load, each change between cutscene and gameplay, the hand pieces and head parts hidden, and the cast's faces ([ACTORS.md](ACTORS.md) "Cutscene cast") |
| `RECVX_HANDS_CHECK=1` | at each draw of a model in place of the player, the cutscene double or a cast record, logs every hand piece of the original's drawn in the same frame on a hand the model has of its own (`hands: ... drawn with the original's hand piece`) and once per room and model what it looked at (`hands: ... checked`); `pc/tools/hands_check.sh` ([ACTORS.md](ACTORS.md) "Cutscene cast") |
| `RECVX_CAST_PARTS=0`, `RECVX_FEET_TRACE=1` | the head parts (Claire's ponytail) kept on a cast record or cutscene double drawn as another model; every 15 ticks each display model's lowest ankle or toe and its source's ([ACTORS.md](ACTORS.md) "Retargeting") |
| `RECVX_TEST_EVENT="f:level:ev,..."` | start the room script's event ev at that task level at game frame f, as its `EvtOn` (a cutscene without walking to its trigger; entries of one frame start together) |
| `RECVX_ENEMY_KILL=n[:r\|:x]` | from n game frames into each room, the room's enemies (`:r` only its records, `:x` only its extra enemies) take heavy hits until they die; logs the living ones and deaths ([ENEMIES.md](ENEMIES.md#tools)) |
| `RECVX_HEADSHOT=n` | n game frames into each room, every walking zombie takes one head hit that bursts its head; logs its head state ([ENEMIES.md](ENEMIES.md#head-blow-offs)) |
| `RECVX_HUB_FAKE=n` | the hub test aid: n fake players (at most 32, throwaway identities) join the same hub as the game when it connects to it and walk circles from the spawn points, wearing a spread of looks in turn (Claire, the player looks, a catalogue entry, an import nobody has) ([HUB.md](HUB.md) 7.1; `pc/src/net/hub_client.c` `hub_fake_start`) |
| `RECVX_HUB_FAKE_ACT="ms:what,..."` | what the fake players do besides walking, ms after they started (M3's screens): `pubN` (the first N list a game each, their setups spread over the enumerations), `invite` / `inviteK` (fake 01 / fake K invites the game's player), `unpub` (`hub_client.c fake_act`) |
| `RECVX_HUB_FAKE_ANSWER=accept\|decline` | how the fake players answer the game player's invites (unset: they let them time out) |
| `RECVX_HUB_FAKE_STILL=1` | the fake players stand on their spawn points (a ghost to face: the ghost's menu) |
| `RECVX_HUB=host[:port]` | as `--hub host:port`: the title starts the co-op hub's game at once, connected to that hub (tests: a local `recvx-hub` under `unshare -rn`; [HUB.md](HUB.md) 5.1) |
| `RECVX_HUB_TEST=1` | a test run in the hub: the test aids of `cheat_glue.c` (`RECVX_TELEPORT`, `RECVX_WARP`, `RECVX_EQUIP`, ...) act there (a player's hub ignores them), and `RECVX_HUB_TRY` / `RECVX_HUB_LEAVE` work; "test: hub state" lines every 30 hub frames, "test: hub ghosts" every 5 s ([HUB.md](HUB.md) 5.2b) |
| `RECVX_HUB_STATE=1` | the "test: hub state" lines alone, without the test aids (`hub_sandbox_check.sh`: the aids are inert) |
| `RECVX_HUB_CYCLE=F` | (with `RECVX_HUB_TEST`) leave the hub at hub frame F for a plain new game, go back to the title F frames into it (as its game over does), which brings us into the hub again; over and over (stress: many hub entries and exits in one run, `hub_ghost_free` and the room each time) |
| `RECVX_HUB_TRY="f:what,..."` | (with `RECVX_HUB_TEST`) at hub frame f do what a tool or the game would: `give`, `spawn`, `teleport`, `save`, `box`, `load` (the F2 window's requests), `noclip`, `unlock` (its switches), `f2`, `f3` (the windows), `hurt`, `poison`, `dead`, `map`, `status`, `typewriter`, `computer`; the sandbox must refuse each (`pc/tools/hub_sandbox_check.sh`) |
| `RECVX_HUB_LEAVE="f:title\|game"` | (with `RECVX_HUB_TEST`) leave the hub at hub frame f: for the title, or for a plain new game as if the hub's lobby had started it (`hub_return`: its end comes back into the hub) |
| `RECVX_HUB_DO="f:what,..."` | (with `RECVX_HUB_TEST`) at hub frame f do what a player does on the terminal: `ask` (ASK TO JOIN the first listed game of a real player, YES), `invite` (INVITE the first real player of the hall), `create` / `createpub` (CREATE GAME, Listing Private / Public: the game opens, we stay in the hub), `uncreate` (CANCEL GAME), `lobby` / `lobbypub` (OPEN LOBBY: the lobby at once), `cancel` (our request), `terminal` / `locker` (the HUB TERMINAL or the locker opened, as their button and prop do) (`pc/tools/hub_check.sh`) |
| `RECVX_HUB_MENU=F` | (with `RECVX_HUB_TEST`) the hub's screens (terminal, locker) close F frames after they opened, unless a dialog is up (`hub_check.sh` cases N, B in the terminal or the locker while invites come) |
| `RECVX_HUB_ANSWER=accept\|decline\|mute\|none[:ms]` | (with `RECVX_HUB_TEST`) answer every incoming join request or invite ms (default 2000) after it came, in the hub and in the host's lobby; `none`: let it time out |
| `RECVX_HUB_HOLD=ms` | (with `RECVX_HUB_TEST`) the hub holds a received handoff that long before it leaves for the join (a re-handoff can arrive meanwhile: `hub_check.sh` case R) |
| `RECVX_HUB_LOBBY="what:F"` | (with `RECVX_HUB_TEST`) the new lobby: `start:F` the host starts F frames after a partner came in, `solo:F` F frames after the lobby opened, `close:F` CLOSE LOBBY F frames after it opened, `pw:F` a room password typed F frames after it opened, `leave:F` a guest's LEAVE F frames after it was in |
| `RECVX_SHOVE_TRACE=1` | "Break Free Pushes Enemies": logs our player's grabs (frames since the last break free), the grabber's release, the push ("broke free"), the player standing again ("player free"), and the enemies within 60 units every 5 frames for 150 frames after a break free ([ENEMIES.md](ENEMIES.md#breaking-free)) |
| `RECVX_ENEMY_FLOORS=n` | n game frames into each room, logs every enemy with its floor and the ground under it ([ENEMIES.md](ENEMIES.md#tools)) |
| `RECVX_ENEMY_TRACE=dist` | one line per step of every enemy within dist units of a player |
| `RECVX_KNIFE_TRACE=1`, `RECVX_KNIFE_DROP=1` | quick knife: log its state; drawing the knife empties the previous weapon's slot |
| `RECVX_POSE_TRACE=file` | one line per game frame: the player's state (modes, weapon, motion, frame, `at_flg`, `ay`, `wax`) and every node of the body as drawn ("Character Model" included) in its base matrix's frame; twitches show as nodes moving back and forth; the co-op partner's body as drawn goes to `file.partner` (`pc/glue/pose_trace.c`) |
| `RECVX_STRESS_SETTINGS=1` / `=seed` | volumes change every frame (settings/audio thread test) / 2 or more: now and then a random graphics setting or window size, by that seed (`stress:` lines) |
| `RECVX_MONKEY=seed[:pace[:walk]]` | a random player by that seed: pad and sticks, and in game every up to `pace` frames (150) a teleport, a door or trigger, an enemy, a game over, a save, a weapon, ... (`monkey:` lines; `pc/tools/playtest.py`); walk 1: only doors and fights, no menus (two of them in co-op meet), +2: dying too, +4: with spawned enemies; 8: mostly doors and triggers, the map or status screen's button within a few frames of the action button |

### Rendering

| Variable | Effect |
|---|---|
| `RECVX_NATIVE3D=0/1`, `RECVX_NATIVE_TEX=0/1` | native 3D / native textures off/on |
| `RECVX_NATIVE_RTEX=0` | `StoreRenderTex` through the emulated readback instead of the GPU capture |
| `RECVX_NATIVE_DEBUG=1` | log the first native strips' vertices |
| `RECVX_NO_GUARD=1` | enhanced mode without the widened clip volume (diagnosis) |
| `RECVX_DBG_NOTEX=1` | draw everything untextured |
| `RECVX_DUMP_FRAMES=dir` | every 30th frame (and its in-between predecessor) and all render targets as BMP, with frame statistics |
| `RECVX_DUMP_EVERY=n`, `RECVX_DUMP_FROM=n`, `RECVX_DUMP_OVERLAY=1` | with `RECVX_DUMP_FRAMES`: also every n-th frame; nothing before frame n; also the window image with the overlay |
| `RECVX_DUMP_TEX=dir` | dump decoded textures |
| `RECVX_HD_TEXTURES=dir`, `RECVX_HD_CACHE_MB=n` | HD texture pack folder (instead of `mods/textures`), memory budget of loaded replacements (default 1024, OpenGL ES 512) |
| `RECVX_TRACE_HD=1`, `RECVX_HD_DUMP=dir` | log every HD texture lookup and check; write each looked-up original as PNG under its PCSX2 name |
| `RECVX_INTERP_T=t` | the first refresh after each game frame shows the in-between image at t (comparable dumps) |
| `RECVX_INTERP_STATS=1` | per-frame interpolation matching statistics |
| `RECVX_AA_TRACE=1` | with Anti-Aliasing on: per executed frame where the filter runs (`stream.c aa_split`), or why not, and how many 3D draws came after the first 2D |
| `RECVX_AA_WIN=0\|1` | Anti-Aliasing and Deband never (0) / whenever the picture is reduced (1) at the window's resolution; default from 3 target pixels per window pixel on (`gs_gl.c gs_scene_aa`) |
| `RECVX_REPLAY_CHECK=1` (or `=n`), `RECVX_REPLAY_CHECK_DIR=dir` | replay each interpolated frame at t = 1, which must reproduce it; log and save differing frames |
| `RECVX_REPLAY_RTSTART=0` | in-between images start from the executed frame's display image (old behaviour) |
| `RECVX_DISPLAY_HZ=n` | assume an n Hz display (e.g. 1000 with vsync off: present as fast as possible; 120 or 144 with vsync on: Smoother Motion Rate's and Adaptive's pacing headless, on the time grid) |
| `RECVX_TRACE_PRESENT=file` | one line per present: frame, t (-1: the image before held for a refresh, Smoother Motion Rate), start time, swap duration, executed frames so far; every 300 presents a `#` line: images, held, refreshes skipped (next frame queued, GPU behind), the frame's own image instead, time in the GPU check, the image step |
| `RECVX_TEST_GPU=exec:replay` | a slow-GPU model for the pacing: `gs_gpu_ready` asks a virtual GPU that takes exec ms per executed frame and replay ms per in-between image |
| `RECVX_PACE_FALLBACK=0`, `RECVX_PACE_GAP=n` | no own image of a frame for a GPU behind (by time); game-frame periods without an image before a frame whose successor is already waiting shows its own (default 1.5, 0 always) |
| `RECVX_FAST_CLEAR=0` | clears drawn as sprites (as before) |
| `RECVX_GLES=1` / `=0` | an OpenGL ES 3.0 context instead of OpenGL 3.3 core / the other way round (default: the build's CMake `RECVX_GLES`, on for Android; [OpenGL ES](#opengl-es)) |
| `RECVX_GLES_NOEXT=GL_EXT_...,...` | OpenGL ES: these extensions count as missing, to run the fallbacks on a GPU that has them (clip distances, S3TC/BPTC, timer queries) |
| `RECVX_TEST_CONTEXT_LOSS=n` | every n executed frames the GL context is destroyed and a new one made, then `gs_gl_context_lost` / `_restored` (Android's lost context) |
| `RECVX_ZROW_CHECK=1` (or `=2`) | before each whole-target clear and after a replay puts back a reload, read back the rows a target's (and its depth's) `zrow` say are 0 and log any that is not (`zrow: ... not 0`). `=2` also reloads the draw target from GS memory at the draw after each executed frame's whole-target clear (other pictures), so replays go through clear, reload put back, clear: `RECVX_ZROW_CHECK=2 MODES=enhanced pc/tools/layout_check.sh build/pc/recvx build/pc/recvx scratch/zrow` and `grep -c 'zrow: ' scratch/zrow/*/log.txt` must find none |
| `RECVX_GPU_TIME_FROM=n` | with `RECVX_GPU_TIME`: at the end one line with the mean GPU time of every executed frame, in-between image and own image from executed frame n on (scripted runs) |
| `RECVX_AB=mask` | with `RECVX_GPU_TIME`: the optimizations in mask (1 clear, 8 whole-target clear, 16 capture pool, 128 two-pass groups apart on screen in shared draws, 256 two-pass groups whose texels all pass the alpha test in shared draws, 512 no alpha test where all texels pass, 1024 background colour clear, 2048 swap copy by exchange, 4096 off-screen strips skipped, 8192 RGBA8 targets, 16384 one present tap up to 1.5 texels, 32768 repeated CLUT loads skipped, 131072 OpenGL ES: native strips straight into the vertex stream) off in every other 2-second interval (`gputime: ab 0/1`) |
| `RECVX_AB_OFF=mask` | the same optimizations off for the whole run (two runs compared, pictures) |
| `RECVX_BATCH_CENSUS=n` | why the executed frames' batches (GL draw state runs) end: one `batches:` line per scene (stage, room, camera cut) every n executed frames and at a cut change, per frame the batches (native 3D among them), GL draws, the batches drawn in alpha-test passes and their draws, triangles, distinct draw states (texture epoch left out: the fewest batches any reordering could reach), then each reason's batches (native 3D in brackets), most first: a draw-state register written with a new value (`TEST_1`, `ALPHA_2`, `FRAME_2`, ...), the next primitive's state (`tex` texture address/format/size, `tex-func`, `tex0-clut`, `prim-bits`, `prim-type`, `xyoffset`, `epoch`, `full`), `texbind` / `texbind-same` (a native texture bound to a slot; the slot held it already), `clut-change`, `clut-slot`, `upload`, `readback`, `scene` (AA, scene start), `movie`, `frame-end`. Off: a test per flush and draw |
| `RECVX_MOVIE_TRACE=file` | one line per game frame of a movie: time, vblanks, frame shown, game-thread time, sound position and queue, sound minus picture (ms); at the end decode times and frames shown before they were decoded; when the movie opens, starts and ends a `#` line with its sound (open, rate, seconds queued, paused, gain, RMS at that gain) and the room's (BGM, background SE, playing MIDI ports) |
| `RECVX_PERF_LOG=s` | every s seconds (also `perf_log = s` in `recvx.ini`; off by default, the census's wrappers and the GPU timestamps only then) two `perf:` lines: game frames and shown images a second, the game thread's wait for the render thread (`blocked`, a frame in flight or a download) and how late its vblank sleeps woke, the render thread's ms per executed frame, per image and in the swap, its event handling, the GPU's ms (timestamps), the internal resolution; then per executed frame the GL calls that can wait for the GPU, copy or compile (draws, vertex uploads, texture uploads, framebuffer binds and rebinds of the bound one, blits, clears, readbacks, fence waits, glFinish, glGetError, compiles): count, ms, MB, worst call (`gl_loader.h` census) |
| `RECVX_GL_DEBUG=1` | (also `gl_debug = 1` in `recvx.ini`; off by default) a debug context, and the driver's KHR_debug messages in the log as `gl debug:` lines with the time and game frame: errors, performance warnings (e.g. a shader recompiled for a new GL state, which some drivers report), portability and other remarks; `2` also the notifications; at most 2000 lines (`gs_gl.c` `gl_debug_setup`) |
| `RECVX_AUTO_SCALE_MAX=n` | Internal Resolution Auto at most n (1.5 too; Android: 2, elsewhere 8) |
| `RECVX_GPU_TIME=1` | every 2 s: frames and in-between images per second, render-thread CPU and GPU time; GL draws, GS-path sprites and other primitives, native triangles per frame and per in-between image |
| `RECVX_GPU_TIME=2` | also a timestamp and a samples-passed query at every pass boundary (each GS draw, copy, filter, present), one `gpupass:` line per executed frame / in-between / frame image: GPU ms and million pixels written per kind of pass (3D opaque/blended, GS-path draws reading a render target, textured, flat, clears, the final-image copy, replay start copies, captures, reloads, AA, present, overlay). The queries cost time per draw: the totals are only roughly comparable with `=1` |
| `RECVX_TRACE_NTEX=1` | log native texture binds, misses and render-texture captures |
| `RECVX_TRACE_DMA=1` | log GIF DMA chain tags |
| `RECVX_STREAM_HASH=file`, `RECVX_STREAM_HASH_DUMP=n,...` | one line per submitted frame: event, pool, native and raw vertex counts and an XXH3 of everything the render thread gets (tags by order of appearance, an upload by the bytes its transfer takes); the dump list writes frame n's events to `file.n` (`pc/tools/identity_check.sh`) |
| `RECVX_VU_CHECK=1`, `RECVX_VU_INTERP=1` | compare the static and native VU code with the interpreter on every call / use the interpreter |
| `RECVX_VU_NATIVE=0` | the VU0 programs with a native version (CALCPOINT, CALC_COLOR, WAVE, ...) run the static microcode instead (A/B) |
| `RECVX_VU_AVX=0` | the CALCPOINT run kernel in SSE2 instead of AVX |
| `RECVX_DUMP_CALCPOINT=n`, `RECVX_DUMP_VU1=n` | dump VU0/VU1 state at the n-th call |
| `RECVX_EFF_TRACE=1` | log live effects each frame |
| `RECVX_TPS=0/1` | third person off / on for the run, as `--third-person` (Android: the debug app's `recvx_env`) |
| `RECVX_TPS_TRACE=1/2`, `RECVX_TPS_AIM_AT=f`, `RECVX_TPS_ORBIT=deg`, `RECVX_ATMOS_TRACE=1` | third person: log free aim (`=2`: aim at the locked enemy, `f` along its hit capsule); turn the view about the player; log light and fog ([THIRDPERSON.md](THIRDPERSON.md)) |

### Other traces

| Variable | Effect |
|---|---|
| `RECVX_TRACE_TASKS=1` | game task (`sys->tk_flg`) changes |
| `RECVX_AUDIO_DUMP=file` | the audio mix as raw s16 stereo 48 kHz, in step with the game: streams pulled per vblank, vblanks one per wait (no clock), the sound driver on the sample clock (`audio.c`; `pc/tools/identity_check.sh`) |
| `RECVX_TRACE_SND=1` | sound driver commands, key-ons, dropped requests (bank not loaded, no such program or block), stolen voices and notes released before they sounded (key-ons print from the audio thread) |
| `RECVX_TRACE_MC=1` | memory card commands and results |
| `RECVX_PAD_TRACE=1` | DS2 buttons and the left stick of the pad report when they change |
| `RECVX_RUMBLE_TRACE=1` | the game's motor values and what goes to the gamepad (`rumble: frame N motors small S large L -> gamepad low X high Y`) when they change; `RECVX_VPAD`'s virtual gamepad has motors (unless `RECVX_VPAD_RUMBLE=0`) and logs what SDL sends them |
| `RECVX_MODERN_TRACE=1` | modern controls: each frame a direction is translated, the direction, cut (and whether the previous cut is held), target and facing angle, the player's place on screen and the camera |
| `RECVX_MENU_TRACE=1` | menu clicks with the menu state; every state change of the inventory screens (`menu-state: frame ...`, pc/tools/screens_check.sh); Redesigned's drops (`menu: drag: ...`) |
| `RECVX_MOUSE_TRACE=1` | who has the mouse, on each change: captured (third person), OS cursor shown, a menu screen up, the player in control, overlay, focus; and the look motion each game frame takes (`mouse: frame N look dx dy`) |
| `RECVX_ITEM_TRACE=1` | the bag (equipped slot, lighter slot, slots), the item box's first 16 entries (`sys->itm[64]`) and the metal detector's security boxes (`sys->itm[192]`, `[224]`) whenever a word changes, with the box screen's cursors, by presented frame; in 0/9 also the detector's floor zone (`sys->flr_idx`), its "metal carried" flag (`rm_flg` bit 2) and whether it went off (`ev_flg` bit 53) |
| `RECVX_PROFILE=file` | sampling profiler (as `--profile-samples`) |
| `RECVX_PROFILE_CSV=file` | the per-frame CSV, as `--profile=file` (Android: through the debug app's `recvx_env` intent extra, [ANDROID.md](ANDROID.md)) |
| `RECVX_BIG_CORES=0/1` | Android: 0 the game and render threads are not kept on the faster cores, 1 only the game thread (`android.c android_big_cores`; the debug app's `recvx_env`) |
| `RECVX_CPUTIME=1` | with `--profile`: each category's thread CPU time (`*_cpu_ms` columns) besides its wall time |
| `--profile` + `RECVX_PERF_LOG=s` | the CSV's appended columns ([Profiling and logging](#profiling-and-logging)): the game's steps (Linux), the render side with GPU times and texture uploads, the room, camera cut, enemies and effects per game frame |

## Tools

| Tool | Purpose |
|---|---|
| `pc/tools/asm2c.py`, `vsm2inc.py` | EE/VU0 inline asm to C; VU microcode listings to decoded tables |
| `pc/tools/asm2c_ptr.py` | asm2c output: operand registers that are only base addresses as C pointers (ctest `asm2c_ptr`) |
| `pc/tools/layout_check.sh` | determinism check (above) |
| `pc/tools/identity_check.sh` | render and audio identity of two builds: stream hash per frame, audio sample for sample, frames (above) |
| `pc/tools/audio_output_check.sh` | Linux: the search for a sound output with missing sound libraries, and a start without sound (silent) |
| `pc/tools/compare_native.sh`, `compare_frames.py` | compare native and emulated rendering, frame dumps |
| `pc/tools/profile.py` | summarise sampling profiles |
| `pc/tools/decomp_warnings.py` | regenerate the lists in [dev/](dev/missing-returns.txt) |
| `pc/tools/enemies.py` | enemy census over the room files ([ENEMIES.md](ENEMIES.md)) |
| room and map tools | [modding/README.md](modding/README.md) |
