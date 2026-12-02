#include "sf_input_service.h"
#include "sf_input_broker.h"
#include <chrono>
#include <cstdio>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <string>
#include <sys/prctl.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
namespace surface_lab {
namespace {
bool IsSF(pid_t sf) {
    char link[64]{}, executable[512]{};
    snprintf(link,sizeof(link),"/proc/%d/exe",sf);
    const auto length=readlink(link,executable,sizeof(executable)-1);
    const char* name=strrchr(executable,'/');
    return length>0 && name && !strcmp(name+1,"surfaceflinger");
}
bool ReserveStdio() {
    for (int fd=0; fd<3; ++fd) {
        if (fcntl(fd,F_GETFD)>=0) continue;
        if (errno!=EBADF) return false;
        int opened=open("/dev/null",O_RDWR|O_CLOEXEC);
        if (opened<0) return false;
        if (opened!=fd) { bool ok=dup2(opened,fd)>=0; close(opened); if(!ok) return false; }
    }
    return true;
}
bool RedirectStdio() {
    const int fd=open("/dev/null",O_RDWR|O_CLOEXEC);
    if (fd<0) return false;
    bool ok=true;
    for (int output=0; output<3; ++output) if(dup2(fd,output)<0) ok=false;
    if (fd>2) close(fd);
    return ok;
}
int Listen(const InputConfig& config) {
    // Preserve the existing relay socket label and SF credentials.
    const int attr=open("/proc/self/attr/sockcreate",O_WRONLY|O_CLOEXEC);
    if (attr<0) return -1;
    constexpr char label[]="u:r:surfaceflinger:s0";
    if (write(attr,label,sizeof(label)-1)!=sizeof(label)-1) { int e=errno;close(attr);errno=e;return -1; }
    const int server=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC|SOCK_NONBLOCK,0);
    const int saved=errno;
    const bool reset=write(attr,"",0)==0;
    close(attr);
    if (!reset) { if(server>=0) close(server); errno=EACCES; return -1; }
    errno=saved;
    if (server<0) return -1;
    sockaddr_un address{}; address.sun_family=AF_UNIX;
    memcpy(address.sun_path+1,config.socketName,strlen(config.socketName));
    socklen_t size=offsetof(sockaddr_un,sun_path)+1+strlen(config.socketName);
    if (bind(server,reinterpret_cast<sockaddr*>(&address),size) || listen(server,16)) {
        int e=errno;close(server);errno=e;return -1;
    }
    return server;
}
void Loop(int server, pid_t sf, uid_t sfUid, const InputConfig& config) {
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(30);
    InputBroker inputs;
    int lease=-1;
    while (IsSF(sf)) {
        if (lease<0 && std::chrono::steady_clock::now()>=deadline) break;
        std::vector<pollfd> pollers{{server,POLLIN,0},{lease,POLLIN,0}};
        inputs.AppendPoll(pollers);
        const int ready=poll(pollers.data(),pollers.size(),250);
        if (ready<0) { if(errno==EINTR) continue; break; }
        if (ready==0) continue;
        if (lease>=0 && pollers[1].revents) break;
        inputs.Dispatch(pollers,2);
        if (pollers[0].revents&(POLLERR|POLLHUP|POLLNVAL)) break;
        if (!(pollers[0].revents&POLLIN)) continue;
        const int connection=accept4(server,nullptr,nullptr,SOCK_CLOEXEC);
        if (connection<0) continue;
        bool retained=false;
        ucred peer{};socklen_t size=sizeof(peer);
        if (!getsockopt(connection,SOL_SOCKET,SO_PEERCRED,&peer,&size) && size==sizeof(peer) &&
            peer.pid==sf && peer.uid==sfUid) {
            timeval timeout{2,0};
            setsockopt(connection,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout));
            setsockopt(connection,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof(timeout));
            InputRequest request{};
            if (recv(connection,&request,sizeof(request),MSG_TRUNC)==sizeof(request) && ValidInputRequest(request,config)) {
                if (request.operation==InputOperation::List) inputs.SendList(connection);
                else if (request.operation==InputOperation::Stream) retained=inputs.StartStream(connection,request.event);
                else if (request.operation==InputOperation::Lease) {
                    InputReply response{};response.error=lease<0?0:EBUSY;
                    if (send(connection,&response,sizeof(response),MSG_NOSIGNAL)==sizeof(response) && !response.error) {
                        lease=connection;retained=true;
                    }
                }
            }
        }
        if (!retained) close(connection);
    }
    if (lease>=0) close(lease);
    close(server);
}
}
bool InputHelper::Start(pid_t sf, int launchLockFd) {
    Stop(); retained_=false; config=InputConfig{};
    if (!IsSF(sf) || geteuid()!=0) { errno=EPERM; return false; }
    struct stat target{};
    const std::string proc="/proc/"+std::to_string(sf);
    if (stat(proc.c_str(),&target) || !ReserveStdio()) return false;
    size_t filled=0;
    while (filled<sizeof(config.secret)) {
        const ssize_t count=getrandom(config.secret+filled,sizeof(config.secret)-filled,0);
        if (count<0 && errno==EINTR) continue;
        if (count<=0) return false;
        filled+=static_cast<size_t>(count);
    }
    snprintf(config.socketName,sizeof(config.socketName),"%s%d.%02x%02x%02x%02x",
        InputSocketPrefix,getpid(),config.secret[0],config.secret[1],config.secret[2],config.secret[3]);
    int ready[2];
    if (pipe2(ready,O_CLOEXEC)) return false;
    child_=fork();
    if (child_<0) { int e=errno;close(ready[0]);close(ready[1]);errno=e;return false; }
    if (child_==0) {
        if (launchLockFd>=0) close(launchLockFd);
        close(ready[0]);prctl(PR_SET_NAME,"SLab.input",0,0,0);
        int error=0;
        if (setsid()<0 || !RedirectStdio()) error=errno?errno:EIO;
        config.helperPid=getpid();
        const int server=error?-1:Listen(config);
        if (server<0 && !error) error=errno?errno:EIO;
        ssize_t sent;
        do { sent=write(ready[1],&error,sizeof(error)); } while(sent<0 && errno==EINTR);
        close(ready[1]);
        if (server>=0 && sent==sizeof(error)) Loop(server,sf,target.st_uid,config);
        else if (server>=0) close(server);
        _exit(error?1:0);
    }
    close(ready[1]);config.helperPid=child_;
    int error=EIO;pollfd poller{ready[0],POLLIN,0};
    if (poll(&poller,1,3000)<=0 || read(ready[0],&error,sizeof(error))!=sizeof(error)) error=ETIMEDOUT;
    close(ready[0]);
    if (error) { Stop();errno=error;return false; }
    return true;
}
void InputHelper::Stop() {
    if (child_<=0) return;
    int status=0;
    pid_t waited;
    do {waited=waitpid(child_,&status,WNOHANG);} while(waited<0 && errno==EINTR);
    if (waited==0) { kill(child_,SIGTERM); while(waitpid(child_,&status,0)<0 && errno==EINTR){} }
    child_=-1;config=InputConfig{};
}
} // namespace surface_lab
