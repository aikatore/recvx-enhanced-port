# Importing from Resident Evil: The Umbrella Chronicles

Nothing from any disc is in the repository: the importer reads the user's own disc image in place and writes what it
extracts to the user's mods folder (`mods/import/umbrella/`, or `import_dir`), as the Outbreak import does
([IMPORT_OUTBREAK.md](IMPORT_OUTBREAK.md): the `.cvxm` format, the registry, the F9 window and the IMPORT screen are
shared).

Goal: the playable characters of *Resident Evil: The Umbrella Chronicles* (Wii, US, RBUE08) as looks ("Character
Model") and cutscene cast models, moving with Claire's / Chris's motions, blinking and talking.

## PROGRESS

| Stage | State |
|---|---|
| 1. Format research | done (phase 1, outside the repository: a Python reference extractor of all 152 character models) |
| 2. Converter (C, `pc/src/import/rvz.c`, `uc.c`) | done for the 16 player models: PCR1, PCR2, PJL1..3, PRB1, PRC1, PKS1, PBI1, PCA1, PAD1, PAD2, PHK1, PWS1..3 |
| 3. Faces | the blink (the game's own morph), a jaw made for the mouth; the monsters' own jaws, the Tyrant ETY0's lids |
| 4. Monsters and others (phase 3) | done: 35 zombies (EZ00..EZ21, EZ26..EZ38), Hunter EHT1, Licker ELK1, Nemesis ENS1, Tyrants ETY0, ETY5..7, Lisa Trevor ELT1, Eliminator EEL0, Ivy EIV1, an office worker OSIT1: "Monsters and Others" |
| 5. Skeleton review (phase 3) | done: the limbs posed to Code: Veronica's rest pose, the gun-grip hands, coat tails and skirts on the thighs, repeating textures cut into tiles |
| 6. Mouths (phase 4) | done: the lips part when the made jaw turns (the lower lip on the jaw, the upper on the head, by the slit between them), a dark mouth inside behind them, Kenneth talks too. **Import again**: files from before keep the old jaw (the chin moves, the lips stay closed) |
| 7. Voice lines | done: the 940 played lines and 75 grunts as ADX for "Randomize Voice Lines", speakers guessed (`uc_voice.c`; "Voice lines" below) |

Headless: `RECVX_MODS=<out> RECVX_IMPORT=umbrella RECVX_IMPORT_ISO=<image>.rvz build/pc/recvx --save-dir <tmp>`
(exit status 0 = no failures; the players only, about 8 seconds; `RECVX_IMPORT_WHAT=5` with the monsters and others, 62
models in 13 seconds). `RECVX_IMPORT_MESHES=1` also writes per model
`<KEY>.meshes.txt` (each object of the model: kept, left out and why; the textures by slot).

## Disc format

**RVZ** (Dolphin's compressed Wii image; `rvz.c`): a header (0x48 bytes), a second header (compression 5 = zstd or 0,
the chunk size: 128 KiB on this disc, the disc header's first 0x80 bytes with the id `RBUE08`, where the partition,
raw-data and group tables are), the raw-data and group tables (zstd-compressed), the groups. The partitions are stored
decrypted, without their hashes: a partition group holds chunk / 0x8000 sectors of 0x7C00 bytes, after a list of hash
exceptions (u16 count, 22 bytes each) that is skipped; a group may be packed (runs of data and of junk: the disc's
padding, given by a seed; read as zeros, no file lies in it). Of the two partitions (update, game) the game's: its
file system table at 0x424 / 0x428 of its data (offsets and sizes / 4). A plain Wii ISO is encrypted (AES with the
common key) and is not supported; other discs are refused by their id ("Use a US Resident Evil: The Umbrella Chronicles
disc image (RBUE08)."). zstd's decompressor (BSD) is built from its official sources (FetchContent, `zstd_dec`).

`Data/chara/<KEY>.arc` is a **U8** archive (magic `55AA382D`; 12-byte nodes): `<KEY>.brres`, `collision.col`,
`expression.exp` (a small RPN script for helper bones: `62 63 2.0 radv` turns bone 62 by half of bone 63's rotation).

**BRRES** (Nintendo NW4R; `uc.c`, our own reading of the layouts the Wii modding community documents): resource
dictionaries of 16-byte entries; `3DModels(NW4R)` holds one **MDL0** (version 9; PKS1's 8): 11 sections (definitions,
bones, positions, normals, colours, UVs, materials, shaders, objects, texture links, palette links).

* Bones (0xD0 bytes): index +0x0C, parent +0x5C (an offset from the bone), the world rest matrix 3x4 +0x70. A T-pose
  facing +z, the character's left at +x, 1 unit = 10 cm: the game's scale (Chris's pelvis 11.4, Claire's 11).
* Definitions (bytecode): 3 envelopes (matrix id, n, then n x (matrix id, f32 weight)), 4 draw calls (material,
  object, visibility bone), 2/5/6 the node tree. The matrix-id table (info + 0x24): bone index, -1 an envelope.
* Objects: the vertex descriptor (+0x0C, +0x10), the display list (+0x24 + offset at +0x2C, size +0x28), the array ids
  (+0x48: position, normal, colour 0/1, UV 0..7). The display list: 0x20 loads a matrix into a slot (address / 12),
  each vertex's matrix byte / 3 picks it; primitives 0x90 triangles, 0x98 strips, 0xA0 fans, 0x80 quads. A vertex on
  one bone is stored in that bone's frame, one on an envelope in model space (up to 4 weights).
* Materials, through the texture links: per layer the texture's name and the wrap modes (+0x18 / +0x1C: 0 clamp,
  1 repeat, 2 mirror).
* **TEX0**: GX textures (level 0 read): CMPR (DXT1 in 8x8 tiles, with its 3-colour + transparent mode: 1-bit alpha),
  IA8, RGB5A3, RGB565, I8, RGBA8, IA4, I4. No palettes on this disc.
* The blink (`AnmShp` "mepati", 4 frames 0 -> 1 -> 0): a second position array per face mesh that no object uses, the
  eyes closed. Paired with the array of the same length, the same material suffix first (as the reference extractor;
  the SHP0's vertex sets would name the pair for sure).

## Conversion (`uc.c`)

Both Wii games go through `uc_convert_all` with a table of their own (`import.h UcGame`: the characters, the Gindex base, The
Darkside Chronicles' blink bone and held weapons: [IMPORT_DARKSIDE.md](IMPORT_DARKSIDE.md)); UC's files are as before. Per
model, in this order:

1. **The meshes of the body**: every object with a draw call and a textured material. Left out: materials without
   layers (environment shells), the hands' half-open poses (`hand_l2`, `hand_r2`; the relaxed `hand_?0` and the gun grip
   `hand_?1` are both kept, see "Hand poses"), the knife and Samurai Edge of the model's weapon set (by their visibility
   bone), **weapons held in a hand**: an object wholly on one wrist, past it and flat (under 0.6 high): Ada's and Carlos's
   pistols, HUNK's gun, Billy's and Wesker's (2003) guns, Jill's stun gun, and **loose parts far out of the body**
   (objects or visibility bones named `Tongue`, `syo_`, `cube1`, `it_root` reaching 5 units past the joints' box: the
   Licker's tongue stretched 2.5 m forward, Lisa Trevor's chains, Nemesis's rocket launcher; by name, since the Tyrant
   ETY0's claw and Ivy's leaves reach as far and are the body). The colour map of a material: the first layer whose name
   is not an environment, sphere, specular, light or indirect (`_ind`) map (a name rule, as the reference extractor).
2. **Textures**: GX decoded to RGBA, resized to powers of two where needed (PKS1's 550x312 -> 512x256), then 8-bit
   indexed with a 32-bit CLUT (median cut to 256 colours, refined three times, alpha weighed double; the CLUT in CSM1
   order and the PS2's alpha range): the `.cvxm`'s texture path unchanged. 6..15 textures, 0.24..0.66 MB per model. What
   the game reads must fit the model buffer (1.5 MB): above 1 MB of texels the largest texture is halved until they fit
   (Nemesis: six of 512x512; the glTF keeps them whole).
3. **The glTF** of the whole model (`<KEY>.glb`: every bone, the source weights; scale 0.1 to metres) and the textures
   as PNG.
4. **Repeating textures** (`cut_tiles`): the monsters repeat (and mirror) textures, one strip of a zombie's coat over u
   -18..+9; the game clamps. A strip inside one tile per repeating axis moves into it (mirrored for an odd tile of a
   mirroring axis); one over several is cut: each triangle clipped at the tile edges (Sutherland-Hodgman), each piece
   in one tile, the new vertices' position, normal, weights and blink offset interpolated. Never clamped: no smeared
   edge texels, no texture stretched across a seam. Clamped textures with UVs outside 0..1 (the zombies EZ06, EZ13,
   EZ18, EZ20, EZ33, Nemesis's belt, the T-103's zipper) take Outbreak's round-9 rule in the writer: a strip mostly
   outside moves by whole tiles into the tile holding most of it (EZ33's shirt at v 1..2), the overhang clamped as the Wii
   shows it.
5. **The skeleton** (`reduce`): 20 roles (root, pelvis, spine, chest, neck, head, both arms clavicle / shoulder /
   elbow / wrist, both legs hip / knee / ankle) + the face (jaw, lids), from the family's bone names ("a|b": either; a
   name also matches with `0` or `_root_<n>` after it):

   | family | models | root | pelvis | spine..head | arms (right) | legs (right) | face |
   |---|---|---|---|---|---|---|---|
   | A `_00.._23` | Chris, Jill, Rebecca, Richard, Kenneth; zombies, Lisa, Ivy | N_ALL | _00 (+ hips _15) | _01.._04 | _05 _07 _08 _09 | _16 _17 _18 (+ toe _19) | jaw _24 (on the head) |
   | B `_NN_Sxx` | Ada, Carlos, HUNK, Wesker | N_ALL | _00 (+ hips _17) | _01.._04 | _05_S _07_S _08_S _10_S | _18_S _19_S _20_S | |
   | H numbered | Hunter | N_ALL | _00 (+ hips _21) | _01.._04 | _07 _09 _10 _11 | _22 _23 _24 | jaw _05 |
   | C1 Japanese | Billy; Tyrant ETY0 | trans / N_ALL | kosi | hara/kara mune kubi atama | kata jowan/jyowan kawan/hiji te | momo sune/hiza asikub/asi | jaw ago, lids mabu_l / mabu_r |
   | C1E | Eliminator | trans | hara | koshi mune kubi kao | kata jouwan kawan tekubi | momo sune asikubi | jaw ago |
   | C2 `L_` / `R_` | Licker, Nemesis, T-103 ETY5..7, office worker | locator2 | koshi | hara mune kubi kao | R_sako R_kata R_hiji R_te | R_momo R_hiza R_ashi | jaw ago / kuchi |

   A family is taken only if its bones hang from each other as the roles do (the forearm from the upper arm, the arm
   from the chest, the leg from the pelvis, the head from the neck): the Hunter's `_05` is its jaw, not a clavicle,
   so family A does not fit it, and the Eliminator's legs hang from `hara`. A face bone must hang from the head
   (the players' `_24` is a knee helper or Jill's chest: no jaw).
   Every other bone's weight goes to its nearest kept ancestor (toes to the ankle, fingers to the wrist, the hips'
   pivot, packs to the pelvis, Jill's skirt flaps and shoulder pads to the thigh / clavicle they hang from, family B's
   forearm twist `_09_S15` to the elbow); a bone hung from the root beside the body (the Licker's tongue chain) to the
   nearest joint. Except **driven bones**, split by how far they turn: an `.exp` `a b r radv` bone by 1/r to b's role
   and the rest to its parent's (the upper-arm twists `_06`/`_11`: half), family B's `_NN_D<a>_<b>_<pct>` bones by pct
   between bones a and b, C1's `kenko` half to the clavicle and half to the shoulder. **Coat tails and skirts** (bones
   below the pelvis that are not the legs: Wesker's 12 coat tails in PWS2, the office worker's skirt): a vertex's
   share on them goes to the thigh on its side as far as it hangs down (none at the hips, 0.6 from the knees down,
   between the legs half on each; Outbreak's `flaps_to_thighs`, softened). Weights are summed per role (never
   duplicated), the 4 largest kept, normalised. Right and left by x (the character's right at -x). Family B's
   clavicles start 0.11 from the chest's middle: moved to 0.2 (the rig takes a sideways child of the chest for an arm
   only from 0.15). Scale 1:1, turned 180 degrees about y (the writer, as Outbreak's).
6. **The rest pose** (`repose`): an imported model takes the player's world rotations unchanged (`actor_glue.c
   retarget`: it is skinned to its own rest pose), so a limb that lies otherwise than the game's at rest lies otherwise
   in every pose. UC's limbs are straight (arms level, legs plumb); Code: Veronica's player skeleton (Claire's offsets,
   which also drive the hidden copy that moves a man) has its upper arms 4 degrees down, its thighs 4 degrees in and 5
   back, its shins 6 back. Measured in game on the pose dumps (`RECVX_IMPORT_POSE`, Chris and Jill): every limb 4..6.5
   degrees off the player's, the feet 0.5 wider apart and 0.8 ahead. So the mesh is posed: upper arm, forearm and hand,
   thigh and shin turned onto the game's bone directions (the shortest turn: no twist), the feet moved along without
   turning (flat as before), by the vertices' weights (linear blend). After: every limb within 0.1 degrees, the ankles
   within 0.07. The spine keeps its own curve (the mesh is upright in both; only the joints' places differ). Monsters
   whose arms are not level at rest come out in the same pose.
7. **The jaw** (`make_jaw`; the players have none): a new node under the head, its pivot below the ears (0.75 of the
   way from the chin up to the eyes: the eyes from the blink morph, else half way up the head; the head bone's depth),
   on the face's meshes (a texture named `face` or `lip`, a material `*_lip` (Rebecca's lips on her jacket's texture)
   or `M_head` (Kenneth: no face texture, no blink), or a mesh of the blink). Of each vertex the head's share moves
   to it by how much it belongs to the lower jaw:
   * **The mouth's slit.** UC's mouths are open in the mesh: the lips' inner edges are a boundary loop, 0.01..0.5 mm
     apart on the closed mouths (on Rebecca's and Jill's lip meshes, on the face mesh of the others). The face's
     meshes welded by position (0.05 mm: Rebecca's and Jill's lips join the face there), the slit is the widest
     boundary loop 0.2..1 wide, at most a fifth as high, centred, in front of the head's pivot, between the chin and
     the eyes. It is walked edge by edge: Chris's and Wesker's pinch near the corners (a vertex on four boundary
     edges), where the walk keeps its direction and goes round the corner's little loop. Its two arcs between the
     corners (the left- and rightmost vertex) are the lips' edges.
   * **Upper or lower lip**: the arc a vertex reaches first over the mesh (breadth first from both arcs, not within
     the outer tenth of the width: Wesker's lips join beyond the slit's end); the lips' inner faces curl past each
     other (Carlos's lower edge lies above his upper one), so height alone cannot tell them. The upper lip is the side
     whose vertices lie higher (Ada's arcs are 0.1 mm apart). Lower lip, chin: 1; upper lip, nose: 0; a corner 0.5;
     beside the corners by height, the softer the farther out (cheeks); what lies behind the slit, not joined to
     the lips (teeth, a backing) 0; towards the ears down to 0 at the head's pivot (except near the mouth).
   * **Billy's lips are closed** (they share their line: no slit; the loop found is his teeth's): his line is in a
     table (`closed_mouths`, measured on the disc's model: its height and half width). Near it a vertex goes by the
     way it faces (the upper lip's inner face looks down, the lower's up: they lie 0.02 mm apart), what lies behind,
     not joined to the face's front, stays.
   * **The mouth's inside**: the lips' edges are the boundary already (no vertex shared), so the slit opens as the
     lower lip turns. Behind it a pocket: a ring of copies of the slit's vertices and one 0.2 L back (L: chin to eyes;
     pulled in to 0.8 of the width), quads between them and a fan closing the back, on a texture of its own (16x16
     dark red; the model's 7..16th); each with its lip's share (upper on the head, lower on the jaw, the corners and
     the back's middle half), so the walls follow the lips and the back opens with them. The teeth (Chris's, Rebecca's,
     Wesker's box, Billy's) stay on the head in front of it. A flat backing behind the lips off the face (Jill's quad,
     grey on PJL2's texture) is left out: the pocket takes its place. 17..61 vertices more (PCR2: 12226 of 12288).
   No slit (none of the 15): chin and lower lip below the mouth's line (a third of the way up), the lips stretch. The
   jaw turns half the game's angle (`.cvxm` header `jaw gain`): at the opening's loudest lines (10 degrees) the lips
   part by about 1 cm, Claire's own a little less; Talking Mouths / the double's lip sync and the player's voice as for
   Outbreak. PHK1 (a mask) gets none. **A jaw bone of the model's own** (the zombies' `_24`, the Hunter's `_05`, `ago` of the
   Licker, Nemesis, the Tyrants, the Eliminator; the office worker's mouth `kuchi`) becomes the jaw with what hangs from
   it, turned by half the game's angle (gain 0.5: the Licker gaped through every line at the full angle). **Lid bones** (the Tyrant ETY0's `mabu_l` / `mabu_r`) become the lids
   (`IMP_FACE_LID_L` / `_R`): they slide down by 2.5 times the height of what is on them (a thin flap; at most 0.29).
8. **Welding** (`imp_weld`): the display lists give a vertex per triangle corner (12000..24000); vertices of the
   same position, normal, weights and blink offset are merged, the UVs move into the strips (CsUvh has a UV per strip
   index): 5100..11200 vertices.
9. **The fit** (`uc_fit`, `fits[]`): the arms moved in by 0.8 of the difference to Claire's width-to-height
   proportion (Chris: 0.15 units), not lowered (UC's shoulders sit at the game's height: Chris 0.52 below the neck,
   CVX's Chris 0.56).
10. **The `.cvxm`** (`imp_write_cvxm`, version 5, 6 with hand poses): **UVs**: every strip in one tile (`cut_tiles`, or
   moved by whole tiles into the one holding most of it: the round-9 rule). **See-through** strips (hair, lashes: texels under 255 alpha) are drawn last, blended. **The blink** as a morph
   block: per moving vertex its offset with the eyes closed (56..271 vertices). **Strips**: a triangle list (0x90) or a
   fan or quads give one 3-corner strip per triangle; the zombie EZ00's whole body is lists: 5631 strips of one
   triangle, each one draw and one Smoother Motion group per zombie (four of them: 19 fps). The writer joins the single
   triangles of each texture and pass into strips through the edges they share (`impmodel.c join_tris`): a corner is
   the chunk's (vertex, u, v) as written, so a joined strip draws the same corners, each triangle keeps its turn (a
   strip's odd triangles are flipped), at most 64 corners (`pc_native_strip` draws no more); the see-through strips
   keep their order (they show through each other), the opaque ones are taken greedily (the fewest free sides first).
   EZ00: 5631 -> 1560 strips (3.6 triangles a strip, as EZ01's 4.0); the other 61 models lose 1..76 strips. The same
   triangles: in the game EZ00's zombies differ from the old file's in ~30 edge pixels an image by at most 32 levels
   (where two triangles meet: the corners come in another order), none further. **Import again** for it: the manifest
   says `# recvx import manifest 2`; an Umbrella Chronicles import of version 1 shows "An older import: import again."
   on its IMPORT page and logs it (now by its `version.txt`: docs/ARCHITECTURE.md "Import versions", `import.c import_old`).
   **See-through strips joined** (manifest 3, `ImpModel.join_see`, `impmodel.c see_pack`; Umbrella Chronicles only,
   Outbreak's files stay byte for byte): the game draws each see-through strip through its CPU path (`njCnkCsUvh` ->
   `vu1DrawTriangleStripTransDouble`: per vertex VU0 `CALC_COLOR`, per strip an ordering-table entry, a CLUT load and two
   GL draws for the two-pass alpha test). Carlos's hair and lashes were 1014 such strips (~2100 draws an image), Jill's
   (2003) 425. Now per texture: the single triangles joined in any order (as the opaque ones), then strips of at most 60
   corners (one ordering-table entry each; longer ones the game splits) through degenerate triangles (both sides are drawn:
   the turn does not matter): each takes the first strip left, then one beginning or ending where the last ended (the same
   lock) or else the nearest; inside it the strips nearest the texture's centre first (layers inside out). The whole model is
   one skinned mesh on the pelvis (`actor_glue.c` skins every vertex), the material is the same for all: the texture is the
   only key. Carlos 1014 -> 132 strips, Jill 425 -> 66, Chris (2003) 53 -> 9, the zombie EZ00 485 -> 30; the strips' corners
   (VU0 work): Carlos 5812 -> 7358, Jill 3111 -> 3803, EZ00 1871 -> 1701. Draws an image (layout_check's 0/6 walk, third
   person): Carlos ~1100 -> ~300, Jill ~560 -> ~190. Looks: the old per-strip depth sort becomes one per joined strip, so
   overlapping translucent strand edges blend in another order in places: close-ups differ by at most 13 levels of 255
   (mostly 1..5) on the hair, Jill's large back cards most. Measured over 24 close-ups (Jill, Carlos, Ada, 8 views) the
   chosen order differs least from the old look (sum of differences 1.39 M; the source order 2.41 M). Strips that could be
   drawn opaque: an exact test of the texels the triangles filter from found 2 of Carlos's 1014 (Jill 5, EZ00 4): not done.
   **Hair drawn from the front only** (manifest 4, `ImpStrip.front`; Umbrella and Darkside Chronicles, Outbreak's files stay
   byte for byte): the Wii draws its translucent materials (hair, lashes) with back faces culled (MDL0 material +0x18, GX
   cull mode 2); everything was drawn from both sides, and the hair's inner layer (cards facing into the head, their normals
   too: Leon 165 of his 1006 hair triangles) showed through and over the outer one from outside, lit as seen from inside:
   dark blocks in the lit hair that flip to bright ones when the light changes (a muzzle flash). A strip of such a material
   (`uc.c`: `mat->xlu && mat->cull == 2`; opaque materials stay two-sided: cloth open to the game's low cameras, a collar
   seen from below) goes into strip chunks of its own with the flag bit 0x80 (unused by the PS2's `njCnkCsUvh`); the
   writer keeps every triangle's turn for them (`see_pack` repeats a strip's first corner once more where it would start on
   the wrong one; `cut_tiles` takes a strip's odd triangles flipped). In the game `njCnkCsUvh` sets `pc_front_only` for such a
   chunk of an imported model (`actor_glue.c actor_import_mem`: its chunks lie in a loaded `.cvxm`; -1 where the matrix
   mirrors, MdlPut.c's mirror pass); `native_glue.c` skips the triangles facing away (the determinant of the homogeneous
   screen positions x, y, w, the strip's odd ones turned): the native strips (`pc_native_strip`) and the CPU strips
   (`ps2_Vu1Strip.c PC_ADDPRIM3DEX*` -> `pc_front_cull`, their skip mark), so the emulated renderer (`RECVX_NATIVE3D=0`)
   culls the see-through strips too (not its opaque ones: those are the VU1 microprograms'). Leon close-ups (6 costumes,
   4 views): 0.8..2.9 % of the pixels change, at most 32 levels of 255; Carlos (his hair's materials are two-sided on the
   Wii) and Ada (2003) do not change. From behind and above, thin gaps between the outer cards show what lies behind at
   Leon's crown (at most 19 levels), where the inner cards filled them before.

### `.cvxm` version 5 and the vertex limit

* Header 44: morph block offset, 48: entries (u32 vertex, float d[3]; by vertex), 52: jaw gain (0 = 1). Versions
  1..4 load as before (`pc_cvxm_check`; Outbreak's files differ from version 4 only in the version byte).
* `actor_glue.c`: `imp_face` keeps its lid value (the player blink, or the record's eyelids for the double and the
  cast: muscles 8/9) in `d->shut`; `imp_skin` adds `shut` x the offset to each morph vertex's bind position before
  skinning. The jaw angle times the file's gain.
* **Vertices**: the vertex work buffer (`njInit3D`, 64 bytes an entry) holds 12288 entries now (`pc_prelude.h
  PC_VERTEX_ENTRIES`, decomp `main.c`; was 8192): Carlos 9706, Jill (2003) 10795, Chris (2003) 11141. Above 8189 a
  vertex chunk's size word cannot hold its size: it is written as 0xFFFF (`njCnkCvVnPs2` reads the count). 16384 would
  push the image's bss past 0x40000000 (the address window). The game's own models stay below 8192.
* Memory: what the game reads is 0.55..0.9 MB a model (`KEEP_SIZE` 1.5 MB; the cast's 3 MB fit three).

### Hand poses (`.cvxm` version 6)

UC's hands come in three poses, each a mesh of its own shown by a visibility bone: `hand_r0` / `hand_l0` relaxed,
`hand_?1` the gun grip, `hand_?2` half open. The relaxed and the gun-grip hands are both kept; header 56 points to a byte
per vertex (`IMP_HAND_R_OPEN`, `_R_GRIP`, `_L_OPEN`, `_L_GRIP`, 0 the rest; `imp_weld` keeps the poses apart at the wrist's
seam). A side with only one of them (Kenneth's hands have no visibility bones) gets no poses. `actor_glue.c`: the right
hand grips while the player (or the partner) holds a weapon (`wpnr_no` > 0: the gun in the hand at all times, aimed or
not), the left one too while the model's wrists are under 2.5 apart (a long gun's fore-end, a two-handed aim); the
cutscene double and the cast keep their hands open. The pose not shown is shrunk to its wrist in `imp_skin`.
`RECVX_IMPORT_GRIP=0/1/3` holds them (test aid). Files with poses are version 6 (older builds refuse them: both hands
would show); files without them stay version 5, Outbreak's byte for byte.

## The source in the menus

`import_sources[]` "umbrella" (`IMPORT_UMBRELLA`, at the end: the hide bits): `offered` = playable characters and the
second group, here "Monsters and Others" (`IMPORT_GROUP_NPCS`; `uc_group`: `P*` players, `E*`/`O*` the others; the IMPORT
screen's row and its help say so for this source, heading "Umbrella Chronicles Monsters and Others"),
`ext` = `rvz` (the file dialogs' filter, F9 and the IMPORT screen's), its group headings ("Umbrella Chronicles
Characters"). IMPORT > CHARACTERS lists it in the new and the legacy screen (Playable Characters, Monsters and Others, Voice Lines, Disc Image, START
IMPORT, DELETE, Show in Model Lists); F9 has its section ("Other Characters"). Names: Chris Redfield (S.T.A.R.S. / Umbrella's End), Jill
Valentine (S.T.A.R.S. / Raccoon City / Umbrella's End), Rebecca Chambers, Richard Aiken, Kenneth J. Sullivan, Billy
Coen, Carlos Oliveira, Ada Wong (Costume 1 / 2), HUNK, Albert Wesker (S.T.A.R.S. / Umbrella's End / S.T.A.R.S.,
Wounded); women move with Claire's motions. The others: Zombie (1..35, the file order), Hunter, Licker, Nemesis, Tyrant
(T-002 / T-103, 2, 3), Lisa Trevor, Eliminator, Ivy, Office Worker; Lisa and the office worker move with Claire's
motions, the others with a man's.

How they are used: only while the game is checked (its check box in the look picker and the "Custom" lists, GAME
SETUP > CHARACTERS > Umbrella Chronicles, or "Show in Model Lists" here; unchecked at first: [ACTORS.md](ACTORS.md)
"Imported games"). Then, as every import, "Character Model" (the player's look, the partner's), the cutscene cast's
"Any Model" / "Custom" pools (`cast_pool`), and so the cutscene monsters while "Cutscene Monsters" is "Like Story
Characters" (`cast_model`: with "Enemy Models" the same as the cast, the creatures pick from the cast's pool). With the
voice lines imported, the playable characters with lines (Jill, Rebecca, Billy, Carlos, Richard, Ada, Wesker, Chris,
HUNK; not Kenneth) are also in **Swapped** (the story characters swap among characters, `cast.c story_import`), so Steve
or Alfred can be drawn as UC Jill and say her lines below; Wesker is never swapped to UC Wesker (he counts as Wesker).
The monsters and others stay in "Any Model" / "Custom". The enemies' own list (cutscene monsters "Any Monster" /
"Custom") takes no imports at all (`cast.c imps`), as for Outbreak.

## Voice lines

`uc_voice.c`: the IMPORT screen's row "Voice Lines" (Umbrella Chronicles only, on by default; `IMPORT_VOICES`, headless
`RECVX_IMPORT_WHAT=17` with the players) writes the game's voice lines next to the models, for "Randomize Voice Lines":
what an imported model says when the cast shows a speaker as it. Nothing of them is in the repository; the speakers are
guesses that the user checks in the local voice tool (`voice_curation.json` -> `pc/tools/voice_curation.py` ->
`voice_curation.inc`, ids and flags only).

**From the disc.** The lines are the stream sounds named `VO_...` of `Data/sound/biosound.brsar` (the ones the game plays:
951, of them 940 on the disc; `VO_civwomzonbie` and ten others name files that are not there; the other 177 `VO_` files
are unused retakes and are skipped), each `Data/sound/stream/<name>.brstm`: DSP-ADPCM, mono, 32 kHz (24 at 48 kHz). The
grunts: the RWSD of the brsar's groups `CV1_Gr` .. `CV9_Gr` (9..11 waves each; `CV7_Gr` is `CV6_Gr` again and skipped):
1 Rebecca, 2 Billy, 3 Chris, 4 Jill, 5 Carlos, 6 Wesker, 8 Ada, 9 HUNK (main.dol's table). The cutscenes' `EV_` / `AC_` / `RT_`
streams are stereo mixes with music and are not used. The subtitles: `Data/message/mes_us.txtres` (`TRES`: a count at 8,
the table's offset at 12, records of 20 bytes: id, key, line count, the first line; the lines follow one another, NUL
ended). The scripts (`Data/script/sXXcY.arc`, Lua 5.0) only call `_Jimaku("VO_...")`: no speaker, not read.

**Converted.** DSP-ADPCM decoded (8-byte frames: a header byte of coefficient pair and scale, 14 nibbles), the first
channel; one gain per file to Code: Veronica's loudness, -20 dBFS RMS, lowered further where a peak would pass -1 dBFS (the
disc's lines are about 7 dB louder: median -13 dBFS, peaks at 0); written as standard CRI ADX at the file's own rate: a
0x24-byte header (`80 00 00 20`, encoding 3, 18-byte frames, 4 bits, 1 channel, rate, samples, cutoff 500, version 3, no
loop, `(c)CRI` at 0x1E), frames of a big-endian scale - 1 and 32 nibbles (as `audio.c` and every ADX decoder read them;
the scale per frame the best of four by the decoder's own error). About 28..34 dB SNR against the decoded original; 34 MB,
about 30 seconds with the players. A bank's wave (RWSD, `uc_rwsd_wave`): its WaveInfo's channel table holds the offsets of
the channels' infos (each: the data's offset, the ADPCM info's); until voices.txt 2 the table was read as the info itself,
so all 75 grunts decoded with coefficients from the WaveInfo's own bytes: noise uncorrelated with the voice (-28..-60 dB SNR
against the prototype's decode; HUNK, who has only grunts, said nothing else), now 22..38 dB.

**Files** in `<import dir>/umbrella/` (`mods/import/umbrella/`, or `import_dir`):

* `voice/<n>.adx`, n = 0.. in the order of voices.txt: the `VO_` lines by their id (byte order), then the grunts by bank
  and wave. The same disc gives the same numbers on every machine.
* `voices.txt`: a first line `# recvx Umbrella Chronicles voice lines 2: ...` (lines starting with `#` are comments; 1: the
  grunts static and `guess` lines in the game: an import before the import versions, which `import_old` asks to import again), then one line per file, fields
  separated by ` | `:
  `n | source id | speaker guess | confidence | ms | kind | scenario`, e.g. `190 | VO_1010013 | Jill | sure | 449 | line | 10`.
  * source id: `VO_...` as the brsar names it, or `CV<bank>_Gr_<wave>`.
  * speaker guess: Rebecca, Billy, Chris, Jill, Carlos, Wesker, Richard, Ada, HUNK, an extra's name (Sergei), or `-` none.
  * confidence: `sure` (the line names its speaker or calls the other one by name; the grunt banks), `pair` (the scenario
    has one speaker), `weak` (a suggestion for the voice tool, below; not used in the game until checked), `none` (nothing
    applies: the radio, the civilians, scenario 21's one sound). (`guess`, voices.txt 1 only: right next to a sure line.)
  * ms: the length. kind: `line`, `grunt` (no letters in its subtitle: a shout, a gasp; the banks), `radio` (VO_2311...,
    Raccoon City's radio and TV, the police's calls), `npc` (the civilians, `VO_civ...`).
  * scenario: the id's two digits after `VO_` (`10`), the bank (`CV3`), or `-`.
* `voices_text.txt`: `source id | subtitle` per line (the subtitle's lines joined by a space; `|`, tabs and line breaks
  as spaces; empty when it has none). The user's own disc's text, for the voice tool; never in the repository.

**The guess** (`uc_voice_guess`, rules only, no data): the scenario (`VO_<story><sub-scenario><chapter><0/1><nnn>`, chapter
0 the battle shouts) gives the speakers: 00 Rebecca / Billy, 01 Wesker, 10 Jill / Chris, 11 Rebecca / Richard, 12 Wesker,
20 Jill / Carlos, 21 none (HUNK speaks only in his grunt bank), 22 Ada, 23 Wesker / another (2311 radio), 30 Jill / Chris,
31 Wesker / Sergei. One speaker: `pair`. Two: a line that starts with the other's name, has ", <name>" or ends with it
(only punctuation after it), or names its speaker ("I'm Carlos", "Wesker here"): `sure`; both names in it: no cue. Every
other line or shout of a two-speaker scenario gets a `weak` suggestion, the first of these that applies: **the pitch** (`uc_voice_f0`: the median F0
of the decoded line, normalized autocorrelation per 32 ms at about 8 kHz, voiced frames only) nearer to one speaker's, each
speaker's the median of their sure and scenario lines on this disc; none when the two are under 20 % apart (Jill's and
Chris's sure lines are shouted calls, both about 360 Hz; Rebecca 334 / Billy 250 / Richard 222 / Carlos 154 / Wesker 87
Hz); **the turn** further along the numbered dialogue (from the nearest sure line by number: the other one an odd number
away, the same one an even; none when the two nearest disagree); **words** weaker than the calls: the other's name not as
a call ("Sorry Richard. I'm on it!"), a title (Colonel: Sergei, Captain: Wesker; the other says it), a word for a woman or a
man said to the other ("Watch your step, princess!": the man) or of the speaker ("Don't call me princess!": the woman);
else **the scenario's first speaker**. Left out on the 40 lines the names make sure, each rule alone: the turn one step
away (`guess`) 6 of 6 right, further away 9 of 23 (the banter is call and answer, not a strict alternation), the pitch 12
of 16 (37 lines, 19 right, without the 20 % rule), the first speaker 21 of 40; the words name the other on these lines, so
they say nothing there. The pitch before the turn: 26 of 40 combined (the turn first: 23). The turn one step away was used
in the game as `guess` until voices.txt 2: on the whole disc it was right on 6 of the user's 11 checked lines and 34 of the 49
others the voice tool's voice ID tells reliably (Jill: "Forest…", "This one's tougher than I expected." are Chris's, "I've
been using a gun since I was a kid," Carlos's), so it is a `weak` suggestion now. The import of the US disc: 1015 files, 115
sure (75 of them the banks), 78 by the scenario, 786 weak, 36 none; usable as below (weak not): Wesker 58, Ada 41, Jill 22,
Chris 17, Rebecca 15, Billy 12, HUNK 11, Carlos 10, Richard 7 (grunts counted; the checked lines come on top).

**In the game** (`host/voices.c`, `glue/cast_glue.c`, `audio/adx.c`; docs/ACTORS.md "Voice lines"):
`import_registry_load` reads voices.txt (`voice_import_load`). Its lines whose speaker is sure or from the scenario (not
`weak`; an older import's `guess` too), and of kind `line` or `grunt` (a grunt for a grunt), join the catalogue after the cast's as disc 3
(`VOICE_DISC_UC`, file n), unless the voice tool's table (`voice_curated(3, n)`) says otherwise: a checked speaker
(`VOICE_CONFIRMED`) whatever the guess, also for a line of confidence `weak` or `none`; "do not use" none. So until the lines are
checked, the guesses count: a wrong one says a line in the wrong voice now and then, which the check fixes. The voice
characters go past the cast's 7 (`cast.h VOICE_*`: Jill, Rebecca, Billy, Carlos, Richard, Ada, HUNK; ids kept for
Outbreak's eight survivors, off; then the imported pools of Chris and Wesker): `voice_model_chr` gives an imported
model's by its id (PJL Jill, PRB Rebecca, PBI Billy, PCA Carlos, PRC Richard, PAD Ada, PHK HUNK, grunts only; PCR / PWS
Chris's and Wesker's imported lines, never mixed with their own: without imported lines their own; a Chris record shown as
an imported Chris keeps its line; PKS and the monsters none). The lines play from partition 30, a folder partition
(`adx_folder_partition`: `<dir>/voice/<n>.adx`), so lengths, lips made from the sound, fades and the cut at the next
line work as for the disc's. The voice plan (`--voice-plan`, format 3) picks them like any other; its JSON is version 2
still, with disc 3 lines. voices.txt's hash is part of the catalogue's key (`voice_cat_hash`), `cast_import_id` (co-op:
both need the same imports, voices too) and so the plan's key; without imported voice lines every key and pick is as
before.

**The voice tool** (local, outside the repository) reads `voices.txt`, `voices_text.txt` and decodes `<n>.adx`; its
`voice_curation.json` (version 1) holds the checks of these lines in `"imported"`: `{"3:<n>": {disc: 3, vid: n, id: "<source
id>", speaker: <name or null>, speaker_name, confirmed, exclude, grunt, notes, group: null, next, guess, confidence, ms, kind,
scenario}}` (null speaker: not a playable voice; an entry whose n moved is matched by `id`; `next`: the source id of the next
part of lines said as one, the tool's merge, else null). `voice_curation.py [--voices <dir>/voices.txt] voice_curation.json`
(default `mods/import/umbrella/voices.txt`) writes them as rows `{ 3, n, character, flags, next }`, n from voices.txt by the id,
the character the speaker's index in the voice characters up to `VOICE_NAMED` (the cast's 7, then Jill .. HUNK, Kevin .. Cindy,
Leon .. Marvin), -1 none; an id the import does not have is skipped; a merged set's next part by its id, its later parts
`VOICE_PART` (played as one, as the disc's groups). The Darkside Chronicles' import works the same way with disc 4
([IMPORT_DARKSIDE.md](IMPORT_DARKSIDE.md) "Voice lines"); the reading of the sound archive is shared (`wii_voice_extract`).

## Monster sounds

With the voice lines (`wii_monster_sounds`, both Wii games, the same brsar) the import writes the monsters' own cries, for a
story character the cast shows as an imported monster (docs/ACTORS.md "Voice lines": in place of the game's monster like it,
`voices.c imp_monster`, which an import without them still uses).

**Which bank.** The monsters' sounds are named `EM<nn><class><n>` (`EM0541`), `nn` the sound group `EM<nn>_Gr` (Umbrella
Chronicles: one RWSD of wave sounds each) or the bank `EM<nn>` (Darkside: sequenced sounds of a bank; `EM73..`, `EM74..` are
bank `EM72`'s). A model's are the ones its motion data names: Umbrella Chronicles' `Data/chara/<seq>.arc` (main.dol's enemy
table gives each model its sequence file: `ETY6` `ety5s_seq`; the zombies `EZ0S_r<room>_seq`), Darkside's `<key>_SOUND.seq` in
the model's own arc (the Tyrant's `ETY1S1.arc`, the zombies' `EZ0S_SEQM.arc` and the women's `EZ0S_SEQW.arc`, which main.dol's
enemy table gives `EZD1`, `EZU1`, `EZU2`, `EZZ1`). The tables in `uc_voice.c` / `dsc_voice.c` (key prefix -> banks):

| Umbrella Chronicles | bank | evidence (sounds named) | Darkside | bank | evidence |
|---|---|---|---|---|---|
| `EZ..` zombies | EM01 | `EZ0S_r100_seq`: EM0111, 0121, 0135, 0143 | `EZ..`, `EFZ1`, `EMZ1` | EM01 | `EZ0S_SEQM`, main.dol: all rows `EM01_Gr` |
| `EHT1` Hunter | EM05 | `EHT1_seq`: EM0522..0551 | `EZD1`, `EZU1/2`, `EZZ1` | EM01 (women) | `EZ0S_SEQW`: EM0112, 0114, 0145, 0146 |
| `ELK1` Licker | EM08 | `ELK1_seq`: EM0822..0843 | `EHT1/2` | EM05 | `EHT1_SOUND.seq`: EM0511..0551A |
| `EIV1` Ivy | EM09 | `eiv1_seq`: EM0922..0951 | `ELK1/2` | EM08 | `ELK1_SOUND.seq`; main.dol `EM08_Gr` |
| `ELT1` Lisa Trevor | EM20 | `elt1_seq`: EM2021..2045 | `EIV3` | EM09 | `EIV3_SOUND.seq`: EM0921..0942A |
| `EEL0` Eliminator | EM22 | `EEL0_seq`: EM2222..2251 | `ETY1` Tyrant | EM40 | `ETY1S1.arc`, `ETY1S2.arc`: EM4022..4053 |
| `ETY0` Tyrant T-002 | EM24 | `ety0_seq`: EM2422..2444 | `EGF1` G 1 | EM63 | `EGF1_SOUND.seq` |
| `ENS1` Nemesis | EM31 | `ens1_seq`: EM3122..3152 | `EGF2` G 2 | EM64 | `EGF2_SOUND.seq` |
| `ETY7` T-103 3 | EM34 | `ety7_seq`: EM3422..3451 | `EGF3` G 3 | EM64, 65, 66 | `EGF3_SOUND.seq`: EM64.., EM6532.., EM6652 |
| `ETY5`, `ETY6` T-103 | EM46 | `ety5s_seq`: EM4622..4671 | `EAX1` Alexia | EM72 | `EAX1_SOUND.seq`: EM72.., EM73.., EM74.. |

`OSIT1` (an office worker) names no sounds and stays a person (his original line).

**Which sounds.** The class digit by the motions that name it: 1 idle (the moans, played by the code: in no motion), 2 walking
and running (footsteps), 3 the attacks, 4 hurt and dying (`dm_...`, `dead`), 5 threats (`threat`, `jump_announce`), 6.. other
effects. Imported: 1, 3, 4, 5 (`wii_monster_class`), each wave once, with the lowest class of the sounds that play it (a
zombie's idle moans are also its hurt sounds). A wave sound plays its RWSD entry's notes' waves; a sequenced sound the waves
its notes reach through the bank (RBNK: a wave, a table by key range, one by key) with every program and transposition its
random prefixes allow (`wii_seq_waves`: a zombie's `EM0111` is one note with a random transposition of -38..+36 over the 14
moans). Placeholders under 0.1 s (`EM0144`, `EM2011`: a sample or two) are left out, and noise (`wii_flatness`: the median
spectral flatness of its 128-sample frames within 20 dB of the loudest over 0.3; a voice, roared or growled, stays under about
0.25, a swing, a hiss or a breath goes to 0.3..0.5: Darkside's attack sounds are mostly swings, `EM0532` 0.48, the Hunter's
cry `EM0542` 0.006). Decoded and written as the voice lines (the first channel, -20 dBFS RMS, ADX at the wave's rate). The US
discs: Umbrella Chronicles 84 sounds of 10 groups (2 noise left out), Darkside 149 of 10 banks (23 left out; 2.1 MB and 1.6
MB, a second or two); 16.8..47 dB SNR against an independent decode (the lower ones noisy in the source too), none silent or
clipped.

An import before them has no `monsters.txt` (and no `version.txt`: the title asks to import again, docs/ARCHITECTURE.md
"Import versions"; Umbrella Chronicles' and Darkside's `why` name the monster sounds); until then the stand-ins play.

**Files** in `<import dir>/umbrella/` (and `darkside/`): `monster/<n>.adx`, and `monsters.txt`: a first line `# recvx
Umbrella Chronicles monster sounds 1: ...`, then `n | sound | class | ms` per file (`22 | EM0832 | attack | 628`: the first
sound that plays the wave), then `model | <key prefix> | <files>` per row of the table (the first row whose key starts the
model's id: `EZD1` before `EZ`).

**In the game** (`host/voices.c voice_monster`, `glue/cast_glue.c monster_line`): `import_registry_load` reads monsters.txt
(`voice_monster_load`). A speaker shown as an imported monster with sounds makes a few of them, chosen as the stand-ins'
(`voice_creature_plan`: one for a short line, filling it; up to three a short gap apart in half of a longer one; not the one
before again), on the voice slot from partition 26 (Darkside 27; a folder partition of `monster/`): the first where the line
would play, the next ones after the gap, faded out a little after the original's end where they go on longer (or by the next line's start, where it is known sooner); the script
waits the original's time; the mouth moves with the original's lips while one sounds. An import without monsters.txt (or
without the model's row): the game's monster like it, as before. The voice plan says "shown as an imported monster: its own
sounds" for these lines (the picks and the plan's key are the same: the sounds are not in the plan). As an enemy model
(Enemy Models, fighting) the imported model keeps the sounds of the type it replaces: those are the room's SE bank 3,
played by the type's code with its program numbers; a monster's own sounds there would need its programs mapped to the
imported files per type (each type requests its own numbers) and an ADX or SE path for positioned, overlapping sounds.

## Verification

* Against the phase-1 Python reference (outside the repository, `check.py`): per model every reference body mesh
  with the same vertex count (16/16, 0 mismatches; the held weapons left out on purpose), skin weights per vertex
  position in the `.glb` 99.94..100% the same (4 of Rebecca's 6662 differ), textures: mean error 0.08..0.52 of 255,
  PSNR 43..52 dB after the 256-colour quantising, alpha within 1; the blink: the same vertices and largest offset.
* In game (headless, Linux): each of the 16 as Claire's look in third person, front / side / back: idle, walk, run,
  turn, aim, fire; face close-ups open, lids held closed (`RECVX_IMPORT_BLINK=1`), jaw held open
  (`RECVX_IMPORT_JAW=14`), back of the head; as Claire's double in the opening's talking scene (six of them: the lips
  move with the lines, the lids follow the record's); Rodrigo as an imported model in the cast (`RECVX_CAST=1:imports`).
* Outbreak: its 30 player files imported by main's build and this one identical but for the version byte; main's
  files shown by both builds: the same frames (Kevin, Alyssa, Cindy).
* `layout_check.sh` (legacy menu) main vs this: 156 vanilla and 311 enhanced frames identical. ctest.

Phase 3 (the skeleton review, the monsters; sheets outside the repository):

* The limbs measured on the pose dumps (`RECVX_IMPORT_POSE`, idle, walk, run, turn, aim, fire): before 3.9..6.5 degrees
  off the player's at every pose (the feet 0.5 wider apart, 0.8 ahead), after 0.0..0.1 (the ankles within 0.07); the
  left arm of a two-handed aim differs by its IK, as before. All 62 models load with the player's motions (the rig maps
  every role).
* `check.py` against the reference for all 62: the body meshes as the reference's (the extra gun-grip hands, the
  tongue, Lisa's chains and Nemesis's launcher left out on purpose), skin weights per position 100% the same, textures
  PSNR 35..52 dB (EZ00's 212x256 texture resized to 256: 25.6 against the unresized reference).
* In game, before (main's build and import) and after, each of the 16 players: gameplay at three orbits (idle, walk,
  run, turn on the stairs, aim, fire), the handgun, shotgun, sniper rifle (normal aim), bow gun and rocket launcher held
  and fired, a zombie's bite (grab, struggle) and the death; the coat, skirt and pack side by side in the walk.
  The monsters and others (15 of them): the same, and face close-ups (jaw at 14 degrees, lids). Cutscenes: Claire's
  double in the opening's talk as Chris, Jill, a zombie, the Licker, the Tyrant ETY0 and the office worker (mouths
  with the lines), Rodrigo as a random import (`RECVX_CAST=1:imports`: Lisa Trevor, Nemesis).
* Outbreak: its players and NPCs (306 models) imported by main's build and this one: all 1032 files identical; main's
  files shown by both builds: the same game frames (Kevin, Alyssa, Cindy, HN13).

Phase 4 (the mouths; sheets outside the repository):

* The slit found on 14 of the 15 faces (Billy: the table), its lips checked on front / side plots of the welded face
  (each vertex's lip). `check.py`: meshes, glTF weights, textures and blink as before; the `.cvxm`s 17..61 vertices
  more (PCR2 12226, under 12288), PKS1 with a jaw; the monsters' files byte for byte the same (Lisa Trevor's and
  HUNK's but for the unused gain); the hand poses as before.
* In game, before (main's build and import) and after, each of the 15: face close-ups with the jaw held at 0, 7 and 14
  degrees (`RECVX_IMPORT_JAW`), the lids shut with the jaw open; Claire's double in the opening's talk (all 15:
  before, the chin moved and the lips stayed shut; after, they part with the lines, about as far as Claire's own and
  a little less than two Outbreak imports). The zombies', Nemesis's, the Tyrant's and the office worker's own
  jaws as before.
* Outbreak: 1032 files identical. `layout_check.sh` (legacy menu) main vs this: 156 vanilla and 311 enhanced frames
  identical. ctest.

## Next steps

1. Eye direction: the eyeball bones of Ada, Wesker, Carlos, Richard and the office worker (`L_me` / `R_me`) could turn
   the eyes towards the camera or what the record looks at.
2. The Tyrant ETY0's lids slide down (UC turns its flaps): they close only partly.
3. Toes: merged into the ankles (the game's skeleton has toe nodes: walking would roll the foot).
4. The colour-map choice is a name rule; the TEV stages would decide it for sure.
5. The monsters move with a person's motions; the enemies' own list (cutscene monsters "Any Monster" / "Custom") takes
   no imports. Non-humanoids (dogs, crows, plants, spiders) export glTF only.
