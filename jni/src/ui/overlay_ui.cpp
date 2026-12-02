#include "overlay_ui.h"
#include "surface_lab/project.h"
#include "surface_lab/demo_font.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace surface_lab::ui {
namespace {
constexpr ImVec4 accents[] = {
    {0.38f, 0.88f, 0.72f, 1.0f},
    {0.42f, 0.70f, 1.00f, 1.0f},
    {1.00f, 0.63f, 0.47f, 1.0f},
};
ImU32 Color(ImVec4 color, float alpha = 1.0f) {
    color.w *= alpha;
    return ImGui::ColorConvertFloat4ToU32(color);
}
void Palette(int accent) {
    auto &style = ImGui::GetStyle();
    const auto tint = accents[std::clamp(accent, 0, 2)];
    style.Colors[ImGuiCol_Text] = {0.91f, 0.94f, 0.96f, 1.0f};
    style.Colors[ImGuiCol_TextDisabled] = {0.55f, 0.63f, 0.68f, 1.0f};
    style.Colors[ImGuiCol_WindowBg] = {0.055f, 0.075f, 0.095f, 1.0f};
    style.Colors[ImGuiCol_ChildBg] = {0.085f, 0.11f, 0.135f, 1.0f};
    style.Colors[ImGuiCol_Border] = {0.20f, 0.26f, 0.29f, 0.65f};
    style.Colors[ImGuiCol_Separator] = style.Colors[ImGuiCol_Border];
    style.Colors[ImGuiCol_FrameBg] = {0.13f, 0.18f, 0.21f, 1.0f};
    style.Colors[ImGuiCol_FrameBgHovered] = {0.19f, 0.27f, 0.30f, 1.0f};
    style.Colors[ImGuiCol_FrameBgActive] = {0.22f, 0.33f, 0.35f, 1.0f};
    style.Colors[ImGuiCol_Button] = {0.14f, 0.21f, 0.24f, 1.0f};
    style.Colors[ImGuiCol_ButtonHovered] = {0.20f, 0.32f, 0.35f, 1.0f};
    style.Colors[ImGuiCol_ButtonActive] = {0.24f, 0.40f, 0.41f, 1.0f};
    style.Colors[ImGuiCol_CheckMark] = tint;
    style.Colors[ImGuiCol_SliderGrab] = tint;
    style.Colors[ImGuiCol_SliderGrabActive] = tint;
    style.Colors[ImGuiCol_PlotLines] = tint;
    style.Colors[ImGuiCol_PlotHistogram] = tint;
    style.Colors[ImGuiCol_Header] = {tint.x, tint.y, tint.z, 0.16f};
    style.Colors[ImGuiCol_HeaderHovered] = {tint.x, tint.y, tint.z, 0.24f};
    style.Colors[ImGuiCol_HeaderActive] = {tint.x, tint.y, tint.z, 0.32f};
}
void Mark(ImVec2 origin, float size, ImU32 color) {
    auto *draw = ImGui::GetWindowDrawList();
    draw->AddRect({origin.x, origin.y + size * 0.25f},
                  {origin.x + size * 0.72f, origin.y + size}, color, size * 0.10f, 0, size * 0.075f);
    draw->AddRectFilled({origin.x + size * 0.28f, origin.y},
                        {origin.x + size, origin.y + size * 0.72f}, color, size * 0.10f);
}
void Metric(const char *id, const char *label, const char *value, const char *unit,
            float width, float scale, ImVec4 accent) {
    ImGui::BeginChild(id, {width, 106.0f * scale}, ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar);
    ImGui::TextDisabled("%s", label);
    ImGui::SetWindowFontScale(1.65f);
    ImGui::TextColored(accent, "%s", value);
    ImGui::SetWindowFontScale(1.0f);
    ImGui::SameLine();
    ImGui::TextDisabled("%s", unit);
    ImGui::EndChild();
}
} // namespace

void ConfigureStyle(float scale) {
    ImGui::StyleColorsDark();
    auto &style = ImGui::GetStyle();
    style.WindowPadding = {20.0f, 18.0f};
    style.FramePadding = {12.0f, 10.0f};
    style.ItemSpacing = {12.0f, 12.0f};
    style.ItemInnerSpacing = {8.0f, 6.0f};
    style.WindowRounding = 18.0f;
    style.ChildRounding = 12.0f;
    style.FrameRounding = 8.0f;
    style.GrabRounding = 8.0f;
    style.ScrollbarRounding = 8.0f;
    style.ScrollbarSize = 10.0f;
    style.WindowBorderSize = 1.0f;
    style.ChildBorderSize = 1.0f;
    style.GrabMinSize = 22.0f;
    style.TouchExtraPadding = {2.0f, 2.0f};
    style.ScaleAllSizes(scale);
    Palette(0);
    auto &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigWindowsMoveFromTitleBarOnly = true;
    io.Fonts->Clear();
    ImFontConfig font;
    font.FontDataOwnedByAtlas = false;
    font.OversampleH = 2;
    font.OversampleV = 2;
    font.SizePixels = 20.0f * scale;
    io.FontDefault = io.Fonts->AddFontFromMemoryTTF(
        const_cast<unsigned char *>(assets::FontData), sizeof(assets::FontData), font.SizePixels, &font);
    if (!io.FontDefault) io.FontDefault = io.Fonts->AddFontDefault();
}

void OverlayUi::Reset(float scale) {
    scale_ = std::clamp(scale, 0.75f, 1.65f);
    state_ = {};
    frameRates_.fill(0.0f);
    frameOffset_ = 0;
    compactDragged_ = false;
    padPosition_ = {0.5f, 0.5f};
}

void OverlayUi::ClampPosition(const RuntimeInfo &runtime, ImVec2 size) {
    const float margin = 12.0f * scale_;
    state_.position.x = std::clamp(state_.position.x, margin,
                                  std::max(margin, runtime.width - size.x - margin));
    state_.position.y = std::clamp(state_.position.y, margin,
                                  std::max(margin, runtime.height - size.y - margin));
}

void OverlayUi::Header(bool &running, float width) {
    const float button = 42.0f * scale_;
    const auto origin = ImGui::GetCursorScreenPos();
    const float handleWidth = std::max(1.0f, width - 2 * button - 2 * ImGui::GetStyle().ItemSpacing.x);
    ImGui::InvisibleButton("##header-drag", {handleWidth, 52.0f * scale_});
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
        state_.position.x += ImGui::GetIO().MouseDelta.x;
        state_.position.y += ImGui::GetIO().MouseDelta.y;
    }
    Mark({origin.x, origin.y + 7 * scale_}, 30 * scale_, Color(accents[state_.accent]));
    auto *draw = ImGui::GetWindowDrawList();
    draw->AddText(ImGui::GetFont(), 24 * scale_, {origin.x + 44 * scale_, origin.y},
                  IM_COL32(233, 242, 244, 255), "SurfaceLab");
    draw->AddText({origin.x + 44 * scale_, origin.y + 29 * scale_},
                  IM_COL32(142, 161, 174, 255), "OVERLAY PLAYGROUND");
    ImGui::SameLine();
    if (ImGui::Button("-##minimize", {button, button})) state_.minimized = true;
    ImGui::SameLine();
    if (ImGui::Button("x##close", {button, button})) running = false;
}

void OverlayUi::Overview(const RuntimeInfo &runtime) {
    ImGui::SetWindowFontScale(1.20f);
    ImGui::TextUnformatted("A little space to experiment.");
    ImGui::SetWindowFontScale(1.0f);
    ImGui::TextWrapped("Rendering, touch and a few useful controls. All in one floating window.");
    ImGui::Spacing();
    char fps[24], frameTime[24];
    const float rate = ImGui::GetIO().Framerate;
    std::snprintf(fps, sizeof(fps), "%.0f", rate);
    std::snprintf(frameTime, sizeof(frameTime), "%.1f", rate > 0 ? 1000.0f / rate : 0.0f);
    const float width = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    Metric("##fps", "FRAME RATE", fps, "fps", width, scale_, accents[state_.accent]);
    ImGui::SameLine();
    Metric("##time", "FRAME TIME", frameTime, "ms", width, scale_, accents[state_.accent]);
    ImGui::Spacing();
    ImGui::TextDisabled("SESSION");
    ImGui::Text("Display       %d x %d", runtime.width, runtime.height);
    ImGui::TextUnformatted("Touch input");
    ImGui::SameLine();
    ImGui::TextColored(runtime.touchReady ? accents[state_.accent] : ImVec4(1, 0.70f, 0.4f, 1),
                       "%s", runtime.touchReady ? "Connected" : "Unavailable");
    if (state_.showGraph) {
        ImGui::Spacing();
        ImGui::TextDisabled("FRAME HISTORY");
        const float ceiling = std::max(120.0f, *std::max_element(frameRates_.begin(), frameRates_.end()) * 1.15f);
        ImGui::PlotLines("##frame-history", frameRates_.data(), static_cast<int>(frameRates_.size()),
                         frameOffset_, nullptr, 0, ceiling, {ImGui::GetContentRegionAvail().x, 80 * scale_});
    }
    ImGui::Spacing();
    ImGui::TextWrapped("Drag the header to move. Use - to fold into a small floating tile.");
}

void OverlayUi::Playground() {
    ImGui::SetWindowFontScale(1.20f);
    ImGui::TextUnformatted("Touch. Move. Make it yours.");
    ImGui::SetWindowFontScale(1.0f);
    ImGui::TextWrapped("These controls only change this demo.");
    ImGui::Spacing();
    char counter[48];
    std::snprintf(counter, sizeof(counter), "Tap to count  /  %d", state_.taps);
    if (ImGui::Button(counter, {ImGui::GetContentRegionAvail().x - 92 * scale_, 46 * scale_})) ++state_.taps;
    ImGui::SameLine();
    if (ImGui::Button("Reset", {80 * scale_, 46 * scale_})) state_.taps = 0;
    ImGui::TextDisabled("PROGRESS");
    ImGui::SetNextItemWidth(-1);
    ImGui::SliderFloat("##progress", &state_.progress, 0, 100, "%.0f %%");
    ImGui::Spacing();
    ImGui::TextDisabled("TOUCH CANVAS");
    const auto origin = ImGui::GetCursorScreenPos();
    const ImVec2 size{ImGui::GetContentRegionAvail().x, 148 * scale_};
    ImGui::InvisibleButton("##touch-canvas", size);
    const bool active = ImGui::IsItemActive();
    if (active) {
        const auto pointer = ImGui::GetIO().MousePos;
        padPosition_ = {std::clamp((pointer.x - origin.x) / size.x, 0.0f, 1.0f),
                        std::clamp((pointer.y - origin.y) / size.y, 0.0f, 1.0f)};
    }
    auto *draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(origin, {origin.x + size.x, origin.y + size.y}, IM_COL32(25, 40, 47, 255), 12 * scale_);
    draw->AddRect(origin, {origin.x + size.x, origin.y + size.y}, Color(accents[state_.accent], active ? 0.7f : 0.25f), 12 * scale_);
    const ImVec2 point{origin.x + padPosition_.x * size.x, origin.y + padPosition_.y * size.y};
    const float pulse = state_.animate ? 2.5f * static_cast<float>(std::sin(ImGui::GetTime() * 3)) : 0;
    draw->AddCircleFilled(point, (22 + pulse) * scale_, Color(accents[state_.accent], 0.13f));
    draw->AddCircleFilled(point, 7 * scale_, Color(accents[state_.accent]));
    draw->AddText({origin.x + 14 * scale_, origin.y + 12 * scale_}, IM_COL32(142, 161, 174, 255), "Drag a finger here");
    ImGui::TextDisabled("x %.0f%%   y %.0f%%", padPosition_.x * 100, padPosition_.y * 100);
}

void OverlayUi::Appearance() {
    ImGui::SetWindowFontScale(1.20f);
    ImGui::TextUnformatted("A quieter kind of overlay.");
    ImGui::SetWindowFontScale(1.0f);
    ImGui::TextWrapped("Choose an accent and adjust the feel of your window.");
    ImGui::Spacing();
    ImGui::TextDisabled("ACCENT COLOR");
    const char *names[] = {"Mint", "Sky", "Peach"};
    for (int index = 0; index < 3; ++index) {
        if (index) ImGui::SameLine();
        ImGui::PushID(index);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(accents[index].x, accents[index].y, accents[index].z, state_.accent == index ? 0.35f : 0.12f));
        if (ImGui::Button(names[index], {92 * scale_, 44 * scale_})) state_.accent = index;
        ImGui::PopStyleColor();
        ImGui::PopID();
    }
    ImGui::Spacing();
    ImGui::TextDisabled("WINDOW OPACITY");
    ImGui::SetNextItemWidth(-1);
    ImGui::SliderFloat("##opacity", &state_.opacity, 0.75f, 1.0f, "%.2f");
    ImGui::Checkbox("Animate touch feedback", &state_.animate);
    ImGui::Checkbox("Show frame history", &state_.showGraph);
    ImGui::Spacing();
    if (ImGui::Button("Restore appearance", {0, 44 * scale_})) {
        state_.accent = 0;
        state_.opacity = 0.97f;
        state_.animate = true;
        state_.showGraph = true;
    }
    ImGui::Spacing();
    ImGui::TextWrapped("Preferences last for this session. Close the window with x when you are done.");
}

void OverlayUi::DrawCompact(const RuntimeInfo &runtime) {
    const float side = 72 * scale_;
    ClampPosition(runtime, {side, side});
    ImGui::SetNextWindowPos(state_.position);
    ImGui::SetNextWindowSize({side, side});
    ImGui::SetNextWindowBgAlpha(state_.opacity);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    ImGui::Begin("SurfaceLab##tile", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    const auto origin = ImGui::GetCursorScreenPos();
    const bool released = ImGui::InvisibleButton("##restore", {side, side});
    if (ImGui::IsItemActivated()) compactDragged_ = false;
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 6 * scale_)) {
        compactDragged_ = true;
        state_.position.x += ImGui::GetIO().MouseDelta.x;
        state_.position.y += ImGui::GetIO().MouseDelta.y;
    }
    if (released && !compactDragged_) state_.minimized = false;
    Mark({origin.x + 21 * scale_, origin.y + 21 * scale_}, 30 * scale_, Color(accents[state_.accent]));
    ImGui::End();
    ImGui::PopStyleVar();
}

bool OverlayUi::Draw(const RuntimeInfo &runtime) {
    if (runtime.width <= 0 || runtime.height <= 0) return true;
    Palette(state_.accent);
    frameRates_[frameOffset_] = ImGui::GetIO().Framerate;
    frameOffset_ = (frameOffset_ + 1) % static_cast<int>(frameRates_.size());
    const float margin = 12 * scale_;
    const ImVec2 size{std::min(560 * scale_, runtime.width - 2 * margin),
                      std::min(720 * scale_, runtime.height - 2 * margin)};
    if (state_.position.x < 0) {
        state_.position = {(runtime.width - size.x) * 0.5f,
                           std::min(72 * scale_, (runtime.height - size.y) * 0.5f)};
    }
    if (state_.minimized) {
        DrawCompact(runtime);
        return true;
    }
    ClampPosition(runtime, size);
    ImGui::SetNextWindowPos(state_.position);
    ImGui::SetNextWindowSize(size);
    ImGui::SetNextWindowBgAlpha(state_.opacity);
    ImGui::Begin("SurfaceLab##panel", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar);
    bool running = true;
    const float contentWidth = ImGui::GetContentRegionAvail().x;
    Header(running, contentWidth);
    ImGui::Separator();
    const bool narrow = size.x < 450 * scale_;
    const char *labels[] = {narrow ? "Status" : "Overview", narrow ? "Play" : "Playground", narrow ? "Style" : "Appearance"};
    const float tabWidth = (contentWidth - 2 * ImGui::GetStyle().ItemSpacing.x) / 3;
    for (int index = 0; index < 3; ++index) {
        if (index) ImGui::SameLine();
        if (ImGui::Selectable(labels[index], static_cast<int>(state_.page) == index, 0, {tabWidth, 36 * scale_}))
            state_.page = static_cast<Page>(index);
    }
    const float bodyHeight = std::max(1.0f, ImGui::GetContentRegionAvail().y - 39 * scale_);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
    if (ImGui::BeginChild("##content", {0, bodyHeight})) {
        switch (state_.page) {
            case Page::Overview: Overview(runtime); break;
            case Page::Playground: Playground(); break;
            case Page::Appearance: Appearance(); break;
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::Separator();
    ImGui::TextDisabled("SurfaceLab %s", Version);
    const char *hint = state_.minimized ? "Folded" : "Drag header to move";
    if (ImGui::GetContentRegionAvail().x > 350 * scale_) {
        ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::CalcTextSize(hint).x - 20 * scale_);
        ImGui::TextDisabled("%s", hint);
    }
    ImGui::End();
    return running;
}
} // namespace surface_lab::ui
