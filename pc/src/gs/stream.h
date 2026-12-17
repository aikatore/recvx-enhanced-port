/* GS command stream: game thread -> render thread, and frame interpolation (stream.c). */
#pragma once
#include <stdint.h>

typedef struct Frame Frame;

void     stream_init(void);
/* game thread */
void     stream_reg(int reg, uint64_t v);
void     stream_image(const uint8_t* data, uint32_t len);
void     stream_disp(uint32_t fbp, uint32_t fbw, uint32_t psm);
void     stream_tag(uint32_t mesh);                 /* following GS output belongs to this mesh (0: none) */
void     stream_strip(uint32_t strip);              /* ... and within it to this strip */
void     stream_tag_last(uint32_t mesh, uint32_t strip);   /* the primitive group just drawn belongs to this mesh and strip */
void     stream_tex_def_begin(uint32_t id, uint32_t tbp, uint32_t cbp, uint32_t image_pages, int flags);   /* flags: NTEX_FONT, NTEX_KEEP (textures.h) */
void     stream_tex_def_end(void);
void     stream_tex_bind(uint32_t id, uint32_t tbp, uint32_t cbp);
void     stream_tex_forget(uint32_t id);
void     stream_rtex_capture(uint32_t id, uint32_t fbp, uint32_t fbw, uint32_t w, uint32_t h, int wide);
void     stream_movie(uint32_t tbp, int index);    /* movie frame index is the texture at tbp */
void     stream_pic(const void* d, uint32_t len);   /* a room picture over the frame's image (gs.h GsPicDraw) */
/* a point the overlay draws at (the co-op name tag), kept with the frame being drawn: screen x, y
   (640x480) and view depth w, STREAM_PT_* (only the frame's last call counts; none: 0) */
enum { STREAM_PT_FRONT = 1, STREAM_PT_BEHIND = 2 };
void     stream_point(float x, float y, float w, int flags);
void     stream_submit(void);                       /* end of frame (buffer swap) */
#define  STREAM_CAM 20                              /* view_glue.c pc_frame_view: the frame's camera and projection */
void     stream_download(void* dst, uint32_t len);  /* StoreImage: waits for the pixels */
uint64_t stream_game_frames(void);
/* render thread */
/* the quit (host.c): the game thread stops for good at its next frame hand-off (or a wait for a free frame or a
   download); 1 once it has, 0 after timeout_ms (it is elsewhere, a long disc read) */
int      stream_park(int timeout_ms);
Frame*   stream_pop(int timeout_ms);
void     stream_release(Frame* f);
int      stream_is_partial(const Frame* f);
int      stream_queued(void);      /* render thread: a game frame waits to be executed */
void     stream_exec(Frame* f);
void     stream_note_upload(const uint64_t* pages);
int      stream_match(const Frame* prev, const Frame* cur);
void     stream_replay(const Frame* f, float t);
/* cur's stream_point at t (in-between frames): blended from prev's as the 3D is, while both are
   in front of the camera; prev NULL or t >= 1: cur's. Returns cur's flags (0: no point). */
int      stream_point_at(const Frame* prev, const Frame* cur, float t, float* x, float* y);
/* the third-person HUD (tps.h) as of frame f: what its images show (overlay_hud), not what the game thread has made since */
struct TpsHud;
const struct TpsHud* stream_hud(const Frame* f);
