/* Minimal OpenGL 3.3 core / OpenGL ES 3.0 loader (the functions both have; glClearDepth: gs_gl.c es_init on ES). */
#pragma once
#include <stdint.h>
#include <stddef.h>
typedef unsigned int GLenum; typedef unsigned char GLboolean; typedef unsigned int GLbitfield; typedef int GLint; typedef int GLsizei;
typedef unsigned int GLuint; typedef float GLfloat; typedef double GLdouble; typedef char GLchar; typedef unsigned char GLubyte;
typedef ptrdiff_t GLsizeiptr; typedef ptrdiff_t GLintptr;
#ifdef _WIN32
#define GLAPIENTRY __stdcall
#else
#define GLAPIENTRY
#endif

#define GL_TEXTURE_2D 0xDE1
#define GL_RGBA 0x1908
#define GL_RGBA8 0x8058
#define GL_UNSIGNED_BYTE 0x1401
#define GL_FLOAT 0x1406
#define GL_UNSIGNED_SHORT 0x1403
#define GL_UNSIGNED_INT 0x1405
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_NEAREST 0x2600
#define GL_LINEAR 0x2601
#define GL_REPEAT 0x2901
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_TEXTURE0 0x84C0
#define GL_FRAMEBUFFER 0x8D40
#define GL_READ_FRAMEBUFFER 0x8CA8
#define GL_DRAW_FRAMEBUFFER 0x8CA9
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_DEPTH_ATTACHMENT 0x8D00
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#define GL_DEPTH_COMPONENT32F 0x8CAC
#define GL_DEPTH_COMPONENT 0x1902
#define GL_COLOR_BUFFER_BIT 0x4000
#define GL_DEPTH_BUFFER_BIT 0x100
#define GL_DEPTH_TEST 0xB71
#define GL_BLEND 0xBE2
#define GL_SCISSOR_TEST 0xC11
#define GL_CLIP_DISTANCE0 0x3000
#define GL_CLIP_DISTANCE1 0x3001
#define GL_DEPTH_CLAMP 0x864F
#define GL_CULL_FACE 0xB44
#define GL_NEVER 0x200
#define GL_LESS 0x201
#define GL_EQUAL 0x202
#define GL_LEQUAL 0x203
#define GL_GREATER 0x204
#define GL_NOTEQUAL 0x205
#define GL_GEQUAL 0x206
#define GL_ALWAYS 0x207
#define GL_ZERO 0x0
#define GL_ONE 0x1
#define GL_SRC_ALPHA 0x302
#define GL_ONE_MINUS_SRC_ALPHA 0x303
#define GL_DST_ALPHA 0x304
#define GL_ONE_MINUS_DST_ALPHA 0x305
#define GL_SRC_COLOR 0x300
#define GL_DST_COLOR 0x306
#define GL_CONSTANT_COLOR 0x8001
#define GL_ONE_MINUS_CONSTANT_COLOR 0x8002
#define GL_CONSTANT_ALPHA 0x8003
#define GL_SRC1_ALPHA 0x8589
#define GL_SRC1_COLOR 0x88F9
#define GL_FUNC_ADD 0x8006
#define GL_FUNC_SUBTRACT 0x800A
#define GL_FUNC_REVERSE_SUBTRACT 0x800B
#define GL_MIN 0x8007
#define GL_MAX 0x8008
#define GL_VERTEX_SHADER 0x8B31
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_ARRAY_BUFFER 0x8892
#define GL_STREAM_DRAW 0x88E0
#define GL_DYNAMIC_DRAW 0x88E8
#define GL_TRIANGLES 0x4
#define GL_LINES 0x1
#define GL_POINTS 0x0
#define GL_UNPACK_ALIGNMENT 0xCF5
#define GL_UNPACK_ROW_LENGTH 0xCF2
#define GL_R8 0x8229
#define GL_RED 0x1903
#define GL_PACK_ALIGNMENT 0xD05
#define GL_VERSION 0x1F02
#define GL_RENDERER 0x1F01
#define GL_FALSE 0x0
#define GL_TRUE 0x1

typedef void (GLAPIENTRY *PFN_glGenTextures)(GLsizei n, GLuint* textures);
extern PFN_glGenTextures gl_GenTextures;
#define glGenTextures gl_GenTextures
typedef void (GLAPIENTRY *PFN_glDeleteTextures)(GLsizei n, const GLuint* textures);
extern PFN_glDeleteTextures gl_DeleteTextures;
#define glDeleteTextures gl_DeleteTextures
typedef void (GLAPIENTRY *PFN_glBindTexture)(GLenum target, GLuint texture);
extern PFN_glBindTexture gl_BindTexture;
#define glBindTexture gl_BindTexture
typedef void (GLAPIENTRY *PFN_glTexImage2D)(GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLint border, GLenum format, GLenum type, const void* pixels);
extern PFN_glTexImage2D gl_TexImage2D;
#define glTexImage2D gl_TexImage2D
typedef void (GLAPIENTRY *PFN_glTexSubImage2D)(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width, GLsizei height, GLenum format, GLenum type, const void* pixels);
extern PFN_glTexSubImage2D gl_TexSubImage2D;
#define glTexSubImage2D gl_TexSubImage2D
typedef void (GLAPIENTRY *PFN_glTexParameteri)(GLenum target, GLenum pname, GLint param);
extern PFN_glTexParameteri gl_TexParameteri;
#define glTexParameteri gl_TexParameteri
typedef void (GLAPIENTRY *PFN_glActiveTexture)(GLenum texture);
extern PFN_glActiveTexture gl_ActiveTexture;
#define glActiveTexture gl_ActiveTexture
typedef void (GLAPIENTRY *PFN_glGenFramebuffers)(GLsizei n, GLuint* ids);
extern PFN_glGenFramebuffers gl_GenFramebuffers;
#define glGenFramebuffers gl_GenFramebuffers
typedef void (GLAPIENTRY *PFN_glDeleteFramebuffers)(GLsizei n, const GLuint* ids);
extern PFN_glDeleteFramebuffers gl_DeleteFramebuffers;
#define glDeleteFramebuffers gl_DeleteFramebuffers
typedef void (GLAPIENTRY *PFN_glBindFramebuffer)(GLenum target, GLuint framebuffer);
extern PFN_glBindFramebuffer gl_BindFramebuffer;
#define glBindFramebuffer gl_BindFramebuffer
typedef void (GLAPIENTRY *PFN_glFramebufferTexture2D)(GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level);
extern PFN_glFramebufferTexture2D gl_FramebufferTexture2D;
#define glFramebufferTexture2D gl_FramebufferTexture2D
typedef GLenum (GLAPIENTRY *PFN_glCheckFramebufferStatus)(GLenum target);
extern PFN_glCheckFramebufferStatus gl_CheckFramebufferStatus;
#define glCheckFramebufferStatus gl_CheckFramebufferStatus
typedef void (GLAPIENTRY *PFN_glBlitFramebuffer)(GLint srcX0, GLint srcY0, GLint srcX1, GLint srcY1, GLint dstX0, GLint dstY0, GLint dstX1, GLint dstY1, GLbitfield mask, GLenum filter);
extern PFN_glBlitFramebuffer gl_BlitFramebuffer;
#define glBlitFramebuffer gl_BlitFramebuffer
typedef void (GLAPIENTRY *PFN_glViewport)(GLint x, GLint y, GLsizei width, GLsizei height);
extern PFN_glViewport gl_Viewport;
#define glViewport gl_Viewport
typedef void (GLAPIENTRY *PFN_glScissor)(GLint x, GLint y, GLsizei width, GLsizei height);
extern PFN_glScissor gl_Scissor;
#define glScissor gl_Scissor
typedef void (GLAPIENTRY *PFN_glEnable)(GLenum cap);
extern PFN_glEnable gl_Enable;
#define glEnable gl_Enable
typedef void (GLAPIENTRY *PFN_glDisable)(GLenum cap);
extern PFN_glDisable gl_Disable;
#define glDisable gl_Disable
typedef void (GLAPIENTRY *PFN_glClear)(GLbitfield mask);
extern PFN_glClear gl_Clear;
#define glClear gl_Clear
typedef void (GLAPIENTRY *PFN_glClearColor)(GLfloat r, GLfloat g, GLfloat b, GLfloat a);
extern PFN_glClearColor gl_ClearColor;
#define glClearColor gl_ClearColor
typedef void (GLAPIENTRY *PFN_glClearDepth)(GLdouble d);
extern PFN_glClearDepth gl_ClearDepth;
#define glClearDepth gl_ClearDepth
typedef void (GLAPIENTRY *PFN_glDepthFunc)(GLenum func);
extern PFN_glDepthFunc gl_DepthFunc;
#define glDepthFunc gl_DepthFunc
typedef void (GLAPIENTRY *PFN_glDepthMask)(GLboolean flag);
extern PFN_glDepthMask gl_DepthMask;
#define glDepthMask gl_DepthMask
typedef void (GLAPIENTRY *PFN_glColorMask)(GLboolean r, GLboolean g, GLboolean b, GLboolean a);
extern PFN_glColorMask gl_ColorMask;
#define glColorMask gl_ColorMask
typedef void (GLAPIENTRY *PFN_glBlendFuncSeparate)(GLenum sfactorRGB, GLenum dfactorRGB, GLenum sfactorAlpha, GLenum dfactorAlpha);
extern PFN_glBlendFuncSeparate gl_BlendFuncSeparate;
#define glBlendFuncSeparate gl_BlendFuncSeparate
typedef void (GLAPIENTRY *PFN_glBlendEquationSeparate)(GLenum modeRGB, GLenum modeAlpha);
extern PFN_glBlendEquationSeparate gl_BlendEquationSeparate;
#define glBlendEquationSeparate gl_BlendEquationSeparate
typedef void (GLAPIENTRY *PFN_glBlendColor)(GLfloat r, GLfloat g, GLfloat b, GLfloat a);
extern PFN_glBlendColor gl_BlendColor;
#define glBlendColor gl_BlendColor
typedef GLuint (GLAPIENTRY *PFN_glCreateShader)(GLenum type);
extern PFN_glCreateShader gl_CreateShader;
#define glCreateShader gl_CreateShader
typedef void (GLAPIENTRY *PFN_glShaderSource)(GLuint shader, GLsizei count, const GLchar* const* string, const GLint* length);
extern PFN_glShaderSource gl_ShaderSource;
#define glShaderSource gl_ShaderSource
typedef void (GLAPIENTRY *PFN_glCompileShader)(GLuint shader);
extern PFN_glCompileShader gl_CompileShader;
#define glCompileShader gl_CompileShader
typedef void (GLAPIENTRY *PFN_glGetShaderiv)(GLuint shader, GLenum pname, GLint* params);
extern PFN_glGetShaderiv gl_GetShaderiv;
#define glGetShaderiv gl_GetShaderiv
typedef void (GLAPIENTRY *PFN_glGetShaderInfoLog)(GLuint shader, GLsizei bufSize, GLsizei* length, GLchar* infoLog);
extern PFN_glGetShaderInfoLog gl_GetShaderInfoLog;
#define glGetShaderInfoLog gl_GetShaderInfoLog
typedef GLuint (GLAPIENTRY *PFN_glCreateProgram)(void);
extern PFN_glCreateProgram gl_CreateProgram;
#define glCreateProgram gl_CreateProgram
typedef void (GLAPIENTRY *PFN_glAttachShader)(GLuint program, GLuint shader);
extern PFN_glAttachShader gl_AttachShader;
#define glAttachShader gl_AttachShader
typedef void (GLAPIENTRY *PFN_glLinkProgram)(GLuint program);
extern PFN_glLinkProgram gl_LinkProgram;
#define glLinkProgram gl_LinkProgram
typedef void (GLAPIENTRY *PFN_glGetProgramiv)(GLuint program, GLenum pname, GLint* params);
extern PFN_glGetProgramiv gl_GetProgramiv;
#define glGetProgramiv gl_GetProgramiv
typedef void (GLAPIENTRY *PFN_glGetProgramInfoLog)(GLuint program, GLsizei bufSize, GLsizei* length, GLchar* infoLog);
extern PFN_glGetProgramInfoLog gl_GetProgramInfoLog;
#define glGetProgramInfoLog gl_GetProgramInfoLog
typedef void (GLAPIENTRY *PFN_glUseProgram)(GLuint program);
extern PFN_glUseProgram gl_UseProgram;
#define glUseProgram gl_UseProgram
typedef void (GLAPIENTRY *PFN_glDeleteShader)(GLuint shader);
extern PFN_glDeleteShader gl_DeleteShader;
#define glDeleteShader gl_DeleteShader
typedef GLint (GLAPIENTRY *PFN_glGetUniformLocation)(GLuint program, const GLchar* name);
extern PFN_glGetUniformLocation gl_GetUniformLocation;
#define glGetUniformLocation gl_GetUniformLocation
typedef void (GLAPIENTRY *PFN_glUniform1i)(GLint location, GLint v0);
extern PFN_glUniform1i gl_Uniform1i;
#define glUniform1i gl_Uniform1i
typedef void (GLAPIENTRY *PFN_glUniform1f)(GLint location, GLfloat v0);
extern PFN_glUniform1f gl_Uniform1f;
#define glUniform1f gl_Uniform1f
typedef void (GLAPIENTRY *PFN_glUniform2f)(GLint location, GLfloat v0, GLfloat v1);
extern PFN_glUniform2f gl_Uniform2f;
#define glUniform2f gl_Uniform2f
typedef void (GLAPIENTRY *PFN_glUniform4f)(GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3);
extern PFN_glUniform4f gl_Uniform4f;
#define glUniform4f gl_Uniform4f
typedef void (GLAPIENTRY *PFN_glUniform4i)(GLint location, GLint v0, GLint v1, GLint v2, GLint v3);
extern PFN_glUniform4i gl_Uniform4i;
#define glUniform4i gl_Uniform4i
typedef void (GLAPIENTRY *PFN_glGenVertexArrays)(GLsizei n, GLuint* arrays);
extern PFN_glGenVertexArrays gl_GenVertexArrays;
#define glGenVertexArrays gl_GenVertexArrays
typedef void (GLAPIENTRY *PFN_glBindVertexArray)(GLuint array);
extern PFN_glBindVertexArray gl_BindVertexArray;
#define glBindVertexArray gl_BindVertexArray
typedef void (GLAPIENTRY *PFN_glGenBuffers)(GLsizei n, GLuint* buffers);
extern PFN_glGenBuffers gl_GenBuffers;
#define glGenBuffers gl_GenBuffers
typedef void (GLAPIENTRY *PFN_glBindBuffer)(GLenum target, GLuint buffer);
extern PFN_glBindBuffer gl_BindBuffer;
#define glBindBuffer gl_BindBuffer
typedef void (GLAPIENTRY *PFN_glBufferData)(GLenum target, GLsizeiptr size, const void* data, GLenum usage);
extern PFN_glBufferData gl_BufferData;
#define glBufferData gl_BufferData
typedef void (GLAPIENTRY *PFN_glBufferSubData)(GLenum target, GLintptr offset, GLsizeiptr size, const void* data);
extern PFN_glBufferSubData gl_BufferSubData;
#define glBufferSubData gl_BufferSubData
typedef void (GLAPIENTRY *PFN_glEnableVertexAttribArray)(GLuint index);
extern PFN_glEnableVertexAttribArray gl_EnableVertexAttribArray;
#define glEnableVertexAttribArray gl_EnableVertexAttribArray
typedef void (GLAPIENTRY *PFN_glVertexAttribPointer)(GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride, const void* pointer);
extern PFN_glVertexAttribPointer gl_VertexAttribPointer;
#define glVertexAttribPointer gl_VertexAttribPointer
typedef void (GLAPIENTRY *PFN_glVertexAttribIPointer)(GLuint index, GLint size, GLenum type, GLsizei stride, const void* pointer);
extern PFN_glVertexAttribIPointer gl_VertexAttribIPointer;
#define glVertexAttribIPointer gl_VertexAttribIPointer
typedef void (GLAPIENTRY *PFN_glDrawArrays)(GLenum mode, GLint first, GLsizei count);
extern PFN_glDrawArrays gl_DrawArrays;
#define glDrawArrays gl_DrawArrays
typedef void (GLAPIENTRY *PFN_glReadPixels)(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, void* pixels);
extern PFN_glReadPixels gl_ReadPixels;
#define glReadPixels gl_ReadPixels
typedef void (GLAPIENTRY *PFN_glPixelStorei)(GLenum pname, GLint param);
extern PFN_glPixelStorei gl_PixelStorei;
#define glPixelStorei gl_PixelStorei
typedef GLenum (GLAPIENTRY *PFN_glGetError)(void);
extern PFN_glGetError gl_GetError;
#define glGetError gl_GetError
typedef const GLubyte* (GLAPIENTRY *PFN_glGetString)(GLenum name);
extern PFN_glGetString gl_GetString;
#define glGetString gl_GetString
typedef void (GLAPIENTRY *PFN_glFinish)(void);
extern PFN_glFinish gl_Finish;
#define glFinish gl_Finish
typedef struct __GLsync* GLsync; typedef uint64_t GLuint64;
#define GL_SYNC_GPU_COMMANDS_COMPLETE 0x9117
#define GL_SYNC_FLUSH_COMMANDS_BIT 0x1
#define GL_TIMEOUT_EXPIRED 0x911B
#define GL_WAIT_FAILED 0x911D
typedef GLsync (GLAPIENTRY *PFN_glFenceSync)(GLenum condition, GLbitfield flags);
extern PFN_glFenceSync gl_FenceSync;
#define glFenceSync gl_FenceSync
typedef GLenum (GLAPIENTRY *PFN_glClientWaitSync)(GLsync sync, GLbitfield flags, GLuint64 timeout);
extern PFN_glClientWaitSync gl_ClientWaitSync;
#define glClientWaitSync gl_ClientWaitSync
typedef void (GLAPIENTRY *PFN_glDeleteSync)(GLsync sync);
extern PFN_glDeleteSync gl_DeleteSync;
#define glDeleteSync gl_DeleteSync
/* optional (gl_load does not fail without them): the vertex stream's unsynchronized writes on OpenGL ES (gs_gl.c vbo_put) */
#define GL_MAP_WRITE_BIT 0x0002
#define GL_MAP_INVALIDATE_RANGE_BIT 0x0004
#define GL_MAP_UNSYNCHRONIZED_BIT 0x0020
#define GL_DRAW_FRAMEBUFFER_BINDING 0x8CA6
#define GL_READ_FRAMEBUFFER_BINDING 0x8CAA
typedef void* (GLAPIENTRY *PFN_glMapBufferRange)(GLenum target, GLintptr offset, GLsizeiptr length, GLbitfield access);
extern PFN_glMapBufferRange gl_MapBufferRange;
#define glMapBufferRange gl_MapBufferRange
typedef GLboolean (GLAPIENTRY *PFN_glUnmapBuffer)(GLenum target);
extern PFN_glUnmapBuffer gl_UnmapBuffer;
#define glUnmapBuffer gl_UnmapBuffer
typedef void (GLAPIENTRY *PFN_glGetIntegerv)(GLenum pname, GLint* data);
extern PFN_glGetIntegerv gl_GetIntegerv;
#define glGetIntegerv gl_GetIntegerv
int gl_load(void* (*getproc)(const char*));

/* The GL call census (the perf log, host/render.c): the calls that can wait for the GPU, copy much or compile, counted
   with the render thread's time in them (and bytes, where known), by wrappers put over the pointers above. On from
   gl_census_start (Android always, elsewhere RECVX_PERF_LOG); a later gl_load (a new context) keeps them. */
enum { GLC_DRAW, GLC_VBO, GLC_TEXUP, GLC_FBO, GLC_FBO_SAME, GLC_BLIT, GLC_CLEAR, GLC_READ, GLC_WAIT, GLC_FINISH, GLC_GETERR,
       GLC_COMPILE, GLC_N };
typedef struct { uint64_t n, ns, max_ns, bytes; } GlCensus;
extern GlCensus gl_census[GLC_N];
void gl_census_start(void);
