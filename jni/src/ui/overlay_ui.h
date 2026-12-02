#pragma once

#include "imgui.h"
#include <array>

namespace surface_lab::ui {
struct RuntimeInfo {
    int width = 0;
    int height = 0;
    bool touchReady = false;
};

enum class Page { Overview, Playground, Appearance };

struct UiState {
    ImVec2 position{-1.0f, -1.0f};
    Page page = Page::Overview;
    bool minimized = false;
    bool animate = true;
    bool showGraph = true;
    int taps = 0;
    int accent = 0;
    float progress = 42.0f;
    float opacity = 0.97f;
};

// Shared by the Android overlay and the headless UI test/preview harness.
void ConfigureStyle(float scale);
class OverlayUi {
public:
    void Reset(float scale);
    bool Draw(const RuntimeInfo &runtime);
    const UiState &State() const { return state_; }

private:
    void Header(bool &running, float width);
    void Overview(const RuntimeInfo &runtime);
    void Playground();
    void Appearance();
    void DrawCompact(const RuntimeInfo &runtime);
    void ClampPosition(const RuntimeInfo &runtime, ImVec2 size);
    UiState state_{};
    float scale_ = 1.0f;
    bool compactDragged_ = false;
    std::array<float, 120> frameRates_{};
    int frameOffset_ = 0;
    ImVec2 padPosition_{0.5f, 0.5f};
};
} // namespace surface_lab::ui
