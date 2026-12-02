#pragma once
#include <cstdint>
using GLuint = unsigned int;
constexpr int GL_COLOR_BUFFER_BIT=0x4000, GL_TEXTURE_2D=0x0de1, GL_TEXTURE_MAG_FILTER=0x2800;
constexpr int GL_TEXTURE_MIN_FILTER=0x2801, GL_LINEAR=0x2601, GL_TEXTURE_WRAP_S=0x2802, GL_TEXTURE_WRAP_T=0x2803;
constexpr int GL_CLAMP_TO_EDGE=0x812f, GL_RGBA=0x1908, GL_UNSIGNED_BYTE=0x1401;
void glClearColor(float, float, float, float);
void glClear(unsigned int);
void glGenTextures(int, GLuint *);
void glBindTexture(unsigned int, GLuint);
void glTexParameterf(unsigned int, unsigned int, float);
void glTexImage2D(unsigned int, int, int, int, int, int, unsigned int, unsigned int, const void *);
void glDeleteTextures(int, const GLuint *);
