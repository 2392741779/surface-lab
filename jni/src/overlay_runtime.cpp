#include "overlay_runtime.h"
#include "ui/overlay_ui.h"

#include <algorithm>
#include <chrono>

std::unique_ptr<AndroidImgui> graphics;
ANativeWindow *overlayWindow = nullptr;
android::ANativeWindowCreator::DisplayInfo displayInfo{};
int inputLongEdge = 0, inputShortEdge = 0;
int surfaceWidth = 0, surfaceHeight = 0;
bool overlayRunning = true;
bool secureSurface = false;

namespace {
surface_lab::ui::OverlayUi ui;
}

void RefreshDisplayInfo() {
    using Clock = std::chrono::steady_clock;
    static Clock::time_point lastQuery{};
    const auto now = Clock::now();
    if (now - lastQuery < std::chrono::milliseconds(500)) return;
    const auto current = android::ANativeWindowCreator::GetDisplayInfo();
    if (current.width > 0 && current.height > 0) displayInfo = current;
    lastQuery = now;
}

void InitializeOverlayUi() {
    const float shortEdge = static_cast<float>(std::min(displayInfo.width, displayInfo.height));
    const float scale = std::clamp(shortEdge / 800.0f, 0.85f, 1.65f);
    surface_lab::ui::ConfigureStyle(scale);
    ui.Reset(scale);
    graphics->UpdateFontTexture();
}

void BeginOverlayFrame() {
    Touch::setOrientation(displayInfo.orientation);
    // The backing surface can be square; layout follows the visible display rectangle.
    ImGui::GetIO().DisplaySize = {static_cast<float>(displayInfo.width), static_cast<float>(displayInfo.height)};
}

void RenderOverlayUi(bool *running) {
    const surface_lab::ui::RuntimeInfo runtime{displayInfo.width, displayInfo.height, Touch::LastInitError() == 0};
    if (!ui.Draw(runtime) && running) *running = false;
}
