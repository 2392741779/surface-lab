// Synthetic Linux regression. No card login, real input device access, or SF injection.
#define SURFACELAB_SF_HOSTED 1
#define SURFACELAB_INPUT_RELAY 1
#include "../jni/src/Android_touch/SfTouch.cpp"
#include "sf_input_service.h"
#include "sf_input.h"
#include "sf_input_broker.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <functional>
#include <sys/socket.h>
#include <sys/un.h>
#include <thread>
#include <unistd.h>
using namespace surface_lab;
static int checks=0;
static void Require(bool ok,const char* message) {
    ++checks;
    if(!ok) {fprintf(stderr,"FAIL: %s errno=%d\n",message,errno);abort();}
}
static input_event Event(unsigned short type,unsigned short code,int value) {
    input_event e{};e.type=type;e.code=code;e.value=value;return e;
}
static InputInfo Info(int event=7) {
    InputInfo i{};i.event=event;i.x.maximum=1216;i.y.maximum=2640;
    i.properties=InputDirect;strcpy(i.name,"synthetic-touch");return i;
}
static InputFrame snapshot{};
static int snapshots=0;
static bool Snapshot(int,InputFrame& out) {++snapshots;out=snapshot;return true;}
static bool BadSnapshot(int,InputFrame&) {return false;}
static void WriteEvents(int fd,std::initializer_list<input_event> events) {
    Require(write(fd,events.begin(),events.size()*sizeof(input_event))==static_cast<ssize_t>(events.size()*sizeof(input_event)),"write synthetic events");
}
static InputFrame Frame(int fd) {
    pollfd p{fd,POLLIN,0};Require(poll(&p,1,1000)==1,"frame arrives promptly");
    InputFrame f{};Require(recv(fd,&f,sizeof(f),MSG_TRUNC)==sizeof(f)&&ValidInputFrame(f),"valid complete frame");return f;
}
static void RelayTests() {
    int input[2],client[2];
    Require(pipe2(input,O_CLOEXEC|O_NONBLOCK)==0,"input source");
    Require(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,client)==0,"relay sockets");
    const int sourceFd=input[0],clientFd=client[0];
    {
        InputRelay relay(input[0],client[0],InputFrame{},Snapshot);
        WriteEvents(input[1],{Event(EV_ABS,ABS_MT_SLOT,1),Event(EV_ABS,ABS_MT_TRACKING_ID,50),
            Event(EV_ABS,ABS_MT_POSITION_X,123),Event(EV_ABS,ABS_MT_POSITION_Y,456),Event(EV_SYN,SYN_REPORT,0)});
        Require(relay.Pump(),"forward press");auto frame=Frame(client[1]);
        Require(frame.slots[1].tracking==50&&frame.slots[1].x==123&&frame.slots[1].y==456&&frame.slots[0].tracking==-1,"press slot and coordinates");
        WriteEvents(input[1],{Event(EV_ABS,ABS_MT_POSITION_X,321),Event(EV_SYN,SYN_REPORT,0),
            Event(EV_ABS,ABS_MT_TRACKING_ID,-1),Event(EV_SYN,SYN_REPORT,0)});
        Require(relay.Pump(),"forward movement and release");frame=Frame(client[1]);
        Require(frame.slots[1].tracking==50&&frame.slots[1].x==321,"movement preserves finger");
        Require(Frame(client[1]).slots[1].tracking==-1,"release delivered");
        WriteEvents(input[1],{Event(EV_ABS,ABS_MT_SLOT,99),Event(EV_ABS,ABS_MT_TRACKING_ID,900),Event(EV_SYN,SYN_REPORT,0)});
        Require(relay.Pump(),"ignore invalid slot");frame=Frame(client[1]);
        for(const auto& s:frame.slots) Require(s.tracking==-1,"invalid slot cannot create finger");
        snapshot=InputFrame{};snapshot.slots[2]={80,800,900};snapshots=0;
        WriteEvents(input[1],{Event(EV_SYN,SYN_DROPPED,0),Event(EV_ABS,ABS_MT_SLOT,0),
            Event(EV_ABS,ABS_MT_TRACKING_ID,999),Event(EV_SYN,SYN_REPORT,0)});
        Require(relay.Pump(),"recover SYN_DROPPED");frame=Frame(client[1]);
        Require(snapshots==1&&frame.slots[0].tracking==-1&&frame.slots[2].tracking==80,"discard stale events and publish kernel state");
        close(client[1]);WriteEvents(input[1],{Event(EV_SYN,SYN_REPORT,0)});
        Require(!relay.Pump(),"closed client does not SIGPIPE");
    }
    Require(fcntl(sourceFd,F_GETFD)==-1&&errno==EBADF,"source closed on destruction");
    Require(fcntl(clientFd,F_GETFD)==-1&&errno==EBADF,"socket closed on destruction");close(input[1]);
    Require(pipe2(input,O_CLOEXEC|O_NONBLOCK)==0,"resync source");
    Require(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,client)==0,"resync sockets");
    {
        InputRelay relay(input[0],client[0],InputFrame{},BadSnapshot);
        WriteEvents(input[1],{Event(EV_SYN,SYN_DROPPED,0),Event(EV_SYN,SYN_REPORT,0)});
        Require(!relay.Pump(),"failed resync closes stream instead of preserving pressed state");
    }
    close(input[1]);close(client[1]);
    Require(pipe2(input,O_CLOEXEC|O_NONBLOCK)==0,"backpressure source");
    Require(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,client)==0,"backpressure sockets");
    int small=1024;setsockopt(client[0],SOL_SOCKET,SO_SNDBUF,&small,sizeof(small));
    {
        InputRelay relay(input[0],client[0],InputFrame{},Snapshot);bool ok=true;
        for(int i=0;ok&&i<1000;++i) {auto e=Event(EV_SYN,SYN_REPORT,0);assert(write(input[1],&e,sizeof(e))==sizeof(e));ok=relay.Pump();}
        Require(!ok,"slow receiver does not block broker or silently lose release");
    }
    close(input[1]);close(client[1]);
}
struct Server {
    int fd{-1};InputConfig config{};
    Server() {
        fd=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0);Require(fd>=0,"listener");
        static unsigned sequence=0;config.helperPid=getpid();config.secret[0]=27;
        snprintf(config.socketName,sizeof(config.socketName),"aycpu.sf.input.test.%d.%u",getpid(),++sequence);
        sockaddr_un a{};a.sun_family=AF_UNIX;memcpy(a.sun_path+1,config.socketName,strlen(config.socketName));
        const auto size=offsetof(sockaddr_un,sun_path)+1+strlen(config.socketName);
        Require(bind(fd,reinterpret_cast<sockaddr*>(&a),size)==0&&listen(fd,2)==0,"abstract listener");
        Require(ConfigureInputClient(config),"valid handoff");
    }
    ~Server() {close(fd);}
    std::thread Respond(std::function<void(int,const InputRequest&)> reply) {
        return std::thread([this,reply] {
            int c=accept4(fd,nullptr,nullptr,SOCK_CLOEXEC);assert(c>=0);InputRequest r{};
            if(recv(c,&r,sizeof(r),MSG_TRUNC)==sizeof(r)) {
                assert(r.magic==HelperProtocol&&memcmp(r.secret,config.secret,sizeof(r.secret))==0);reply(c,r);
            }
            close(c);
        });
    }
};
static void ListCase(InputList response,int expected) {
    Server s;auto worker=s.Respond([&](int fd,const InputRequest& r) {
        assert(r.operation==InputOperation::List);assert(send(fd,&response,sizeof(response),MSG_NOSIGNAL)==sizeof(response));
    });
    std::vector<InputInfo> devices;const bool ok=QueryInputDevices(devices);const int error=errno;worker.join();
    Require(expected==0?ok&&devices.size()==response.count:!ok&&error==expected,"validate input list response");
}
static void ProtocolTests() {
    InputList list{};list.count=2;list.devices[0]=Info(7);list.devices[1]=Info(300);ListCase(list,0);
    list.count=InputDevices+1;ListCase(list,EPROTO);
    list.count=2;list.devices[1].event=7;ListCase(list,EPROTO);
    list.count=1;memset(list.devices[0].name,'x',sizeof(list.devices[0].name));ListCase(list,EPROTO);
    list.devices[0]=Info();list.devices[0].x.maximum=0;ListCase(list,EPROTO);
    list.devices[0]=Info();list.error=EACCES;ListCase(list,EACCES);
    list.error=-EACCES;ListCase(list,EPROTO);
    {
        Server s;auto worker=s.Respond([&](int fd,const InputRequest& r) {
            assert(r.operation==InputOperation::Stream&&r.event==7);
            InputStart start{};start.info=Info();start.initial.slots[3]={99,100,200};
            assert(send(fd,&start,sizeof(start),MSG_NOSIGNAL)==sizeof(start));
            InputFrame release{};assert(send(fd,&release,sizeof(release),MSG_NOSIGNAL)==sizeof(release));
        });
        InputInfo info{};InputFrame initial{};int fd=OpenInputStream(7,info,initial);
        Require(fd>=0&&info.event==7&&initial.slots[3].tracking==99,"initial held finger in authenticated stream");
        Require(Frame(fd).slots[3].tracking==-1,"release after handshake");close(fd);worker.join();
    }
    {
        Server s;++s.config.helperPid;Require(ConfigureInputClient(s.config),"wrong expected PID test config");
        auto worker=s.Respond([](int,const InputRequest&){abort();});std::vector<InputInfo> devices;
        Require(!QueryInputDevices(devices)&&errno==EACCES,"wrong broker PID rejected before sending secret");worker.join();
    }
    {
        int pair[2];Require(socketpair(AF_UNIX,SOCK_SEQPACKET,0,pair)==0,"error socketpair");InputBroker broker;
        Require(!broker.StartStream(pair[0],-1),"invalid device index rejected");InputStart response{};
        Require(recv(pair[1],&response,sizeof(response),MSG_TRUNC)==sizeof(response)&&response.error==EINVAL,"actual open error returned");
        close(pair[0]);close(pair[1]);
    }
    InputInfo info{};InputFrame initial{};
    Require(OpenInputStream(4096,info,initial)<0&&errno==EINVAL,"client rejects out-of-range device");
}

static bool Near(float a,float b) {return fabsf(a-b)<0.01f;}
static InputFrame Press(int slot=0,int tracking=42,int x=121,int y=264) {
    InputFrame frame{};frame.slots[slot]={tracking,x,y};return frame;
}
static void PointerTests() {
    InputInfo info=Info();info.x.minimum=100;info.x.maximum=1316;info.y.minimum=200;info.y.maximum=2840;
    Require(Near(NormalizeAxis(221,info.x),121.0f/1216.0f),"normalize nonzero X minimum");
    Require(Near(NormalizeAxis(544,info.y),344.0f/2640.0f),"normalize nonzero Y minimum");
    Require(NormalizeAxis(-999,info.x)==0&&NormalizeAxis(999999,info.y)==1,"clamp raw coordinates");
    for(int rotation=0;rotation<4;++rotation) {
        auto pos=MapPointer(0.25f,0.5f,1080,2400,rotation);
        const PointerPosition expected[]={{270,1200},{1200,810},{810,1200},{1200,270}};
        Require(Near(pos.x,expected[rotation].x)&&Near(pos.y,expected[rotation].y),"all four display rotations");
    }
    const auto hit=[](float x,float){return x<0.6f;};
    PointerTracker tracker;info=Info();auto frame=Press();
    tracker.Apply(0,info,frame,false,hit);auto events=tracker.Drain();
    Require(events.size()==1&&events[0].down&&events[0].edge,"primary press queued once");
    for(int i=0;i<1000;++i) {
        frame.slots[0].x=121+i%500;
        frame.slots[4]={77,1000,2200};
        tracker.Apply(0,info,frame,false,hit);
        tracker.Apply(1,Info(300),InputFrame{},false,hit);
        Require(tracker.Down(),"secondary device reports cannot release primary drag");
    }
    events=tracker.Drain();
    Require(events.size()<=1&&(!events.empty()&&!events[0].edge&&events[0].down),"movement coalesced without false release");
    frame.slots[4].tracking=-1;tracker.Apply(0,info,frame,false,hit);
    Require(tracker.Down()&&tracker.Drain().empty(),"secondary finger release preserves drag");
    frame.slots[0].tracking=-1;tracker.Apply(0,info,frame,false,hit);events=tracker.Drain();
    Require(!tracker.Down()&&events.size()==1&&!events[0].down,"primary release ends drag");
    frame=Press(0,80);tracker.Apply(0,info,frame,false,hit);tracker.Drain();
    frame.slots[0].tracking=81;tracker.Apply(0,info,frame,false,hit);events=tracker.Drain();
    Require(events.size()==2&&!events[0].down&&events[1].down,"slot reuse preserves release/press boundary");
    tracker.Remove(0);events=tracker.Drain();
    Require(!tracker.Down()&&events.size()==1&&!events[0].down,"disconnect releases primary");
    tracker.Apply(0,info,Press(),true,hit);
    Require(!tracker.Down()&&tracker.Drain().empty(),"opening held snapshot does not synthesize click");
    tracker.Apply(0,info,InputFrame{},false,hit);
    tracker.Apply(0,info,Press(),false,hit);tracker.Apply(0,info,InputFrame{},false,hit);events=tracker.Drain();
    Require(events.size()==2&&events[0].down&&!events[1].down,"rapid tap keeps both edges");
    frame=Press(0,90,1000,2000);tracker.Apply(0,info,frame,false,hit);tracker.Drain();
    frame.slots[1]={91,121,264};tracker.Apply(0,info,frame,false,hit);events=tracker.Drain();
    Require(events.size()==2&&!events[0].down&&events[1].down,"fresh UI touch can take over outside primary");
    tracker.Cancel();tracker.Drain();
    for(int i=0;i<1000;++i) {
        tracker.Apply(0,info,Press(0,i),false,hit);tracker.Apply(0,info,InputFrame{},false,hit);
    }
    events=tracker.Drain();
    Require(events.size()<=256&&!events.empty()&&!events.back().down,"overflow is bounded and cannot leave stuck press");
    InputDecoder decoder;
    decoder.Consume(Event(EV_ABS,ABS_MT_SLOT,999));decoder.Consume(Event(EV_ABS,ABS_MT_TRACKING_ID,50));
    Require(decoder.Consume(Event(EV_SYN,SYN_REPORT,0))==InputDecoder::Result::Frame&&decoder.Frame().slots[0].tracking==-1,"invalid slot ignored by direct decoder");
    decoder.Consume(Event(EV_SYN,SYN_DROPPED,0));decoder.Consume(Event(EV_ABS,ABS_MT_SLOT,0));
    decoder.Consume(Event(EV_ABS,ABS_MT_TRACKING_ID,99));
    Require(decoder.Consume(Event(EV_SYN,SYN_REPORT,0))==InputDecoder::Result::Snapshot,"direct SYN_DROPPED requires snapshot");
    Require(decoder.Frame().slots[0].tracking==-1,"dropped direct events discarded");
    decoder.Reset(InputFrame{});decoder.Consume(Event(EV_ABS,ABS_MT_TRACKING_ID,-2));
    Require(decoder.Consume(Event(EV_SYN,SYN_REPORT,0))==InputDecoder::Result::Invalid,"invalid tracking fails safely");
}
static void ExtraProtocolTests() {
    Server server;Require(ValidInputConfig(server.config),"valid randomized helper configuration");
    auto invalid=server.config;memset(invalid.secret,0,sizeof(invalid.secret));
    Require(!ValidInputConfig(invalid)&&!ConfigureInputClient(invalid),"zero secret rejected");
    invalid=server.config;memset(invalid.socketName,'a',sizeof(invalid.socketName));
    Require(!ValidInputConfig(invalid),"unterminated socket name rejected");
    InputRequest request{};memcpy(request.secret,server.config.secret,sizeof(request.secret));
    Require(ValidInputRequest(request,server.config),"matching session request accepted");
    request.secret[31]^=1;Require(!ValidInputRequest(request,server.config),"different session secret rejected");
    request.secret[31]^=1;request.operation=static_cast<InputOperation>(99);
    Require(!ValidInputRequest(request,server.config),"unknown operation rejected");
    auto lease=server.Respond([](int fd,const InputRequest& request) {
        assert(request.operation==InputOperation::Lease);InputReply reply{};
        assert(send(fd,&reply,sizeof(reply),MSG_NOSIGNAL)==sizeof(reply));
    });
    const int leaseFd=ConnectInputLease();Require(leaseFd>=0,"authenticated lease established");close(leaseFd);lease.join();
    InputList list{};list.count=1;list.devices[0]=Info();list.reserved=1;ListCase(list,EPROTO);
    list.reserved=0;list.magic^=1;ListCase(list,EPROTO);
    {
        Server s;auto worker=s.Respond([](int fd,const InputRequest&){char byte=1;assert(send(fd,&byte,1,MSG_NOSIGNAL)==1);});
        std::vector<InputInfo> devices;Require(!QueryInputDevices(devices)&&errno==EPROTO,"short response rejected");worker.join();
    }
    char directory[]="/tmp/aycpu-event-list-XXXXXX";
    Require(mkdtemp(directory)!=nullptr,"synthetic event directory");
    const char* names[]={"event0","event7","event300","event4095","event4096","event7x","event","note"};
    for(auto name:names) {std::string path=std::string(directory)+"/"+name;int fd=open(path.c_str(),O_CREAT|O_WRONLY,0600);Require(fd>=0,"synthetic event name");close(fd);}
    const auto numbers=InputEventNumbers(directory);
    Require(numbers==std::vector<int>({0,7,300,4095}),"enumerate actual sparse event numbers");
    for(auto name:names) {std::string path=std::string(directory)+"/"+name;unlink(path.c_str());}rmdir(directory);
}
static bool WaitFor(const std::function<bool()>& predicate) {
    for(int i=0;i<1000;++i) {if(predicate()) return true;usleep(1000);}return false;
}
static bool IsDown() {auto& state=Touch::Get();std::lock_guard<std::mutex> lock(state.mutex);return state.pointer.Down();}
static size_t Pending() {auto& state=Touch::Get();std::lock_guard<std::mutex> lock(state.mutex);return state.pointer.PendingCount();}
static void GuiFrame() {ImGui::NewFrame();ImGui::EndFrame();}
static bool GuiUntil(const std::function<bool()>& condition) {
    for(int frame=0;frame<4;++frame) {GuiFrame();if(condition()) return true;}return false;
}
static void SendFrame(int fd,const InputFrame& frame) {Require(send(fd,&frame,sizeof(frame),MSG_NOSIGNAL)==sizeof(frame),"send synthetic full state");}
static void TouchReaderTests() {
    ImGui::CreateContext();auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.LogFilename=nullptr;
    io.DisplaySize={1216,2640};io.DeltaTime=1.0f/60;
    unsigned char* pixels;int width,height;io.Fonts->GetTexDataAsRGBA32(&pixels,&width,&height);
    for(int pass=0;pass<2;++pass) {
        Touch::Close();auto& state=Touch::Get();state.pointer.Drain();
        int pairs[2][2];
        for(auto& pair:pairs) Require(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair)==0,"actual SF reader socket");
        for(int i=0;i<2;++i) {
            Touch::Source source;source.fd=pairs[i][0];source.relayed=true;source.info=Info(7+i);state.sources.push_back(source);
        }
        state.shortSide=1216;state.longSide=2640;state.rotation=0;
        state.rectangles={ImRect(0,0,1216,2640)};
        state.wake=eventfd(0,EFD_CLOEXEC|EFD_NONBLOCK);Require(state.wake>=0,"reader wake event");
        state.stopping.store(false);state.lost.store(false);
        Require(pthread_create(&state.reader,nullptr,Touch::Read,nullptr)==0,"actual SF reader started");state.initialized=true;
        const auto press=Press();SendFrame(pairs[0][1],press);
        Require(WaitFor(IsDown),"actual reader records press");
        Require(!io.MouseDown[0],"reader thread never modifies ImGui mouse state");
        Touch::FeedImGui();Require(GuiUntil([&]{return io.MouseDown[0];}),"render thread receives press with touchscreen event trickling");
        auto move=press;move.slots[0].x=300;
        for(int i=0;i<20;++i) {SendFrame(pairs[0][1],move);SendFrame(pairs[1][1],InputFrame{});}
        Require(WaitFor([&]{std::lock_guard<std::mutex> lock(state.mutex);return Near(state.pointer.Position().x,300.0f/1216.0f);}),"actual reader receives movement");
        Touch::FeedImGui();Require(GuiUntil([&]{return io.MouseDown[0]&&fabsf(io.MousePos.x-300)<=1;}),"movement and secondary device preserve continuous drag");
        if(pass==0) {
            SendFrame(pairs[0][1],InputFrame{});Require(WaitFor([]{return !IsDown();}),"actual reader receives release");
            Touch::FeedImGui();Require(GuiUntil([&]{return !io.MouseDown[0];}),"render thread receives release");
            SendFrame(pairs[0][1],press);SendFrame(pairs[0][1],InputFrame{});
            Require(WaitFor([]{return Pending()>=2;}),"actual reader retains fast tap edges between frames");
            Touch::FeedImGui();Require(GuiUntil([&]{return io.MouseDown[0];}),"fast tap press survives ImGui trickle queue");
            Require(GuiUntil([&]{return !io.MouseDown[0];}),"fast tap release survives ImGui trickle queue");
        }
        close(pairs[0][1]);close(pairs[1][1]);
        Require(WaitFor(Touch::NeedsReopen),"disconnect requests reopen");
        Require(WaitFor([]{return !IsDown();}),"disconnect releases tracked pointer");
        Touch::FeedImGui();Require(GuiUntil([&]{return !io.MouseDown[0];}),"disconnect clears ImGui press");
        auto begin=std::chrono::steady_clock::now();Touch::Close();
        Require(std::chrono::steady_clock::now()-begin<std::chrono::seconds(1),"reader wakes and joins promptly");
        Require(state.sources.empty()&&state.wake<0&&!state.initialized,"reader resources released before reuse");
        for(auto& pair:pairs) Require(fcntl(pair[0],F_GETFD)<0&&errno==EBADF,"SF receiver descriptor closed");
    }
    {
        auto& state=Touch::Get();state.pointer.Drain();int input[2];Require(pipe2(input,O_CLOEXEC|O_NONBLOCK)==0,"direct synthetic evdev pipe");
        Touch::Source source;source.fd=input[0];source.info=Info();state.sources.push_back(source);
        state.wake=eventfd(0,EFD_CLOEXEC|EFD_NONBLOCK);state.stopping.store(false);state.lost.store(false);
        Require(pthread_create(&state.reader,nullptr,Touch::Read,nullptr)==0,"actual direct decoder thread");state.initialized=true;
        WriteEvents(input[1],{Event(EV_ABS,ABS_MT_SLOT,0),Event(EV_ABS,ABS_MT_TRACKING_ID,99),Event(EV_ABS,ABS_MT_POSITION_X,121),Event(EV_ABS,ABS_MT_POSITION_Y,264),Event(EV_SYN,SYN_REPORT,0)});
        Require(WaitFor(IsDown),"direct path tracks press");Touch::FeedImGui();Require(GuiUntil([&]{return io.MouseDown[0];}),"direct path feeds ImGui through render thread");
        WriteEvents(input[1],{Event(EV_SYN,SYN_DROPPED,0),Event(EV_SYN,SYN_REPORT,0)});
        Require(WaitFor(Touch::NeedsReopen)&&WaitFor([]{return !IsDown();}),"failed direct snapshot releases press and requests reopen");
        Touch::FeedImGui();Require(GuiUntil([&]{return !io.MouseDown[0];}),"failed direct snapshot cannot leave stuck drag");
        Touch::Close();close(input[1]);
    }
    ImGui::DestroyContext();
}
int main() {
    Require(geteuid()==0,"root host fixture for peer credential tests");
    std::vector<InputInfo> devices;Require(!QueryInputDevices(devices)&&errno==ENODEV,"no root input without authenticated handoff");
    RelayTests();ProtocolTests();ExtraProtocolTests();PointerTests();TouchReaderTests();
    printf("PASS: %d input relay, primary-finger, protocol, coordinate and actual render-thread checks; no phone input or SF injection\n",checks);
}
