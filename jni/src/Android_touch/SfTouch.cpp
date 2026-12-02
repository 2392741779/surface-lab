// SF uses read-only evdev or the authenticated root input relay.
#include "TouchHelperA.h"
#include "sf_input_broker.h"
#include "sf_pointer.h"
#include "imgui.h"
#include "imgui_internal.h"
#include <android/log.h>
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <mutex>
#include <poll.h>
#include <pthread.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>
#define TOUCH_LOG(level, ...) __android_log_print(level,"SurfaceLab.SF",__VA_ARGS__)
namespace Touch {
namespace {
using namespace surface_lab;
struct Source {int fd{-1};bool relayed{},alive{true};InputInfo info{};InputDecoder decoder;};
struct State {
    std::mutex mutex;
    PointerTracker pointer;
    std::vector<ImRect> rectangles;
    std::vector<Source> sources;
    std::atomic<bool> stopping{false},lost{false};
    bool initialized{},popup{},swap{};
    int wake{-1},error{},rotation{};
    float shortSide{},longSide{};
    pthread_t reader{};
    std::function<void(float,float)> tap;
};
State& Get() {static auto* state=new State;return *state;}
PointerPosition Map(float x,float y) {
    auto& state=Get();return MapPointer(x,y,state.shortSide,state.longSide,state.rotation,state.swap);
}
bool Hit(float x,float y) {
    auto& state=Get();const auto pos=Map(x,y);
    for (const auto& rect:state.rectangles) if(rect.Contains(ImVec2(pos.x,pos.y))) return true;
    return state.popup;
}
void Apply(size_t index,const InputFrame& frame,bool initial=false) {
    auto& state=Get();std::lock_guard<std::mutex> lock(state.mutex);
    state.pointer.Apply(index,state.sources[index].info,frame,initial,Hit);
}
void Lost(size_t index,int error) {
    auto& state=Get();auto& source=state.sources[index];source.alive=false;
    {std::lock_guard<std::mutex> lock(state.mutex);state.pointer.Remove(index);}
    state.lost.store(true);
    TOUCH_LOG(ANDROID_LOG_WARN,"SurfaceLab touch %s event%d disconnected: errno=%d; releasing pointer",
        source.relayed?"relay":"direct",source.info.event,error);
}
void* Read(void*) {
    auto& state=Get();pthread_setname_np(pthread_self(),"SLab.touch");
    while (!state.stopping.load()) {
        std::vector<pollfd> pollers{{state.wake,POLLIN,0}};
        for (const auto& source:state.sources) pollers.push_back({source.alive?source.fd:-1,POLLIN,0});
        const int ready=poll(pollers.data(),pollers.size(),250);
        if (ready<0) {if(errno==EINTR) continue;break;}
        if (state.stopping.load() || pollers[0].revents) break;
        if (ready==0) continue;
        for (size_t index=0; index<state.sources.size(); ++index) {
            auto& source=state.sources[index];const short events=pollers[index+1].revents;
            if (!source.alive) continue;
            if (events&(POLLERR|POLLHUP|POLLNVAL)) {Lost(index,ENODEV);continue;}
            if (!(events&POLLIN)) continue;
            if (source.relayed) {
                InputFrame frame{};
                const ssize_t count=recv(source.fd,&frame,sizeof(frame),MSG_TRUNC);
                if (count<0 && (errno==EINTR || errno==EAGAIN)) continue;
                if (count!=sizeof(frame) || !ValidInputFrame(frame)) {Lost(index,count<0?errno:EPROTO);continue;}
                Apply(index,frame);continue;
            }
            input_event batch[64]{};
            const ssize_t count=read(source.fd,batch,sizeof(batch));
            if (count<0 && (errno==EINTR || errno==EAGAIN)) continue;
            if (count<=0 || count%sizeof(input_event)) {Lost(index,count<0?errno:EIO);continue;}
            for (size_t n=0; n<static_cast<size_t>(count)/sizeof(input_event); ++n) {
                auto result=source.decoder.Consume(batch[n]);
                if (result==InputDecoder::Result::Snapshot) {
                    InputFrame frame{};input_absinfo slot{};
                    if (!ReadInputSnapshot(source.fd,frame) || ioctl(source.fd,EVIOCGABS(ABS_MT_SLOT),&slot)) {
                        Lost(index,errno?errno:EIO);break;
                    }
                    source.decoder.Reset(frame,slot.value);Apply(index,frame);
                } else if (result==InputDecoder::Result::Invalid) {Lost(index,EPROTO);break;}
                else if (result==InputDecoder::Result::Frame) Apply(index,source.decoder.Frame());
            }
        }
    }
    {std::lock_guard<std::mutex> lock(state.mutex);state.pointer.Cancel();}
    state.lost.store(true);return nullptr;
}
bool AddDirect(const InputInfo& candidate) {
    auto& state=Get();Source source;source.info=candidate;
    source.fd=OpenInputEvent(candidate.event);
    if (source.fd<0) return false;
    InputFrame initial{};input_absinfo slot{};
    if (!InspectInputDevice(source.fd,candidate.event,source.info) ||
        !ReadInputSnapshot(source.fd,initial) || ioctl(source.fd,EVIOCGABS(ABS_MT_SLOT),&slot)) {
        const int error=errno;close(source.fd);errno=error;return false;
    }
    source.decoder.Reset(initial,slot.value);state.sources.push_back(source);
    Apply(state.sources.size()-1,initial,true);
    TOUCH_LOG(ANDROID_LOG_INFO,"SurfaceLab touch direct event%d ready (uid=%d)",candidate.event,getuid());
    return true;
}
bool AddRelay(const InputInfo& candidate) {
    auto& state=Get();Source source;source.relayed=true;
    InputFrame initial{};
    source.fd=OpenInputStream(candidate.event,source.info,initial);
    if (source.fd<0) return false;
    source.decoder.Reset(initial);state.sources.push_back(source);
    Apply(state.sources.size()-1,initial,true);
    TOUCH_LOG(ANDROID_LOG_INFO,"SurfaceLab touch relay event%d ready (uid=%d)",candidate.event,getuid());
    return true;
}
}
bool Init(const My_Vector2& size,bool readOnly) {
    auto& state=Get();state.error=0;
    if (!readOnly || size.x<=0 || size.y<=0 || !std::isfinite(size.x) || !std::isfinite(size.y)) {
        state.error=!readOnly?ENOTSUP:EINVAL;errno=state.error;return false;
    }
    if (state.initialized && !state.lost.load()) return true;
    Close();
    {std::lock_guard<std::mutex> lock(state.mutex);
     state.shortSide=std::min(size.x,size.y);state.longSide=std::max(size.x,size.y);}
    std::vector<InputInfo> direct;
    ListLocalInputDevices(direct);
    for (const auto& info:direct) if(state.sources.size()<InputDevices) AddDirect(info);
    std::vector<InputInfo> remote;
    if (QueryInputDevices(remote)) {
        for (const auto& info:remote) {
            const bool present=std::any_of(state.sources.begin(),state.sources.end(),
                [&](const Source& source){return source.info.event==info.event;});
            if (!present && state.sources.size()<InputDevices) AddRelay(info);
        }
    } else TOUCH_LOG(ANDROID_LOG_WARN,"SurfaceLab touch root input list unavailable: errno=%d",errno);
    if (state.sources.empty()) {
        state.error=errno?errno:ENODEV;state.lost.store(true);
        TOUCH_LOG(ANDROID_LOG_ERROR,"SurfaceLab touch no direct/relay input available: uid=%d errno=%d",getuid(),state.error);
        return false;
    }
    state.wake=eventfd(0,EFD_CLOEXEC|EFD_NONBLOCK);
    if (state.wake<0) {const int error=errno;Close();state.error=error;return false;}
    state.stopping.store(false);state.lost.store(false);
    const int result=pthread_create(&state.reader,nullptr,Read,nullptr);
    if (result) {Close();state.error=result;errno=result;return false;}
    state.initialized=true;
    const auto relayed=std::count_if(state.sources.begin(),state.sources.end(),[](const Source& source){return source.relayed;});
    TOUCH_LOG(ANDROID_LOG_INFO,"SurfaceLab touch ready: direct=%zu relay=%zu; input queued for render thread",
        state.sources.size()-relayed,static_cast<size_t>(relayed));
    return true;
}
void Close() {
    auto& state=Get();state.stopping.store(true);
    if (state.wake>=0) {const uint64_t wake=1;const auto ignored=write(state.wake,&wake,sizeof(wake));(void)ignored;}
    if (state.initialized) pthread_join(state.reader,nullptr);
    state.initialized=false;
    for (const auto& source:state.sources) if(source.fd>=0) close(source.fd);
    state.sources.clear();
    if (state.wake>=0) close(state.wake);
    state.wake=-1;
    {std::lock_guard<std::mutex> lock(state.mutex);state.pointer.Cancel();state.tap=nullptr;}
}
bool NeedsReopen() {return !Get().initialized || Get().lost.load();}
int LastInitError() {return Get().error;}
void FeedImGui() {
    auto* context=ImGui::GetCurrentContext();if(!context) return;
    std::vector<ImRect> rectangles;
    for (auto* window:context->Windows) {
        if (!window->Active || window->Hidden || window->RootWindow!=window || (window->Flags&ImGuiWindowFlags_NoMouseInputs)) continue;
        ImRect rect=window->OuterRectClipped;rect.Expand(context->Style.TouchExtraPadding);rectangles.push_back(rect);
    }
    std::vector<PointerEvent> events;
    std::vector<PointerPosition> positions;
    std::function<void(float,float)> tap;
    PointerPosition tapped{};
    auto& state=Get();
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.rectangles.swap(rectangles);state.popup=context->OpenPopupStack.Size>0;
        events=state.pointer.Drain();
        for (const auto& event:events) positions.push_back(Map(event.x,event.y));
        if (state.tap) for(size_t i=0;i<events.size();++i) if(events[i].down && events[i].edge) {
            tap=std::move(state.tap);tapped=positions[i];break;
        }
    }
    auto& io=ImGui::GetIO();
    if (!events.empty()) io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
    for (size_t i=0;i<events.size();++i) {
        io.AddMousePosEvent(positions[i].x,positions[i].y);
        io.AddMouseButtonEvent(ImGuiMouseButton_Left,events[i].down);
    }
    if(tap) tap(tapped.x,tapped.y);
}
void setOrientation(int rotation) {auto& state=Get();std::lock_guard<std::mutex> lock(state.mutex);state.rotation=rotation&3;}
void setOtherTouch(bool swap) {auto& state=Get();std::lock_guard<std::mutex> lock(state.mutex);state.swap=swap;}
My_Vector2 Touch2Screen(const My_Vector2& coord) {
    auto& state=Get();std::lock_guard<std::mutex> lock(state.mutex);
    auto pos=Map(coord.x,coord.y);return {pos.x,pos.y};
}
My_Vector2 GetScale() {return {1,1};}
bool Touchpoint() {auto& state=Get();std::lock_guard<std::mutex> lock(state.mutex);return state.pointer.DownCount()>=2;}
bool ListenNextTap(const std::function<void(float,float)>& callback) {
    auto& state=Get();std::lock_guard<std::mutex> lock(state.mutex);
    if(!state.initialized || state.tap || !callback) return false;state.tap=callback;return true;
}
void CancelListenNextTap() {auto& state=Get();std::lock_guard<std::mutex> lock(state.mutex);state.tap=nullptr;}
// This SF path only observes input, as requested by Init(..., true).
void Down(float,float) {errno=ENOTSUP;}
void Move(float,float) {errno=ENOTSUP;}
void Up() {errno=ENOTSUP;}
void Move(touchObj*,float,float) {errno=ENOTSUP;}
void Upload() {}
void SetCallBack(const std::function<void(std::vector<Device>*)>&) {}
void RemoveCallBack() {}
} // namespace Touch
