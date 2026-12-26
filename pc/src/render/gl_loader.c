#include "gl_loader.h"
#include <SDL3/SDL.h>
#include <stdlib.h>
#include <string.h>

PFN_glGenTextures gl_GenTextures;
PFN_glDeleteTextures gl_DeleteTextures;
PFN_glBindTexture gl_BindTexture;
PFN_glTexImage2D gl_TexImage2D;
PFN_glTexSubImage2D gl_TexSubImage2D;
PFN_glTexParameteri gl_TexParameteri;
PFN_glActiveTexture gl_ActiveTexture;
PFN_glGenFramebuffers gl_GenFramebuffers;
PFN_glDeleteFramebuffers gl_DeleteFramebuffers;
PFN_glBindFramebuffer gl_BindFramebuffer;
PFN_glFramebufferTexture2D gl_FramebufferTexture2D;
PFN_glCheckFramebufferStatus gl_CheckFramebufferStatus;
PFN_glBlitFramebuffer gl_BlitFramebuffer;
PFN_glViewport gl_Viewport;
PFN_glScissor gl_Scissor;
PFN_glEnable gl_Enable;
PFN_glDisable gl_Disable;
PFN_glClear gl_Clear;
PFN_glClearColor gl_ClearColor;
PFN_glClearDepth gl_ClearDepth;
PFN_glDepthFunc gl_DepthFunc;
PFN_glDepthMask gl_DepthMask;
PFN_glColorMask gl_ColorMask;
PFN_glBlendFuncSeparate gl_BlendFuncSeparate;
PFN_glBlendEquationSeparate gl_BlendEquationSeparate;
PFN_glBlendColor gl_BlendColor;
PFN_glCreateShader gl_CreateShader;
PFN_glShaderSource gl_ShaderSource;
PFN_glCompileShader gl_CompileShader;
PFN_glGetShaderiv gl_GetShaderiv;
PFN_glGetShaderInfoLog gl_GetShaderInfoLog;
PFN_glCreateProgram gl_CreateProgram;
PFN_glAttachShader gl_AttachShader;
PFN_glLinkProgram gl_LinkProgram;
PFN_glGetProgramiv gl_GetProgramiv;
PFN_glGetProgramInfoLog gl_GetProgramInfoLog;
PFN_glUseProgram gl_UseProgram;
PFN_glDeleteShader gl_DeleteShader;
PFN_glGetUniformLocation gl_GetUniformLocation;
PFN_glUniform1i gl_Uniform1i;
PFN_glUniform1f gl_Uniform1f;
PFN_glUniform2f gl_Uniform2f;
PFN_glUniform4f gl_Uniform4f;
PFN_glUniform4i gl_Uniform4i;
PFN_glGenVertexArrays gl_GenVertexArrays;
PFN_glBindVertexArray gl_BindVertexArray;
PFN_glGenBuffers gl_GenBuffers;
PFN_glBindBuffer gl_BindBuffer;
PFN_glBufferData gl_BufferData;
PFN_glBufferSubData gl_BufferSubData;
PFN_glEnableVertexAttribArray gl_EnableVertexAttribArray;
PFN_glVertexAttribPointer gl_VertexAttribPointer;
PFN_glVertexAttribIPointer gl_VertexAttribIPointer;
PFN_glDrawArrays gl_DrawArrays;
PFN_glReadPixels gl_ReadPixels;
PFN_glPixelStorei gl_PixelStorei;
PFN_glGetError gl_GetError;
PFN_glGetString gl_GetString;
PFN_glFinish gl_Finish;
PFN_glFenceSync gl_FenceSync;
PFN_glClientWaitSync gl_ClientWaitSync;
PFN_glDeleteSync gl_DeleteSync;
PFN_glGetIntegerv gl_GetIntegerv;
GlCensus gl_census[GLC_N];
static int census_on;
static void census_install(void);

/* the framebuffer bindings (gl_loader.h), by a wrapper always put over glBindFramebuffer / glDeleteFramebuffers; a bind of
   what is bound is not passed on (as the other render state below) */
extern SDL_Window* g_window;
GLuint gl_fb_draw, gl_fb_read;
static PFN_glBindFramebuffer trk_BindFramebuffer;
static PFN_glDeleteFramebuffers trk_DeleteFramebuffers;
static void GLAPIENTRY t_BindFramebuffer(GLenum a, GLuint fb)
{
    if ((a == GL_READ_FRAMEBUFFER || gl_fb_draw == fb) && (a == GL_DRAW_FRAMEBUFFER || gl_fb_read == fb)) return;
#ifdef RECVX_IOS   /* no framebuffer 0 there: SDL's view has one of its own */
    trk_BindFramebuffer(a, fb ? fb : (GLuint)SDL_GetNumberProperty(SDL_GetWindowProperties(g_window), SDL_PROP_WINDOW_UIKIT_OPENGL_FRAMEBUFFER_NUMBER, 0));
#else
    trk_BindFramebuffer(a, fb);
#endif
    if (a != GL_READ_FRAMEBUFFER) gl_fb_draw = fb;
    if (a != GL_DRAW_FRAMEBUFFER) gl_fb_read = fb;
}
static void GLAPIENTRY t_DeleteFramebuffers(GLsizei n, const GLuint* fb)
{
    for (GLsizei i = 0; i < n; i++) { if (fb[i] == gl_fb_draw) gl_fb_draw = 0; if (fb[i] == gl_fb_read) gl_fb_read = 0; }   /* (deleting the bound one binds 0) */
    trk_DeleteFramebuffers(n, fb);
}

/* Render state set to what it already is: not passed to the driver. The renderer sets its whole state for every batch (a
   frame of the third-person spider room: ~270 batches, ~4900 state calls, ~430 of them changing something; on NVIDIA
   ~1.5 ms of the render thread). Wrappers always put over these pointers keep the state they set (gl_load: unknown, a new
   context); everything that sets it goes through them, except ImGui's own loader, which restores what it changes. */
static struct {
    GLuint prog, vao, abuf, unit, tex[8];
    uint8_t cap[6];                 /* blend, depth test, scissor test, cull face, clip distance 0, 1: 0 unknown, 1 off, 2 on */
    GLenum bf[4], be[2], df;
    GLfloat bc[4];
    GLint dm, cm, sc[4], vp[4];
} gs_st;
#define TP_N 4096
static struct { GLuint name; GLint v[4]; } tparm[TP_N];   /* min/mag filter, wrap s/t + 1 of texture `name` (0: unknown) */
static PFN_glUseProgram f_UseProgram_; static PFN_glBindVertexArray f_BindVertexArray_; static PFN_glBindBuffer f_BindBuffer_;
static PFN_glActiveTexture f_ActiveTexture_; static PFN_glBindTexture f_BindTexture_; static PFN_glTexParameteri f_TexParameteri_;
static PFN_glGenTextures f_GenTextures_; static PFN_glDeleteTextures f_DeleteTextures_; static PFN_glEnable f_Enable_;
static PFN_glDisable f_Disable_; static PFN_glBlendFuncSeparate f_BlendFuncSeparate_; static PFN_glBlendEquationSeparate f_BlendEquationSeparate_;
static PFN_glBlendColor f_BlendColor_; static PFN_glDepthFunc f_DepthFunc_; static PFN_glDepthMask f_DepthMask_;
static PFN_glColorMask f_ColorMask_; static PFN_glScissor f_Scissor_; static PFN_glViewport f_Viewport_;
static void state_unknown(void) { memset(&gs_st, 0xFF, sizeof(gs_st)); memset(gs_st.cap, 0, sizeof(gs_st.cap)); memset(tparm, 0, sizeof(tparm)); }
static void GLAPIENTRY f_UseProgram(GLuint p) { if (gs_st.prog != p) { gs_st.prog = p; f_UseProgram_(p); } }
static void GLAPIENTRY f_BindVertexArray(GLuint a) { if (gs_st.vao != a) { gs_st.vao = a; f_BindVertexArray_(a); } }
static void GLAPIENTRY f_BindBuffer(GLenum t, GLuint b)
{
    if (t != GL_ARRAY_BUFFER) { f_BindBuffer_(t, b); return; }   /* (the element buffer is the vertex array's) */
    if (gs_st.abuf != b) { gs_st.abuf = b; f_BindBuffer_(t, b); }
}
static void GLAPIENTRY f_ActiveTexture(GLenum u) { if (gs_st.unit != u - GL_TEXTURE0) { gs_st.unit = u - GL_TEXTURE0; f_ActiveTexture_(u); } }
static void GLAPIENTRY f_BindTexture(GLenum t, GLuint x)
{
    if (t != GL_TEXTURE_2D || gs_st.unit >= 8) { f_BindTexture_(t, x); return; }
    if (gs_st.tex[gs_st.unit] != x) { gs_st.tex[gs_st.unit] = x; f_BindTexture_(t, x); }
}
static void GLAPIENTRY f_TexParameteri(GLenum t, GLenum n, GLint v)
{
    int k = n == GL_TEXTURE_MIN_FILTER ? 0 : n == GL_TEXTURE_MAG_FILTER ? 1 : n == GL_TEXTURE_WRAP_S ? 2 : n == GL_TEXTURE_WRAP_T ? 3 : -1;
    GLuint name = t == GL_TEXTURE_2D && gs_st.unit < 8 ? gs_st.tex[gs_st.unit] : 0;
    if (k >= 0 && name && name != ~0u) {
        if (tparm[name % TP_N].name != name) { tparm[name % TP_N].name = name; memset(tparm[name % TP_N].v, 0, sizeof(tparm[0].v)); }
        if (tparm[name % TP_N].v[k] == v + 1) return;
        tparm[name % TP_N].v[k] = v + 1;
    }
    f_TexParameteri_(t, n, v);
}
static void tex_forget(GLsizei n, const GLuint* x)   /* new or deleted names: their parameters are the defaults again / gone */
{
    for (GLsizei i = 0; i < n; i++) {
        if (tparm[x[i] % TP_N].name == x[i]) tparm[x[i] % TP_N].name = 0;
        for (int u = 0; u < 8; u++) if (gs_st.tex[u] == x[i]) gs_st.tex[u] = 0;   /* (deleting a bound texture binds 0; a new name is not bound) */
    }
}
static void GLAPIENTRY f_GenTextures(GLsizei n, GLuint* x) { f_GenTextures_(n, x); tex_forget(n, x); }
static void GLAPIENTRY f_DeleteTextures(GLsizei n, const GLuint* x) { tex_forget(n, x); f_DeleteTextures_(n, x); }
static int cap_slot(GLenum c)
{
    return c == GL_BLEND ? 0 : c == GL_DEPTH_TEST ? 1 : c == GL_SCISSOR_TEST ? 2 : c == GL_CULL_FACE ? 3 : c == GL_CLIP_DISTANCE0 ? 4 : c == GL_CLIP_DISTANCE1 ? 5 : -1;
}
static void GLAPIENTRY f_Enable(GLenum c) { int s = cap_slot(c); if (s < 0 || gs_st.cap[s] != 2) { if (s >= 0) gs_st.cap[s] = 2; f_Enable_(c); } }
static void GLAPIENTRY f_Disable(GLenum c) { int s = cap_slot(c); if (s < 0 || gs_st.cap[s] != 1) { if (s >= 0) gs_st.cap[s] = 1; f_Disable_(c); } }
static void GLAPIENTRY f_BlendFuncSeparate(GLenum a, GLenum b, GLenum c, GLenum d)
{
    GLenum v[4] = { a, b, c, d };
    if (memcmp(v, gs_st.bf, sizeof(v))) { memcpy(gs_st.bf, v, sizeof(v)); f_BlendFuncSeparate_(a, b, c, d); }
}
static void GLAPIENTRY f_BlendEquationSeparate(GLenum a, GLenum b)
{
    if (gs_st.be[0] != a || gs_st.be[1] != b) { gs_st.be[0] = a; gs_st.be[1] = b; f_BlendEquationSeparate_(a, b); }
}
static void GLAPIENTRY f_BlendColor(GLfloat r, GLfloat g, GLfloat b, GLfloat a)
{
    GLfloat v[4] = { r, g, b, a };
    if (memcmp(v, gs_st.bc, sizeof(v))) { memcpy(gs_st.bc, v, sizeof(v)); f_BlendColor_(r, g, b, a); }
}
static void GLAPIENTRY f_DepthFunc(GLenum f) { if (gs_st.df != f) { gs_st.df = f; f_DepthFunc_(f); } }
static void GLAPIENTRY f_DepthMask(GLboolean m) { if (gs_st.dm != m) { gs_st.dm = m; f_DepthMask_(m); } }
static void GLAPIENTRY f_ColorMask(GLboolean r, GLboolean g, GLboolean b, GLboolean a)
{
    GLint m = (r != 0) | (g != 0) << 1 | (b != 0) << 2 | (a != 0) << 3;
    if (gs_st.cm != m) { gs_st.cm = m; f_ColorMask_(r, g, b, a); }
}
static void GLAPIENTRY f_Scissor(GLint x, GLint y, GLsizei w, GLsizei h)
{
    GLint v[4] = { x, y, w, h };
    if (memcmp(v, gs_st.sc, sizeof(v))) { memcpy(gs_st.sc, v, sizeof(v)); f_Scissor_(x, y, w, h); }
}
static void GLAPIENTRY f_Viewport(GLint x, GLint y, GLsizei w, GLsizei h)
{
    GLint v[4] = { x, y, w, h };
    if (memcmp(v, gs_st.vp, sizeof(v))) { memcpy(gs_st.vp, v, sizeof(v)); f_Viewport_(x, y, w, h); }
}
#define FILTER(name) do { f_##name##_ = gl_##name; gl_##name = f_##name; } while (0)

int gl_load(void* (*getproc)(const char*))
{
    int ok = 1;
    if (!(gl_GenTextures = (PFN_glGenTextures)getproc("glGenTextures"))) ok = 0;
    if (!(gl_DeleteTextures = (PFN_glDeleteTextures)getproc("glDeleteTextures"))) ok = 0;
    if (!(gl_BindTexture = (PFN_glBindTexture)getproc("glBindTexture"))) ok = 0;
    if (!(gl_TexImage2D = (PFN_glTexImage2D)getproc("glTexImage2D"))) ok = 0;
    if (!(gl_TexSubImage2D = (PFN_glTexSubImage2D)getproc("glTexSubImage2D"))) ok = 0;
    if (!(gl_TexParameteri = (PFN_glTexParameteri)getproc("glTexParameteri"))) ok = 0;
    if (!(gl_ActiveTexture = (PFN_glActiveTexture)getproc("glActiveTexture"))) ok = 0;
    if (!(gl_GenFramebuffers = (PFN_glGenFramebuffers)getproc("glGenFramebuffers"))) ok = 0;
    if (!(gl_DeleteFramebuffers = (PFN_glDeleteFramebuffers)getproc("glDeleteFramebuffers"))) ok = 0;
    if (!(gl_BindFramebuffer = (PFN_glBindFramebuffer)getproc("glBindFramebuffer"))) ok = 0;
    if (!(gl_FramebufferTexture2D = (PFN_glFramebufferTexture2D)getproc("glFramebufferTexture2D"))) ok = 0;
    if (!(gl_CheckFramebufferStatus = (PFN_glCheckFramebufferStatus)getproc("glCheckFramebufferStatus"))) ok = 0;
    if (!(gl_BlitFramebuffer = (PFN_glBlitFramebuffer)getproc("glBlitFramebuffer"))) ok = 0;
    if (!(gl_Viewport = (PFN_glViewport)getproc("glViewport"))) ok = 0;
    if (!(gl_Scissor = (PFN_glScissor)getproc("glScissor"))) ok = 0;
    if (!(gl_Enable = (PFN_glEnable)getproc("glEnable"))) ok = 0;
    if (!(gl_Disable = (PFN_glDisable)getproc("glDisable"))) ok = 0;
    if (!(gl_Clear = (PFN_glClear)getproc("glClear"))) ok = 0;
    if (!(gl_ClearColor = (PFN_glClearColor)getproc("glClearColor"))) ok = 0;
    gl_ClearDepth = (PFN_glClearDepth)getproc("glClearDepth");   /* (not in OpenGL ES: gs_gl.c es_init puts glClearDepthf in) */
    if (!(gl_DepthFunc = (PFN_glDepthFunc)getproc("glDepthFunc"))) ok = 0;
    if (!(gl_DepthMask = (PFN_glDepthMask)getproc("glDepthMask"))) ok = 0;
    if (!(gl_ColorMask = (PFN_glColorMask)getproc("glColorMask"))) ok = 0;
    if (!(gl_BlendFuncSeparate = (PFN_glBlendFuncSeparate)getproc("glBlendFuncSeparate"))) ok = 0;
    if (!(gl_BlendEquationSeparate = (PFN_glBlendEquationSeparate)getproc("glBlendEquationSeparate"))) ok = 0;
    if (!(gl_BlendColor = (PFN_glBlendColor)getproc("glBlendColor"))) ok = 0;
    if (!(gl_CreateShader = (PFN_glCreateShader)getproc("glCreateShader"))) ok = 0;
    if (!(gl_ShaderSource = (PFN_glShaderSource)getproc("glShaderSource"))) ok = 0;
    if (!(gl_CompileShader = (PFN_glCompileShader)getproc("glCompileShader"))) ok = 0;
    if (!(gl_GetShaderiv = (PFN_glGetShaderiv)getproc("glGetShaderiv"))) ok = 0;
    if (!(gl_GetShaderInfoLog = (PFN_glGetShaderInfoLog)getproc("glGetShaderInfoLog"))) ok = 0;
    if (!(gl_CreateProgram = (PFN_glCreateProgram)getproc("glCreateProgram"))) ok = 0;
    if (!(gl_AttachShader = (PFN_glAttachShader)getproc("glAttachShader"))) ok = 0;
    if (!(gl_LinkProgram = (PFN_glLinkProgram)getproc("glLinkProgram"))) ok = 0;
    if (!(gl_GetProgramiv = (PFN_glGetProgramiv)getproc("glGetProgramiv"))) ok = 0;
    if (!(gl_GetProgramInfoLog = (PFN_glGetProgramInfoLog)getproc("glGetProgramInfoLog"))) ok = 0;
    if (!(gl_UseProgram = (PFN_glUseProgram)getproc("glUseProgram"))) ok = 0;
    if (!(gl_DeleteShader = (PFN_glDeleteShader)getproc("glDeleteShader"))) ok = 0;
    if (!(gl_GetUniformLocation = (PFN_glGetUniformLocation)getproc("glGetUniformLocation"))) ok = 0;
    if (!(gl_Uniform1i = (PFN_glUniform1i)getproc("glUniform1i"))) ok = 0;
    if (!(gl_Uniform1f = (PFN_glUniform1f)getproc("glUniform1f"))) ok = 0;
    if (!(gl_Uniform2f = (PFN_glUniform2f)getproc("glUniform2f"))) ok = 0;
    if (!(gl_Uniform4f = (PFN_glUniform4f)getproc("glUniform4f"))) ok = 0;
    if (!(gl_Uniform4i = (PFN_glUniform4i)getproc("glUniform4i"))) ok = 0;
    if (!(gl_GenVertexArrays = (PFN_glGenVertexArrays)getproc("glGenVertexArrays"))) ok = 0;
    if (!(gl_BindVertexArray = (PFN_glBindVertexArray)getproc("glBindVertexArray"))) ok = 0;
    if (!(gl_GenBuffers = (PFN_glGenBuffers)getproc("glGenBuffers"))) ok = 0;
    if (!(gl_BindBuffer = (PFN_glBindBuffer)getproc("glBindBuffer"))) ok = 0;
    if (!(gl_BufferData = (PFN_glBufferData)getproc("glBufferData"))) ok = 0;
    if (!(gl_BufferSubData = (PFN_glBufferSubData)getproc("glBufferSubData"))) ok = 0;
    if (!(gl_EnableVertexAttribArray = (PFN_glEnableVertexAttribArray)getproc("glEnableVertexAttribArray"))) ok = 0;
    if (!(gl_VertexAttribPointer = (PFN_glVertexAttribPointer)getproc("glVertexAttribPointer"))) ok = 0;
    if (!(gl_VertexAttribIPointer = (PFN_glVertexAttribIPointer)getproc("glVertexAttribIPointer"))) ok = 0;
    if (!(gl_DrawArrays = (PFN_glDrawArrays)getproc("glDrawArrays"))) ok = 0;
    if (!(gl_ReadPixels = (PFN_glReadPixels)getproc("glReadPixels"))) ok = 0;
    if (!(gl_PixelStorei = (PFN_glPixelStorei)getproc("glPixelStorei"))) ok = 0;
    if (!(gl_GetError = (PFN_glGetError)getproc("glGetError"))) ok = 0;
    if (!(gl_GetString = (PFN_glGetString)getproc("glGetString"))) ok = 0;
    if (!(gl_Finish = (PFN_glFinish)getproc("glFinish"))) ok = 0;
    if (!(gl_FenceSync = (PFN_glFenceSync)getproc("glFenceSync"))) ok = 0;
    if (!(gl_ClientWaitSync = (PFN_glClientWaitSync)getproc("glClientWaitSync"))) ok = 0;
    if (!(gl_DeleteSync = (PFN_glDeleteSync)getproc("glDeleteSync"))) ok = 0;
    gl_GetIntegerv = (PFN_glGetIntegerv)getproc("glGetIntegerv");
    if (ok) {   /* (a new context: the default framebuffer, the default state) */
        trk_BindFramebuffer = gl_BindFramebuffer; gl_BindFramebuffer = t_BindFramebuffer;
        trk_DeleteFramebuffers = gl_DeleteFramebuffers; gl_DeleteFramebuffers = t_DeleteFramebuffers;
        gl_fb_draw = gl_fb_read = 0;
        FILTER(UseProgram); FILTER(BindVertexArray); FILTER(BindBuffer); FILTER(ActiveTexture); FILTER(BindTexture);
        FILTER(TexParameteri); FILTER(GenTextures); FILTER(DeleteTextures); FILTER(Enable); FILTER(Disable);
        FILTER(BlendFuncSeparate); FILTER(BlendEquationSeparate); FILTER(BlendColor); FILTER(DepthFunc); FILTER(DepthMask);
        FILTER(ColorMask); FILTER(Scissor); FILTER(Viewport);
        state_unknown();
    }
    if (census_on) census_install();
    return ok;
}

/* ---------------------------------------------------------------- the census (gl_loader.h) */
static uint64_t census_t0(void) { return SDL_GetTicksNS(); }
static void census_add(int c, uint64_t t0, uint64_t bytes)
{
    uint64_t d = SDL_GetTicksNS() - t0;
    gl_census[c].n++; gl_census[c].ns += d; gl_census[c].bytes += bytes;
    if (d > gl_census[c].max_ns) gl_census[c].max_ns = d;
}
static void census_time(int c, uint64_t t0)   /* time only (the second half of a counted call) */
{
    uint64_t d = SDL_GetTicksNS() - t0;
    gl_census[c].ns += d;
    if (d > gl_census[c].max_ns) gl_census[c].max_ns = d;
}
#define REAL(name) static PFN_gl##name real_##name
REAL(DrawArrays); REAL(BufferSubData); REAL(BufferData); REAL(TexImage2D); REAL(TexSubImage2D);
REAL(BindFramebuffer); REAL(BlitFramebuffer); REAL(Clear); REAL(ReadPixels); REAL(ClientWaitSync);
REAL(Finish); REAL(GetError); REAL(CompileShader); REAL(LinkProgram); REAL(GetShaderiv); REAL(GetProgramiv);
static void GLAPIENTRY c_DrawArrays(GLenum m, GLint f, GLsizei n) { uint64_t t = census_t0(); real_DrawArrays(m, f, n); census_add(GLC_DRAW, t, 0); }
static void GLAPIENTRY c_BufferSubData(GLenum a, GLintptr o, GLsizeiptr n, const void* d) { uint64_t t = census_t0(); real_BufferSubData(a, o, n, d); census_add(GLC_VBO, t, (uint64_t)n); }
static void GLAPIENTRY c_BufferData(GLenum a, GLsizeiptr n, const void* d, GLenum u) { uint64_t t = census_t0(); real_BufferData(a, n, d, u); census_add(GLC_VBO, t, d ? (uint64_t)n : 0); }
static void GLAPIENTRY c_TexImage2D(GLenum a, GLint l, GLint i, GLsizei w, GLsizei h, GLint b, GLenum f, GLenum ty, const void* p)
{ uint64_t t = census_t0(); real_TexImage2D(a, l, i, w, h, b, f, ty, p); census_add(GLC_TEXUP, t, p ? (uint64_t)w * h * 4 : 0); }
static void GLAPIENTRY c_TexSubImage2D(GLenum a, GLint l, GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum ty, const void* p)
{ uint64_t t = census_t0(); real_TexSubImage2D(a, l, x, y, w, h, f, ty, p); census_add(GLC_TEXUP, t, (uint64_t)w * h * 4); }
static void GLAPIENTRY c_BindFramebuffer(GLenum a, GLuint fb)
{
    uint64_t t = census_t0();
    int same = (a == GL_READ_FRAMEBUFFER || gl_fb_draw == fb) && (a == GL_DRAW_FRAMEBUFFER || gl_fb_read == fb);
    real_BindFramebuffer(a, fb);   /* (t_BindFramebuffer) */
    census_add(same ? GLC_FBO_SAME : GLC_FBO, t, 0);
}
static void GLAPIENTRY c_BlitFramebuffer(GLint a, GLint b, GLint c, GLint d, GLint e, GLint f, GLint g, GLint h, GLbitfield m, GLenum fl)
{ uint64_t t = census_t0(); real_BlitFramebuffer(a, b, c, d, e, f, g, h, m, fl); census_add(GLC_BLIT, t, (uint64_t)abs(g - e) * abs(h - f)); }
static void GLAPIENTRY c_Clear(GLbitfield m) { uint64_t t = census_t0(); real_Clear(m); census_add(GLC_CLEAR, t, 0); }
static void GLAPIENTRY c_ReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum ty, void* p)
{ uint64_t t = census_t0(); real_ReadPixels(x, y, w, h, f, ty, p); census_add(GLC_READ, t, (uint64_t)w * h * 4); }
static GLenum GLAPIENTRY c_ClientWaitSync(GLsync s, GLbitfield f, GLuint64 to) { uint64_t t = census_t0(); GLenum r = real_ClientWaitSync(s, f, to); census_add(GLC_WAIT, t, 0); return r; }
static void GLAPIENTRY c_Finish(void) { uint64_t t = census_t0(); real_Finish(); census_add(GLC_FINISH, t, 0); }
static GLenum GLAPIENTRY c_GetError(void) { uint64_t t = census_t0(); GLenum r = real_GetError(); census_add(GLC_GETERR, t, 0); return r; }
static void GLAPIENTRY c_CompileShader(GLuint s) { uint64_t t = census_t0(); real_CompileShader(s); census_add(GLC_COMPILE, t, 0); }
static void GLAPIENTRY c_LinkProgram(GLuint p) { uint64_t t = census_t0(); real_LinkProgram(p); census_add(GLC_COMPILE, t, 0); }
/* the status queries: where a driver that compiles or links in the background is waited for (counted with the compiles) */
static void GLAPIENTRY c_GetShaderiv(GLuint o, GLenum n, GLint* r) { uint64_t t = census_t0(); real_GetShaderiv(o, n, r); census_time(GLC_COMPILE, t); }
static void GLAPIENTRY c_GetProgramiv(GLuint o, GLenum n, GLint* r) { uint64_t t = census_t0(); real_GetProgramiv(o, n, r); census_time(GLC_COMPILE, t); }
#define WRAP(name) do { if (gl_##name && gl_##name != c_##name) { real_##name = gl_##name; gl_##name = c_##name; } } while (0)
static void census_install(void)
{
    WRAP(DrawArrays); WRAP(BufferSubData); WRAP(BufferData); WRAP(TexImage2D); WRAP(TexSubImage2D);
    WRAP(BindFramebuffer); WRAP(BlitFramebuffer); WRAP(Clear); WRAP(ReadPixels); WRAP(ClientWaitSync);
    WRAP(Finish); WRAP(GetError); WRAP(CompileShader); WRAP(LinkProgram); WRAP(GetShaderiv); WRAP(GetProgramiv);
}
void gl_census_start(void)
{
    if (census_on) return;
    census_on = 1;
    if (gl_DrawArrays) census_install();   /* (else at gl_load) */
}
