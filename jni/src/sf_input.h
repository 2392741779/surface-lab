#pragma once
#include <cerrno>
#include <cstddef>
#include <type_traits>
#include <cstdint>
#include <cstring>
#include <linux/input.h>
#include <vector>

namespace surface_lab {
constexpr uint32_t InputProtocol = 0x41534931;
constexpr size_t InputSlots = 10;
constexpr size_t InputDevices = 16;
constexpr uint32_t InputDirect = 1, InputPointer = 2;
struct InputSlot { int32_t tracking{-1}, x{}, y{}; };
// A complete frame prevents dropped socket packets from leaving a finger pressed.
struct InputFrame {
    uint32_t magic{InputProtocol};
    uint32_t reserved{};
    InputSlot slots[InputSlots]{};
};
struct InputInfo {
    int32_t event{-1};
    uint32_t properties{};
    input_absinfo x{}, y{};
    input_id id{};
    char name[80]{};
};
struct InputList {
    uint32_t magic{InputProtocol};
    int32_t error{};
    uint32_t count{};
    uint32_t reserved{};
    InputInfo devices[InputDevices]{};
};
struct InputStart {
    uint32_t magic{InputProtocol};
    int32_t error{};
    InputInfo info{};
    InputFrame initial{};
};
static_assert(sizeof(InputFrame) == 128 && sizeof(InputInfo) == 144 &&
              sizeof(InputList) == 2320 && sizeof(InputStart) == 280);
static_assert(std::is_trivially_copyable_v<InputFrame> && std::is_trivially_copyable_v<InputInfo>);
inline bool ValidInputInfo(const InputInfo& info) {
    return info.event >= 0 && info.event <= 4095 &&
        !(info.properties & ~(InputDirect | InputPointer)) &&
        memchr(info.name, 0, sizeof(info.name)) &&
        info.x.maximum > 0 && info.y.maximum > 0 &&
        info.x.maximum > info.x.minimum && info.y.maximum > info.y.minimum;
}
inline bool ValidInputFrame(const InputFrame& frame) {
    if (frame.magic != InputProtocol || frame.reserved) return false;
    for (const auto& slot : frame.slots) if (slot.tracking < -1) return false;
    return true;
}
// Read-only UI input, shared by the SF client and the root input helper.
bool QueryInputDevices(std::vector<InputInfo>& devices);
int OpenInputStream(int event, InputInfo& info, InputFrame& initial);
} // namespace surface_lab
