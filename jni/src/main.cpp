#include "overlay_runtime.h"
#include "AndroidImgui.h"
#include "GraphicsManager.h"

#include <algorithm>
#include <cerrno>
#include <unistd.h>

#ifdef SURFACELAB_SF_HOSTED
#include <atomic>
#include <cstring>
#include <dlfcn.h>
#include <pthread.h>
#ifdef SURFACELAB_INPUT_RELAY
#include "sf_input_service.h"
#include <chrono>
#endif

// 0 idle, 1 starting, 2 drawing, 3 stopped, negative errno on startup failure.
static std::atomic<int> sfState{0};
static std::atomic<bool> sfStopRequested{false};
#endif

static int RunOverlay() {
    secureSurface = false;

    ::graphics = GraphicsManager::getGraphicsInterface(GraphicsManager::OPENGL);

    ::RefreshDisplayInfo();
    if (::displayInfo.width <= 0 || ::displayInfo.height <= 0) {
        __android_log_print(ANDROID_LOG_ERROR, "SurfaceLab.SF", "Display query failed, pid=%d", getpid());
        return ENODEV;
    }

    ::surfaceWidth = std::max(displayInfo.width, displayInfo.height);
    ::surfaceHeight = std::max(displayInfo.width, displayInfo.height);
    ::inputLongEdge = std::max(displayInfo.width, displayInfo.height);
    ::inputShortEdge = std::min(displayInfo.width, displayInfo.height);

    ::overlayWindow = android::ANativeWindowCreator::Create("SurfaceLab", surfaceWidth, surfaceHeight, secureSurface);
    if (!::overlayWindow || !graphics->Init_Render(::overlayWindow, surfaceWidth, surfaceHeight)) {
        __android_log_print(ANDROID_LOG_ERROR, "SurfaceLab.SF", "Window/EGL initialization failed, pid=%d", getpid());
        return EIO;
    }

    if (!Touch::Init({static_cast<float>(inputLongEdge), static_cast<float>(inputShortEdge)}, true)) {
        __android_log_print(ANDROID_LOG_WARN, "SurfaceLab.SF", "Input unavailable for uid=%d; drawing continues without touch", getuid());
    } // Input remains read-only.
    Touch::setOrientation(displayInfo.orientation);
#ifdef SURFACELAB_INPUT_RELAY
    auto nextInputRetry=std::chrono::steady_clock::now()+std::chrono::seconds(2);
#endif

    ::InitializeOverlayUi();

#ifdef SURFACELAB_SF_HOSTED
    sfState.store(2);
    __android_log_print(ANDROID_LOG_INFO, "SurfaceLab.SF", "Drawing in surfaceflinger: pid=%d uid=%d", getpid(), getuid());
#endif
    while (overlayRunning
#ifdef SURFACELAB_SF_HOSTED
           && !sfStopRequested.load()
#endif
    ) {
#ifdef SURFACELAB_INPUT_RELAY
        ::RefreshDisplayInfo();
        Touch::setOrientation(displayInfo.orientation);
        if (Touch::NeedsReopen() && std::chrono::steady_clock::now()>=nextInputRetry) {
            Touch::Init({static_cast<float>(inputLongEdge),static_cast<float>(inputShortEdge)},true);
            nextInputRetry=std::chrono::steady_clock::now()+std::chrono::seconds(2);
        }
#endif
        BeginOverlayFrame();

        android::ANativeWindowCreator::ProcessMirrorDisplay();

#ifdef SURFACELAB_INPUT_RELAY
        Touch::FeedImGui();
#endif
        graphics->NewFrame();

#ifndef SURFACELAB_INPUT_RELAY
        ::RefreshDisplayInfo();
#endif
        ::RenderOverlayUi(&overlayRunning);

        graphics->EndFrame();
    }
    overlayRunning = false;
#ifdef SURFACELAB_SF_HOSTED
    Touch::Close();
#endif
    graphics->Shutdown();
    android::ANativeWindowCreator::Destroy(::overlayWindow);
    android::ANativeWindowCreator::Cleanup();
    return 0;
}

#ifdef SURFACELAB_SF_HOSTED
extern "C" __attribute__((visibility("default"))) int AYCPU_SF_Status() {
    return sfState.load();
}

extern "C" __attribute__((visibility("default"))) void AYCPU_SF_Stop() {
    sfStopRequested.store(true);
}

static void *SfWorker(void *) {
    pthread_setname_np(pthread_self(), "SurfaceLab.sf");
    // Take the linker lock once: wait until all dlopen constructors have completed.
    // Keep worker code pinned until the host process exits.
    const int result = []() -> int {
        Dl_info info{};
        if (!dladdr(reinterpret_cast<void *>(&AYCPU_SF_Status), &info) ||
            !dlopen(info.dli_fname, RTLD_NOW | RTLD_NOLOAD | RTLD_NODELETE)) {
            return ENOENT;
        }
#ifdef SURFACELAB_INPUT_RELAY
        struct Lease { int fd; ~Lease(){if(fd>=0) close(fd);} } inputLease{surface_lab::ConnectInputLease()};
        if (inputLease.fd<0)
            __android_log_print(ANDROID_LOG_WARN,"SurfaceLab.SF","Root input lease unavailable: errno=%d; trying direct input",errno);
#endif
        const auto &api = android::detail::Functionals::GetInstance();
        if (!api.RefBase__IncStrong || !api.RefBase__DecStrong ||
            !api.String8__Constructor || !api.String8__Destructor || !api.LayerMetadata__Constructor ||
            !api.SurfaceComposerClient__Constructor || !api.SurfaceComposerClient__CreateSurface ||
            !api.SurfaceControl__GetSurface || !api.SurfaceControl__DisConnect ||
            !api.SurfaceComposerClient__Transaction__Constructor ||
            !api.SurfaceComposerClient__Transaction__SetLayer ||
            !api.SurfaceComposerClient__Transaction__SetTrustedOverlay ||
            !api.SurfaceComposerClient__Transaction__Apply || !api.SurfaceComposerClient__GetDisplayState ||
            (api.systemVersion < 14 ? !api.SurfaceComposerClient__GetInternalDisplayToken :
                (!api.SurfaceComposerClient__GetPhysicalDisplayIds || !api.SurfaceComposerClient__GetPhysicalDisplayToken))) {
            __android_log_print(ANDROID_LOG_ERROR, "SurfaceLab.SF", "Required libgui/libutils API missing; worker stopped");
            return ENOSYS;
        }
        return RunOverlay();
    }();
    // The lease and all drawing resources are closed before publishing stopped.
    sfState.store(result == 0 ? 3 : -result);
    return nullptr;
}

#ifdef SURFACELAB_INPUT_RELAY
extern "C" __attribute__((visibility("default"))) int AYCPU_SF_ConfigureInput(const surface_lab::InputConfig* config) {
    if (!config) return EINVAL;
    const int state=sfState.load();
    if (state!=0 && state!=3) return EBUSY;
    return surface_lab::ConfigureInputClient(*config)?0:EINVAL;
}
#endif

extern "C" __attribute__((visibility("default"))) int AYCPU_SF_Start() {
    char process[256]{};
    ssize_t length = readlink("/proc/self/exe", process, sizeof(process) - 1);
    const char *name = strrchr(process, '/');
    if (length <= 0 || !name || strcmp(name + 1, "surfaceflinger") != 0)
        return EPERM;
    int expected = sfState.load();
    if (expected != 0 && expected != 3)
        return EALREADY;
    // State 3 is published only after the previous worker has released its resources.
    sfStopRequested.store(false);
    overlayRunning = true;
    if (!sfState.compare_exchange_strong(expected, 1))
        return EALREADY;
    pthread_attr_t attributes;
    int error = pthread_attr_init(&attributes);
    if (error == 0) {
        error = pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);
        if (error == 0) {
            pthread_t worker;
            error = pthread_create(&worker, &attributes, SfWorker, nullptr);
        }
        pthread_attr_destroy(&attributes);
    }
    if (error != 0) sfState.store(-error);
    return error;
}

#ifndef SURFACELAB_INPUT_RELAY
__attribute__((constructor)) static void LoadInSurfaceFlinger() {
    int error = AYCPU_SF_Start();
    if (error != 0)
        __android_log_print(ANDROID_LOG_WARN, "SurfaceLab.SF", "Startup refused: %d", error);
}
#endif // Legacy constructor: relay builds configure input before explicit Start.
#else
int main(int, char **) {
    return RunOverlay();
}
#endif
