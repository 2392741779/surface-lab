#pragma once
#include "sf_input.h"
#include <algorithm>
#include <array>
#include <functional>
#include <utility>
namespace surface_lab {
struct PointerPosition { float x{}, y{}; };
struct PointerEvent { float x{}, y{}; bool down{}, edge{}; };
inline float NormalizeAxis(int32_t value, const input_absinfo& axis) {
    const int64_t span=static_cast<int64_t>(axis.maximum)-axis.minimum;
    if (span<=0) return 0;
    return std::clamp(static_cast<float>((static_cast<double>(value)-axis.minimum)/span),0.0f,1.0f);
}
inline PointerPosition MapPointer(float x, float y, float shortSide, float longSide, int rotation, bool swap=false) {
    if (swap) std::swap(x,y);
    switch (rotation&3) {
    case 1: return {y*longSide,(1-x)*shortSide};
    case 2: return {(1-x)*shortSide,(1-y)*longSide};
    case 3: return {(1-y)*longSide,x*shortSide};
    default:return {x*shortSide,y*longSide};
    }
}
class InputDecoder {
    InputFrame frame_{};
    int slot_{};
    bool dropped_{};
public:
    enum class Result { None, Frame, Snapshot, Invalid };
    void Reset(const InputFrame& initial, int slot=0) { frame_=initial;slot_=slot;dropped_=false; }
    const InputFrame& Frame() const { return frame_; }
    Result Consume(const input_event& event) {
        if (event.type==EV_SYN && event.code==SYN_DROPPED) { dropped_=true;return Result::None; }
        if (dropped_) return event.type==EV_SYN && event.code==SYN_REPORT?Result::Snapshot:Result::None;
        if (event.type==EV_ABS) {
            if (event.code==ABS_MT_SLOT) {slot_=event.value;return Result::None;}
            if (slot_<0 || slot_>=static_cast<int>(InputSlots)) return Result::None;
            auto& slot=frame_.slots[slot_];
            if (event.code==ABS_MT_TRACKING_ID) slot.tracking=event.value;
            else if (event.code==ABS_MT_POSITION_X) slot.x=event.value;
            else if (event.code==ABS_MT_POSITION_Y) slot.y=event.value;
        }
        if (event.type==EV_SYN && event.code==SYN_REPORT)
            return ValidInputFrame(frame_)?Result::Frame:Result::Invalid;
        return Result::None;
    }
};
// All methods run under the touch state mutex. Readers never access ImGui.
class PointerTracker {
    std::array<InputFrame,InputDevices> previous_{};
    int device_{-1},slot_{-1},tracking_{-1};
    bool onUI_{};
    PointerPosition last_{};
    std::vector<PointerEvent> queue_;
    void Push(PointerEvent event) {
        if (!event.edge && !queue_.empty() && !queue_.back().edge) {queue_.back()=event;return;}
        if (queue_.size()>=256) {
            // Explicit release on overflow avoids a stuck drag after a stalled renderer.
            queue_.clear();queue_.push_back({last_.x,last_.y,false,true});
            if (!event.down) return;
            event.edge=true;
        }
        queue_.push_back(event);
    }
    void Release() {
        if (device_>=0) Push({last_.x,last_.y,false,true});
        device_=slot_=tracking_=-1;onUI_=false;
    }
public:
    using HitTest=std::function<bool(float,float)>;
    void Apply(size_t device, const InputInfo& info, const InputFrame& frame,
               bool initial=false, const HitTest& hit={}) {
        if (device>=InputDevices || !ValidInputFrame(frame)) return;
        if (initial) { previous_[device]=frame;return; }
        auto point=[&](size_t slot) {return PointerPosition{
            NormalizeAxis(frame.slots[slot].x,info.x),NormalizeAxis(frame.slots[slot].y,info.y)};};
        if (device_==static_cast<int>(device)) {
            if (frame.slots[slot_].tracking!=tracking_) Release();
            else {
                const auto pos=point(slot_);
                if (pos.x!=last_.x || pos.y!=last_.y) {last_=pos;Push({pos.x,pos.y,true,false});}
            }
        }
        for (size_t slot=0; slot<InputSlots; ++slot) {
            const int tracking=frame.slots[slot].tracking;
            if (tracking<0 || tracking==previous_[device].slots[slot].tracking) continue;
            const auto pos=point(slot);
            const bool onUI=hit && hit(pos.x,pos.y);
            if (device_>=0 && (onUI_ || !onUI)) continue;
            Release();device_=static_cast<int>(device);slot_=static_cast<int>(slot);
            tracking_=tracking;onUI_=onUI;last_=pos;
            Push({pos.x,pos.y,true,true});break;
        }
        previous_[device]=frame;
    }
    void Remove(size_t device) {
        if (device>=InputDevices) return;
        if (device_==static_cast<int>(device)) Release();
        previous_[device]=InputFrame{};
    }
    void Cancel() {
        Release();previous_={};
        if (queue_.empty() || queue_.back().down) Push({last_.x,last_.y,false,true});
    }
    std::vector<PointerEvent> Drain() { std::vector<PointerEvent> result;result.swap(queue_);return result; }
    size_t PendingCount() const {return queue_.size();}
    bool Down() const {return device_>=0;}
    PointerPosition Position() const {return last_;}
    size_t DownCount() const {
        size_t count=0;
        for (const auto& frame:previous_) for(const auto& slot:frame.slots) count+=slot.tracking>=0;
        return count;
    }
};
} // namespace surface_lab
