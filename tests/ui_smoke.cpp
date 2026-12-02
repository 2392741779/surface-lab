// Headless interaction regression and actual ImGui draw-data preview.
#include "ui/overlay_ui.h"
#include "imgui_internal.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace {
std::unordered_map<ImGuiID, ImRect> rectangles;
std::unordered_map<std::string, ImGuiID> labels;
int checks = 0;
void CheckImpl(bool condition, int line) {
    ++checks;
    if (!condition) { std::fprintf(stderr, "UI check failed at line %d (check %d)\n", line, checks); std::abort(); }
}
#define Check(...) CheckImpl((__VA_ARGS__), __LINE__)
}
void ImGuiTestEngineHook_ItemAdd(ImGuiContext *, ImGuiID id, const ImRect &rect, const ImGuiLastItemData *) { rectangles[id] = rect; }
void ImGuiTestEngineHook_ItemInfo(ImGuiContext *, ImGuiID id, const char *label, ImGuiItemStatusFlags) { labels[label] = id; }
void ImGuiTestEngineHook_Log(ImGuiContext *, const char *, ...) {}
const char *ImGuiTestEngine_FindItemDebugLabel(ImGuiContext *, ImGuiID) { return "headless-ui-test"; }

namespace {
class Harness {
public:
    surface_lab::ui::OverlayUi ui;
    surface_lab::ui::RuntimeInfo runtime{1080, 860, true};
    bool running = true;
    ImVec2 pointer{-1000, -1000};
    bool down = false;
    Harness() {
        ImGui::CreateContext();
        surface_lab::ui::ConfigureStyle(1);
        ImGui::GetCurrentContext()->TestEngineHookItems = true;
        ImGui::GetIO().ConfigInputTrickleEventQueue = false;
        unsigned char *pixels; int width, height;
        ImGui::GetIO().Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
        ui.Reset(1);
        Frame(); Frame();
    }
    ~Harness() { ImGui::DestroyContext(); }
    void Frame() {
        rectangles.clear(); labels.clear();
        auto &io = ImGui::GetIO();
        io.DisplaySize = {static_cast<float>(runtime.width), static_cast<float>(runtime.height)};
        io.DeltaTime = 1.0f / 60;
        io.AddMousePosEvent(pointer.x, pointer.y);
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, down);
        ImGui::NewFrame();
        const bool current = ui.Draw(runtime);
        running = running && current;
        ImGui::Render();
    }
    ImRect Item(const std::string &label) {
        const auto found = labels.find(label);
        if (found == labels.end()) { std::fprintf(stderr, "Missing UI item: %s\n", label.c_str()); std::abort(); }
        Check(rectangles.count(found->second) == 1);
        return rectangles.at(found->second);
    }
    void Click(const std::string &label, float fraction = 0.5f) {
        const auto rect = Item(label);
        pointer = {rect.Min.x + rect.GetWidth() * fraction, rect.GetCenter().y};
        Frame(); down = true; Frame(); down = false; Frame(); Frame();
    }
    void Drag(const std::string &label, ImVec2 delta) {
        pointer = Item(label).GetCenter(); Frame(); down = true; Frame();
        pointer.x += delta.x; pointer.y += delta.y; Frame();
        down = false; Frame(); Frame();
    }
};

float Edge(const ImVec2 &a, const ImVec2 &b, float x, float y) {
    return (x - a.x) * (b.y - a.y) - (y - a.y) * (b.x - a.x);
}

// Small software rasterizer: samples the real font atlas and composites the
// real UI triangles. It is a documentation tool, not an Android renderer.
void SavePreview(const std::filesystem::path &path, int width, int height) {
    std::vector<unsigned char> image(width * height * 3);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const bool grid = x % 48 == 0 || y % 48 == 0;
            const int offset = (y * width + x) * 3;
            image[offset] = static_cast<unsigned char>(18 + y * 7 / height + (grid ? 4 : 0));
            image[offset + 1] = static_cast<unsigned char>(27 + y * 7 / height + (grid ? 4 : 0));
            image[offset + 2] = static_cast<unsigned char>(35 + y * 7 / height + (grid ? 4 : 0));
        }
    }
    unsigned char *atlas; int atlasWidth, atlasHeight;
    ImGui::GetIO().Fonts->GetTexDataAsRGBA32(&atlas, &atlasWidth, &atlasHeight);
    const auto *data = ImGui::GetDrawData();
    for (int listIndex = 0; listIndex < data->CmdListsCount; ++listIndex) {
        const auto *list = data->CmdLists[listIndex];
        for (const auto &command : list->CmdBuffer) {
            if (command.UserCallback) continue;
            for (unsigned int element = 0; element < command.ElemCount; element += 3) {
                const auto &a = list->VtxBuffer[list->IdxBuffer[command.IdxOffset + element] + command.VtxOffset];
                const auto &b = list->VtxBuffer[list->IdxBuffer[command.IdxOffset + element + 1] + command.VtxOffset];
                const auto &c = list->VtxBuffer[list->IdxBuffer[command.IdxOffset + element + 2] + command.VtxOffset];
                const float area = Edge(a.pos, b.pos, c.pos.x, c.pos.y);
                if (std::abs(area) < 0.0001f) continue;
                const int minX = std::max({0, static_cast<int>(std::floor(std::min({a.pos.x, b.pos.x, c.pos.x}))), static_cast<int>(command.ClipRect.x)});
                const int maxX = std::min({width, static_cast<int>(std::ceil(std::max({a.pos.x, b.pos.x, c.pos.x}))), static_cast<int>(command.ClipRect.z)});
                const int minY = std::max({0, static_cast<int>(std::floor(std::min({a.pos.y, b.pos.y, c.pos.y}))), static_cast<int>(command.ClipRect.y)});
                const int maxY = std::min({height, static_cast<int>(std::ceil(std::max({a.pos.y, b.pos.y, c.pos.y}))), static_cast<int>(command.ClipRect.w)});
                for (int y = minY; y < maxY; ++y) {
                    for (int x = minX; x < maxX; ++x) {
                        const float wa = Edge(b.pos, c.pos, x + 0.5f, y + 0.5f) / area;
                        const float wb = Edge(c.pos, a.pos, x + 0.5f, y + 0.5f) / area;
                        const float wc = 1 - wa - wb;
                        if (wa < 0 || wb < 0 || wc < 0) continue;
                        const int tx = std::clamp(static_cast<int>((wa * a.uv.x + wb * b.uv.x + wc * c.uv.x) * atlasWidth), 0, atlasWidth - 1);
                        const int ty = std::clamp(static_cast<int>((wa * a.uv.y + wb * b.uv.y + wc * c.uv.y) * atlasHeight), 0, atlasHeight - 1);
                        const auto *texel = &atlas[(ty * atlasWidth + tx) * 4];
                        auto channel = [&](int shift) {
                            return wa * ((a.col >> shift) & 255) + wb * ((b.col >> shift) & 255) + wc * ((c.col >> shift) & 255);
                        };
                        const float alpha = channel(IM_COL32_A_SHIFT) * texel[3] / (255 * 255);
                        for (int component = 0; component < 3; ++component) {
                            const int shift = component == 0 ? IM_COL32_R_SHIFT : component == 1 ? IM_COL32_G_SHIFT : IM_COL32_B_SHIFT;
                            const float source = channel(shift) * texel[component] / 255;
                            auto &destination = image[(y * width + x) * 3 + component];
                            destination = static_cast<unsigned char>(std::clamp(source * alpha + destination * (1 - alpha), 0.0f, 255.0f));
                        }
                    }
                }
            }
        }
    }
    std::ofstream output(path, std::ios::binary);
    output << "P6\n" << width << ' ' << height << "\n255\n";
    output.write(reinterpret_cast<const char *>(image.data()), image.size());
    Check(output.good());
}
} // namespace

int main(int argc, char **argv) {
    Check(argc == 2);
    Harness app;
    for (int frame = 0; frame < 130; ++frame) app.Frame();
    SavePreview(std::filesystem::path(argv[1]) / "overview.ppm", app.runtime.width, app.runtime.height);
    app.Click("Playground");
    Check(app.ui.State().page == surface_lab::ui::Page::Playground);
    app.Click("Tap to count  /  0");
    Check(app.ui.State().taps == 1);
    app.Click("Reset");
    Check(app.ui.State().taps == 0);
    app.Click("##progress", 0.75f);
    Check(app.ui.State().progress > 60);
    app.Drag("##touch-canvas", {70, 25});
    SavePreview(std::filesystem::path(argv[1]) / "playground.ppm", app.runtime.width, app.runtime.height);
    app.Click("Appearance");
    Check(app.ui.State().page == surface_lab::ui::Page::Appearance);
    app.Click("Sky");
    Check(app.ui.State().accent == 1);
    app.Click("Show frame history");
    Check(!app.ui.State().showGraph);
    app.Click("Restore appearance");
    Check(app.ui.State().accent == 0 && app.ui.State().showGraph);
    SavePreview(std::filesystem::path(argv[1]) / "appearance.ppm", app.runtime.width, app.runtime.height);
    const auto before = app.ui.State().position;
    app.Drag("##header-drag", {60, 40});
    Check(app.ui.State().position.x >= before.x + 59 && app.ui.State().position.y >= before.y + 39);
    app.Click("-##minimize");
    Check(app.ui.State().minimized);
    const auto compactBefore = app.ui.State().position;
    app.Drag("##restore", {35, 35});
    Check(app.ui.State().minimized && app.ui.State().position.x >= compactBefore.x + 34);
    app.Click("##restore");
    Check(!app.ui.State().minimized);
    for (auto size : {ImVec2{320, 480}, ImVec2{720, 1600}, ImVec2{1080, 2400},
                      ImVec2{2400, 1080}, ImVec2{1216, 2640}}) {
        app.runtime.width = static_cast<int>(size.x);
        app.runtime.height = static_cast<int>(size.y);
        app.runtime.touchReady = false;
        app.Frame(); app.Frame();
        const auto *window = ImGui::FindWindowByName("SurfaceLab##panel");
        Check(window && window->Pos.x >= 0 && window->Pos.y >= 0);
        Check(window->Pos.x + window->Size.x <= size.x && window->Pos.y + window->Size.y <= size.y);
        Check(app.running);
    }
    app.Click("x##close");
    Check(!app.running);
    std::printf("PASS UI: %d checks; tabs, counter, slider, touch canvas, appearance, drag, fold/restore, viewport bounds and close\n", checks);
}
