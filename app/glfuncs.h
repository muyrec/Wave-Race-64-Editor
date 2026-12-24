// Minimal OpenGL function access shared by desktop (loaded through SDL) and Android (GLES2).
// Copyright (c) 2026 Muyrec. MIT License.
#pragma once
#if defined(__ANDROID__)
#include <GLES2/gl2.h>
#define WR_GLES 1
inline bool wrLoadGL() { return true; }
#else
#include <SDL.h>
#include <SDL_opengl.h>
#define WR_GL_LIST(X) \
    X(PFNGLCREATESHADERPROC, glCreateShader) X(PFNGLSHADERSOURCEPROC, glShaderSource) X(PFNGLCOMPILESHADERPROC, glCompileShader) \
    X(PFNGLGETSHADERIVPROC, glGetShaderiv) X(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog) X(PFNGLCREATEPROGRAMPROC, glCreateProgram) \
    X(PFNGLATTACHSHADERPROC, glAttachShader) X(PFNGLLINKPROGRAMPROC, glLinkProgram) X(PFNGLUSEPROGRAMPROC, glUseProgram) \
    X(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation) X(PFNGLBINDATTRIBLOCATIONPROC, glBindAttribLocation) \
    X(PFNGLUNIFORMMATRIX4FVPROC, glUniformMatrix4fv) X(PFNGLUNIFORM1IPROC, glUniform1i) X(PFNGLUNIFORM1FPROC, glUniform1f) X(PFNGLUNIFORM4FPROC, glUniform4f) \
    X(PFNGLGENBUFFERSPROC, glGenBuffers) X(PFNGLBINDBUFFERPROC, glBindBuffer) X(PFNGLBUFFERDATAPROC, glBufferData) X(PFNGLDELETEBUFFERSPROC, glDeleteBuffers) \
    X(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray) X(PFNGLDISABLEVERTEXATTRIBARRAYPROC, glDisableVertexAttribArray) \
    X(PFNGLVERTEXATTRIBPOINTERPROC, glVertexAttribPointer) X(PFNGLVERTEXATTRIB4FPROC, glVertexAttrib4f) X(PFNGLACTIVETEXTUREPROC, glActiveTexture) \
    X(PFNGLGENVERTEXARRAYSPROC, glGenVertexArrays) X(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray)
#define WR_GL_DECL(type, name) extern type wr_##name;
WR_GL_LIST(WR_GL_DECL)
#define glCreateShader wr_glCreateShader
#define glShaderSource wr_glShaderSource
#define glCompileShader wr_glCompileShader
#define glGetShaderiv wr_glGetShaderiv
#define glGetShaderInfoLog wr_glGetShaderInfoLog
#define glCreateProgram wr_glCreateProgram
#define glAttachShader wr_glAttachShader
#define glLinkProgram wr_glLinkProgram
#define glUseProgram wr_glUseProgram
#define glGetUniformLocation wr_glGetUniformLocation
#define glBindAttribLocation wr_glBindAttribLocation
#define glUniformMatrix4fv wr_glUniformMatrix4fv
#define glUniform1i wr_glUniform1i
#define glUniform1f wr_glUniform1f
#define glUniform4f wr_glUniform4f
#define glGenBuffers wr_glGenBuffers
#define glBindBuffer wr_glBindBuffer
#define glBufferData wr_glBufferData
#define glDeleteBuffers wr_glDeleteBuffers
#define glEnableVertexAttribArray wr_glEnableVertexAttribArray
#define glDisableVertexAttribArray wr_glDisableVertexAttribArray
#define glVertexAttribPointer wr_glVertexAttribPointer
#define glVertexAttrib4f wr_glVertexAttrib4f
#define glActiveTexture wr_glActiveTexture
#define glGenVertexArrays wr_glGenVertexArrays
#define glBindVertexArray wr_glBindVertexArray
bool wrLoadGL();
#endif
