// The test executable is named surfaceflinger; only local fixture processes are used.
// Requests never open evdev: tests cover only authentication and the lifecycle lease.
#include <fcntl.h>
#include <sys/file.h>
#include <cstring>
// Host-only socket-label substitute: never access the real SELinux attribute.
static int LocalFixtureOpen(const char *path, int flags, mode_t mode = 0600) {
    if (!strcmp(path, "/proc/self/attr/sockcreate")) return open("/dev/null", flags, mode);
    return open(path, flags, mode);
}
#define open LocalFixtureOpen
#include "../jni/src/sf_input_server.cpp"
#undef open
#include <cassert>
#include <chrono>
#include <cstdio>
using namespace surface_lab;
int main() {
    assert(geteuid()==0);
    InputConfig config{};config.secret[0]=83;
    snprintf(config.socketName,sizeof(config.socketName),"aycpu.sf.input.server-test.%d",getpid());
    const pid_t expected=getpid();const uid_t uid=getuid();
    int ready[2];assert(pipe2(ready,O_CLOEXEC)==0);
    const pid_t serverChild=fork();assert(serverChild>=0);
    if(serverChild==0) {
        close(ready[0]);
        const int server=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC|SOCK_NONBLOCK,0);assert(server>=0);
        sockaddr_un address{};address.sun_family=AF_UNIX;memcpy(address.sun_path+1,config.socketName,strlen(config.socketName));
        const socklen_t size=offsetof(sockaddr_un,sun_path)+1+strlen(config.socketName);
        assert(bind(server,reinterpret_cast<sockaddr*>(&address),size)==0 && listen(server,8)==0);
        const int ok=0;assert(write(ready[1],&ok,sizeof(ok))==sizeof(ok));close(ready[1]);
        Loop(server,expected,uid,config);_exit(0);
    }
    close(ready[1]);int status=-1;assert(read(ready[0],&status,sizeof(status))==sizeof(status)&&status==0);close(ready[0]);
    config.helperPid=serverChild;assert(ConfigureInputClient(config));
    const int lease=ConnectInputLease();assert(lease>=0);
    assert(ConnectInputLease()<0&&errno==EBUSY);
    auto wrong=config;wrong.secret[0]^=1;assert(ConfigureInputClient(wrong));
    std::vector<InputInfo> devices;assert(!QueryInputDevices(devices)); // Rejected before the input list is inspected.
    assert(ConfigureInputClient(config));
    const pid_t outsider=fork();assert(outsider>=0);
    if(outsider==0) {_exit(ConnectInputLease()<0?0:1);}
    assert(waitpid(outsider,&status,0)==outsider&&WIFEXITED(status)&&WEXITSTATUS(status)==0);
    close(lease);
    pid_t ended=0;
    for(int i=0;i<200&&!ended;++i) {ended=waitpid(serverChild,&status,WNOHANG);if(!ended)usleep(10000);}
    if(!ended) {kill(serverChild,SIGKILL);waitpid(serverChild,&status,0);assert(false&&"helper did not follow lease closure");}
    assert(ended==serverChild&&WIFEXITED(status)&&WEXITSTATUS(status)==0);
    // Exercise actual InputHelper::Start, including the child closing its copy
    // of the launcher flock while its input lease remains alive.
    char lockPath[]="/tmp/aycpu-helper-lock-XXXXXX";
    int launchFd=mkstemp(lockPath);assert(launchFd>=0 && flock(launchFd,LOCK_EX|LOCK_NB)==0);
    InputHelper helper;
    assert(helper.Start(getpid(),launchFd));
    const auto helperPid=helper.config.helperPid;
    assert(helperPid>0 && ConfigureInputClient(helper.config));
    const int helperLease=ConnectInputLease();assert(helperLease>=0);
    close(launchFd);
    launchFd=open(lockPath,O_RDWR|O_CLOEXEC);assert(launchFd>=0);
    assert(flock(launchFd,LOCK_EX|LOCK_NB)==0); // Would fail if the helper inherited the lock.
    assert(kill(helperPid,0)==0);
    close(helperLease);
    ended=0;
    for(int i=0;i<200&&!ended;++i) {ended=waitpid(helperPid,&status,WNOHANG);if(!ended)usleep(10000);}
    assert(ended==helperPid && WIFEXITED(status) && WEXITSTATUS(status)==0);
    close(launchFd);assert(unlink(lockPath)==0);
    puts("PASS root input server: actual fork/socket authentication, wrong secret/PID rejection, duplicate lease, lease-close exit and launcher-lock release by the real helper child");
}
