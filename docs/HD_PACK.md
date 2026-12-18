# HD texture packs

The port loads HD texture packs made for PCSX2 as they are: no conversion, no data of ours derived
from a pack. How to install one and the settings: [USER_GUIDE.md](USER_GUIDE.md#hd-texture-packs).
This page is about how it works (`pc/src/gs/hdpack.c`).

## How PCSX2 names a texture

From PCSX2's `GSTextureCache::HashCacheKey::Create` / `HashTextureLevel` and
`GSTextureReplacements.cpp` (file names `%llx-%llx-%08x.dds`, or `%llx-%08x` for direct colour):

- **TEX0 hash**: XXH3-64 over the 2^TW x 2^TH texels at TEX0's TBP0/TBW/PSM in GS memory. For
  PSMCT32, PSMT8 and PSMT4 textures of at least one GS block (8x8, 16x16, 32x16) the raw 256-byte
  memory blocks, block row by block row (the swizzled bytes as they lie in GS memory); otherwise
  (smaller textures and the formats that do not fill 32 bits: CT24, CT16, T8H, T4HL/HH) the
  expanded texels row by row, one byte per index for paletted formats, RGBA32 with TEXA applied
  for direct ones.
- **CLUT hash** (paletted only): XXH3-64 over the 16 or 256 palette entries as RGBA32 from the
  CLUT buffer, CSA applied (for CT32 T8 the offset clamps at the last 16-entry block, as
  `GSClut::ReadCLUT_T32_I8`).
- **bits**: PSM | TW << 6 | TH << 10; for CT24/CT16/CT16S also TEXA's TA0 << 15 | AEM << 23 |
  TA1 << 24. Bit 14 (TCC in old packs) is ignored. Region (`-r`) and mip level (`-mipN`) names
  are not used.

The game issues the same TEX0s from the same GS memory and CLUT contents as on the PS2, and the GS
memory model is exact, so the key is computed exactly: each texture is hashed when the renderer
decodes it (native textures: `textures.c ntex_lookup`, after the deferred uploads over the
texture are written into GS memory; everything else: `gs_gl.c tex_get`). A hit binds the
replacement instead of the decoded texture; the draw keeps the original texture's size for its
UVs, so the replacement covers the same 0..1 space at its own resolution.

- Palette animation: decoded textures are cached per palette, so a new palette is a new decode
  and a new key (its own replacement if the pack has one, else the original).
- Render-to-texture (render targets sampled as textures, `StoreRenderTex` captures) and movie
  frames never reach a decode, so they are never replaced (PCSX2 does not hash them either).
- Textures whose 2^TW x 2^TH area reaches past the uploaded image hash whatever else lies in GS
  memory there, as on the PS2; they match only if that memory matches too.
- The game never sets TEX1 MXL > 0, so PCSX2's mip-level hashing does not come up.

## Content check

A key match only says the pack was made from the same texture data, not that the replacement shows
the same picture. Packs made on a translated disc or with a redesigned UI replace menu, inventory
and title textures with other layouts and text, and the port builds its own entries
(MULTIPLAYER, ENHANCED SETTINGS, RETURN TO TITLE) from sub-rectangles of the original menu
textures. So the first time a replacement is loaded it is compared with the original texels
(taken from GS memory and the CLUT at the lookup) on a grid of at most 32 x 32 of them: each
against the replacement's texels over its area (box filter, colour weighted by alpha), decoding
only the BC blocks those cover (bcdec: BC1/2/3/7; RGBA; PNG). A result near a threshold is
repeated over all texels.

- **alpha**: PCSX2 dumps GS alpha (0x80 = 1.0) and uses a replacement's alpha byte as is, but
  pack authors often store 0..255, which doubles the strength of blended UI. The check picks what
  fits the original best: as is, scaled by 128/255, or (when the original's alpha is constant)
  the original's constant. The draw uses it (`u_tex_alpha_scale`; the constant through
  `GL_TEXTURE_SWIZZLE_A`). Different if it still differs by more than 32 on average.
- **colour** (texels visible in the original): different if it differs by more than 24 on average,
  or by more than 48 in over 8% of the texels. Upscaled textures of a large pack stayed within 21
  and 7%; translated or redesigned ones started at 19 and 13%.
- **broken**: a replacement that is (nearly) transparent where the original shows is never used.

A different replacement is logged (`hd textures: <file> does not show the original (...)`) and
used only with `hd_textures_ui` (or, for font pages, `hd_textures_font`). Verdicts are kept in
`<save>/hd_textures.txt` (verdict, alpha mode, file size, path in the pack folder), so each file
is checked once; delete it to check again.

## Tags: font and the port's menu letters

Native texture definitions carry tags set by the game thread when the TIM2 is uploaded
(`texture_glue.c`, sent with the definition in the frame stream):

- **font**: the game's font pages, the first four textures of the effect list
  (`bhSetFontTexture`, drawn by `bhDispFont`/`bhDispFontEx`: messages, item names and
  descriptions), while `sys->ss_flg & 0x40` says they are loaded. Replaced only with
  `hd_textures_font`.
- **keep**: the textures the port cuts its own menu entries from (`pc_tex_keep_original` in
  `lobby_glue.c` and `options_glue.c`). Even with `hd_textures_ui` they get only replacements
  that show the original.

A tag that changes makes a new definition. Textures resolved from GS memory (native textures off)
carry no tags.

## Loading

The folder: `RECVX_HD_TEXTURES`, `hd_textures_dir`, else `mods/textures`. Started by RecompLauncher, `mods/` is the
one in its data folder; while that has no pack, the `mods/textures/` beside the program is used (the download's
folder for packs, and the only one up to 0.8.4; 0.9.0 read no pack there and logged nothing), with a log line
saying so (`pc/tools/hd_pack_dir_check.sh`).

The folder is indexed by file name once, at the first texture (some 6700 files: a few ms). When
several files have the same name (the same key, e.g. two packs in `1_...` and `2_...` folders), the
one whose path in the pack folder comes first wins (byte order, `\` read as `/`, so the same on
Windows and Linux; logged as `hd textures: N names in several folders, the first folder in name
order wins`); the others are never loaded. A file
is loaded when its texture is first drawn (DDS: BC1/BC2/BC3/BC7 compressed as they are,
uncompressed RGBA/BGRA; PNG through SDL):

- Three **loader threads** read it and check it (the first time); the draws keep the original
  texture meanwhile. The render thread uploads what is read within 3 ms per executed frame: a file
  when its estimated time (the measured time per byte of the uploads so far) still fits, the
  frame's first one always. Files read but not uploaded are capped at 128 MB.
- **Under a screen fade that lets the picture through** (`pc_frame_fade`: the game's fade alpha
  between 0 and 255, as in a room's fade-in) a draw whose file is not uploaded yet waits for the
  loader threads to read it, if nothing was uploaded in that frame yet, up to 50 ms of waiting per
  executed frame; the other files of the frame come in within the budget, in the next frames. Files
  the CPU must decode (PNG, and on OpenGL ES without S3TC / BPTC the DDS files in those formats) are
  not waited for: decoding a room's files took seconds on the render thread. Up to 0.8.3 every file
  of the fade's first frame was uploaded in that frame: 180 MB in one frame in a 14-room tour's room,
  22 ms of uploads in a 24 ms frame (AMD iGPU, Mesa, fast desktop CPU); on a first visit, with the
  waits, frames of 59-100 ms. Now the tour's longest frame on its first visit is 11 ms (NVIDIA) and
  14 ms (that AMD iGPU), 7 and 8 ms without a pack.
- **Under the black screen before a room shows.** The game draws a room's first frame under an
  opaque black fade (`bhDrawScreenFade` at alpha 255, `pc_frame_covered`), then fades in over four
  frames (alpha 204, 153, 102, 0); the frames of the load screen before it draw nothing. So the
  room's replacements are found in a frame nobody sees, and its black image is still up while the
  next frame is executed. In the black frame what the loader threads have read of the files held for
  (those drawn, and those of the room's list and its room model loaded ahead, below) is uploaded at once
  (no budget), the rest within the budget; before the next frame draws, the render thread waits for every
  held file still being read (or decoded on the CPU) and uploads it, its draws wait for files first drawn there, and `glFinish` lets the GPU take the
  uploads too (else it held up the next image by a refresh). All of that while the black image
  stays up, at most 0.4 s per span of black (`HOLD_NS`): a slow disk lengthens the black screen by at
  most that, and what is still missing then comes in within the budget. The signal is the fade the
  game draws, not its value: during a door animation the value stays at 255 while the door shows.
  In the 14-room tour on its first visit (a fresh save, the files not in the page cache, 11 room
  changes) the visible frames that showed an original where a replacement belongs, in the first 8
  after a room change, went from 32-33 to 1 (the 4090 and the 2-CU AMD iGPU); the black screen got
  15-20 ms longer on average (the wait was 7-90 ms a room, the first room the longest; through a door
  37-48 ms), the longest gap between images while a picture shows stayed at 17-20 ms. With the files
  decoded on the CPU (OpenGL ES without S3TC / BPTC, a fast desktop CPU) the wait was up to 336 ms.
  On revisits the rooms' lists leave little to wait for (6 ms on average, at most 30).
- **Rooms visited before load ahead.** The checked files looked up and drawn in a room join its
  list in `<save>/hd_textures_rooms.txt` (not the textures of the room left, still drawn in its
  fade-out; lists are only added to, as a later visit in the same session looks up only what the
  texture cache no longer holds). When the game changes to that room again, as the door or the fade
  to black starts, its files that are not loaded go to the loader threads at once and are uploaded
  (within the budget) during the door and the black screen, so the room's first visible frames
  have (nearly) nothing left to upload and show the replacements from the start. In the tour on its
  second run, 361 of 415 files were loaded ahead; in the 4 s after each room change the uploads
  went from 99 to 16 MB (the rest: the game's own textures), the longest frame from 22-26 to 7 ms
  (NVIDIA) and from 24 to 10 ms (AMD iGPU), the longest gap between images from 33-41 to 20-26 ms.
  Files the HD budget dropped are loaded ahead again the same way: in a session with a 400 MB
  budget that revisited four rooms after eight, no original showed on the revisits.
- **Textures first drawn later** (another camera cut, an enemy, an effect, a menu without a
  fade) show the original until their file is in, usually one to a few frames later. Loading them
  where they were drawn (up to 0.6.3) paused the render thread at the cut: measured in nine
  rooms, up to 53 ms per cut with the files in the page cache and up to 147 ms from a cold disk
  on the first visit (NVMe; slower disks pause longer). Now a cut costs the decoding of its new
  original textures and their keys: up to 23 ms where a cut shows 35 new ones (11 ms without a
  pack), whatever the disk.
- A room's first visible frame waits for its files: in the same nine rooms up to 33 ms with the
  files in the page cache, up to 90 ms from a cold disk on the first visit (46 files, 195 MB);
  read on the render thread alone they took up to 72 and 303 ms. A 14-room tour on its first visit
  (every file checked) stood still 495 ms in all, at most 220 ms at once, while the render thread
  still read files itself; with the wait capped, 115 ms and 71 ms. On OpenGL ES without S3TC / BPTC
  (the files decoded on the CPU) it stood still 4.0 s in all, up to 0.85 s at once; now 0.8 s and
  79 ms.

The game knows which replacements a room needs only when it draws them: native texture definitions are
recorded at a TIM2's first upload, which the ordering-table walker makes when it first draws
that texture, and the key needs the draw's TEX0 (size, format, CLUT bank) and palette. The census
below works the keys out from the files instead, so first visits load ahead too.

Loaded replacements stay in a budget of 1024 MB, 512 MB with OpenGL ES (Android: the GPU's memory is
the device's; `RECVX_HD_CACHE_MB`); the least recently used are dropped and read again when needed,
but none drawn in the last 128 executed frames (about 4 s: a view that needs more than the budget keeps all
it draws, instead of reading its files again and again). A replacement is at most 8192 x 8192 texels (8 times the
PS2's largest texture) and 384 MB in memory (a DDS file as it is, mipmaps included; a PNG, or a
DDS the GPU cannot sample (OpenGL ES without S3TC / BPTC), decoded to RGBA); a larger one, a DDS declaring more mipmap levels than its size has or one whose first level does
not fit the file is skipped (`cannot load ...` in the log); of a mipmap chain only the levels the file holds are used. This is read from the file's size and
header before the file is: a loader thread starts a file only when its memory fits, with the files
read but not uploaded yet and those the other threads are reading, in 128 MB (a larger file is
read alone). One log line sums it up 2 s after lookups and loads stop
(ahead: the loaded files that came from the rooms' lists and the census, the census's whose originals it was asked for; read and check times on either thread, upload on the render thread):

```
hd textures: 456 hits (8 rejected, 1 font kept), 0 misses; 844 loaded (792 ahead, 792 of them from the census, its originals asked for 786), 1021 MB kept (read 1197 ms, checks 911 ms, upload 310 ms, keys 6 ms)
```

Test aids: `RECVX_TRACE_HD=1` logs every lookup (`hit`/`miss` with its PCSX2 name and tags) and
every check; `RECVX_HD_DUMP=dir` writes each looked-up original as PNG under its PCSX2 name.

## Census

The game's own textures are TIM2 pictures in the room files' texture tables (the room model, the
enemies, objects, items and effects of the room), uploaded the same way every time
(`bhSetMemPvpTexture`: `Ps2CheckTextureAlpha` on the palette, `Set_GsTex`, `Clut_Load_Func`). So the
key of each picture follows from the file (`pc/src/gs/hdcensus.c`): its texels in GS memory blocks
(how texels lie in a block depends only on their place in it, not on TBP or TBW) and its palette as
the CLUT buffer gets it (the 16-wide CT32 image read back in CSM1 order, the alpha conversions). A
test checks it against `make_key` after the game's upload into the GS memory model, for every size
and palette case (`ctest hdcensus`). On the disc, 6004 of the 6070 room keys are files of a large
pack; in play 82-95 % of the replacements a room looked up were in its census, 2-7 % in the global
part, 2-8 % in another room's (enemies brought in, shared models); the rest (2-12 %) are mostly
pictures of the shared palette banks, which take their palette from the effects as they run, and
menu pages.

- **When**: only with a pack, on a thread of its own at low priority, once the disc is open: every
  room file of the set the game loads (the disc's, the mods folder's over them, BioRand's pack over
  those while BioRand is chosen; `teleport.c`) is read and expanded once, and the global files
  `SYSTEM.AFS` (player models, weapons; its entries as the mods folder or BioRand's pack serve them)
  and `SYSEFF.ALD` (effects). On a desktop (9800X3D) that took 2.7 s and 2.5 s of CPU (16169
  pictures of 205 room files, 415 global ones; 575 MB read), and it keeps 1.6 MB; the title and the
  game do not wait for it (the longest gap between images meanwhile: 17 ms). The result goes to
  `<save>/hd_census.bin` (`hd_census_br.bin` with BioRand's pack), keyed by the room files (the
  disc's places and lengths, the mods and BioRand files' names, sizes and times), the global files
  and the census version: the next start reads it instead (4 ms), a room file added to the mods
  folder makes a new one. Another BioRand pack or choice makes a new one in the background. The
  census does not depend on the pack: its keys are matched with the pack's index as they are used,
  so another pack needs no new census.
- **Loading ahead**: when the game changes rooms (as the door or the fade to black starts) the room's
  list goes to the loader threads first, then the room model's files of its census, both held for
  under the black frames (above), then its enemies', objects', items' and effects' files, loaded in
  the background within the upload budget. An enemy or a cast model the game brings in from another
  room file (the randomizer, extra enemies, the F2 spawner: `spawn_glue.c spawn_at`; cast swaps and
  "You appear as": `actor_glue.c`) has its files loaded as it is decided. The global files'
  replacements are loaded once, when the census is there (at the title, with the room the game is
  in: the title's room 0/0 is a new game's first room), and a player model's or weapon's again
  whenever the game reads its `SYSTEM.AFS` entry (`adx.c`: one dropped from the budget meanwhile
  comes back). With OpenGL ES (512 MB budget) only the room model's are loaded ahead. All of it
  stays within the memory budget (above): the least recently used go first.
- **Checks**: a file never checked (`hd_textures.txt`) needs the original's texels for the content
  check. For a file loaded ahead the census thread reads them from the room or global file and the
  file starts as they come; one checked before starts at once.
- **Not covered**: pictures of the shared palette banks, textures the game builds (render targets,
  movies), menu pages not in those files, a language's own font and menu pages (its files are not
  read by the census): these load when drawn and join the rooms' lists as before. An enemy spawned
  in view (F2) shows its originals for the one or two frames its files take, as before.

First visits with a fresh save (no checks, no rooms' lists; the pack's files not in the page cache;
x86_64, 60 Hz; the same on the 4090 and the 2-CU AMD iGPU), textures shown as their original in a
visible frame (counted once per room visit) and visible frames showing any, without and with the
census:

| | without | with |
|---|---|---|
| 14-room tour, 4090 / AMD iGPU | 62 / 62 textures, 27 / 28 frames | 3 / 3, 3 / 3 |
| ... with randomized and extra enemies (15 from other room files) | 78, 33 | 4, 4 |
| ... i686 | 62, 31 | 3, 3 |
| ... OpenGL ES (room models only) | 62, 29 | 29, 18 |
| scene sweep (61 cutscenes and events, played to their end), 4090 | 993, 295 | 99, 86 |
| scene sweep (46 scenes), AMD iGPU | 624, 241 | 56, 50 |
| scripted play in 7 rooms (walk, status screen, map, files, 2 enemies spawned, shooting) | 533, 163 | 112, 57 |

What is left is mostly the shared palette banks' pictures (in the sweeps 68-77 % of it; all of it
in the tour), in the scripted play the enemies spawned in view (the frame they appear in), and some
menu pages. In the tour the black screen before a
room got shorter (mean 458 to 435 ms, the longest 534 to 459 ms: little is left to wait for under
it) and the start room (no black frame before it) no longer stalls (the longest gap between images
107-118 ms to 28-38 ms). The cost: more files read and checked by the loader threads (the tour: 844
instead of 415, as a room's census holds more than one visit draws), uploads within the budget (the
most in a visible frame 4.3 ms; the tour's uploads 310-359 instead of 178-194 ms in all), the census
thread's 2.5 s of CPU once. Pictures once loaded are the same (a second run of the tour: 192 of 192
frames identical).

## Limitations

- Packs usually have no mipmaps (PCSX2 draws them the same way): 2048/4096 replacements on
  distant surfaces shimmer.
- The content check is a threshold: a replacement that changes a few small letters in a big
  texture can pass, a heavily repainted one fail.
- Menus and other 2D: with `hd_textures_ui` (on by default) redesigned menus are used; the
  textures the port cuts its own menu entries from keep the original (`NTEX_KEEP`). A layout
  that moves things the game draws at fixed coordinates can still look off; turn the option
  off to keep the original menus.
- Without a pack nothing changes (frame-identical, `pc/tools/layout_check.sh`).
