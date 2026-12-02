#pragma once
#include "sf_input.h"
#include <poll.h>

namespace surface_lab {
std::vector<int> InputEventNumbers(const char* directory = "/dev/input");
int OpenInputEvent(int event);
bool InspectInputDevice(int fd, int event, InputInfo& info);
bool ListLocalInputDevices(std::vector<InputInfo>& devices);
bool ReadInputSnapshot(int fd, InputFrame& frame);
// Owns a read-only evdev source and an authenticated SOCK_SEQPACKET client.
// Never grabs a physical input device or creates a virtual input device.
class InputRelay {
    int source_{-1}, client_{-1}, slot_{};
    bool dropped_{false};
    InputFrame frame_{};
    bool (*snapshot_)(int, InputFrame&);
    bool Publish();
public:
    InputRelay(int source, int client, const InputFrame& initial,
               bool (*snapshot)(int, InputFrame&) = ReadInputSnapshot);
    ~InputRelay();
    InputRelay(InputRelay&& other) noexcept;
    InputRelay& operator=(InputRelay&& other) noexcept;
    InputRelay(const InputRelay&) = delete;
    InputRelay& operator=(const InputRelay&) = delete;
    int Source() const { return source_; }
    int Client() const { return client_; }
    bool Pump();
};
class InputBroker {
    std::vector<InputRelay> streams_;
public:
    bool SendList(int connection);
    // On success, takes ownership of connection; caller keeps ownership on failure.
    bool StartStream(int connection, int event);
    void AppendPoll(std::vector<pollfd>& descriptors) const;
    void Dispatch(const std::vector<pollfd>& descriptors, size_t offset);
};
} // namespace surface_lab
