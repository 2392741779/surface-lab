#include "sf_input_service.h"
#include <fcntl.h>
#include <mutex>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
namespace surface_lab {
namespace {
struct ClientState { std::mutex mutex; InputConfig config{}; };
ClientState& State() { static auto* state=new ClientState; return *state; }
int Connect(InputOperation operation, int event=-1) {
    InputConfig config;
    { std::lock_guard<std::mutex> lock(State().mutex); config=State().config; }
    if (!ValidInputConfig(config)) { errno=ENODEV; return -1; }
    const int fd=socket(AF_UNIX, SOCK_SEQPACKET|SOCK_CLOEXEC, 0);
    if (fd<0) return -1;
    struct Close { int fd; ~Close() { if(fd>=0) close(fd); } } cleanup{fd};
    timeval timeout{2,0};
    if (setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout)) ||
        setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof(timeout))) return -1;
    sockaddr_un address{}; address.sun_family=AF_UNIX;
    memcpy(address.sun_path+1,config.socketName,strlen(config.socketName));
    const socklen_t size=offsetof(sockaddr_un,sun_path)+1+strlen(config.socketName);
    if (connect(fd,reinterpret_cast<sockaddr*>(&address),size)) return -1;
    ucred peer{}; socklen_t peerSize=sizeof(peer);
    if (getsockopt(fd,SOL_SOCKET,SO_PEERCRED,&peer,&peerSize) || peerSize!=sizeof(peer) ||
        peer.uid!=0 || peer.pid!=config.helperPid) { errno=EACCES; return -1; }
    InputRequest request{}; request.operation=operation; request.event=event;
    memcpy(request.secret,config.secret,sizeof(request.secret));
    if (send(fd,&request,sizeof(request),MSG_NOSIGNAL)!=sizeof(request)) return -1;
    cleanup.fd=-1;
    return fd;
}
bool Receive(int fd, void* data, size_t size) {
    ssize_t count;
    do { count=recv(fd,data,size,MSG_TRUNC); } while(count<0 && errno==EINTR);
    if (count==static_cast<ssize_t>(size)) return true;
    if (count>=0) errno=EPROTO;
    return false;
}
}
bool ConfigureInputClient(const InputConfig& config) {
    if (!ValidInputConfig(config)) { errno=EINVAL; return false; }
    std::lock_guard<std::mutex> lock(State().mutex); State().config=config; return true;
}
bool QueryInputDevices(std::vector<InputInfo>& devices) {
    devices.clear();
    const int fd=Connect(InputOperation::List);
    if (fd<0) return false;
    InputList response{};
    bool ok=Receive(fd,&response,sizeof(response));
    const int error=errno;
    close(fd);
    if (!ok) { errno=error; return false; }
    if (response.magic!=InputProtocol || response.reserved || response.count>InputDevices || response.error<0) {
        errno=EPROTO; return false;
    }
    if (response.error) { errno=response.error; return false; }
    for (uint32_t i=0; i<response.count; ++i) {
        if (!ValidInputInfo(response.devices[i])) { devices.clear(); errno=EPROTO; return false; }
        for (const auto& old : devices) if (old.event==response.devices[i].event) {
            devices.clear(); errno=EPROTO; return false;
        }
        devices.push_back(response.devices[i]);
    }
    return true;
}
int OpenInputStream(int event, InputInfo& info, InputFrame& initial) {
    if (event<0 || event>4095) { errno=EINVAL; return -1; }
    const int fd=Connect(InputOperation::Stream,event);
    if (fd<0) return -1;
    InputStart response{};
    bool ok=Receive(fd,&response,sizeof(response));
    const int error=errno;
    if (!ok || response.magic!=InputProtocol || response.error ||
        !ValidInputInfo(response.info) || response.info.event!=event || !ValidInputFrame(response.initial)) {
        close(fd); errno=!ok?error:(response.error>0?response.error:EPROTO); return -1;
    }
    info=response.info; initial=response.initial;
    return fd;
}
int ConnectInputLease() {
    const int fd=Connect(InputOperation::Lease);
    if (fd<0) return -1;
    InputReply response{};
    bool ok=Receive(fd,&response,sizeof(response));
    const int error=errno;
    if (!ok || response.magic!=HelperProtocol || response.error) {
        close(fd); errno=!ok?error:(response.error>0?response.error:EPROTO); return -1;
    }
    return fd;
}
} // namespace surface_lab
