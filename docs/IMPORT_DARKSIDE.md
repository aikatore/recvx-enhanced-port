# Importing from Resident Evil: The Darkside Chronicles

Nothing from any disc is in the repository: the importer reads the user's own disc image in place and writes what it
extracts to the user's mods folder (`mods/import/darkside/`, or `import_dir`). The Darkside Chronicles (Wii, US, SBDE08,
Capcom / Cavia 2009) is built on The Umbrella Chronicles' engine: the same disc image format, archives and model format, so
the importer is UC's ([IMPORT_UMBRELLA.md](IMPORT_UMBRELLA.md): formats, conversion, the `.cvxm`, the menus) with a table
of its own (`pc/src/import/dsc.c`); this page says what differs.

Goal: the playable characters and the cast of *The Darkside Chronicles* (its Code: Veronica, Raccoon City and Operation
Javier scenarios) as looks ("Character Model") and cutscene cast models, moving with Claire's / Chris's motions, blinking
and talking; its monsters as "Monsters and Others".

## PROGRESS

| Stage | State |
|---|---|
| 1. Format research | done (outside the repository: UC's Python reference extractor, unchanged, reads every model of the disc) |
| 2. Converter (C, `dsc.c` + UC's `uc.c`, `rvz.c`) | done for the 32 players and cast: PCL1..5, PLO1..6, PCR1..3, PKR1..4, PST1..2, PSH1..2, PAF1, PAX1, PAN1, PAD1, PMA1..2, PBE1, PMB1, PRK1, PJT1 |
| 3. Skeleton (rest pose, coats, hands) | done: UC's posing to Code: Veronica's rest pose (every limb within 0.1 degrees in game), coat tails and skirts on the thighs, weapons in the hands left out |
| 4. Faces | done with the game's own bones: the blink from the lid bone `mabuta`, the mouth from the model's own `Jaw` (lips, teeth, tongue and the mouth's inside are in the models) |
| 5. Monsters and others | done for 39: 28 zombies (EZ01, EZA1..EZZ1, EFZ1), Marvin as a zombie EMZ1, Hunters EHT1..2, Lickers ELK1..2, Ivy EIV3, the Tyrant ETY1, G EGF1..3, Alexia transformed EAX1. Not yet: EHT3, EIV1, ETY2, ETY3, EMS1, EMS3, EBS1 (skeletons of their own, "Next steps") |
| 6. Voice lines | done: the 3529 lines the game plays and 197 grunts as ADX for "Randomize Voice Lines", speakers by the line's id (`dsc_voice.c`; "Voice lines" below) |

Headless: `RECVX_MODS=<out> RECVX_IMPORT=darkside RECVX_IMPORT_ISO=<image>.rvz build/pc/recvx --save-dir <tmp>` (exit status 0 =
no failures; the players, about 8 seconds; `RECVX_IMPORT_WHAT=5` with the monsters and others, 71 models in 10 seconds).
`RECVX_IMPORT_MESHES=1` writes `<KEY>.meshes.txt` as for UC.

## Disc format

The same as UC's: RVZ (`rvz.c`, zstd, 128 KiB chunks, the game partition stored decrypted), the disc id `SBDE08` (other discs
are refused: "Use a US Resident Evil: The Darkside Chronicles disc image (SBDE08)."). `dsc_open` opens it; the character
archives are taken from dsc.c's `chars[]` table by key, and the audio import (`dsc_voice.c`) reads its files by path.

`Data/chara/<KEY>.arc` is a U8 archive: `<KEY>.brres` (the model), `<KEY>.exp` (helper bones, a binary table, below),
`.cgs`, `.dng`, `.gaz`, `.lis`, `.sft`, `<KEY>_look.opt`, sound / effect sequences. `<KEY>RE.arc` is the rail view's arms (no
legs or head): not a character. `E1xx_XX_0.arc` .. `E4xx_..` hold the cutscenes' animations (one of them, `E143_AD_0.arc`,
also its tool's text export, which gives the blink's angle). `E*` are the monsters, `O*` objects, `W*` weapons.

**MDL0 version 11** (UC: 9): 14 sections (fur vectors and fur layers after the UVs; materials at 8, objects at 10, texture
links at 11: `uc.c` reads both). The texture links come by the texture's name, not by the layer's slot (every material's
`CHL_dummy` first): the layers are sorted by slot (`UcGame.tidy`; UC's files stay as they were: Wesker's and Lisa Trevor's
colour maps come by the links' order there). Textures: CMPR 280, RGB5A3 34, I4 14, IA4 13, IA8 4, I8 4, RGB565 2, RGBA8 1 (the
players). No SHP0 morphs: the faces move by bones.

**The skeleton** (family D, `uc.c fam_names`): one HumanIK skeleton for every player and the cast, 30..137 bones: `N_ALL`,
`Hips` (the legs on its pivot `HipsBone`, as UC's `_15`), `Spine`, `Spine1`, `Neck`, `Head`, `Right/LeftShoulder`, `Arm`,
`ForeArm`, `Hand` (+ fingers on some), `UpLeg`, `Leg`, `Foot`, `ToeBase`; the face `Jaw`, `mabuta` (both upper lids),
`LeftEye`, `RightEye` (+ `brow` on Alfred and Alexia); `As_Left/RightShoulder` beside the clavicle, which `<KEY>.exp` turns by
half of the arm's rotation; jiggle bones (`*_yurasi*`: chest, hair, pouches), coat and skirt chains (Annette's coat: 24
bones on `HipsBone`; Steve's jacket on `Spine`), hair (`HAIR_*`). The character's right at -x, a T-pose facing +z, 1 unit =
10 cm (Claire's head 15.3 high, Chris's 16.5, Sherry's 11.2). The zombies and Hunters are on UC's family A (`_00.._24`), the
Lickers on C2 (their root `locator`), G and Alexia's second form on D.

**`<KEY>.exp`** (DSC): a count (u32), then per 0x7C bytes the driving bone's name (32 bytes), the driven one's (32) and the
share of each axis's turn (3 floats): `LeftArm`, `As_LeftShoulder`, 0.5 0.5 0.5. Read as UC's `radv` (`read_exp`): the driven
bone's weight half on the upper arm, half on the clavicle.

## Conversion

UC's (`uc_convert_all` with DSC's `UcGame`), with these differences:

* **Weapons in the hands** (`UcGame.held_tex`): the handgun, knife, rifle (Alfred's and Alexia's, with its scope and laser) and
  Krauser's SOCOM are objects wholly on a hand's bones (the wrist, or a bone under it not named as it is: `RightHand/Rifle/
  Rifle_body`, not the fingers), flat (under 0.6 high) and either with a weapon's texture (`WHG`, `WRF`, `knife`, `gun`,
  `socom`, `WEPON`, ...) or reaching 1.4 forward (a blade, a knife's grip on the body's texture: Claire's). 1..15 objects a
  model; their textures are dropped with them (Alfred: 11 -> 6 textures). Knives in sheaths, holsters and belts stay.
* **The blink** (`UcGame.blink_bone`): the upper lids of both eyes are on one bone, `mabuta`, which the cutscenes turn about
  its own z axis (30.4 degrees at the shut: open, shut, open in 7 frames, `E143_AD_0`). Made UC's blink morph from it
  (`bone_blink`): per vertex its offset with the bone turned so, by its weight on it (the way that moves the lids down);
  13..617 vertices.
* **The mouth**: the models' own `Jaw` (on the head; the lower lip, the chin, the lower teeth and the tongue on it, the upper
  lip and teeth on the head, the mouth's inside modelled) becomes the jaw as a monster's own (no made jaw, no pocket), turned
  by half the game's angle as UC's (`jaw gain` 0.5).
* The fit (shoulders in by 0.8 of the difference to Claire's proportion), the rest pose, coat tails, see-through strips
  joined (manifest 3), the hair drawn from the front only (manifest 4: a Darkside import below it shows "An older import:
  import again."), the 1 MB texture limit, the vertex limit: as UC's. After welding 5400..11900 vertices a player
  (PCL4 11903 of 12288), 1500..2300 the small cast models, 1900..8640 the monsters.
* Gindex `0x00C00000 + 16 x` the character's place (UC 0x00E..., Outbreak 0x00F..., Dreamcast 0x00D...).

## The source in the menus

`import_sources[]` "darkside" (`IMPORT_DARKSIDE`, at the end: the hide bits), offered: playable characters and "Monsters and
Others" (`uc_group`), `ext` = `rvz`; the IMPORT screen, F9, the look picker's and the lists' check box "Darkside Chronicles"
(unchecked at first, as every imported game; ini `import_darkside_shown`). Names: Claire Redfield (Costume 1..5), Leon S.
Kennedy (1..6), Chris Redfield (1..3), Jack Krauser (1..4), Steve Burnside (1, 2), Sherry Birkin (1, 2), Alfred Ashford,
Alexia Ashford, Annette Birkin, Ada Wong, Manuela Hidalgo (1, 2), Ben Bertolucci, Marvin Branagh, Robert Kendo, Civilian
(PJT1: a man with glasses and a bandaged leg, not named on the disc); women move with Claire's motions. The others: Zombie
(1..28), Marvin Branagh (Zombie), Hunter (1, 2), Licker (1, 2), Ivy, Tyrant, G (1..3), Alexia Ashford (Transformed).

## Voice lines

`dsc_voice.c`: the IMPORT screen's row "Voice Lines" (on by default; `IMPORT_VOICES`, headless `RECVX_IMPORT=darkside
RECVX_IMPORT_WHAT=16`, 21 with the models) writes the game's voice lines next to the models, for "Randomize Voice Lines", as Umbrella Chronicles'
([IMPORT_UMBRELLA.md](IMPORT_UMBRELLA.md) "Voice lines": the files, their format, the game's side, the voice tool). The reading
is shared (`uc_voice.c wii_voice_extract`, the game's settings a `WiiVoices`): Umbrella Chronicles' import stays byte for byte
the same.

**From the disc.** The lines: the stream sounds named `VO_...` of `Data/sound/bsrsound.brsar` (3533; 3529 of them on the disc,
`Data/sound/stream/<name>.brstm`, 385 of those as `vo_...` in lower case: the disc's file table is read in any case; 21 more
`VO_` files the brsar does not name are skipped as unused), DSP-ADPCM mono, 32 kHz. The grunts are sequenced sounds here
(`CV111` .. `CV583`, RSEQ) playing the waves of a bank each: the banks `CV01` .. `CV05` (25..28 waves, 16 kHz) and the
companions' `NP06`, `NP08`; their waves are taken from the bank's wave archive (RBNK -> RWAR: a table of RWAV files, each an
INFO with the wave as RWSD's and a DATA block), one file per wave. Who a bank is: by the chapters whose sound groups load it
(`CP101_Gr` .. `CP307_Gr`): `CV01` the first and third story's (Leon), `CV02` the first and second's (Claire), `CV03` the
second's but its last chapter (Steve), `CV04` only that one (Chris), `CV05` the third's (Krauser); `NP06` the first story's
chapters with Sherry, `NP08` the third's with Manuela (a suggestion: `NP06` also holds short sounds that are not a voice). The
banks `NP01`, `NP07`, `CM_bank`, `MR_bank` hold no voices (no pitch) and are left out. The cutscenes are movies (`Data/movie`)
and not used. The subtitles: `Data/message/mes_us.txtres` (as Umbrella Chronicles'), and `mes_jp.txtres` for the speaker's sex
(below).

**Who says it** (`dsc_voice_guess`): unlike Umbrella Chronicles, the id names the speaker: `VO_<story>0<chapter><speaker><nnn>`,
the speaker a digit per story: the first (Memories of a Lost City) 1 Leon, 2 Claire; the second (Game of Oblivion) 2 Claire,
3 Steve, 4 Chris; the third (Operation Javier) 0 Leon, 5 Krauser; 6 the chapter's companion (Ada in chapter 104, Sherry in 105
and 108, Manuela in the third story); 7 the others; 8 announcements. Checked on the disc's subtitles: of the 3300 lines of a
speaker digit none calls its own speaker by name (three name themselves: "Ada Wong.", "It's me, Claire!", "Manuela."), and
the Japanese sentence endings that mark a woman or a man agree with the digit's speaker on all but two of about 380 such lines;
a sample of 40 read by hand: all 40 right. These are `sure` (the companion's `pair`). The others (7): the chapter's cast
(Marvin; Sherry, Annette; Alfred, Alexia, Wesker; Javier) as a `weak` suggestion, the one whose sex the Japanese ending gives
(wa, wa yo, no yo, kashira, atashi: a woman; ze, zo, ore, boku: a man), else the chapter's first; a Japanese subtitle in the
polite form of a public address (kudasai; masu, mashita at the end) and the second story's 8 are `radio`. On the US disc: 3726
files (3529 lines, 197 grunts; 6869 s, 125 MB; about 2 minutes), 3300 sure, 166 by the companion, 221 weak, 39 none; usable
before any check: Claire 1149, Leon 1029, Steve 585, Krauser 411, Chris 126, Manuela 124, Ada 25, Sherry 17 (grunts counted).
Of the weak ones read by hand: Marvin's, Annette's, Alexia's in chapter 207 and Javier's right; Alfred's mostly (Wesker's four
lines in chapter 204 and Alexia's there come out as Alfred: check them in the voice tool).

**Files** in `<import dir>/darkside/`: `voice/<n>.adx` (the lines by id, then the banks' waves: `CV01_0` ..), `voices.txt` and
`voices_text.txt` as Umbrella Chronicles' (`# recvx Darkside Chronicles voice lines 1: ...`; the scenario field the chapter,
`101` .. `306`, or the bank, `CV01`).
`monster/<n>.adx` and `monsters.txt`: the monsters' own sounds, as Umbrella Chronicles' ([IMPORT_UMBRELLA.md](IMPORT_UMBRELLA.md)
"Monster sounds": the banks of the zombies, the Hunters, the Lickers, Ivy, the Tyrant, G 1..3 and Alexia).

**In the game** (`host/voices.c`, `glue/cast_glue.c`): `import_registry_load` reads both imports' voices.txt
(`voice_import_load(VOICE_DISC_UC / VOICE_DISC_DSC, text)`); The Darkside Chronicles' lines are disc 4 (`VOICE_DISC_DSC`), played
from the folder partition 31 (`<dir>/darkside/voice/<n>.adx`), checked by hand as `voice_curated(4, n)`. The voice characters
gain Leon, Krauser, Sherry, Annette, Manuela, Javier, Marvin (named, after Outbreak's), and the imported pools of Claire, Steve,
Alfred and Alexia (after Chris's and Wesker's, which both imports share; Ada's lines of both games are Ada's): never mixed with
the cast's own (`voice_base`; "Swapped" counts them as their character). `voice_model_chr` gives a Darkside model's by its id:
PLO Leon, PCL Claire, PST Steve, PCR Chris, PKR Krauser, PAD Ada, PSH Sherry, PAN Annette, PMA Manuela, PMB Marvin, PAF Alfred,
PAX Alexia (the cast's: their imported lines while there are any, else their own; the others none). The key of the imported
lines (`voice_import_hash`) is Umbrella Chronicles' alone as before when there is no Darkside import, so every catalogue,
plan and co-op key is as before without it.

**The voice tool** (local): its **Darkside** tab is the Imported page for this import (`serve.py /api/imported?disc=4`,
`/api/wav?disc=4`), curated under `"4:<n>"` in `"imported"`; lines said as one are merged there (M, split S; also on the
Umbrella Chronicles page). `spkid.py --disc 4` writes its voice-ID suggestions (`spk_suggestions_darkside.json`).
`voice_curation.py [--dsc-voices <dir>/voices.txt]` (default `mods/import/darkside/voices.txt`) writes the rows `{ 4, n, ... }`.

**Verified:** Umbrella Chronicles' and Outbreak's imports (UC with its voice lines) by main's build and this one: all 2503
files the same; the Darkside import with its models and voice lines (`RECVX_IMPORT_WHAT=21`): exit 0, 71 models and 3726
voice files in about 100 seconds, the voice files the same on a second run; ctest (`import`: `dsc_voice_guess` on made-up
lines; `cast`: both imports' lines, the key, the models); `--voice-plan` with the user's settings, without imports, with the
Umbrella Chronicles import, and with the story characters' pool and the imports shown: the same JSON as main's; with the
Darkside import too, the plan picks 78 Darkside lines (Claire's, for a role shown as her Darkside model), and a headless
cutscene (RM_1020, Alfred shown as Claire, Costume 2) plays them from partition 31 with lips made from the sound;
`identity_check.sh` (intro, play, door, fx) as main's; `voice_curation.py` on the user's curation: the same
`voice_curation.inc` as before. Voice ID (`spkid.py --disc 4`, leave-one-out over the sure lines): 95.4 % agree with the id's
speaker (the misses mostly Claire / Sherry and Leon / Krauser), so the digits hold by the voices too.

## Verification

* Headless import (US disc): 71 models, 0 failures, exit 0, about 10 seconds; UC's and Outbreak's imports by main's build and
  this one: all 2503 files the same (the manifests' times aside).
* In game (Linux, RTX 4090): each of the 32 as Claire's look in third person at three orbits (idle, walk, run, turn, aim,
  fire with the game's handgun), face close-ups (open, jaw held at 14 degrees, lids held shut, back), Claire's double in the
  opening's talk (Claire, Leon, Steve, Alfred, Alexia, Ada: the lips move with the lines), Rodrigo drawn from "Any Model"
  (Leon, Alfred, Claire, Krauser picked), the look picker's "Darkside Chronicles Characters". The limbs on the pose dumps
  (`RECVX_IMPORT_POSE`, Claire, Leon, Steve, Sherry, Alfred, Alexia): within 0.1 degrees of the player's, the ankles within
  0.1 (Sherry, a child, 0.1..0.4: her shorter legs).

## Next steps

1. The monsters on skeletons of their own: the Hunter EHT3 (C2 without a neck), Ivy EIV1, the Tyrants ETY2 / ETY3 and the
   Bandersnatch EBS1 (numbered otherwise than family A), the mutated Steve EMS1 / EMS3 (Japanese names without arms).
2. Eye direction: the eyeball bones `LeftEye` / `RightEye` (every player) could follow the camera or the record's look.
3. The hands' poses: DSC has one hand mesh a side (UC's gun grip is not there).
4. The costumes' names: "Costume 1..n" (which one the game calls what is not on the model).
