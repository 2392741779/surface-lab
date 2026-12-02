#include <cassert>
#include <cmath>
#include <cstdio>
#include "imgui.h"
#include "AndroidImgui.h"
#include "OpenGLGraphics.h"
#include "imgui_impl_opengl3.h"
#include <GLES3/gl3.h>
#include <android/native_window.h>

static int failStage = 0;
static int acquires = 0, releases = 0, displayCalls = 0;
static int contextDestroys = 0, surfaceDestroys = 0, terminates = 0;
static int platformShutdowns = 0, rendererShutdowns = 0;
void ANativeWindow_acquire(ANativeWindow *) { ++acquires; }
void ANativeWindow_release(ANativeWindow *) { ++releases; }
int32_t ANativeWindow_setBuffersGeometry(ANativeWindow *, int32_t, int32_t, int32_t) { return failStage == 7 ? -22 : 0; }
EGLint eglGetError() { return 0x3003; }
EGLDisplay eglGetDisplay(EGLNativeDisplayType) { ++displayCalls; return failStage == 1 ? nullptr : reinterpret_cast<void *>(1); }
EGLBoolean eglInitialize(EGLDisplay, EGLint *, EGLint *) { return failStage != 2; }
EGLBoolean eglBindAPI(EGLint) { return failStage != 3; }
EGLBoolean eglChooseConfig(EGLDisplay, const EGLint *, EGLConfig *config, EGLint, EGLint *count) {
    *count = failStage == 5 ? 0 : 1;
    if (config) *config = reinterpret_cast<void *>(2);
    return failStage != 4;
}
EGLBoolean eglGetConfigAttrib(EGLDisplay, EGLConfig, EGLint, EGLint *value) { *value = 1; return failStage != 6; }
EGLContext eglCreateContext(EGLDisplay, EGLConfig, EGLContext, const EGLint *) { return failStage == 8 ? nullptr : reinterpret_cast<void *>(3); }
EGLSurface eglCreateWindowSurface(EGLDisplay, EGLConfig, EGLNativeWindowType, const EGLint *) { return failStage == 9 ? nullptr : reinterpret_cast<void *>(4); }
EGLBoolean eglMakeCurrent(EGLDisplay, EGLSurface, EGLSurface, EGLContext context) { return !(context && failStage == 10); }
EGLBoolean eglSwapBuffers(EGLDisplay, EGLSurface) { return EGL_TRUE; }
EGLBoolean eglDestroyContext(EGLDisplay, EGLContext) { ++contextDestroys; return EGL_TRUE; }
EGLBoolean eglDestroySurface(EGLDisplay, EGLSurface) { ++surfaceDestroys; return EGL_TRUE; }
EGLBoolean eglTerminate(EGLDisplay) { ++terminates; return EGL_TRUE; }
void glClearColor(float, float, float, float) {}
void glClear(unsigned int) {}
void glGenTextures(int, GLuint *) {}
void glBindTexture(unsigned int, GLuint) {}
void glTexParameterf(unsigned int, unsigned int, float) {}
void glTexImage2D(unsigned int, int, int, int, int, int, unsigned int, unsigned int, const void *) {}
void glDeleteTextures(int, const GLuint *) {}
bool My_ImGui_ImplAndroid_Init(ANativeWindow *) { return failStage != 12; }
void My_ImGui_ImplAndroid_Shutdown() { ++platformShutdowns; }
void My_ImGui_ImplAndroid_NewFrame(bool) {}
bool ImGui_ImplOpenGL3_Init(const char *) { return failStage != 11; }
void ImGui_ImplOpenGL3_Shutdown() { ++rendererShutdowns; }
void ImGui_ImplOpenGL3_NewFrame() {}
void ImGui_ImplOpenGL3_RenderDrawData(ImDrawData *) {}

static void Reset() {
    acquires = releases = displayCalls = contextDestroys = surfaceDestroys = terminates = 0;
    platformShutdowns = rendererShutdowns = 0;
}
int main() {
    for (int stage : {1, 2, 4, 5, 6, 7, 8, 9, 10}) {
        Reset();
        failStage = stage;
        OpenGLGraphics graphics;
        assert(!graphics.Create());
        assert(terminates == 0);
        assert(contextDestroys == (stage >= 9 ? 1 : 0));
        assert(surfaceDestroys == (stage >= 10 ? 1 : 0));
    }
    Reset();
    failStage = 0;
    OpenGLGraphics graphics;
    assert(graphics.Create());
    graphics.Cleanup();
    assert(contextDestroys == 1 && surfaceDestroys == 1);
#ifdef SURFACELAB_SF_HOSTED
    assert(terminates == 0);
    puts("PASS SF EGL: nine failure paths, owned surface/context cleanup, host display is not terminated");
#else
    assert(terminates == 1);
    puts("PASS standalone EGL: owned resources and display are terminated");
#endif
}
