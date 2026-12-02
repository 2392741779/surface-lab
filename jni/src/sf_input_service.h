#pragma once
#include "sf_input.h"
#include <sys/types.h>
namespace surface_lab {
constexpr uint32_t HelperProtocol = 0x41534831;
constexpr char InputSocketPrefix[] = "aycpu.sf.input.";
struct InputConfig {
    uint32_t magic{HelperProtocol};
    int32_t helperPid{};
    char socketName[96]{};
    unsigned char secret[32]{};
};
enum class InputOperation : uint32_t { List = 1, Stream = 2, Lease = 3 };
struct InputRequest {
    uint32_t magic{HelperProtocol};
    unsigned char secret[32]{};
    InputOperation operation{InputOperation::List};
    int32_t event{-1};
};
struct InputReply { uint32_t magic{HelperProtocol}; int32_t error{}; };
static_assert(sizeof(InputConfig)==136 && sizeof(InputRequest)==44 && sizeof(InputReply)==8);
static_assert(std::is_trivially_copyable_v<InputConfig> && std::is_trivially_copyable_v<InputRequest>);
inline bool ValidInputConfig(const InputConfig& config) {
    unsigned char bits = 0;
    for (auto byte : config.secret) bits |= byte;
    return config.magic == HelperProtocol && config.helperPid > 0 && bits &&
        memchr(config.socketName, 0, sizeof(config.socketName)) &&
        !strncmp(config.socketName, InputSocketPrefix, sizeof(InputSocketPrefix)-1) &&
        strlen(config.socketName) > sizeof(InputSocketPrefix)-1;
}
inline bool ValidInputRequest(const InputRequest& request, const InputConfig& config) {
    unsigned char difference = 0;
    for (size_t i=0; i<sizeof(request.secret); ++i) difference |= request.secret[i] ^ config.secret[i];
    return request.magic == HelperProtocol && !difference &&
        (request.operation == InputOperation::List || request.operation == InputOperation::Lease ||
         (request.operation == InputOperation::Stream && request.event >= 0 && request.event <= 4095));
}
bool ConfigureInputClient(const InputConfig& config);
int ConnectInputLease();
class InputHelper {
    pid_t child_{-1};
    bool retained_{};
public:
    InputConfig config{};
    bool Start(pid_t sf, int launchLockFd = -1);
    void Retain() { retained_=true; }
    void Stop();
    ~InputHelper() { if (!retained_) Stop(); }
    InputHelper() = default;
    InputHelper(const InputHelper&) = delete;
    InputHelper& operator=(const InputHelper&) = delete;
};
} // namespace surface_lab
