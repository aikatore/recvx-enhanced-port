# Third-person mode

An optional over-the-shoulder camera with mouse/keyboard or twin-stick gamepad movement and free
aim, in the style of RE4/RE5 and the RE2/RE4 remakes. Off by default. With it off the game behaves exactly as without it: every decomp
hook is `#ifdef TARGET_PC` + `if (tps_on)`; the logic lives in `pc/glue/tps_glue.c` (game
thread), `pc/src/host/tps.h`, `pc/src/input/tps_input.c` and the F1 overlay (settings, mouse).

## Usage

Toggle with **F5** (it steps Fixed -> Over Shoulder -> [First Person](#first-person) -> Fixed), the
`--third-person` / `--first-person` command-line flags, or `tps = 1` (with `tps_first_person = 1`: first person) in
`<save dir>/recvx.ini`. It can be switched at any time; it only takes over in normal play.
While it is on the mouse is captured whenever you have control (F1/F2/F3, a menu, a question or
a puzzle with mouse support free it until you are back in control).

| Key | Action |
|---|---|
| W / S | walk forward / back (back + Shift = quick turn, as in the original); with "Aim Assist" also aim up / down while the weapon is raised, as the original's up / down |
| A / D | turn |
| Shift | run; in the scope ([Scope](#scope)): zoom in while held |
| mouse | X turns the character, Y looks up/down |
| right mouse (hold) | ready weapon; the mouse now aims (camera closer, narrower FOV, crosshair) |
| left mouse | fire while aiming; otherwise action like E |
| E | action / examine / confirm |
| Space (hold) | quick knife: knife drawn and raised, left mouse slashes ([USER_GUIDE.md](USER_GUIDE.md)) |
| Q | cancel |
| R | reload ([USER_GUIDE.md](USER_GUIDE.md#reload)) |
| Tab | status screen (inventory) |
| M | map |

Arrows, Enter, Backspace, Z/X, 1/2 and gamepads keep working. Any key bound to a third-person
row stops pressing its DualShock 2 button while third person is on (by default W/A/S/Q lose
R1/Square/Triangle/L1). All third-person keys, a quick-turn key (unbound by default) and the
toggle key can be rebound in F1 -> Controls or OPTION -> ENHANCED SETTINGS -> CONTROLS (ini
`key_tps_*`: `tps_forward`, `tps_back`, `tps_left`, `tps_right`, `tps_run`, `tps_action`,
`tps_cancel`, `tps_inventory`, `tps_map`, `tps_aim`, `tps_fire`, `tps_reload`, `tps_quickturn`,
`tps_toggle`; the toggle key's first slot is also `tps_key`).

### Mouse/keyboard camera (A/B)

Setting "Mouse Camera Style" (THIRD PERSON page, ini `tps_free_camera`):

* **Behind Character** (B), the default: the camera stays behind the character and the mouse
  turns it (the table above).
* **Free Camera** (A): the mouse orbits the camera around the character (pitch within +-60 degrees,
  walls as in B) without turning it. W/A/S/D walk towards that direction on screen
  (diagonals too) and the character turns to it smoothly (0.3 of the angle per game frame);
  Shift runs. Aiming turns the character to the camera direction (free aim: at once, through
  the crosshair as in B; with "Aim Assist": towards the camera unless the game locks on);
  after aiming the camera stays where it looked. The quick-turn key does the game's quick
  turn (S + Shift runs towards the camera); the camera turns with the character. Arrow keys (and the gamepad with Classic gamepad
  controls) keep tank controls; while they steer, the camera follows behind as in B.

Doors, events and cutscenes put the camera behind the character again in both. The game's quick
turn (`player.c bhCPM2_act_bak/bk2`: `flg 0x4100000`, `ay` turned by 180 degrees over 8 game frames)
turns the camera's yaw by the same steps in every style, so the view faces the new direction when
the turn ends. A/B are this
document's short names for the two values, not the game's KEY CONFIG types.

### Scope

The sniper rifle and the linear launcher aim through the game's own first-person scope
(`playpch2.c bhCPM2_act_scp`, `mode2` 71, both weapons); our camera is off there
(`st_flg 0x800000`). The game turns it with the d-pad and the left stick only: `ay`, and `wax`
within +-45 degrees. The view is `cam.ay = -ay`, `cam.ax = -wax` from the head
(`cut.c bhSetPlEyeCamera`), and the shot (the rifle's bullet ray, the launcher's beam) leaves
from the same point along the same angles, so it goes where the scope's centre is.

* **Mouse** (`tps_player` -> `scope_look`, after the mode handler): X turns `ay`, Y pitches `wax`
  (invert Y as set), straight in game units with the part below one unit kept for the next frame,
  so it turns smoothly rather than in the stick's steps. Speed: the aiming sensitivity (X / Y
  times "Aiming Sensitivity") scaled by the field of view shown against "Aiming Field of View"
  (`cam.pers`): the scope's 65 degrees turn as third-person aiming does, zoomed in (20 degrees)
  about a third as fast, and in between while the zoom moves. `wax` is clamped as the game clamps
  it. During a shot's recoil (`mode3` 3, a second) the game sets `wax` to its base `ct3` plus the
  kick every frame and ignores the stick; the mouse moves `ct3`, so it keeps aiming under the
  kick. The scope's first tick still has our camera, whose free aim points the scope at what the
  crosshair was on (as before).
* **Zoom**: the game zooms while its "change aim" bit (`0x80`, L1) is held. L1's key is Q, the
  third-person cancel, so in the scope run (Shift) presses it (`tps_pad`).
* **Fire, leave, reload**: left mouse fires (the fire row), letting go of aim leaves the scope and
  our camera comes back behind the direction the scope looked; reload (R) works in the scope
  ([USER_GUIDE.md](USER_GUIDE.md#reload)).
* **Gamepad, Modern**: its third-person buttons keep playing in the scope (`pad_play` while
  `in_scope`: `mode2` 71, or `st_flg 0x800000` through the scope's reload), so the held LT keeps
  the scope up, RT fires and RB reloads. Before, the scope turned `pad_play` off with our camera,
  and an input held through that change counts for neither set until let go (`bindings.c
  pad_row_reads`): the held LT was no aim any more and the scope closed as it opened. The right
  stick turns the scope as the mouse does (`scope_look`: `stick_yaw` / `stick_pitch` from
  `pad_sticks`, with the stick speed, invert Y and "Stick Aiming Speed", scaled by the zoom); the
  left stick and d-pad up / left / right still turn it the game's way. The right stick click
  (`pad_tps_recenter`, which has nothing to recenter there) switches the zoom on and off: the
  stick that aims holds no button well, and LB, the game's zoom (L1), is the quick knife here. The
  zoom ends with the scope. Run (X) held zooms too, as Shift does.
* **Gamepad, Classic**: the game's own scope controls (R1 aims, the left stick and d-pad turn it, L1
  zooms), and the right stick turns it as in Modern.
* **Widescreen**: the view through the scope is hor+ as the normal view, and its tint fills the
  width as the DISPLAY setting "Screen Effects" says (Original keeps it 4:3, Off leaves it out);
  the reticle stays round in the middle, where the shots go.
* With the fixed cameras the scope keeps the original controls: the mouse is captured only in
  third person, and the fixed cameras have no mouse aim or fire.
* [Precise Shots](#precise-hits): the sniper rifle's shot is tested along the scope's centre against
  the enemies' joint volumes (the game's own test was nearly that, 0.1 units wide); the linear
  launcher's beam is a projectile and unchanged.

### Gamepad

Setting "Gamepad Controls" (THIRD PERSON page, ini `tps_pad_controls`): **Modern**,
the default, or Classic (the gamepad as a DualShock 2 through the game rows: tank controls, the
camera behind, no camera stick). The game's own turn while aiming cannot move free aim's crosshair
(the shot follows it), so in Classic the right stick, which no key type uses (the game reads only
the left stick), aims while the weapon is raised, at the stick aiming speed as in Modern; with
"Aim Assist" Classic keeps the game's lock-on. In both schemes, while aiming freely, the left
stick and the d-pad also move the crosshair (left / right turn it, up / down raise and lower it, as
they turn and tilt the original aim; with [Move While Aiming](#moving-while-aiming) the left stick walks instead); in the scope the game turns by them itself and only the right
stick is added. Modern, as the RE2/RE4 remakes (button map:
[USER_GUIDE.md](USER_GUIDE.md#third-person)):

* **Camera style** ("Gamepad Camera Style", ini `tps_pad_free_camera`, independent of the mouse's): **Behind
  Character** (0, the default) or **Free Camera** (1). The left and right stick items below are Free Camera's; Behind
  Character is the gamepad's camera B:
  * **Right stick**: X turns the character and the camera with it (`stick_yaw` into `tps_player`'s camera-B turn, as
    the mouse's X; the camera speed, squared response and dead zone below), Y pitches the view (+-60 degrees), the
    click eases the pitch back (`recenter`).
  * **Left stick**: the game's own directions, as W/S/A/D (`pad_sticks`): up walks (pushed 70%: runs), down walks
    back (with run: the game's quick turn), unless pushed mostly sideways (|y| < |x| / 2: no walk); left / right the
    game's turn (`0x4` / `0x8`, with its turn motion: on the spot 7.2 degrees a frame, walking 4, running 4.5), kept
    to |x| of it (`pad_turn_k`: `tps_player` scales the game's turn from `ay_pre`, the facing before the mode handler,
    `tps_player_mode`; not the quick turn's or a lock-on's). The quick-turn button as below.
  * **First person**: its view is the character's, so it keeps Free Camera's code (`free_look`) with the stick's sides
    turning the view (7.2 degrees a frame at full tilt, the body facing it) instead of walking sideways: up walks, down
    the back walk (the quick-turn gesture as below).
  * Aiming, the assist, doors and events as in Free Camera.
* **Left stick**: walks towards its direction seen from the camera (`modern_target` with the
  camera's right axis, as the fixed cameras' modern controls), past its dead zone; pushed 70% or
  with the run button it runs. The character turns as with the fixed cameras' modern controls
  (`modern_turn`: 40% of the way a frame, at most 30 degrees; more than 100 degrees away the
  game's turn on the spot first). Stairs, steps and pushing: "forward" while it points ahead.
* **Right stick**: orbits the camera (yaw free, pitch +-60 degrees, walls as above) at 180 / 120
  degrees a second fully pushed at 100%, a squared response past its dead zone. Nothing pulls the
  camera behind; the right stick click eases it there (pitch back to the start).
* **Aim (LT)**: free aim as the mouse's (the same crosshair ray, shot, pose and aim height): the
  character turns to the camera direction at once, the right stick moves the view (aim speed,
  default 50% of the camera speed). With "Aim Assist" on the gamepad keeps free aim with a
  gentle assist (`modern_assist`): with the middle of the enemy nearest the crosshair within 6
  degrees and no wall in between, the stick turns at half speed, and while it moves (not away
  from the enemy) the view drifts a tenth of the way to it. A still stick never moves the aim.
* **Quick Turn**: its button (d-pad down), or pulling the stick back (more than 100 degrees from the
  facing) and pressing run within 3 frames (the turn on the spot waits that long for it): the
  game's quick turn. Either swings the camera behind the character as it turns. The stick keeps
  the camera it was given in (`modern_hold`, as over the fixed cameras' cuts) until it turns by
  more than 35 degrees or is let go, so holding it keeps going the way it went.
* **Reload** (RB): the game's reload of an empty magazine at any time the magazine is not full
  (`pc/glue/reload_glue.c`, [USER_GUIDE.md](USER_GUIDE.md#reload)). Aiming it is the game's own;
  with the weapon lowered it comes up for the reload and goes down after it, and the camera stays
  as when walking (`reload_at_rest`: no aim view, crosshair, facing or bend). With Classic gamepad
  controls the fixed cameras' Aim + Triangle reloads; any reload binding may share a button with
  another action as Aim + button ([USER_GUIDE.md](USER_GUIDE.md#reload)).
* **Bindings**: the gamepad set has its own third-person rows (ini `pad_tps_aim`, `pad_tps_fire`,
  `pad_tps_action`, `pad_tps_cancel`, `pad_tps_run`, `pad_tps_inventory`, `pad_tps_map`,
  `pad_tps_reload`, `pad_tps_quickturn`, `pad_tps_knife`, `pad_tps_options`, `pad_tps_recenter`;
  options on Start, as the game's Select is the map here and type D's L2 the aim). They play only
  while `g_tps.pad_play` (`tps_frame`: third person on and Modern, our camera active, the game not
  frozen, no attract demo) and then take their buttons over from the game rows (the d-pad but its
  down and anything else they do not use stay the game's). In
  menus, messages, pick-ups, events and doors the gamepad is the DualShock 2 of the KEY CONFIG
  type, as in Classic. An input held when `pad_play` changes counts for neither set until it is
  let go (`bindings.c pad_row_reads`), so the button that opened a menu does not also act in it.
  A new press of the inventory, map or options row while its screen is up closes it, as the game's
  own buttons toggle theirs (`tps_pad` `toggle_closes`: the status / map bit; OPTION:
  `pc_options_mouse0` adds Select; both read the row raw with `bind_pad_raw`).
  Hits, grabs and weapon loads keep `pad_play` (a held trigger stays held).
* **Mixed devices**: `pad_cam` is the device used last (any gamepad button or stick past a third:
  the gamepad; mouse motion, a key or a mouse button: keyboard/mouse). With the gamepad its Gamepad Camera Style
  plays, with the mouse camera A or B as set (`free_look`). "Aim Assist"
  means the lock-on with the mouse and the assist with the gamepad.

Hooks: `tps_pad` (`pad_sticks`: device, right stick as `stick_yaw`/`stick_pitch`, left stick into
the virtual bits; the quick-turn gesture into `tps_input_keys`), `tps_camera` (orbit, recenter),
`tps_player` (the turn towards the stick; the right stick and the assist while aiming), `knife_pad`
(`pad_quick_knife` also reads `pad_tps_knife`). Classic keeps `pad_play` 0 and the game rows; only
while aiming freely `pad_sticks` turns the right stick (and the left stick and d-pad, both schemes)
into `stick_yaw` / `stick_pitch`.

### First person

"Camera Mode" First Person (ini `tps = 1` with `tps_first_person = 1`) is this mode with the camera at the character's
eyes: everything above (keys, mouse, gamepad, free aim, Precise Shots, the crosshair's wall impacts, Move While Aiming,
reload, quick knife, quick turn, the HUD, light and fog, events) is shared; only the camera and the drawing of our own
character differ. Off it is not used at all (`fp` is 0: every first-person branch is skipped). Code: `tps_glue.c`
(`fp`, `fp_w`, `fp_track`, `fp_mix`, `tps_fp_hide`), `game.c bhAllDrawModel` (one hook around our player's draw).

* **Not the Battle Game's first person.** The game has its own (`gm_flg 0x40`, forced on by the Battle Game's
  `bhSyukanModeSet` with `gm_flg 0x1000000`; `cut.c bhInitPlEyeCamera` / `bhSetPlEyeCamera`: the eye at
  `owP[5]` + (0, 1.5, -1), its own flat lighting `gm_flg 0x80`, analogue turning `player.c bhCPM1_act_bas`). It is
  untouched: `camera_allowed` excludes `gm_flg 0x40`, so in that view our camera stays off as for the scope, and the
  Battle Game's controller play is the game's.
* **Camera**: the eye is the head node's point 1.5 above it (as the game's eye camera, `owP[5]`) taken from the pose
  before the free-aim bend (`tps_calc_model`, so the view does not swing with the bend it aims), relative to the point
  the camera follows (`follow`: the position, or the drawn root on stairs, ledges and pushing), eased (0.2 a frame in
  height, 0.3 sideways: the walk's bob and sway damped, a crouch to pick something up followed) and kept within 1 unit
  of the body sideways (the head leans into aims and kicks back with the recoil by several units). From there 1.3 to the
  left, 0.6 up and 0.2 ahead along the view (`FP_SIDE`, `FP_RISE`, `FP_FWD`), so a raised weapon shows in the lower
  right instead of under the crosshair. Kept 0.3 units off the room model; near plane 0.25 (1 over the shoulder).
  Pitch +-80 degrees; the eye turns about the neck, 2.5 below it (`FP_NECK`): looking down it comes forward over the
  chest (80 degrees down: 2.5 ahead, 2.1 lower), so the body below is seen from the front. "First Person Field of View"
  (default 85, horizontal at 4:3: 101 at 16:9, 117 at 21:9: hor+, as Field Of View); aiming with the aim button narrows
  it by the shoulder camera's ratio (Aiming Field of View / Field Of View, 65/75: 74 degrees), from the hip it stays.
  The walk's bob at the eye is 0.15 units (17.00 to 17.15, walking and running alike): no head-bob setting.
* **Aim down**: with the weapon raised or reloading the eye comes down to 3 units above the weapon hand when that is
  lower (`fp_hand`, `FP_ADS`) and back by up to 3 (`FP_BACK`, `fp_back`: 1.5 per unit of the drop): the shotgun, the
  rifles and the launchers are held at the hip, under the view, and show in the lower right as a handgun held at the
  eyes does (before: 4 above, not back, a sliver in the corner). A reload's hands go down: the hand's height as the
  weapon was last aimed (or shot) is kept through it (mode 70 and the reload of a lowered weapon, `reload_at_rest`).
* **Our character** ("First Person Body", ini `fp_body`, default On): drawn without its neck and head (`tps_fp_hide` sets
  `actor_fp_nohead` around our draw; `MdlPut.c bhPutModel`'s hook `variant_glue.c pc_zombie_head` collapses neck node
  4 and the nodes below it onto the neck joint, as a zombie's blown-off head, in every draw of us: the game's model, a
  part file, and "You appear as" another model, native or an import: its neck role, else its head role, and its head
  part is not drawn). Before, only head node 5 went (the neck's ring stayed in view aiming down) and the game's model
  was hidden only while no display model at all was shown (`actor_on`, which the cutscene cast, Enemy Models, enemy
  variants and the partner's look set too): in such rooms our own head stayed in the view. What the head wears (Claire's ponytail, Wesker's
  glasses: `sys->obwp[2]` on node 5) is not drawn (`tps_fp_objects`, a hook around `bhDrawObjItm` in `game.c
  bhAllDrawModel`). Looking down shows the legs, the arms and the weapon in the hand. While the eye is pulled back behind
  the head (a weapon aimed or raised below the eyes: `fp_back` > 0.01) the back and shoulders would fill the view: the
  body is cut away but the forearms and hands, which stay on the weapon (`actor_glue.c actor_fp_cut`). Each mesh of ours
  drawn tags the vertices it writes into the vertex work buffer (`view_glue.c pc_mesh_begin`, `pc_body_cut`) by their
  node: the forearms and below kept; the upper arms put on the elbow and cut just there, so the forearm is closed at the
  elbow (cut by a plane the sleeve's inside showed); the rest cut by a near plane pushed out by `fp_back` x 10 for these
  vertices (`native_glue.c pc_native_strip`; strips without vertex numbers, the see-through ones drawn from the ordering
  table such as hair and fur, `pc_native_prim3d`, are all cut: the cut sweeps out from the eye as the eye moves back, no
  pop). The player's body is one skinned mesh on node 1: by the skin table's node of each vertex (`npCalcSkin`), an
  imported model's by each vertex's strongest bone, "You appear as" by its arm roles (7, 8, 11, 12). Before, the whole
  body was hidden there (`fp_back` >= 0.3): raising the handgun the gun and its glove showed alone for 13 game frames
  (Claire; with Steve's, Wesker's or the Dreamcast Steve's part file, whose hand is lower, for most of the aim), and the
  shotgun's, rifles' and launchers' left hand floated on the fore-grip without an arm while aimed. With the
  setting Off the body is not drawn (the nodes' hide flag, `evalflags 0x8`; "You appear as": not drawn) and the weapon
  model (its hand piece holding it, object 0, and the weapon) stays; a model with hands of its own shows the weapon's
  hand piece then (`actor_weapon_hands` hides it otherwise). Without the body the lowered weapon is not drawn either (it
  hung at the hip under the view: `sys->pt_flg` 1 off around `bhDrawObjItm`, which draws the objects linked to a work
  with id 1210 on, the weapons, only with the player). For our draw only: the shadow, the pose and the co-op partner's
  view of us are unchanged. Test aid `RECVX_FP_TRACE=1`: per drawn frame `fp_back`, the weapon's modes and whether the
  body is drawn.
* **Moving**: the mouse turns the view, W/A/S/D walk towards that direction seen from the view, the body turned to it
  at once (`tps_player`; the game has no sideways walk: A/D turn the body 90 degrees and walk; before, beyond 50 degrees
  0.3 of the way a frame, which curved a strafe and turned before walking back). Back (S, also with A/D) is the game's
  back walk (`pad` down, mode2 9: about 70% of the walk's speed) facing away from the way it goes; S + Shift is the
  game's quick turn, which turns the view with the character. Standing, the body faces the view (what the action button
  examines). The gamepad (Modern): the left stick the same way (pulled back: the back walk, after the quick-turn
  gesture's 3 frames), the right stick looks; with Gamepad Camera Style Behind Character the left stick's sides turn
  the view instead of walking sideways ([Gamepad](#gamepad)).
* **Firing from the hip**: the fire button (left mouse, the gamepad's fire) alone raises the weapon and fires once it
  is up (`tps_pad`, `fp_hip`: the press is held back until mode2 65, then given as a new press; a click let go before
  that fires once it is up); the weapon stays up a second (`FP_HIP`, 30 ticks) after the last press, a movement key
  (without Move While Aiming) or run lowers it at once. From the hip there is no zoom and the mouse and stick turn as
  fast as walking; the aim button aims as before (zoomed, Aiming Sensitivity). Not for the scoped weapons (their aim
  raises the scope; with "Aim Scoped Weapons Normally" they are not scoped). The action button stays E.
* **Aiming**: always free aim through the screen centre (Aim Assist's lock-on is not used with the mouse; the gamepad's
  gentle assist is, as set); the crosshair's ray starts at the eye, so Precise Shots, the impact at the crosshair
  (`pc_shot_ray`, `pc_shot_wall`) and the aim height work as over the shoulder. The free-aim pose bends the upper body
  as always (the partner sees it).
* **Grabs and throws** (`mode0` 4 / 5): the view eases out to the shoulder camera (`fp_w`, 0.25 a frame; the pitch
  eases to the shoulder camera's), which shows the struggle, and back in once in control. Hits (`mode0` 2) stay at the
  eyes. Events, doors, cutscenes, the scope and messages: as for the shoulder camera (the cut camera, then a new view
  facing the way the character faces).
* **The player put elsewhere by code** (a warp, a teleport to the partner, a script) in a frame: the view faces as the
  character was put (`tps_player`).
* **HUD**: "First Person HUD": On (the HUD Style), Off, Minimal (Minimal's bar and counts whatever the HUD Style), on
  the right; it replaces "HUD" while the first-person view is shown (`hud_glue.c`, `g_hud.style`). "Crosshair" adds a
  small light dot at the centre while the weapon is down (`g_tps.fp_view`, `overlay.cpp`).
* **Smoother Motion**: the in-between images interpolate our camera as over the shoulder. The mouse is read once a
  game frame (30 a second), so a turn reaches the screen up to a game frame later, and with Smoother Motion one more
  frame (the in-between images run behind the newest frame). Turning the view per display refresh from the mouse would
  need the replay (`stream.c`) to turn every vertex of an image, and the GS-path effects (particles, 2D) cannot be.
* Test aid: `RECVX_FP_EYE="side:up:forward"` replaces the eye's offsets above (side > 0: right).

### Settings

All on the THIRD PERSON page (F1 or OPTION -> ENHANCED SETTINGS). Lengths are in tenths of a game
unit (the character is about 17 units tall).

| Setting | ini key | Default |
|---|---|---|
| Camera Mode (0 Fixed; 1 with `tps_first_person` 0: Over Shoulder, 1: First Person) | `tps`, `tps_first_person` | 0, 0 |
| First Person Field of View | `fp_fov` | 85 |
| First Person HUD (0 = On, 1 = Off, 2 = Minimal) | `fp_hud` | 0 |
| First Person Body (1 = drawn without its head, 0 = not drawn) | `fp_body` | 1 |
| Field Of View (horizontal over the 4:3 picture; widescreen adds to the sides) | `tps_fov` | 75 |
| Aiming Field of View | `tps_aim_fov` | 65 |
| Camera Distance | `tps_distance` | 140 |
| Aiming Camera Distance | `tps_aim_distance` | 100 |
| Camera Height | `tps_height` | 165 |
| Shoulder Offset | `tps_shoulder` | 35 |
| Left Shoulder | `tps_left_shoulder` | 0 |
| Horizontal / Vertical Mouse Sensitivity (percent; 100 = 0.12 degrees per mouse count) | `tps_sens_x`, `tps_sens_y` | 100 |
| Aiming Sensitivity (percent of the above) | `tps_aim_sens` | 70 |
| Invert Mouse Y | `tps_invert_y` | 0 |
| Crosshair | `tps_crosshair` | 1 |
| HUD ([HUD](#hud); 0 = Auto, 1 = On, 2 = Off) | `hud` | 0 |
| HUD Position (0 = Follow Shoulder, 1 = Left, 2 = Right) | `hud_position` | 0 |
| HUD Style (0 = Weapon Circle, 1 = Minimal) | `hud_style` | 0 |
| Aim Assist (0 = free aim) | `tps_auto_aim` | 0 |
| Precise Shots ([Precise Shots](#precise-hits)) | `tps_precise_hits` | 1 |
| Locational Hit Reactions ([Locational hit reactions](#locational-hit-reactions)) | `tps_hit_react` | 1 |
| Headshots & Piercing ([Headshots and piercing](#headshots-and-piercing); co-op: the host's) | `tps_headshots` | 1 |
| Move While Aiming ([Moving while aiming](#moving-while-aiming)) | `tps_aim_walk` | 0 |
| Move While Aiming (Fixed Cameras) ([Fixed cameras](#fixed-cameras)) | `fixed_aim_walk` | 0 |
| Aim Scoped Weapons Normally ([Scoped weapons aimed normally](#scoped-weapons-aimed-normally)) | `scope_normal` | 0 |
| Mouse Camera Style (0 = Behind Character, 1 = Free Camera) | `tps_free_camera` | 0 |
| Gamepad Controls (0 = Classic, 1 = Modern) | `tps_pad_controls` | 1 |
| Gamepad Camera Style (Modern; 0 = Behind Character, 1 = Free Camera) | `tps_pad_free_camera` | 0 |
| Horizontal / Vertical Camera Speed (percent; 100 = 180 / 120 degrees a second) | `tps_pad_sens_x`, `tps_pad_sens_y` | 100 |
| Stick Aiming Speed (percent of the above) | `tps_pad_aim_sens` | 50 |
| Invert Stick Y | `tps_pad_invert_y` | 0 |
| Movement / Camera Dead Zone (percent) | `tps_pad_dead_move`, `tps_pad_dead_look` | 20, 15 |
| Lighting and Fog (1 = Smooth, 0 = Original) | `tps_atmos` | 1 |
| Camera Key (SDL scancode) | `tps_key` | 62 (F5) |

### Test aids

| Env var | Effect |
|---|---|
| `RECVX_IMPACT_TRACE=1` | logs each hitscan shot ("impact:", any camera): the shot's ray (muzzle, direction, range), the aim's ray (third person: the crosshair's, else the shot's), how far each first meets the collision walls and the room model, the wall effect's place (`fx 0`: none), its distance to where the aim's ray meets the drawn room (`off`) and, with the crosshair, its angle off it seen from the eye (`ang`, degrees) |
| `RECVX_TPS_MOUSE="frame:dx:dy,..."` | moves the mouse dx/dy counts per game frame from that presented frame on |
| `RECVX_TPS_STICKS="frame:lx:ly:rx:ry,..."` | holds the gamepad's sticks (-1..1, y up) from that presented frame until the next entry, read on the game thread where the third-person code reads them (`tps_pad_sticks`, `tps_pad_touched`), so a run repeats exactly (`RECVX_VPAD`'s axes follow the main thread's frames); needs a gamepad: `RECVX_VPAD="1:leftx=0"` plugs a virtual one |
| `RECVX_VPAD="frame:input+input,..."` | a virtual gamepad ([ARCHITECTURE.md](ARCHITECTURE.md)): sticks as `leftx=0.5+lefty=-1` (up is negative), triggers `+lefttrigger`; a trigger after another input needs its own `+` (`+lefttrigger++righttrigger`) |
| `RECVX_TPS_TRACE=1` | logs the walk under the aim per frame ("tps: aimwalk": modes, the input, the legs' walk motion, frame, turn and weight, the position), the gamepad per frame ("tps: pad": the sticks past their dead zones, the walk direction, facing, camera, quick turn, the enemy nearest the crosshair) and its aim assist ("tps: assist"), the free aim per frame, each shot's direction and wall hit against the crosshair target ("SHOT"), the drawn weapon's barrel with "Character Model", the camera ("tps: cam A\|B": yaw, pitch, the player's position, the model's root, the point followed and the eye), the aim height given to the game, the scope per frame ("tps: scope": `ay`, `wax`, the field of view, the turn of the mouse and right stick in game units, the enemy nearest the centre in degrees, the enemies' health), each shot of a dual weapon ("tps: DUAL R\|L": the arms' yaws aimed and shown, the enemy under the crosshair and the other arm's, the aim height, each enemy's health, degrees off the facing and distance), each gun hit ("tps: HIT": weapon, enemy, joint, damage, precise or the game's test, the enemy's state), each precise test that met a body ("tps: PRECISE": joint, volume, along which ray), a zombie's head burst ("tps: HEAD BURST"), each gun hit's region on a zombie ("tps: REGION") and each flinch started, ours or the partner's ("tps: REACT"); `=2` also keeps the camera on the enemy the game locked on to (dual weapons: the nearest of their lock-on), also in the scope, and logs per shot how far the crosshair passed from that enemy's body ("tps: SHOT at enemy") |
| `RECVX_TPS_AIM_AT=f`, `=cN`, `...:side:up` | with `RECVX_TPS_TRACE=2`, where on that enemy: `f` along its hit capsule (0 = `c1`, for a zombie the head, 1 = `c2`, its legs; default 0.5), `cN` the middle of volume N of its joint table ([Precise Shots](#precise-hits); a zombie: `c0` hips to chest, `c4` the head); `:side:up` adds that many units beside it (right of the view, negative left) and above |
| `RECVX_TPS_ORBIT=degrees` | turns only the view about the player (side views; aim unchanged, camera ignores walls) |
| `RECVX_ATMOS_TRACE=1` | logs each game frame's cut, the game's fog, lights and filter, the player's view depth from the view drawn and from the cut camera, and the fog shown with our camera (range in view depth) and what "smooth" shows |
| `RECVX_EFF_TRACE=1` | logs effects spawned and queued |
| `RECVX_HUD_TRACE=1` | logs when the [HUD](#hud) hides ("hud: hidden at frame") and what it shows whenever that changes ("hud: shown at frame": side, health, condition 0..4, item, icon size, rounds (and their kind, 0..4, for the colour), spare; -1 not shown, -2 unlimited) |

## HUD

A small display in a bottom corner of the picture, our own drawing (no other game's art), in one of two styles
("HUD Style"). Weapon Circle (default): a dark semi-transparent disc with the equipped weapon's inventory icon and the
rounds loaded under it, the health gauge as an arc round the disc's outer side, and the reload ammo in the bag
beside the disc on the inner side. Minimal: a plain health bar along the bottom, and above its outer end a small
icon with the rounds loaded and the reload ammo as "loaded/spare" (the spare smaller, on the same baseline).
Code: `pc/glue/hud_glue.c` (game thread, at the frame hand-off: what to show, into `g_hud`, `tps.h`) and
`overlay.cpp hud_draw` (the overlay, drawn in the window's resolution after the game's picture and behind the
F-windows: sharp, untouched by anti-aliasing and dithering). Nothing in the game changes. What it shows goes with
its frame (`stream.c stream_hud`, as the crosshair's state): read live, the images of a frame showed whatever the game
thread had made since (the next frame's health, the weapon a frame early, the crosshair on the image before the aim),
and the fade and the Danger pulse followed the clock, so the in-between images differed from run to run
(`identity_check.sh` with `INI="tps=1"`). The fade is eased per game frame and blended by the image's t, the pulse
runs on the game frames.

* **When**: "HUD" Auto (default) shows it while the over-the-shoulder camera is the view, On also with the fixed
  cameras, Off never. Only in play: the player in control, hit, thrown or held by an enemy. Hidden in events and
  cutscenes (event, cinema, the player hidden by an event), door and room loads, movies, the inventory, map, files,
  item box, save screen and OPTION (status screen `ts_flg 0x80`, menu modes; a weapon loading after a switch does
  not count), messages and questions (`st_flg 0x200`), the co-op trade screen, the weapon shortcut screen, at the
  title and once dead (`mode0` 3, 6, health below 0). The screen's fades fade it too (`fade_an`); it eases in
  and out over about a sixth of a second.
* **Where**: 5% of the picture's height in from its bottom and side edge, in the picture as presented (4:3: inside
  the 4:3 picture; widescreen: at the window's edge). "HUD Position": Follow Shoulder takes the camera's side
  ("Left Shoulder": left), right with the fixed cameras; Left or Right fix it. On the left everything is mirrored.
  Changing side fades it out and in at the other corner. Size: the disc's radius is 7% of the picture's height;
  Minimal's bar is 26% of it long and 1.6% high, its rounds 4.2% high (the icon as high as the rounds), the
  counts 1.2% above the bar. Minimal is not mirrored in its reading order: the icon stays before the counts, the
  group only aligns to the corner's side, and the bar fills from the outer end.
* **Health**: the arc runs 200 degrees from the bottom of the disc up its outer side and over the top, filled by
  health over the most a heal gives (`sys->gm_mode` 2: 320, else 160; sub1.c, system.c). Its colour is the status
  screen's condition (sub1.c, the ECG's panel colours, brighter): Fine from 120 health (green), Caution from 60
  (yellow), Caution from 30 (orange), Danger below (red, pulsing), Poison over all of them (`plp->stflg 0x280000`,
  purple). The thresholds are the game's, not a share of the bar. The gauge's whole length (arc or bar) has a
  thin light outline (1 pixel at 720 lines, more with the window's height) round a dark grey track, so the
  missing part still shows.
* **Rounds**: the equipped slot's count (`sys->itm[ply_id * 16]`, word 0 the equipped index) as the inventory
  shows it (sub1.c `BulletSet`): a count, a percent of the item's most for the assault rifle, sub machine gun and
  M-100P (`itemdata` type 0x1000), an infinity for an unlimited weapon (word bit 0x08000000, `at_flg 0x40000000`, the
  F2 Infinite Ammo cheat: `bhCheckBullet`'s test). Weapons the inventory shows no number for (the knife; also the
  lighter, nothing equipped): only the icon or the empty disc. The dual Gold Lugers and sub machine guns have one
  slot and one count; the grenade launcher's and the bow gun's count is that of the rounds loaded. A count of 0 is red.
  Minimal shows the same counts: "15/85", "100%/50%", only the infinity when unlimited, only the loaded count
  when nothing reloads the weapon, and no text (only the icon) for the knife, lighter or nothing equipped.
* **Spare ammo**: the bag's stacks (8 cells, 10 with the side pack; the item box does not count) that reload the
  equipped weapon as `bhSearchBullet` would: an ammo item (`itemdata` type 0x2) with a combination with the weapon
  that loads it (`combidata` flags 1 or 5; 4, a change of the launcher's rounds, and 7, making arrows, do not). The
  grenade launcher and bow gun are matched by their rounds (`bhSearchBullet`'s ids: 152..154 the launcher with acid,
  flame, gas rounds, 155 the bow gun with gunpowder arrows), so only the rounds loaded count. Shown as the inventory
  shows those stacks (percent for the percent weapons). Hidden for weapons nothing reloads (Gold Lugers, rocket and
  linear launchers) and with unlimited ammo; 0 shown in red.
* **Round colours**: with the grenade launcher and the bow gun, both counts (loaded and spare, in both styles) take
  the colour of the rounds loaded, as their inventory icons show them: acid rounds gold, flame rounds orange (not their icon's red: an empty count is red), gas
  rounds green, gunpowder arrows orange; plain grenade rounds and arrows (grey icons) stay white. A count of 0 is
  red all the same. No other weapon has a choice of rounds (`bhSearchBullet` only tells these two apart).
* **The icon**: the inventory's (ITEM AFS file 145, textures 3 and 4, cells as `sub1.c ItemSet` and the trade
  screen pick them, `trade_glue.c pc_item_icon_cell`), read once when the HUD first shows, its dark blue cell
  background left out, and made into the overlay's own texture: the game's texture memory is not touched. If the
  file cannot be read, the disc (or Minimal's counts) shows without a picture.
* **Co-op**: each player's own character (`ply`); no partner display.
* Per frame: a few table lookups and a scan of the bag; the overlay draws a handful of shapes. No allocations
  after the icons' one read.

## How the original camera works

* **Cuts** (`cut.c`): each room has `rom->cut_n` camera cuts (two versions `cam[camver]`).
  `bhCheckCut` (game.c `bhMainSequence`, after drawing) picks the cut whose floor area contains
  the player; `bhSetCut` loads its camera (`cam.px/py/pz`, `ax/ay/az`, `ln`, `pers`), fog, filter,
  the per-cut **hidden room parts** (`hidobj` -> `NJS_CNK_OBJECT.evalflags |= 8`) and hidden
  lights (`hidlgt`). `bhControlActiveCamera` follows the player inside tracking cuts. Rooms with
  `ts_flg & 0x200` also change the clip range per cut.
* Event cameras (`st_flg & 1`), first person and the sniper scope (`gm_flg & 0x40`,
  `st_flg & 0x800000`) and door transitions (`cb_flg & 1`) are separate paths. First person is the
  precedent for a free camera: it un-hides all room parts and sets `njClipZ(-1, -20000)`.
* **View** (`camera.c bhControlCamera`, before drawing): `njSetPerspective(cam.pers)` and
  `cam.mtx = T(0,0,-ln) Rz(az) Rx(ax) Ry(ay) T(-(p + of))`, plus the view direction `cam.v*` and
  eye `cam.wp*`. Everything 3D uses `cam.mtx`: drawing, billboards, model culling, 3D sound.
* **Projection** (`ps2_NaView.c`): `_nj_screen_.dist = 320 / tan(ang/2)` (horizontal FOV over the
  4:3 screen); culling cone, VU1 projection and clip volume follow (widened by `pc_hor_scale()` in
  widescreen). A different camera needs no change there.

## How the player moves, turns and aims

* `pad.c bhSetPad` (decomp) maps the DualShock 2 bits through the key type table into virtual bits
  `sys->pad_on/pad_ps`: `0x1` forward, `0x2` back, `0x4`/`0x8` turn, `0x10` ready weapon,
  `0x20`/`0x40` aim up/down, `0x100` fire, `0x200` examine, `0x400` run, `0x1000` cancel,
  `0x2000` map, `0x4000` status.
* `player.c bhControlPlayer` runs tank controls; turning adds a fixed rate to `plp->ay`
  (65536 = 360 degrees; forward = `(-sin ay, 0, -cos ay)`).
* Raising a weapon calls `bhSearchNearEnemy` (auto-aim: `plp->ayp`, `flg |= 0x100000`, `ay` turns
  to it over `yrct` frames). Aim pitch is three-way (45 degrees; `at_flg` 2 straight, 4 up,
  8 down), and enemies read it when they take damage ("Aim height" below). Firing casts a ray from
  `(px, py + 11, pz) + forward * (3 + r)` along `Rx(wax) Ry(ay)` against enemy capsules
  (`weapon.c bhCheckGunAtari`); the wall test (`bhCheckL2Wall`) uses the same direction from the
  muzzle on hand node 9 (about 3 units higher). Setting `ay` and `wax` towards the crosshair target
  therefore makes the game's own ray hit it.

## What hides room parts

* Third person draws every room part while its camera is active (`ps2_NinjaCnk.c
  pc_show_hidden`), except nodes without a model: they carry the hide flag for good (`bhSetCut`
  only changes it on nodes with a model; rooms 6/8, 7/25, 9/8 and 9/17 have such nodes). Room records with `flg 0x40000000` (drawn only in the cuts in `hide[0..3]`)
  are drawn too (`objitm.c`). Model culling uses the active view: the bounding-sphere test of
  chunk models (`njCnkDrawModelLocal`) is `view_glue.c pc_model_clip`, the sphere against the
  view's planes with a margin of half the view's half width and height, so room parts do not
  pop at the screen edges while turning (the original test ignores how far an off-axis
  sphere's outline reaches; see ARCHITECTURE.md "Widescreen").
* Rooms are modelled for their camera angles: from elsewhere some walls are missing, single-sided
  or untextured. See "Camera collision".

## Camera collision

The collision walls say where actors walk, not what is drawn. The camera's wall test
(`bhCheckL2Wall` with `0x400`, the bullets' test) skips odd wall types, and ceilings are in no
wall at all: in the vault under the palace dock's stairs (1/13, walls 70/71 its sides, type 1 of
room height; the ceiling only in the room model, 19.6 units at the crown, 10 at the sides) the
camera turned out through the sides and rose over the top, showing the vault from outside. So the
camera (`tps_glue.c view`) also tests the room model:

* **The room model as obstacle**: at the first camera frame in a room (`enemy_room_gen`) its
  object tree is walked as `njCnkEasyDrawObject` draws it (every part: third person shows the
  cuts' hidden ones), vertex chunks 51/41 into world space, strips 64..69 into triangles, without
  the alpha strips (`NJD_FST_UA`: railings, grates, glass, which the eye may pass), each part with
  a bounding sphere; 3000..5500 triangles per room. Rays test them from both sides (a single-sided
  surface seen from behind is what showed the outside). Heap, freed when the camera stops. A
  frame's camera costs about 0.05 ms.
* **Pivot**: a ray from the chest (8 units up) to above the head; a ceiling lowers the head point
  under it.
* **Shoulder**: the shoulder point is pulled in sideways from the head point before collision
  walls and the room model.
* **Arm**: the eye is placed on an arm towards the wanted eye, to the first wall or room part (a
  unit before it), and then nearer while the near plane would reach a surface beside, above or
  below it (its half width and height at 1 unit, widened in hor+ widescreen, plus a quarter
  unit). Walking, the arm starts a quarter of the way from the head to the shoulder point, so a
  shortened arm keeps the character in the picture beside the way ahead (sliding along the view
  ray, the character left the picture with the back to a wall); with free aim it starts at the
  shoulder point, so the screen centre stays on the crosshair's ray. The two blend as aiming
  starts and ends (0.35 a frame).
* **Easing**: the lowered pivot and the shortened arm go into the way at once (the view never goes
  through) and back out by 12% of the rest a game frame. Unobstructed the camera is the same as
  before (frame-identical in open places).
* No fade of room parts near the camera: with the eye kept in front of every room part on its
  way to the character, nothing of the room model is left between them, and fading the room's
  strips would need them drawn after the characters without depth writes (the native path draws
  in the game's order, the in-between images replay that order).

## Design

* **The cut system keeps running** (`bhCheckCut` unchanged), so doors, triggers and per-cut
  lights/fog keep working. A hook in `game.c bhMainSequence` before `bhControlCamera()` writes our
  camera into `cam.px/py/pz, ax, ay, az, ln, pers`, so `cam.mtx`, `cam.v*`, `cam.wp*` and 3D sound
  agree. Not applied with an event/fixed cut, first person/scope, door transitions or events
  (`cb_flg & 5`, `gm_flg & 9`); when it stops, `gm_flg |= 0x800` re-initialises the current cut
  and the room's clip range is restored.
* **Frozen cut camera**: messages, examine texts, pick-up prompts and menu fades clear
  `sys->sp_flg 0x40`; our camera stays active and holds still until it is back.
* **The cut camera underneath**: `bhCheckCut` leaves the cut's camera in `cam`, and the next
  frame's game logic reads it (gore sprites towards `-cam.v*`, `bhEff305/306` towards `cam.wp*`,
  3D sound). `tps_after_cut` (after `bhCheckCut`) puts our view back and clears `gm_flg 0x20`
  (the cut change that wipes lens blood). The cut camera keeps its own state (`cut_cam`):
  `tps_after_draw` puts it into `cam` before `bhCheckCut`, so a tracking cut eases on from where
  it was rather than from our view, as with the fixed cameras, and `tps_after_cut` keeps it with
  its view vector and eye. It is where the fixed camera would be (fog, below; the
  camera-relative fog of `flg & 0x40/0x80` measures its eye).
* Enhanced-mode interpolation: `pc_scene_id` ignores cut changes while our camera is active.
* Hooks: `bhSetPad` (third-person keys and mouse buttons as virtual bits); `bhControlPlayer` after
  the mode handler (mouse yaw into `plp->ay`; while aiming `ay`/`wax` towards the crosshair target,
  auto-aim turn cancelled); its `bhCalcModel(plp)` replaced by `tps_calc_model` (free-aim pose).
* Camera A (`g_tps.free_cam`): `tps_pad` turns W/A/S/D into "forward" in move mode (`mode0` 1; in a
  grab, `mode0` 4, they stay the game's four directions: the struggle, `zonzon.c bhEne_LeverCheck`, counts
  each new direction press 4 and each new run/fire/action/map press 3 off the hold, from `pad_ps`); `tps_player`
  turns `ay` towards camera yaw minus the keys' angle (not in the game's own turns or special
  moves, `mode2 > 13`); `tps_camera` adds the mouse X to the camera yaw. Pose, aim and co-op read
  `ay`/`wax`, never the camera.
* **Stairs and ledges** (the game's own moves, `mode2` 14..22: `bhCPM2_act_kdu`/`kdd` stairs,
  `dnu`/`dnd` climbing on or off a ledge; pushing, `psh`, moves the position every frame and the
  ladder modes are used by no room, ladders between rooms are door animations): these moves leave
  the player's position where the move started and add the motion's travel at once, the stairs
  every two steps (12 units on, 8 up or down), a ledge climb at its end; only the drawn model (its
  root, `owP[0]`) moves smoothly. Following the position, the camera stood still and
  then jumped (up to 14.5 units in a frame on stairs, 10 on a ledge). The camera follows the root
  instead (`follow`), less its offset when the move started, so it starts where the walking camera
  was; its height eases (0.35 a frame: the root bobs with each step and dips as the character
  crouches), and after the move the point followed eases back onto the position. The yaw is
  untouched (B eases behind the character as when walking, A and the gamepad keep theirs), walls
  pull the camera in as always. Largest camera move in a frame on stairs or a ledge now about
  2 units (walking: 1).
* Camera collision never feeds back into the aim: the crosshair ray starts at the wall-free
  shoulder point, and the camera position depends only on the player's position (and the eased
  collision state, "Camera collision").
* Mouse: SDL relative mode while third person is on, the window has focus and no overlay window
  is open, unless a screen with mouse support has it ("Mouse In Menus", `menu_mouse.c`
  `menu_mouse_cursor`). That screen flag never outlasts play: the game thread publishes each frame
  whether the player has control (`g_menu_mouse.play`: `pc_in_play`, not the co-op trade screen),
  and in play the mouse is the camera's whatever a screen left behind. A message's choices count
  as a screen only while the message shows (`st_flg` 0x200): puzzles that end their choice with
  `bhMesDispEndSet` on cancel (the Gold Luger room's switch panel, the office dial, the bio-lab
  keypad) leave `st_flg` 0x8000 and `mes_seln` set until the next message. Deltas are consumed
  once per game frame. Relative mode keeps the motion going past the screen's edges (Wayland:
  `zwp_relative_pointer_manager_v1` and `zwp_pointer_constraints_v1`, X11: XInput2). Where SDL
  has none (X11 without libXi, e.g. the 32-bit build without the 32-bit libXi) the motion would
  stop at the window's edge: on X11 the pointer is then held in the window and put back to its
  middle once it is a quarter of the window away (the warp's own motion is not counted). The log
  says once which it is: `mouse: look by relative mode (wayland)`, `... by centring the pointer,
  no relative mode (x11: ...)`, or `... by the pointer, no relative mode: it stops at the
  window's edges` (Wayland without those protocols). `RECVX_MOUSE_TRACE=1` logs each change
  (captured, cursor, menu, play, overlay, focus) and the look motion each game frame takes.

## Light and fog

With the fixed cameras each cut's atmosphere changes exactly when the picture cuts. With the
third-person camera the cut still follows the player underneath, so light and fog would
switch while walking.

**What a cut sets** (`cut.c bhSetCut`, `CAM_WRK` of `rom->cutp[ncut].cam[camver]`; counts over
all 205 rooms, camera version 0, from `pc/tools/rdx.py`):

| Setting | Where it acts | Rooms whose cuts differ |
|---|---|---|
| fog on/off (`flg & 8`) | `sync.c bhControlEOR` | 31 |
| fog colour (`fog_col`) | `njSetFogColor` | 110 |
| fog range (`fog_nr`, `fog_fr`, linear in view z) | `njGenerateFogTable3` | 172 |
| camera-relative fog (`flg & 0x40` near, `0x80` far): range shifted by eye minus cut camera base, every frame | `bhControlActiveCamera` | 82 |
| light set: lights 4.. hidden per cut (`hidlgt`); the first directional and first three point lights that are on fill the VU1 slots | `light.c bhControlLight` | 181 |
| point lights only if on screen (`flg & 0x10`) | `bhControlLight` | 9 |
| screen filter (`flg & 0x8000`, `fil_no`, `fil_rt`) | `effsub1.c bhEffFil` | 62 |
| under-water view: full-screen distortion (`flg & 0x400` -> `cam.flg 0x20`, room effect 110 type 1 `bhEff110`) | `gm_flg 0x100`: `bhDrawFullScreenRenderTexture` | 2 |
| `ts_flg & 0x200` rooms: view clip, background colour per cut | `event.c`, `ps2_event.c` | (third person keeps its own clip) |

Room ambient and lights 0..3 (muzzle flash, lighter, ...) do not change per cut.

**Smooth** (default; ini `tps_atmos` 1; 0 = Original, per cut). `tps_atmos` (`game.c` after
`bhControlLight`) and `tps_filter` (`bhEffFil`) take the game's per-cut values as the target:

* A change in a frame where the cut changed (`cam.ncut`/`camver`) fades; any other change
  (scripts, flicker, muzzle flash, event fog) applies at once. Lights 0..3 are never faded.
* Lights: a weight per room light, 0 -> 1 in 24 game frames (0.8 s), applied to the values the
  game computed this frame. The target is what `bhControlLight` shows: the first directional
  light that is on and the first three point lights that are on. A light that is on behind those
  gets no weight: the palace main hall's normal version (RM_1020) keeps the red alarm light of
  its alarm version (RM_1021, `ev_flg` 181, which turns the room's directional lights off and the
  red one on) switched on behind the room's directional light, and it showed during every fade.
  The outgoing and incoming directional light cross-fade. A point light fading in waits for a
  free slot (at most three in use); meanwhile the outgoing ones fade twice as fast (a short dip).
  The on-screen test of `flg & 0x10` is not applied.
* Fog: density fades for on/off; colour eases (8% per game frame) and follows the denser fog
  faster; at a cut change the range eases from the one shown (the difference shrinks 8% per game
  frame), otherwise it follows "Fog like the fixed cameras" (below) every frame.
* Screen filter: alpha fades over 0.8 s. Not faded: the per-cut background colour of
  `ts_flg & 0x200` rooms.
* When our camera stops, lights are recomputed and the fog is re-applied (`gm_flg 0x10`).

**Fog like the fixed cameras** (both settings; per cut the range changes at once). The game's fog
is linear in view depth (`ps2_NaFog.c`: `njGenerateFogTable3` fills `fNaFogTbl` from the cut's
`fog_nr`/`fog_fr`, `njCalcFogPower` looks it up by density / depth; 883 of the 1000 cuts with fog
start it at the camera, a near value behind it). It was authored for the fixed cameras, which
stand far off; ours is close behind the player. Measured (`RECVX_ATMOS_TRACE`, the player's depth
from both cameras; same spot, our view along the fixed camera's): the player at 35 to 115 units
from the fixed camera, at 15 from ours, so the player had a quarter to a tenth of the fog (graveyard
0/2: 0.61 fixed, 0.17 ours; Antarctic exterior 6/0: 0.62, 0.07) and the scenery around them as
little. Not the cause: smooth's range was the cut's own (no averaging), its table was made every
frame, and the field of view does not enter (the depth is the view's z).

`tps_atmos` therefore moves the range towards our camera by the player's depth from the cut
camera (`cut_cam`, above; the camera-relative shift of `flg & 0x40/0x80` included, `cam.fog_*`)
less their depth from ours: the player gets the fog the fixed camera gives them, what is near
them about the same, what is farther more, as the fixed camera would show the same surfaces
from a view along ours. The shift is divided by `pc_fog_scale()` (Fog intensity stretches all
depths), so the option scales it as before and the player's fog matches at any setting. A near
value that ends up behind our camera means fog from the camera on, which `njGenerateFogTable3`
cannot express (it starts the fog at the camera then); `fog_table` fills the table itself. The
fixed camera, events and first person keep the game's fog.

Result (`scratch/tpsfog`, not in the repository): the fog fraction of the whole picture, from two
renders of the same frame with white and black fog, averaged 0.50 fixed, 0.24 before and 0.56
after over ten matched views in 0/2, 0/5, 0/6, 4/5 and 6/0; at Fog intensity 50 (graveyard) 0.28
fixed, 0.12 before, 0.31 after. Our view shows more of what lies beyond the player, so a picture
can come out a little foggier than the fixed camera's. Rooms that use black fog as darkness (the
barracks 0/6) get as dark around the player as with the fixed camera, and farther away darker.

**Under-water views** (both settings). Cut flag `0x400` marks a cut whose camera looks in from
under the water: only the submarine dock (RM_4030 and RM_8050, cuts 0, 2 and 5 of 6, whose
cameras sit in the water outside the windows). `bhSetCut` turns it into `cam.flg 0x20`; the
room's effect 110 of type 1 (`effsub1.c bhEff110`) follows it every frame: the frame is drawn
into a render texture (`StoreRenderTex`) and back as a waving 16x16 grid
(`bhDrawFullScreenRenderTexture`, `gm_flg 0x100`), stretched to 1.25 times the height. That
look belongs to the fixed camera's place; ours is always in the room's air (there is no
diving), so while it is the view (`tps_own_view`, asked before `tps_camera` takes over that
frame) the effect stays off. `cam.flg` itself is unchanged, so the fixed camera, the F5
toggle, events and first person show it as the original. Effect 110 of type 0 (room 1/5) does
not follow the cut and is unchanged. The other per-cut screen layer, the
camera vignette (`fil_no`), is a lens effect of every camera and stays (above). `RECVX_ATMOS_TRACE`
shows the cut's flag (`eff110`) and whether the distortion is drawn (`drawn`).

## Effects (blood, hits)

* Creation does not depend on the camera (`bhEne01_SetBlood`, `bhEne_SetBlood*`,
  `bhSetGunSplash`). Drawing uses `cam.mtx`; the camera-dependent parts are the cut camera values
  seen by game logic (`tps_after_cut`) and the lens blood (`bhEff301`, follows our camera).
* Culling: `njDrawTexture3DEx` drops a quad with a vertex behind the camera or all vertices
  off screen (`_Clip_Screen`); its window is widened by `pc_hor_scale()` like the clip volume,
  so effects in the widescreen margins are drawn. Particles and the ordering table cull nothing.

## Free-aim pose

* The weapon motions (file `wpnr_no + ply_id*30 + 20`, motions 100+: 100 raise, 101 fire, 104
  hold, 116 reload, up/down at +5/+10) lack up/down variants for some weapons. Free aim keeps the
  straight pose (`tps_pad` clears the up/down bits) and `tps_calc_model` runs `bhCalcModel`,
  turns the world matrices of nodes 2 (spine) and 3 (chest) by half the pitch each about the
  model's x axis, marks both `O_WORK flg 1` and runs `bhCalcModel` again, so arms, head, hair and
  weapons follow. Node angles are untouched (no feedback into the motion blend). The bend eases in
  and out (0.35 per frame).
* The pitch is measured from the weapon hand (node 9) of the unbent pose to the target. Muzzle
  flash, knife hits and attachments use the bent matrices; the shot ray is the game's (`wax`).
* **Shots on walls** (`aim_at_crosshair`): enemies are aimed from the enemy-test origin (11 units
  up); when the crosshair target is a wall, the aim starts at the muzzle, so wall hits land on the
  crosshair.
* **Another model as "Character Model"** ([ACTORS.md](ACTORS.md) "You appear as"): the weapon is drawn
  in the model's hand, so the bend's pitch is taken from there (`actor_aim_offset`: drawn minus
  real hand, in the frame of the real chest). The shot stays the real skeleton's
  (`actor_hands_back`). With the retargeting ([ACTORS.md](ACTORS.md) "Retargeting") the pitch is
  then solved on the weapon as it will be drawn (`actor_aim_hand`: the drawn hand's position and
  rotation in the frame of the real chest, which the bend turns): up to four steps of bend, measure
  the barrel's pitch against the line from its muzzle to the crosshair target, correct. The barrel
  runs from the muzzle (`wp_fps1`) on to `wp_fps2` where that point lies beyond it (the grenade
  launcher's, 45 degrees off the hand's x axis), else along the hand's x axis (the other weapons:
  their second point is the muzzle again, on that axis, unset or the rocket launcher's back end).
  Measured on the x axis, the grenade launcher was held 44 degrees up with any model. The bend
  swings a hand far from the chest (a tall model's) off the line the unbent pose measured; the drawn
  barrel now stays within about 0.35 degrees of the target (before: up to 1.5 degrees on a far wall,
  11 on a near ceiling). The camera's height, shoulder offset and distance scale with the model's
  head height (`actor_cam_scale`). Nothing changes without a model.
  `actor_aim_hand` is the hand as drawn in the previous tick, so the solve runs only while the aim
  pose stands still: the weapon raised (`mode2` 65) for two ticks without a motion blend, never
  for the knife (it has no barrel). Its correction to the hand's pitch eases in (0.35 per frame)
  and is kept through raising, shots, recoil and slashes. Solved every tick on a moving hand, it
  bent the upper body back and forth from one tick to the next (the twitch when raising a weapon,
  firing or slashing). A step that does not bring the barrel closer to the line ends the solve with the best
  step so far: for a target a few units from the muzzle (an enemy stepping into the crosshair) each
  step moved the muzzle as much as the line, the solve swung to 50 degrees and the upper body jumped
  up for a tick and settled back.
* **The sniper rifle aimed normally** ("Aim Scoped Weapons Normally") on another model: its muzzle point is at 6.15, 0,
  -6.16 in the hand's frame (the rifle is held at 45 degrees to the hand's x axis, as the grenade launcher) and it has no
  second point, so the solve measured the x axis and held the drawn rifle 45 degrees up with every model (Steve, Wesker,
  the cutscene models, Alexia, imports); Claire herself (no model) was level. A weapon without a second point beyond the
  muzzle whose muzzle lies far off the x axis (more than 3 units out, sideways more than 0.7 of that: only the sniper
  rifle) is now measured along the line from the grip to the muzzle. The bow gun's point at 1, 0, -1 is beside the grip,
  not on its bolt: measured towards it the bow gun pointed down, so it stays on the x axis. Frames with every other
  weapon (and Claire with the sniper rifle) are identical to before.
* Sniper rifle and linear launcher switch to the game's scope (first person, [Scope](#scope)); no bend.

### Aim height

The enemies' damage code reads the player's aim height (`plp->at_flg & 0xE`), not only where
the shot went: zombies and the anatomist lying on the ground (`en01.c`/`en26.c`, `exp0 + 0x44 &
0x40`), a knocked-down Hunter (`en05.c`, motions 37/38) and Cerberus and Bandersnatch in one of
their states (`en04.c`, `en09.c`) take no damage from a straight shot (the bow gun and the
grenade, rocket and linear launchers excepted); a shotgun or grenade launcher blows a zombie's
head only aimed up at close range. In the original you aim down at a crawling zombie. Free aim
kept the straight pose and with it the straight aim height, so its hits on lying or crawling
zombies were thrown away.

* `aim_at_crosshair` sets the aim height from the free aim after the mode handler: up when the
  shot rises more than 22.5 degrees (half the original's 45), down when it drops more than that or
  goes at anything lower than 6 units above the player's floor (a crawling zombie, legs, the
  floor), else straight. The enemies read it on their next step (`bhControlEnemy` runs before
  `bhControlPlayer`).
* `tps_player_mode` (a hook before the mode handler in `bhControlPlayer`, and when third person
  stops) puts it back to straight, so the weapon modes keep the straight motions and the shot
  (`bhCheckGunAtari` copies `at_flg`) keeps the straight test; an enemy that cleared `at_flg`
  meanwhile (grabs) is left alone.
* With "Aim Assist" the game's own aim height plays: W / S press the up/down bits as the
  d-pad does (`0x21` / `0x42`).

### Dual weapons

The Gold Lugers and the sub machine guns (`WpnTab flg 0x800`, `playpch.c`) fire one shot per arm:
the right (hand 9) along `ay + arm_dr`, the left (hand 13) two ticks later along `ay + arm_dl`,
each from its own muzzle (`CheckGunHit`), and `PlyPchMain` turns each arm by `arm_ar` / `arm_al`,
eased towards those. The game sets the two offsets only at its lock-on (`SetLockOnDirection`:
raising the weapon, L1): with two enemies in front it turns the character between them and gives
each arm one. Free aim then turned the character to the crosshair and the offsets stayed, so the
arms were held outwards (20 and 27 degrees with a second zombie 45 degrees to the left) and both
shots went past the zombie under the crosshair, which took no damage.

Free aim now sets them every tick (`dual_aim`, after `aim_at_crosshair`; not while lowering, mode2 68):

* One arm aims at the crosshair target. The other aims at the nearest other enemy within 45 degrees
  of the crosshair direction and 15 degrees of its pitch, in the weapon's range, that the game's own
  search would take (alive, targetable, not hidden or behind a wall from that arm's muzzle,
  `bhSearchEnemy`'s tests) and that takes the same aim height as the crosshair target (one pitch,
  `wax`, and one aim height, `at_flg`, serve both arms). The arm on that enemy's side takes it, as
  the game gives the left arm the enemy further left; the head follows the other one (`hed_rate`).
  The enemy of the last tick is kept while it stays within 1.15 times those limits, so two enemies
  at the same distance or at the edge do not take turns (only from one aiming tick to the next in
  the same room: after a gap, a room change or another weapon the choice starts afresh).
* Without such an enemy both arms aim at the crosshair target, so the guns converge to the front.
* Each arm's yaw is taken from its own muzzle (last tick's hand, turned with the character since)
  and kept within 45 degrees; the arms ease there a third of the way per tick (`count` 3).
* Shots therefore go where each arm points; the pitch, bend and aim height are the crosshair
  target's as for single weapons, so lying zombies are hit the same way. The fixed cameras and
  "Aim Assist" with the mouse keep the game's own dual targeting.
* With [Precise Shots](#precise-hits) the other arm takes that enemy only if its own shot, turned to it,
  would hit it (`dual_aim`, `pc_dual_take`): the ray `CheckGunHit` casts, from that arm's muzzle at
  chest height along `Rx(wax) Ry(ay + its yaw)`, must enter the enemy's joint volumes before any other
  enemy's and before a wall. A second enemy beside that ray (other height or distance than the
  crosshair target, as the pitch is shared), behind another or behind a wall is not taken, and both
  arms aim at the crosshair. Shots: the arm at the crosshair is tested along the crosshair's ray, the
  turned arm along its own ray (`pc_precise_hit`: the shot's yaw `way` is the turned arm's).
  Measured (two zombies spawned in 3/0, SMG and Gold Lugers): 15 degrees apart the other arm turned
  23 times and hit the second zombie 26 times along its own ray; with the second zombie at a lower
  pitch, never; beyond 45 degrees, never. Off: as before Precise Shots (pose and health traces
  identical to that build). The fixed cameras run none of this: dual-weapon runs with one and two
  zombies are frame- and health-identical to v0.6.0.
* Co-op: each arm's hits reach the partner as any hit (`EV_ENE_HIT` per enemy hit, with the aim
  height). The partner draws our motions and our aim pitch (the bend, [COOP.md](COOP.md#pose-and-the-partners-model)),
  without the arms' turn.

## Moving while aiming

Setting "Move While Aiming" (THIRD PERSON page, ini `tps_aim_walk`, off by default). In the original you stand
still while the weapon is raised and while reloading. With it on, in third person:

* **When**: the weapon raised with free aim (every weapon, the knife and the quick knife; not with "Aim Assist"
  and the mouse or Classic gamepad controls: the lock-on, whose W / S aim up and down), firing, slashing, a shot's follow-up motion, the reload (raised, and
  the reload of a lowered weapon, [Gamepad](#gamepad) "Reload"). Not while lowering it (mode2
  68), nor in the scope (sniper rifle, linear launcher). Hits, grabs and damage end it at once, as they end the aim.
* **Input** (`tps_pad`, `pad_sticks`): W / A / S / D, or the left stick (both gamepad schemes; linear past its dead
  zone, so half pushed walks at half speed), towards their direction seen from the camera, as camera A walks. While
  it is on they no longer reach the game's directions (its turn while aiming, the arrows' and Classic's stick bits:
  free aim already overrode them); the left stick no longer moves the crosshair (the d-pad still does). The aim
  stays on the crosshair (`aim_at_crosshair` after the step).
* **Speed and step** (`aim_walk`, after the mode handler in `bhControlPlayer`): the game's walk (`PlMtnAct` walk:
  motion 0 / 1 by `wpntp`, 2 / 3 hurt) or its backward walk (16..19) at 0.6 of its frame rate, moving by its
  travel per frame (`PlyTrsZ` through `bhGetTransZ`) times 0.6, so the feet keep step: about 0.23 units a frame
  forward or sideways (the walk: 0.39), 0.16 backwards (the game's backward walk: 0.27). In water 0.8 of that, as
  the walks. Footsteps play on the walks' frames (`PlFootSnd`, and `stflg 0x200`: enemies hear them). The game's
  wall, enemy and floor checks run after it as for any step (`flg 0x10`, `bhCheckEnemies`, `bhCheckFloorP`):
  walls, boxes and enemies stop the character, floors and slopes carry it. Stairs are climbed only with the weapon
  down (the climb is the game's own move): with it raised they stop the character like a wall. Doors and
  examining need the action button, which fires while aiming, so nothing is opened by walking into it.
* **The feet**: the weapon modes keep the feet where they stand (`flg 0x40000`: `bhFixPosition` moves the
  character so the drawn foot stays put). With the legs walking that pulled the character back each step, and
  lowering the weapon, which sets it again, slid it by a stride. It is cleared while the legs are blended in and
  set again a tick after they are out, if the weapon is still raised.
* **Legs and upper body** (`tps_legs`, from `tps_calc_model` in place of `bhCalcModel`): after the weapon motion
  is posed and computed, its upper body's world orientation is kept (node 2, spine, as a world matrix: chest, arms,
  head and weapons hang from it), the hips and legs (nodes 0, 1, 14..21) are posed from the walk (`bhSetMotion`
  on a copy of the work, so the weapon motion's frame and blend stay), blended in and out over about 6 ticks,
  and the tree is computed again (`O_WORK flg 1` on the root, turned, and on node 2). The node angles are put
  back: the game's motion state never sees the legs. Free aim's bend (`bend`) then keeps the hips and legs as
  they are (`flg 1` on them too; identical when no legs walk). Forward: the walk; backward (more than 115 degrees
  off the facing, back to forward under 100): the backward walk; sideways: the walk with the hips turned towards
  the movement, at most 55 degrees off the aim (the feet slide the rest), as the backward walk's do for the back
  diagonals. The upper body keeps the aim, shots and recoil, the knife's slashes and the reload as their motions
  have them.
* **Other models**: "Character Model" with the retargeting reads the posed matrices, so it walks as well; a
  gender-matched pose (another set's motions, `actor_glue.c shadow_step`) plays the same walk from its own set
  under its motion. Steve and Wesker (Battle Game) walk with their own sets.
* **Co-op**: the pose sends the walk (`Pose.legs`, `legs_frm`: which walk, its frame, the hips' turn; protocol 37,
  [COOP.md](COOP.md)); the partner's model plays it under the weapon motion the same way. Position and aim pitch
  arrive as before.
* Off, the fixed cameras, the scope: unchanged (frame-identical runs aiming, walking, firing and reloading).

### Fixed cameras

Setting "Move While Aiming (Fixed Cameras)" (CONTROLS page, ini `fixed_aim_walk`, off by default; the new menu: GAMEPLAY >
COMBAT, beside "Move While Aiming (Third Person)", the row above). A setting of its own: the fixed cameras' aim has its
own controls (the directions turn and tilt it), so walking takes them over, which players of the original may not want
with the third-person option on.

* **When**: as in third person, without the free-aim condition (the game's lock-on is the fixed cameras' aim): the weapon
  raised (`mode1` 1; every weapon, the knife, the quick knife, the dual weapons' `mode2` 164 / 169), firing, slashing,
  the reload (raised or of a lowered weapon). Not lowering it (68), nor the scope (71), nor hit or grabbed (`flg 6`),
  nor in third person, menus, events or the co-op trade screen (`modern_glue.c aim_walk_ok`). Free Aim (E / LT,
  `pad_free_aim`) is the same aim without the lock-on's turn, so it walks too.
* **Input** (`modern_glue.c aim_walk_pad`, from `modern_pad` in `bhSetPad`, for every scheme):
  * Classic, and Combined's d-pad: up / down (`0x1` / `0x2`, the left stick's too) walk forward / back along the
    facing; their aim-up / aim-down bits (`0x20` / `0x40`) are dropped while they walk; left / right keep turning
    the aim (`0x4` / `0x8`, the weapon modes' own turn), so up + left walks an arc. Tank controls: forward is where
    the gun points, as the walk is where the character faces.
  * Modern, and Combined's stick and arrow keys: towards the direction on screen (`modern_target`, held across a cut
    as the walk, `modern_hold`), any way from the facing; the facing stays (the lock-on and the change of target
    still turn it); all direction bits are dropped. The stick's length scales the speed.
  * Run held (`0x400`): nothing walks and the pad stays as it is, so the directions turn and aim up / down as in the
    original (also the quick-turn row, which is back + run). Run does nothing with the weapon raised otherwise.
  * The right stick (`modern_glue.c rstick_aim`, after the above) turns and aims up / down in every scheme, walking
    or not; see "Right stick aim" below.
* **The walk** is third person's (`tps_glue.c aim_walk` through `tps_aim_walk_fixed`, from `modern_player` after the
  mode handler, each tick without third person): speed, the walks' motions and travel, footsteps, the feet's
  `flg 0x40000`, the game's wall / enemy / floor checks; the legs are drawn by `tps_legs` after the player's
  `bhCalcModel` (`player.c`, the fixed cameras' branch; nothing while no legs walk). Co-op sends them as before
  (`Pose.legs`): the partner sees the walk under the aim (checked: host Classic with a handgun, the guest's view).
* Checked (headless, 1/5, `RECVX_TPS_TRACE=1` "aimwalk" lines and frame dumps): Classic forward, back, the turn, an arc,
  firing and the reload (empty magazine) while walking; Modern right, down, left, up (also across a cut) with the
  shotgun; Combined with the arrow keys, Free Aim and the sniper rifle aimed normally; the bow gun, the knife, the
  grenade launcher, the Gold Lugers, the sub machine gun and the rocket launcher. Off: frame-identical to v0.8.0
  (`layout_check.sh`).

#### Right stick aim

With the weapon raised in the fixed cameras (`mode0` 1, `mode1` 1, the scope too (not checked); not in third person, where the
right stick is the camera and the crosshair, nor while the weapon wheel is up, whose button is the stick's click),
the gamepad's right stick gives the d-pad's aim input (`modern_glue.c rstick_aim`, the last step of `modern_pad`;
the game itself reads only the left stick, so the right one did nothing there before). With Move While Aiming
(Fixed Cameras) it turns while the left stick walks; without it, it turns and tilts the aim as the left stick
and the d-pad do. Keyboard and mouse are unchanged; co-op sends the pose as before.

* **Turn**: the weapon modes' own turn bits (`0x8` right, `0x4` left; each mode turns by its own rate, 2.4 degrees
  a tick for the guns), so every mode keeps its rules. The game's turn has no clean variable rate (`rtspd` follows
  the stick only with `gm_flg 0x40`), so the stick sets the bit on a share of the ticks: past the dead zone
  (THIRD PERSON's Camera Dead Zone, `pad_dead_look`), rescaled 0..1, added up each tick, a bit whenever the sum reaches 1.
  Fully pushed it is the d-pad's turn; halfway, half its rate on average.
* **Up / down**: pushed past half, aim up (`0x20`) / aim down (`0x40`), as the d-pad (not inverted by Invert Y).
* Checked (headless, `RECVX_VPAD` `rightx` / `righty` / `lefty`, `RECVX_MODERN_TRACE=1` "modern: aim" lines with
  `ay`, 0/7 with the handgun): right fully turns -2.4 degrees a tick, as d-pad right; `rightx=0.4` (0.29 past the
  dead zone) a tick in three or four; walking with the left stick (Classic, Modern) while turning; aim up and down.
  Option off and no right stick: frame-identical to before (`identity_check.sh` play, door; `layout_check.sh`; a
  run with a gamepad on the left stick).

## Scoped weapons aimed normally

Setting "Aim Scoped Weapons Normally" (GAMEPLAY page, ini `scope_normal`, off by default; the new menu: GAMEPLAY >
COMBAT). The sniper rifle (weapon 13) and the linear launcher (18), `WpnTab flg 0x20`, raise into the scope
(`bhCPM2_act_suw` -> `mode2` 71, `bhCPM2_act_scp`), reload back into it (`bhCPM2_act_rld`) and set the cut camera
up again when lowered (`bhCPM2_act_wre`, `pt_flg 1`). With the setting those three checks read `pc_scoped()` (false),
so the weapons go the other weapons' way: the aim poses (`PlMtnWpn` 104 / 109 / 114: both weapon files have the
straight, up and down aims and the shots 101 / 106 / 111, and the reload 116, as the other rifles), the shot
`bhCPM2_act_wpn` -> `bhCPM2_act_atk` (`mode2` 69) with the weapon's own effects, sounds, ammo and damage: the sniper
rifle's hitscan (`flg 0x10000000`, `bhCheckGunAtari`), the linear launcher's beam (`bhCPM2_act_wpn` case 18, the
game's own branch). The lowered weapon's reload (`reload_glue.c`) is allowed then too. Off: the scope as before.

* **The sniper rifle's shot**: its ray is thin (`flg 0x8`: the enemy's joint capsules, made for the scope's exact aim)
  and starts at the chest, while the lock-on (`bhCalcLockEneYR`) turns the facing for a hand gun's wide cone: the ray
  passed the enemy 4 to 6 degrees off and missed (a zombie at 25 units: every shot). With the lock-on (fixed cameras;
  third person with Aim Assist and the mouse; not Free Aim) `pc_scoped_aim` (`bhCPM2_act_atk`, before
  `bhCheckGunAtari`) turns the ray to the middle of the enemy locked on, when it is within 20 degrees; the aim height
  stays the player's (up / down). Free aim in third person: the crosshair's ray (Precise Shots) as for the other rifles.
* Checked (1/5, a spawned zombie at 25 units, `RECVX_ENEMY_TRACE`): fixed cameras, Classic: the normal aim pose, two
  sniper shots (120 -> 40, killed); the linear launcher's beam kills it with one; third person (Precise Shots, the
  crosshair on it): 120 -> 40 -> 15; the sniper rifle's reload while walking, back into the aim. Co-op: the partner
  plays our motions by number, so it sees the aim poses (nothing on the wire changed).

## Precise hits

Setting "Precise Shots" (THIRD PERSON page, ini `tps_precise_hits`, on by default). Off, and with the
fixed cameras, the game's test as before (frames identical to the build without it).

**How the game hits** (`weapon.c bhCheckGunAtari`, measured with `RECVX_TPS_TRACE=2` at a zombie
spawned in the lift hall 3/0, 10 to 40 units away): the shot is a capsule from the player's chest
(`py + 11`, 3 + `r` ahead), `r` = 2 units plus `rn` per unit of distance, at most `rmax` (handguns
and sub machine guns 0.4 / 4, the magnum 0.2 / 1, the shotgun 0.3 / 40), tested against the enemy's
one hit capsule (`watr`: for a zombie the whole body, 2.5 units thick). The joint damaged is the
bone nearest the point where they touch, so the game does know head, arms and legs, but from where
the cone touched the big capsule, not where the shot went. There is no lock-on in free aim, but the
cone does the same: with the crosshair beside a zombie's body (the gap between the crosshair's ray
and the nearest part of the body, the volumes below), the handgun hit 64 of 66 shots within 0.5
units, 60 of 69 at 0.5 to 1, 57 of 68 at 1 to 2 and 15 of 23 at 2 or more. Only the
sniper rifle and the bow gun (`WpnTab flg 0x8`) test the enemy's joint capsules with a thin ray.

**On** (`tps_glue.c pc_precise_hits`, `pc_precise_hit`, `pc_ray_capsule` in `pc_rules.h`), for the
player's hitscan shots (`WpnTab flg 0x10000000`, not the projectiles `0x20000000`) with our camera
and free aim (not "Aim Assist" with the mouse: its lock-on needs the wide test), and in the scope:

* **The ray**: the crosshair's (from the shoulder point along the view, to the first wall; cast by
  `aim_at_crosshair` the tick before, which turned `ay` / `wax` to it), as seen. The game's ray starts
  at the chest, lower and beside it, and crossed the crosshair's only at its target: aimed just past
  an enemy at a far wall it went through the enemy. In the scope the game's ray, which is the view's.
* **The volumes**: the enemy's joint table (`pp->cpcl`, the game's own for the sniper rifle and bow
  gun: capsules between two bones and spheres on a bone, on the bones as posed this frame, so they
  follow walking, crawling, lying and attacks). A zombie: hips to chest (radius 1.6), two chest
  spheres (1.8), neck (0.6), head (1.1), upper and lower arms (0.6, 0.5), thighs and shins (0.9, 0.8);
  the Tyrant 1 to 2.5, the Gulp Worm 5.5. Chosen over shrinking `watr`: the game already sized them to
  the models and they carry the joint. Enemies without a table (fish, ants, the Spotter, Alexia's
  second form, Alfred, the knights, the ceiling trap) keep their hit capsule, tested with the thin
  ray, the joint the game's nearest bone. The hit is the first volume the ray enters (exact
  ray-capsule test); its joint takes the damage, its entry goes to `cpcl_no` as in the game's test.
  The game's later checks stay: a wall between the gun and the point hit stops the shot.
* **Bats and moths** (types 7 and 6, `body_ray`): their tables hold only the body. A flying bat's is
  1 unit across (radius 0.5, 1.2 long: about 30 pixels of a 640-wide picture at 20 units from the
  camera) under wings 7 units from tip to tip; the moth's 1 to 1.4 under wings about 4 across. A ray
  that misses the table is also tested against their hit capsule (`watr`, `bhEne_SetWeponAtr`: the
  bat's from wing tip to wing tip, the moth's along its body, radius 2), thin, the joint the bone
  nearest the point as the game picks it: a shot on a wing hits. Still smaller than the fixed
  cameras' test (the same capsule plus the shot's cone of 2 units and more). The capsule is only read: only which enemy
  and joint are hit changes (their damage adds up all joints), not damage, AI or collision. Measured in 1/3 (its four bats and bats spawned every 90 frames 8, 12 and 18 units
  away; moths spawned in 6/3), the handgun aimed at the body's middle (`RECVX_TPS_AIM_AT=c0:side`)
  with the crosshair moved sideways (a tick passes between the crosshair's ray and the shot, so a
  fast bat is missed even when aimed at the middle):

  | beside the body's middle | 0 | 0.5 | 1 | 2 | 3 units |
  |---|---|---|---|---|---|
  | bats before | 32/50 (64%) | 29/81 (36%) | 33/89 (37%) | 17/94 (18%) | 1/84 (1%) |
  | bats now | 50/70 (71%) | 46/71 (65%) | 41/62 (66%) | 43/81 (53%) | 39/96 (41%) |
  | moths before | 10/17 (59%) | 10/23 (43%) | 5/30 (17%) | 2/39 (5%) | 1/34 (3%) |
  | moths now | 15/16 (94%) | 11/12 (92%) | 12/12 (100%) | 9/14 (64%) | 4/24 (17%) |

  The Spotter cannot be hurt. With the fixed cameras and Precise Shots off nothing changes (`layout_check.sh`
  identical; state logs of fixed-camera shots at bats in 1/3 identical).
* **Measured** as above with it on: 0 of 674 shots with the crosshair beside the body hit (0 to 0.5
  units: 0 of 131, 0.5 to 1: 0 of 223, 1 to 2: 0 of 244, 2 and more: 0 of 76); 70 of 75 on the body
  hit (the other 5: a wall between the gun hand and the arm hit). Lying zombies (0/6) and crawlers
  (legs shot off with the shotgun) are hit where aimed; the Tyrant, Bandersnatch and Cerberus on their
  bodies and heads, 6 units beside them not.
* **Shotgun** (weapon 11; the game tests one cone per enemy, with no pellets): the volume under the
  crosshair if the ray meets one, else the volumes 0.3 units wider plus 0.06 per unit of distance (3.4
  degrees either side), at most 3. Every enemy in it is hit, each with its own hit point, joint and
  distance (the game gave all of them the nearest one's).
* **Dual weapons**: the second gun turns to another enemy only when its own ray would hit it
  ([Dual weapons](#dual-weapons)); each shot tested along its gun's ray.
* **Not changed**: the knife (`bhCheckKnifeAtari`), the bow gun's arrows, the grenade, rocket and
  linear launchers (projectiles and blasts: `bhCheckFlyAtari`, `bhCheckBombAtari`).

**Heads.** A hit whose joint is the head does 150 % of its damage (`HEAD_DAMAGE`, `pc_precise_dam`) on
zombies and the anatomist (joint 11 / 13), Cerberus (5), the Bandersnatch (4), the Tyrant (5),
Alexia's first form (5) and Steve (5). Not: Nosferatu (its weak spot, below), Alexia's second and
third form, the Gulp Worm (its table already gives its head +30 %), the Hunter (head and chest are one
volume), types without a table. A zombie's head burst (`en01.c bhEne01_CheckExpHead`,
[ENEMIES.md](ENEMIES.md#head-blow-offs)) is the game's for weapons with flag `0x10` (magnum, shotgun,
sniper rifle, the Gold Lugers), but for a precise hit (`pc_precise_head`: the zombie's last gun hit was
precise, with this weapon) only that hit on the head counts: not head damage from earlier shots, the
magnum's near hit on the hips or chest or the shotgun aimed up within 10 units. Measured: the magnum
at the hips 14 units away burst the head with the game's test and does not with this; on the head
it bursts at 14 and at 27 units, the shotgun too. The grenade launcher and bow gun keep the game's rule.
With [Headshots & Piercing](#headshots-and-piercing) the rifles do more on the head, and a killing head
hit bursts a zombie's head in more cases.

**Blood at the hit.** A precise hit's blood comes from where the shot entered, on the joint it hit
(`zonzon.c bhEne_SetBlood` and `en01.c bhEne01_SetBlood` -> `pc_blood_at_hit`): the point in that joint's
frame, as the game already places the sniper rifle's and the bow gun's. The game puts it at a spot of the
enemy's blood table for the joint hit, which for a zombie's head and neck is on its chest (`en01prt_blood_tbl`
joints 10 and 11 link to node 9), and the spray of a killing hit or a shotgun hit on the chest or, for a
leg, the hips (`bhEne_SetBlood4` on node 9 or 1). Now the splash, the drops and the spray start at the
head, the arm or the leg hit, and the shotgun's or a kill's chunks from the hit point. Every enemy with a
blood table (zombies, Cerberus, the Bandersnatch, the anatomist, Steve and the others using
`bhEne_SetBlood`). Always on with Precise Shots: it shows where the hit was judged. The table's random
draws are still made and the hit's joint (`djnt_no`) is left as the game leaves it, so damage, AI and timings
stay the game's. A point more than 10 units from the joint (the magnum's piercing stores the nearest enemy's
point for the others) keeps the game's place. Without Precise Shots, with the fixed cameras and for blasts,
arrows and the knife, the game's places.

**Bosses.** Nosferatu (Battle Game 5/80): the sniper rifle on its core (volume 0) still does five
times the damage (`en15.c`, `cpcl_no` 0) and kills it as with the game's test. The final Alexia
(5/81) still falls to the linear launcher (a projectile, unchanged). The Gulp Worm (5/83) is hit
where it shows.

**Co-op**: the shooter decides as now and sends its damage per joint with `EV_ENE_HIT`; the flag
`COOP_HIT_PRECISE` (protocol 21) says its hit was precise, so the side running the zombie bursts its
head by the same rule (checked: the guest's magnum on the head bursts it on both sides, on the hips
it does not, with the guest's option off it does as before).

## Locational hit reactions

Setting "Locational Hit Reactions" (THIRD PERSON page, ini `tps_hit_react`, on by default). The game has
one hit reaction for a zombie wherever a shot lands: walking, a jolt of its spine over 8 ticks
(`en01.c bhEne01_SetMtn`, `rot_tbl`); heavier weapons its damage motions. With this on, in third person
(and its scope), a gun hit on a zombie's head, arm or leg also flinches that part:

* **Region**: the joint the shot damaged (`bhCheckGunAtari` -> `pc_precise_dam` -> `react_hit`): with
  [Precise Shots](#precise-hits) the volume the crosshair's ray entered; without it the volume under the
  crosshair if its ray meets the zombie's body, else the game's joint (the bone nearest where its wide test
  touched the body). Zombie skeleton (18 nodes, all looks): 10 neck and 11 head; 12..14 right arm, 15..17 left
  arm (shoulder, elbow, hand); 2..4 right leg, 5..7 left leg (hip, knee, ankle); the rest (0, 1, 8, 9: root,
  hips, spine, chest) torso.
* **The flinch** (`react_turns`): the head turns back along the shot about the neck and the head joint (0.3
  and 0.4 radians at the peak); the arm swings back along the shot and out to its side about the shoulder,
  the forearm further about the elbow (0.8, 0.6); the leg's knee buckles: the thigh forward and the shin back
  in the zombie's facing (0.35, -0.9). Up in 2 ticks, eased out by tick 10 (smoothstep), about the game's
  own jolt. A new hit restarts it (one region at a time per zombie). The torso keeps the game's reaction
  alone; no flinch on a zombie lying or crawling (its head not above its chest) nor on the head once it
  burst.
* **Drawing only** (`eneset.c bhDrawEnemy` -> `pc_hit_react`): after the zombie's node matrices are posed,
  the part's nodes (its subtree in the model's tree) are turned in world space for its draw and put back
  after it, as the head blow-off hides the head ([ENEMIES.md](ENEMIES.md#head-blow-offs)). Its linked
  parts on those nodes (caps on the head) turn with it, and so do the effects linked to them (the blood
  at the hit, [Precise hits](#precise-hits)): the nodes are turned the same way while the effects step and
  are drawn (`effect.c bhControlEffect`, `bhDrawEffect` -> `pc_hit_react_fx`, up to 8 zombies at once) and put
  back after. The hit tests an effect makes while they step (`weapon.c`: the bow gun's bolts in `bhCheckGunAtari`,
  `bhCheckFlyAtari`, `bhSetBowDamage`, the blasts' `bhCheckBombAtari`) take the turns off and put them back
  (`PC_UNFLINCHED`), so their hits, joints and damage are the game's (bolts at a zombie flinching from an earlier
  hit, as a co-op partner's: identical with the setting on and off, checked with the flinch stretched to 40 ticks,
  since one player's bolts come further apart than a flinch lasts). Each node's matrix is saved and put back whole (`node_mtx`; before, the copy took 64 bytes
  per node of the 80-byte node works, so the last nodes, the left arm's, kept the flinch until the zombie's
  next pose). The motion, the node angles, the hit volumes, damage,
  stun, damage modes, AI and timings are the game's: runs with the setting off and on are identical in every
  enemy step (hp, modes, motion and frame), hit and aim trace line (handgun on the head, arms and legs,
  Precise Shots off, shotgun, magnum, sub machine gun; to the zombie's death or head burst).
* **Co-op** (protocol 40): our hit goes to the partner as `EV_FX` `FX_REACT` (slot, region, shot direction;
  [COOP.md](COOP.md)); its zombie flinches the same way if its own setting is on and it plays in third
  person, whichever side runs the zombie. Checked both ways (host and guest shooting the head and an arm:
  every hit flinched on both sides).
* Zombies only (type 1, every look). Off, and with the fixed cameras: nothing changes.

## Headshots and piercing

Setting "Headshots & Piercing" (THIRD PERSON page, ini `tps_headshots`, on by default; in co-op the host's
choice, `OPT2_HEADSHOTS`). It changes the balance, in third person and its scope only (`tps_glue.c`):

* **Head damage** (with [Precise Shots](#precise-hits), `pc_precise_dam` -> `head_damage`): a precise head
  hit with the sniper rifle does 300 % of its damage (80 -> 240 on a zombie, which has 60, 90 or 120), with
  the assault rifle 200 % (8 -> 16); every other gun keeps Precise Shots' 150 %. Not on the bosses with a
  head joint (Alexia's first form, Steve, the Tyrant), which keep 150 %.
* **Head bursts** (`en01.c bhEne01_DmgCheck` -> `pc_burst_head` -> `pc_head_burst`): a precise head hit that
  kills a zombie bursts its head, through the game's own burst (hp -1, `exp0 + 0x78` = -1, effect 356 at the
  neck by `bhEne01_ExpHeadEffect2`, sound 4869; [ENEMIES.md](ENEMIES.md#head-blow-offs)), with the magnum,
  the Gold Lugers, the shotgun, the sniper rifle and the assault rifle. The game bursts a head only for its
  `0x10` weapons (magnum, Gold Lugers, shotgun, sniper rifle, grenade rounds, explosive arrows) and only on a
  zombie walking (`bhEne01_DmgCheckType00`, mode 1); with this a killing head hit also bursts it while the
  zombie staggers or falls from an earlier hit. The assault rifle is the one new weapon: a rifle round, but
  four to eight head hits a zombie, so only the killing one bursts. The handguns, the sub machine guns
  and the bow gun never burst a head (the game's choice, and their rounds are the lightest: 4 to 18 a hit).
  Hits on a zombie already dying burst nothing; the game's exclusions stay (model versions 31 and 42, a
  crawling or kneeling zombie, `exp0 + 0x40 & 0x80440000`). Other enemies: only the anatomist has a head
  burst in the game (`en26.c bhEne26_CheckExpHead`, the same weapons); it keeps the game's rule.
* **Piercing** (`weapon.c bhCheckGunAtari` -> `pc_pierce`): the sniper rifle's shot goes through enemies as
  the magnum's and the shotgun's do (`WpnTab` flag `0x80000000`): every enemy along it up to the first wall
  is hit, each with its own hit point, joint and distance, and the full damage. Walls stop it as the game's
  test does (the shot's length ends at the wall, `bhCheckL2Wall`, and a wall between the gun and an enemy's
  hit point, `bhCheckC2WallN`); only enemies are tested, never the player or the co-op partner. Not the
  assault rifle: full-automatic fire through a crowd would clear rooms the game meant to be fought.
* **Co-op**: the host's choice counts for both (`pc_headshots`, `Pose.opts2` bit 2, protocol 41). The shooter
  applies the head damage and the piercing and sends each enemy's damage as before (`EV_ENE_HIT`); the side
  running the zombie bursts its head by the same rule (`COOP_HIT_PRECISE`) and its burst reaches the partner
  as effect 356, as the game's bursts do. The blood is made by the side running the enemy from the hit point
  and joint in `EV_ENE_HIT`, and its effects reach the partner as the game's do, at the same joint.
* Off: the game's head damage (Precise Shots' 150 %), bursts and piercing: shooting runs to the zombie's death
  (handgun, magnum, shotgun, sniper rifle, assault rifle, sub machine gun, Gold Lugers; head, arms, legs, torso)
  are identical to the build without it in every enemy step, hit and aim trace line, the blood at the hit
  included; the fixed cameras frame for frame (`layout_check.sh`).
* **Checked** (lift hall 3/0, `RECVX_TPS_TRACE=2`): the assault rifle at a 120-hp zombie's head, 16 a hit,
  burst it on the eighth (it was staggering: the game's rule would not); the sniper rifle 240 on the head;
  one sniper shot along three zombies hit all three (off: the first); with the third zombie behind the wall it was not
  hit and one in front of it was; co-op both ways: the guest's and the host's assault rifle burst the head on
  both sides, and with the host's setting off the guest's hits did 12 and burst nothing although its own
  setting was on.

## Limits

* **Room geometry**: some corners have no wall, ceiling or back side; looking there shows the
  clear colour. With the back to a wall the camera comes close to the character's head (view and
  aim stay put). Alpha strips (railings, grates), models placed in the room (pushable boxes,
  items) and enemies do not move the camera.
* Aim poses: free aim bends the straight pose up to 60 degrees of pitch. No laser sight.
* Move While Aiming: sideways the hips turn at most 55 degrees and the feet slide the rest (the game has no
  side step); the upper body keeps the weapon motion's pose, so it does not sway with the steps. Not with "Aim
  Assist"'s lock-on (the mouse, Classic gamepad controls).
* The crosshair goes down to 60 degrees: from the shoulder (16.5 units up) it meets the floor
  about 9.5 units ahead, so a crawling zombie nearer than that cannot be put under it (the shot
  goes at the floor behind it; with "Precise Shots" off the game's wide hit test may still reach it).
* Co-op: enemies judge a hit with the aim height of the player they are after; the partner's
  stand-in carries none, so every hit counts on an enemy after the partner.
* Near walls: a wall closer than 40 units on the crosshair ray counts as 40 units away for the
  character's yaw/pitch (else the shoulder offset would turn it by tens of degrees). The shot
  itself goes from the muzzle to the crosshair's point (`pc_shot_ray`), so it lands there.
* **Wall hits** (`weapon.c bhCheckGunAtari`, `tps_glue.c pc_shot_ray`, `pc_shot_wall`): the crosshair's
  point is where its ray first meets a collision wall or the room model as drawn (stairs, shelves and
  ledges the collision walls leave out). A shot at a wall goes from the muzzle to that point, and its
  effect (sparks, dust, splash) is put there, also for a shot that misses the enemy under the
  crosshair, unless a collision wall blocks the muzzle's way first (a ledge or railing below the view:
  the effect stays on it). Before, the effect went where the ray from the muzzle met a collision wall:
  4.5 degrees beside the crosshair on average for walls within 40 units (the 40-unit target), and on
  the wall behind what the room model draws in front of it. Measured over 36 rooms with
  `RECVX_IMPACT_TRACE` (handgun, 16 shots per room at pitches -45..+30): the effect's angle off the
  crosshair from the eye, median 3.7 / 90th percentile 6.7 degrees before, 0.00 / 0.03 after. The
  enemies' hit test and range are unchanged; the room model does not stop shots (an effect only shows
  where a collision wall takes the hit: not on a floor or pit bottom the collision walls leave out).
* The crosshair marks the screen centre. Target selection uses enemy hit capsules and the
  room's collision walls, not every visible prop.
* Mouse turning rotates the character directly (no turning animation while standing). Not
  while climbing stairs/ladders, pushing or in other special moves.
* Events, cutscenes, door transitions, first person/scope and menus use the original camera;
  so does an event without its own camera (`mode0 == 7`, rare).
* Messages, examine texts, pick-up prompts and the fades to the inventory, map, files and
  options keep the third-person view; the camera holds still while the game is frozen.
