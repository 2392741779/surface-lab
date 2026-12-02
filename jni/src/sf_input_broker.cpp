#include "sf_input_broker.h"
#include <algorithm>
#include <iterator>
#include <utility>
#include <cstdio>
#include <cstdlib>
#include <dirent.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace surface_lab {
namespace {
bool IsSet(const unsigned char* bits, unsigned bit) {
    return bits[bit / 8] & (1u << (bit % 8));
}
bool InspectInput(int fd, int event, InputInfo& info) {
    struct stat st{};
    if (fstat(fd, &st) || !S_ISCHR(st.st_mode)) { errno = ENODEV; return false; }
    unsigned char bits[ABS_CNT / 8 + 1]{};
    if (ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(bits)), bits) < 0) return false;
    if (!IsSet(bits, ABS_MT_SLOT) || !IsSet(bits, ABS_MT_POSITION_X) ||
        !IsSet(bits, ABS_MT_POSITION_Y)) { errno = ENODEV; return false; }
    info = InputInfo{};
    info.event = event;
    if (ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &info.x) ||
        ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &info.y)) return false;
    ioctl(fd, EVIOCGID, &info.id);
    ioctl(fd, EVIOCGNAME(sizeof(info.name) - 1), info.name);
    unsigned char props[INPUT_PROP_CNT / 8 + 1]{};
    if (ioctl(fd, EVIOCGPROP(sizeof(props)), props) >= 0) {
        if (IsSet(props, INPUT_PROP_DIRECT)) info.properties |= InputDirect;
        if (IsSet(props, INPUT_PROP_POINTER)) info.properties |= InputPointer;
    }
    if (!ValidInputInfo(info)) { errno = EPROTO; return false; }
    return true;
}
int OpenEvent(int event) {
    if (event < 0 || event > 4095) { errno = EINVAL; return -1; }
    char path[64]{};
    snprintf(path, sizeof(path), "/dev/input/event%d", event);
    return open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
}
} // namespace

bool ReadInputSnapshot(int fd, InputFrame& frame) {
    frame = InputFrame{};
    input_absinfo slots{};
    if (ioctl(fd, EVIOCGABS(ABS_MT_SLOT), &slots)) return false;
    const int count = static_cast<int>(std::max<int64_t>(0, std::min<int64_t>(InputSlots, static_cast<int64_t>(slots.maximum) + 1)));
    struct { __u32 code; __s32 values[InputSlots]; } request{};
    request.code = ABS_MT_TRACKING_ID;
    std::fill(std::begin(request.values), std::end(request.values), -1);
    if (ioctl(fd, EVIOCGMTSLOTS(sizeof(request)), &request)) return false;
    for (int i = 0; i < count; ++i) frame.slots[i].tracking = request.values[i];
    request.code = ABS_MT_POSITION_X;
    if (ioctl(fd, EVIOCGMTSLOTS(sizeof(request)), &request)) return false;
    for (int i = 0; i < count; ++i) frame.slots[i].x = request.values[i];
    request.code = ABS_MT_POSITION_Y;
    if (ioctl(fd, EVIOCGMTSLOTS(sizeof(request)), &request)) return false;
    for (int i = 0; i < count; ++i) frame.slots[i].y = request.values[i];
    return ValidInputFrame(frame);
}

InputRelay::InputRelay(int source, int client, const InputFrame& initial,
                      bool (*snapshot)(int, InputFrame&))
    : source_(source), client_(client), frame_(initial), snapshot_(snapshot) {
    input_absinfo slot{};
    if (!ioctl(source_, EVIOCGABS(ABS_MT_SLOT), &slot)) slot_ = slot.value;
}
InputRelay::~InputRelay() {
    if (source_ >= 0) close(source_);
    if (client_ >= 0) close(client_);
}
InputRelay::InputRelay(InputRelay&& other) noexcept : snapshot_(nullptr) { *this = std::move(other); }
InputRelay& InputRelay::operator=(InputRelay&& other) noexcept {
    if (this != &other) {
        if (source_ >= 0) close(source_);
        if (client_ >= 0) close(client_);
        source_ = other.source_; client_ = other.client_; slot_ = other.slot_;
        frame_ = other.frame_; dropped_ = other.dropped_;
        snapshot_ = other.snapshot_;
        other.source_ = other.client_ = -1;
    }
    return *this;
}
bool InputRelay::Publish() {
    ssize_t sent;
    do { sent = send(client_, &frame_, sizeof(frame_), MSG_NOSIGNAL | MSG_DONTWAIT); }
    while (sent < 0 && errno == EINTR);
    // Disconnect instead of losing a release frame. SF then releases all fingers and reopens.
    return sent == sizeof(frame_);
}
bool InputRelay::Pump() {
    input_event events[64]{};
    ssize_t bytes;
    do { bytes = read(source_, events, sizeof(events)); } while (bytes < 0 && errno == EINTR);
    if (bytes < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return true;
    if (bytes <= 0 || bytes % sizeof(input_event)) return false;
    for (size_t i = 0; i < static_cast<size_t>(bytes) / sizeof(input_event); ++i) {
        const auto& ev = events[i];
        if (ev.type == EV_SYN && ev.code == SYN_DROPPED) { dropped_ = true; continue; }
        if (dropped_) {
            // Linux requires ignoring events through the next SYN_REPORT before a state query.
            if (ev.type != EV_SYN || ev.code != SYN_REPORT) continue;
            if (!snapshot_ || !snapshot_(source_, frame_)) return false;
            input_absinfo slot{};
            slot_ = ioctl(source_, EVIOCGABS(ABS_MT_SLOT), &slot) == 0 ? slot.value : 0;
            dropped_ = false;
            if (!Publish()) return false;
            continue;
        }
        if (ev.type == EV_ABS) {
            if (ev.code == ABS_MT_SLOT) { slot_ = ev.value; continue; }
            if (slot_ < 0 || slot_ >= static_cast<int>(InputSlots)) continue;
            auto& slot = frame_.slots[slot_];
            if (ev.code == ABS_MT_TRACKING_ID) slot.tracking = ev.value;
            else if (ev.code == ABS_MT_POSITION_X) slot.x = ev.value;
            else if (ev.code == ABS_MT_POSITION_Y) slot.y = ev.value;
        } else if (ev.type == EV_SYN && ev.code == SYN_REPORT) {
            if (!ValidInputFrame(frame_) || !Publish()) return false;
        }
    }
    return true;
}

std::vector<int> InputEventNumbers(const char* path) {
    std::vector<int> numbers;
    DIR* directory = opendir(path);
    if (!directory) return numbers;
    while (auto* entry = readdir(directory)) {
        if (strncmp(entry->d_name, "event", 5) || !entry->d_name[5]) continue;
        char* end = nullptr;
        errno = 0;
        const long value = strtol(entry->d_name + 5, &end, 10);
        if (!errno && end && !*end && value >= 0 && value <= 4095)
            numbers.push_back(static_cast<int>(value));
    }
    closedir(directory);
    std::sort(numbers.begin(), numbers.end());
    numbers.erase(std::unique(numbers.begin(), numbers.end()), numbers.end());
    return numbers;
}
int OpenInputEvent(int event) { return OpenEvent(event); }
bool InspectInputDevice(int fd, int event, InputInfo& info) { return InspectInput(fd, event, info); }
bool ListLocalInputDevices(std::vector<InputInfo>& devices) {
    devices.clear();
    const auto numbers = InputEventNumbers();
    int accessError = 0;
    for (int number : numbers) {
        const int fd = OpenEvent(number);
        if (fd < 0) { if (errno == EACCES || errno == EPERM) accessError = errno; continue; }
        InputInfo info{};
        if (InspectInput(fd, number, info)) devices.push_back(info);
        close(fd);
    }
    const bool nonPointer = std::any_of(devices.begin(), devices.end(),
        [](const InputInfo& info) { return !(info.properties & InputPointer); });
    if (nonPointer) devices.erase(std::remove_if(devices.begin(), devices.end(),
        [](const InputInfo& info) { return info.properties & InputPointer; }), devices.end());
    if (devices.size() > InputDevices) devices.resize(InputDevices);
    if (devices.empty()) { errno = accessError ? accessError : ENODEV; return false; }
    return true;
}
bool InputBroker::SendList(int connection) {
    InputList response{};
    std::vector<InputInfo> devices;
    if (!ListLocalInputDevices(devices)) response.error = errno ? errno : ENODEV;
    response.count = static_cast<uint32_t>(devices.size());
    std::copy(devices.begin(), devices.end(), response.devices);
    return send(connection, &response, sizeof(response), MSG_NOSIGNAL) == sizeof(response) && !response.error;
}
bool InputBroker::StartStream(int connection, int event) {
    InputStart response{};
    if (streams_.size() >= InputDevices) response.error = EMFILE;
    const int source = response.error ? -1 : OpenEvent(event);
    if (source < 0 && !response.error) response.error = errno ? errno : ENODEV;
    if (!response.error && !InspectInput(source, event, response.info)) response.error = errno ? errno : EPROTO;
    if (!response.error && !ReadInputSnapshot(source, response.initial)) response.error = errno ? errno : EPROTO;
    if (send(connection, &response, sizeof(response), MSG_NOSIGNAL) != sizeof(response) || response.error) {
        if (source >= 0) close(source);
        return false;
    }
    streams_.emplace_back(source, connection, response.initial);
    return true;
}
void InputBroker::AppendPoll(std::vector<pollfd>& descriptors) const {
    for (const auto& stream : streams_) {
        descriptors.push_back({stream.Source(), POLLIN, 0});
        descriptors.push_back({stream.Client(), POLLIN, 0});
    }
}
void InputBroker::Dispatch(const std::vector<pollfd>& descriptors, size_t offset) {
    for (size_t i = streams_.size(); i-- > 0;) {
        const auto& source = descriptors[offset + i * 2];
        const auto& client = descriptors[offset + i * 2 + 1];
        const bool lost = source.revents & (POLLHUP | POLLERR | POLLNVAL);
        // Clients only receive state after the handshake. Any further request closes this stream.
        if (lost || client.revents || ((source.revents & POLLIN) && !streams_[i].Pump()))
            streams_.erase(streams_.begin() + i);
    }
}
} // namespace surface_lab
