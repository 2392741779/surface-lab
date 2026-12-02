#pragma once
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <unistd.h>
#include <android/log.h>
extern bool sf_test_static_ready;
inline bool Failed(const char *name) { const char *mode = getenv("SF_TEST_FAIL"); return mode && strcmp(mode, name) == 0; }
inline bool inputClosed = false;
class AndroidImgui {
public:
    bool Init_Render(void *, float, float) { return !Failed("renderer"); }
    void NewFrame() {}
    void EndFrame() {}
    void Shutdown() { assert(inputClosed); }
};
inline std::unique_ptr<AndroidImgui> graphics;
struct ANativeWindow {};
namespace android {
struct ANativeWindowCreator {
    struct DisplayInfo { int width = 0, height = 0, orientation = 0; };
    static ANativeWindow *Create(const char *, int, int, bool) { static ANativeWindow overlayWindow; return Failed("window") ? nullptr : &overlayWindow; }
    static void Destroy(ANativeWindow *) {}
    static void Cleanup() {}
    static void ProcessMirrorDisplay() {}
};
}
inline android::ANativeWindowCreator::DisplayInfo displayInfo;
inline ANativeWindow *overlayWindow = nullptr;
inline int surfaceWidth, surfaceHeight, inputLongEdge, inputShortEdge;
inline bool overlayRunning = true, secureSurface = false;
inline void RefreshDisplayInfo() { assert(sf_test_static_ready); displayInfo = {Failed("display") ? 0 : 1440, 3200, 0}; }
inline void BeginOverlayFrame() { usleep(1000); }
inline void InitializeOverlayUi() {}
inline void RenderOverlayUi(bool *) {}
namespace Touch {
struct Size { float x, y; };
inline bool Init(Size, bool) { inputClosed = false; return !Failed("input"); }
inline void Close() { inputClosed = true; }
inline void FeedImGui() {}
inline bool NeedsReopen() { return false; }
inline int LastInitError() { return 0; }
inline void setOrientation(int) {}
}

namespace android::detail {
struct Functionals {
    int systemVersion = 17;
    bool RefBase__IncStrong = true, RefBase__DecStrong = true;
    bool String8__Constructor = true, String8__Destructor = true, LayerMetadata__Constructor = true;
    bool SurfaceComposerClient__Constructor = true, SurfaceComposerClient__CreateSurface = true;
    bool SurfaceControl__GetSurface = true, SurfaceControl__DisConnect = true;
    bool SurfaceComposerClient__Transaction__Constructor = true;
    bool SurfaceComposerClient__Transaction__SetLayer = true;
    bool SurfaceComposerClient__Transaction__SetTrustedOverlay = true;
    bool SurfaceComposerClient__Transaction__Apply = true;
    bool SurfaceComposerClient__GetDisplayState = true, SurfaceComposerClient__GetInternalDisplayToken = true;
    bool SurfaceComposerClient__GetPhysicalDisplayIds = true, SurfaceComposerClient__GetPhysicalDisplayToken = true;
    static const Functionals &GetInstance() { static Functionals instance; instance.SurfaceControl__GetSurface = !Failed("api"); return instance; }
};
}
