#include <cassert>
#include <dlfcn.h>
#include <sys/mman.h>
#include <unistd.h>
static int sleeps;
static int FixtureUsleep(useconds_t) { ++sleeps; return 0; }
#define usleep FixtureUsleep
#define main LoaderMainForTest
#include "src/sf_loader.cpp"
#undef main
#undef usleep

namespace {
void (*resetFixture)(int, int);
void (*setFixtureState)(int);
int (*fixtureState)();
int (*configurations)();
int (*starts)();
int (*stops)();
void (*stopDelay)(int);
int (*configure)(const surface_lab::InputConfig *);
int (*start)();
void (*stop)();
bool denyAttach, failOpen, failOpenCall, failStatus, failCleanup;
bool rejectNoLoad, transitionOnPoll, allowHelper;
int attaches, helperStarts, helperRetains, helperStops, receivedLockFd;
int statusCalls, failStatusAfter;
std::vector<std::pair<uintptr_t, std::string>> callbacks;
std::vector<int> openFlags;
std::vector<std::string> sequence;

class LocalTrace {
    void *scratch{};
    std::vector<void *> handles;
public:
    explicit LocalTrace(pid_t pid) { assert(pid == getpid()); }
    ~LocalTrace() {
        if (scratch) assert(munmap(scratch, 4096) == 0);
        for (auto handle : handles) dlclose(handle);
    }
    bool Attach() {
        ++attaches;
        if (denyAttach) { errno = EPERM; return false; }
        return true;
    }
    bool Read(uintptr_t address, void *output, size_t bytes) {
        memcpy(output, reinterpret_cast<const void *>(address), bytes);
        return true;
    }
    bool Write(uintptr_t address, const void *input, size_t bytes) {
        assert(scratch && address >= reinterpret_cast<uintptr_t>(scratch));
        assert(address + bytes <= reinterpret_cast<uintptr_t>(scratch) + 4096);
        memcpy(reinterpret_cast<void *>(address), input, bytes);
        return true;
    }
    bool Call(uintptr_t function, uint64_t &result, std::array<uint64_t, 6> args = {}) {
        if (function == reinterpret_cast<uintptr_t>(&mmap)) {
            scratch = mmap(nullptr, args[1], args[2], args[3], -1, 0);
            assert(scratch != MAP_FAILED);
            result = reinterpret_cast<uintptr_t>(scratch);
        } else if (function == reinterpret_cast<uintptr_t>(&munmap)) {
            assert(reinterpret_cast<uintptr_t>(scratch) == args[0] && args[1] == 4096);
            assert(munmap(scratch, 4096) == 0);
            scratch = nullptr;
            result = 0;
            return !failCleanup;
        } else if (function == reinterpret_cast<uintptr_t>(&dlopen)) {
            openFlags.push_back(args[1]);
            if (failOpenCall) return false;
            if (failOpen || (rejectNoLoad && (args[1] & RTLD_NOLOAD))) result = 0;
            else {
                auto handle = dlopen(reinterpret_cast<const char *>(args[0]), args[1]);
                assert(handle);
                handles.push_back(handle);
                result = reinterpret_cast<uintptr_t>(handle);
            }
        } else if (function == reinterpret_cast<uintptr_t>(&dlsym)) {
            const char *name = reinterpret_cast<const char *>(args[1]);
            result = reinterpret_cast<uintptr_t>(dlsym(reinterpret_cast<void *>(args[0]), name));
            if (result) callbacks.emplace_back(result, name);
        } else if (function == reinterpret_cast<uintptr_t>(&dlerror)) {
            result = reinterpret_cast<uintptr_t>("fixture linker lookup miss");
        } else {
            std::string name;
            for (const auto &entry : callbacks) if (entry.first == function) name = entry.second;
            if (name == "AYCPU_SF_Status") {
                if (failStatus || (failStatusAfter >= 0 && statusCalls++ >= failStatusAfter)) return false;
                if (transitionOnPoll && attaches > 1 && function == reinterpret_cast<uintptr_t>(fixtureState)) setFixtureState(2);
                result = reinterpret_cast<int (*)()>(function)();
            } else if (name == "AYCPU_SF_ConfigureInput") {
                sequence.push_back("configure");
                result = reinterpret_cast<int (*)(const surface_lab::InputConfig *)>(function)(
                    reinterpret_cast<const surface_lab::InputConfig *>(args[0]));
            } else if (name == "AYCPU_SF_Start") {
                sequence.push_back("start");
                result = reinterpret_cast<int (*)()>(function)();
            } else if (name == "AYCPU_SF_Stop") {
                sequence.push_back("stop");
                reinterpret_cast<void (*)()>(function)();
                result = 0;
            } else assert(false);
        }
        return true;
    }
};
struct Helper {
    surface_lab::InputConfig config;
    bool running{}, retained{};
    Helper() {
        config.helperPid = getpid();
        strcpy(config.socketName, "aycpu.sf.input.fixture");
        config.secret[0] = 1;
    }
    bool Start(pid_t pid, int launchLockFd = -1) {
        assert(pid == getpid());
        receivedLockFd = launchLockFd;
        ++helperStarts;
        running = allowHelper;
        if (!running) errno = EACCES;
        return running;
    }
    void Retain() { assert(running); retained = true; ++helperRetains; }
    ~Helper() { if (running && !retained) ++helperStops; }
};
void Reset(int state = 0, int next = 2) {
    resetFixture(state, next);
    denyAttach = failOpen = failOpenCall = failStatus = failCleanup = transitionOnPoll = false;
    rejectNoLoad = allowHelper = true;
    attaches = helperStarts = helperRetains = helperStops = sleeps = 0;
    openFlags.clear();
    sequence.clear();
    receivedLockFd = -1;
    statusCalls = 0;
    failStatusAfter = -1;
    callbacks = {{reinterpret_cast<uintptr_t>(fixtureState), "AYCPU_SF_Status"}};
}
int Run(const char *library, bool stopRequest = false, bool query = false) {
    return RunHostedOverlay<LocalTrace, Helper>(getpid(), library, stopRequest, query);
}
void CheckNormalOpen() {
    assert(openFlags.size() == 1);
    assert((openFlags[0] & RTLD_NOW) && (openFlags[0] & RTLD_NODELETE));
    assert(!(openFlags[0] & RTLD_NOLOAD));
}
}
int main(int argc, char **argv) {
    assert(argc == 4);
    char library[PATH_MAX]{};
    assert(realpath(argv[1], library));
    void *fixture = dlopen(library, RTLD_NOW | RTLD_NODELETE);
    assert(fixture);
#define ENTRY(variable, name) variable = reinterpret_cast<decltype(variable)>(dlsym(fixture, name)); assert(variable)
    ENTRY(resetFixture, "FixtureReset");
    ENTRY(setFixtureState, "FixtureSetState");
    ENTRY(fixtureState, "AYCPU_SF_Status");
    ENTRY(configurations, "FixtureConfigurations");
    ENTRY(starts, "FixtureStarts");
    ENTRY(stops, "FixtureStops");
    ENTRY(stopDelay, "FixtureStopDelay");
    ENTRY(configure, "AYCPU_SF_ConfigureInput");
    ENTRY(start, "AYCPU_SF_Start");
    ENTRY(stop, "AYCPU_SF_Stop");
#undef ENTRY
    bool mapped = false;
    for (const auto &mapping : ReadMaps(getpid())) mapped |= mapping.path == library;
    assert(mapped); // Exact regression: maps match, but RTLD_NOLOAD is modeled to miss.

    Reset();
    assert(Run(library) == 0);
    CheckNormalOpen();
    assert(configurations() == 1 && starts() == 1);
    assert(sequence == std::vector<std::string>({"configure", "start"}));
    assert(helperStarts == 1 && helperRetains == 1 && helperStops == 0);

    Reset(2);
    assert(Run(library) == 0);
    CheckNormalOpen();
    assert(configurations() == 0 && starts() == 0);
    assert(helperRetains == 0 && helperStops == 1);

    Reset(3);
    assert(Run(library) == 0);
    assert(configurations() == 1 && starts() == 1 && helperRetains == 1);

    Reset(0, 1);
    transitionOnPoll = true;
    assert(Run(library) == 0);
    CheckNormalOpen();
    assert(attaches == 2 && sleeps == 1 && helperRetains == 1);

    Reset(1);
    transitionOnPoll = true;
    assert(Run(library) == 0);
    CheckNormalOpen();
    assert(attaches == 2 && configurations() == 0 && starts() == 0);
    assert(helperRetains == 0 && helperStops == 1);

    Reset(); failOpen = true;
    assert(Run(library) == 1);
    CheckNormalOpen();
    assert(starts() == 0 && helperRetains == 0 && helperStops == 1);

    Reset(); failOpenCall = true;
    assert(Run(library) == 1);
    assert(openFlags.size() == 1 && helperRetains == 0 && helperStops == 1);

    Reset(); denyAttach = true;
    assert(Run(library) == 1);
    assert(attaches == 1 && openFlags.empty() && helperStops == 1);

    Reset(); failStatus = true;
    assert(Run(library) == 1);
    assert(starts() == 0 && openFlags.size() == 1 && helperStops == 1);

    Reset(-EIO);
    assert(Run(library) == 1);
    assert(configurations() == 0 && starts() == 0 && helperStops == 1);

    Reset(999);
    assert(Run(library) == 1);
    assert(starts() == 0 && helperRetains == 0 && helperStops == 1);

    Reset(0, 1);
    assert(Run(library) == 1);
    CheckNormalOpen();
    assert(sleeps == 300 && attaches == 301 && helperRetains == 0 && helperStops == 1);

    Reset(); allowHelper = false;
    assert(Run(library) == 0);
    assert(configurations() == 0 && starts() == 1 && helperRetains == 0 && helperStops == 0);

    Reset(2); rejectNoLoad = false;
    assert(Run(library, false, true) == 0);
    assert(openFlags.size() == 1 && (openFlags[0] & RTLD_NOLOAD));
    assert(helperStarts == 0 && configurations() == 0 && starts() == 0);

    Reset(2); rejectNoLoad = false;
    assert(Run(library, true) == 0);
    assert(stops() == 1 && helperStarts == 0 && starts() == 0);

    Reset();
    assert(Run(library, false, true) == 1);
    assert(openFlags.size() == 1 && (openFlags[0] & RTLD_NOLOAD));
    assert(helperStarts == 0 && starts() == 0);

    Reset(); failCleanup = true;
    assert(Run(library) == 1);
    assert(openFlags.size() == 1 && helperRetains == 0 && helperStops == 1);

    Reset();
    int state = 1;
    assert(ReadPayloadState<LocalTrace>(getpid(), 1, state) == 1 && attaches == 0);
    setFixtureState(2);
    assert(ReadPayloadState<LocalTrace>(getpid(), reinterpret_cast<uintptr_t>(fixtureState), state) == 0);
    assert(state == 2 && attaches == 1 && openFlags.empty());
    puts("PASS loader startup: 18 cases; mapped/NOLOAD miss, normal load, cached polling, duplicate/restart, helper cleanup, timeout, ptrace/linker errors and explicit controls");

    // Selection is restricted to this demo's deployment directory and the
    // explicitly selected current library. Multiple ELF segments are deduped.
    const std::string fixed = "/data/system/aycpu/libAYCPU_sf.so";
    const std::string hashed = "/data/system/aycpu/libAYCPU_sf_0123456789abcdef.so";
    std::vector<Mapping> maps;
    auto mapping = [&](std::string path, bool executable = true) {
        maps.push_back({0x1000, 0x2000, 0, 1, "00:01", path, executable});
    };
    mapping(fixed); mapping(fixed + " (deleted)"); mapping(hashed);
    mapping("/data/system/clover/libClover_sf_0123456789abcdef.so");
    mapping("/other/libAYCPU_sf.so"); mapping(hashed + ".bak");
    mapping("/data/system/aycpu/libAYCPU_sf_0123456789abcdeg.so");
    mapping("/data/system/aycpu/libAYCPU_sf_0123.so");
    mapping("/data/system/aycpu/libAYCPU_full.so");
    mapping("/data/system/aycpu/sub/libAYCPU_sf.so");
    mapping("/data/system/aycpu/libAYCPU_sf_ffffffffffffffff.so", false);
    mapping("/data/system/aycpu/libsurface_lab.so");
    mapping("/data/system/aycpu/libsurface_lab_0123456789abcdef.so (deleted)");
    mapping("/other/libsurface_lab.so");
    mapping("/data/system/aycpu/libsurface_lab_0123456789abcdeg.so");
    mapping(library);
    const auto selected = DemoPayloads(maps, library);
    assert(selected.size() == 5);
    assert(std::find(selected.begin(), selected.end(), fixed) != selected.end());
    assert(std::find(selected.begin(), selected.end(), hashed) != selected.end());
    assert(std::find(selected.begin(), selected.end(), library) != selected.end());

    struct OldFixture {
        void *module;
        const char *path;
        void (*reset)(int, int);
        void (*delay)(int);
        int (*status)();
        int (*stops)();
        int (*starts)();
        explicit OldFixture(const char *file) : module(dlopen(file, RTLD_NOW | RTLD_NODELETE)), path(file) {
            assert(module);
            reset = reinterpret_cast<decltype(reset)>(dlsym(module, "FixtureReset"));
            delay = reinterpret_cast<decltype(delay)>(dlsym(module, "FixtureStopDelay"));
            status = reinterpret_cast<decltype(status)>(dlsym(module, "AYCPU_SF_Status"));
            stops = reinterpret_cast<decltype(stops)>(dlsym(module, "FixtureStops"));
            starts = reinterpret_cast<decltype(starts)>(dlsym(module, "FixtureStarts"));
            assert(reset && delay && status && stops && starts);
        }
        ~OldFixture() { dlclose(module); }
    } old(argv[2]), older(argv[3]);
    const auto replace = [&](std::vector<std::string> previous, int lockFd = -1) {
        return ReplaceHostedOverlay<LocalTrace, Helper>(getpid(), library, previous, lockFd);
    };
    Reset();
    assert(replace({}) == 0 && helperRetains == 1);
    CheckNormalOpen();

    Reset(2); rejectNoLoad = false;
    assert(replace({library}, 77) == 0);
    assert(stops() == 1 && starts() == 1 && configurations() == 1 && receivedLockFd == 77);
    assert(sequence == std::vector<std::string>({"stop", "configure", "start"}));
    assert(openFlags.size() == 2 && (openFlags[0] & RTLD_NOLOAD) && !(openFlags[1] & RTLD_NOLOAD));
    assert(helperRetains == 1 && helperStops == 0);

    Reset(1); rejectNoLoad = false; stopDelay(2);
    assert(replace({library}) == 0 && stops() == 1 && starts() == 1 && sleeps == 3);

    Reset(); rejectNoLoad = false;
    old.reset(2, 2); older.reset(1, 2);
    assert(replace({older.path, old.path, library}) == 0);
    assert(old.stops() == 1 && older.stops() == 1 && old.starts() == 0 && older.starts() == 0);
    assert(old.status() == 3 && older.status() == 3 && starts() == 1);
    assert(sequence == std::vector<std::string>({"stop", "stop", "stop", "configure", "start"}));
    assert(openFlags.size() == 4);

    Reset(2); // A NOLOAD miss for a previous version must prevent a duplicate.
    assert(replace({library}) == 1 && helperStarts == 0 && starts() == 0);
    assert(openFlags.size() == 1 && (openFlags[0] & RTLD_NOLOAD));

    Reset(2); rejectNoLoad = false; stopDelay(-1);
    assert(replace({library}) == 1 && sleeps == 300);
    assert(starts() == 0 && helperStarts == 0 && stops() == 1);

    Reset(2); rejectNoLoad = false; stopDelay(3); failStatusAfter = 1;
    assert(replace({library}) == 1 && helperStarts == 0 && starts() == 0 && sleeps == 1);

    Reset(2); denyAttach = true;
    assert(replace({library}) == 1 && helperStarts == 0 && openFlags.empty());

    Reset(3); rejectNoLoad = false;
    assert(replace({library}) == 0 && configurations() == 1 && starts() == 1);

    Reset(); rejectNoLoad = false; old.reset(2, 2); old.delay(-1);
    assert(replace({old.path, library}) == 1 && helperStarts == 0 && starts() == 0);
    assert(old.stops() == 1 && openFlags.size() == 1);

    Reset(2); rejectNoLoad = false; failCleanup = true;
    assert(replace({library}) == 1 && helperStarts == 0 && starts() == 0);

    dlclose(fixture);
    puts("PASS overlay replacement: 12 cases; strict old-version selection, same-version restart, multiple old workers, stop-before-helper ordering, delayed cleanup, NOLOAD miss/fault/timeout cancellation and lock handoff");
}
