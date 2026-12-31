/****************************************************************************

    AstroMenace
    Hardcore 3D space scroll-shooter with spaceship upgrade possibilities.
    Copyright (C) 2006-2025 Mikhail Kurinnoi, Viewizard


    AstroMenace is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    AstroMenace is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with AstroMenace. If not, see <https://www.gnu.org/licenses/>.


    Website: https://viewizard.com/
    Project: https://github.com/viewizard/astromenace
    E-mail: viewizard@viewizard.com

*****************************************************************************/

/*
OpenGL 1.x/2.x on top of WebGL 2 (OpenGL ES 3.0), for the web build only.

This is not a general purpose emulation. It implements what this game uses:
matrix stacks, lights and materials (as data for our own shaders), client side
vertex arrays, alpha test and two texture units in the fixed-function pipeline.
Fixed-function lighting is not implemented, since the web build always uses shaders.

The macros below redirect the calls that WebGL doesn't have, or has with a
different meaning. Anything not listed goes straight to WebGL.
Should be included by opengl.h only.
*/

#ifndef CORE_GRAPHICS_GLES_SHIM_H
#define CORE_GRAPHICS_GLES_SHIM_H

namespace viewizard {
namespace gles {

// Forget all states. Should be called for each new context.
void Reset();
// Same as SDL_GL_GetProcAddress(), but knows about the functions below.
// Return nullptr, if function is not supported.
void *GetProcAddress(const char *Name);
// Number of vertices in the client side arrays for the next glDrawElements() call,
// since with index buffer object we have no idea what it refers to.
void SetClientVertexCount(int Count);

void Enable(GLenum Cap);
void Disable(GLenum Cap);
void PushAttrib(GLbitfield Mask);
void PopAttrib();
void GetIntegerv(GLenum Name, GLint *Params);
void GetFloatv(GLenum Name, GLfloat *Params);
void Viewport(GLint X, GLint Y, GLsizei Width, GLsizei Height);
void DepthRange(double Near, double Far);
void ClearDepth(double Depth);
void BlendFunc(GLenum Src, GLenum Dst);
void AlphaFunc(GLenum Func, float Ref);
void Clear(GLbitfield Mask);

void MatrixMode(GLenum Mode);
void LoadIdentity();
void LoadMatrixf(const GLfloat *Matrix);
void MultMatrixf(const GLfloat *Matrix);
void PushMatrix();
void PopMatrix();
void Translatef(GLfloat X, GLfloat Y, GLfloat Z);
void Scalef(GLfloat X, GLfloat Y, GLfloat Z);
void Rotatef(GLfloat Angle, GLfloat X, GLfloat Y, GLfloat Z);
void Ortho(double Left, double Right, double Bottom, double Top, double Near, double Far);
void Perspective(double FieldOfView, double Aspect, double Near, double Far);
void LookAt(double EyeX, double EyeY, double EyeZ,
            double CenterX, double CenterY, double CenterZ,
            double UpX, double UpY, double UpZ);

void Color4f(GLfloat R, GLfloat G, GLfloat B, GLfloat A);
void Materialfv(GLenum Face, GLenum Name, const GLfloat *Params);
void Lightf(GLenum Light, GLenum Name, GLfloat Param);
void Lightfv(GLenum Light, GLenum Name, const GLfloat *Params);

void BindTexture(GLenum Target, GLuint Texture);
void DeleteTextures(GLsizei Count, const GLuint *Textures);
void TexEnvi(GLenum Target, GLenum Name, GLint Param);
void TexParameteri(GLenum Target, GLenum Name, GLint Param);
void TexImage2D(GLenum Target, GLint Level, GLint InternalFormat, GLsizei Width, GLsizei Height,
                GLint Border, GLenum Format, GLenum Type, const void *Pixels);
void GetTexLevelParameterfv(GLenum Target, GLint Level, GLenum Name, GLfloat *Params);

void EnableClientState(GLenum Array);
void DisableClientState(GLenum Array);
void VertexPointer(GLint Size, GLenum Type, GLsizei Stride, const void *Pointer);
void NormalPointer(GLenum Type, GLsizei Stride, const void *Pointer);
void ColorPointer(GLint Size, GLenum Type, GLsizei Stride, const void *Pointer);
void TexCoordPointer(GLint Size, GLenum Type, GLsizei Stride, const void *Pointer);
void DrawArrays(GLenum Mode, GLint First, GLsizei Count);
void DrawElements(GLenum Mode, GLsizei Count, GLenum Type, const void *Indices);

} // gles namespace
} // viewizard namespace

#define glEnable viewizard::gles::Enable
#define glDisable viewizard::gles::Disable
#define glPushAttrib viewizard::gles::PushAttrib
#define glPopAttrib viewizard::gles::PopAttrib
#define glGetIntegerv viewizard::gles::GetIntegerv
#define glGetFloatv viewizard::gles::GetFloatv
#define glViewport viewizard::gles::Viewport
#define glDepthRange viewizard::gles::DepthRange
#define glClearDepth viewizard::gles::ClearDepth
#define glBlendFunc viewizard::gles::BlendFunc
#define glAlphaFunc viewizard::gles::AlphaFunc
#define glClear viewizard::gles::Clear
#define glMatrixMode viewizard::gles::MatrixMode
#define glLoadIdentity viewizard::gles::LoadIdentity
#define glLoadMatrixf viewizard::gles::LoadMatrixf
#define glMultMatrixf viewizard::gles::MultMatrixf
#define glPushMatrix viewizard::gles::PushMatrix
#define glPopMatrix viewizard::gles::PopMatrix
#define glTranslatef viewizard::gles::Translatef
#define glScalef viewizard::gles::Scalef
#define glRotatef viewizard::gles::Rotatef
#define glOrtho viewizard::gles::Ortho
#define gluPerspective viewizard::gles::Perspective
#define gluLookAt viewizard::gles::LookAt
#define glColor4f viewizard::gles::Color4f
#define glMaterialfv viewizard::gles::Materialfv
#define glLightf viewizard::gles::Lightf
#define glLightfv viewizard::gles::Lightfv
#define glBindTexture viewizard::gles::BindTexture
#define glDeleteTextures viewizard::gles::DeleteTextures
#define glTexEnvi viewizard::gles::TexEnvi
#define glTexParameteri viewizard::gles::TexParameteri
#define glTexImage2D viewizard::gles::TexImage2D
#define glGetTexLevelParameterfv viewizard::gles::GetTexLevelParameterfv
#define glEnableClientState viewizard::gles::EnableClientState
#define glDisableClientState viewizard::gles::DisableClientState
#define glVertexPointer viewizard::gles::VertexPointer
#define glNormalPointer viewizard::gles::NormalPointer
#define glColorPointer viewizard::gles::ColorPointer
#define glTexCoordPointer viewizard::gles::TexCoordPointer
#define glDrawArrays viewizard::gles::DrawArrays
#define glDrawElements viewizard::gles::DrawElements

// not available in WebGL, and not important
#define glHint(target, mode) ((void)0)
#define glShadeModel(mode) ((void)0)
#define glPolygonMode(face, mode) ((void)0)
// glGenerateMipmap() is always available
#define gluBuild2DMipmaps(target, format, width, height, pixelformat, type, data) ((void)0)

#endif // CORE_GRAPHICS_GLES_SHIM_H
