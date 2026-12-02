// Local ARM64 SurfaceFlinger loader. Lifecycle and input protocol remain compatible with previous releases.
#include <algorithm>
#include "../include/surface_lab/project.h"
#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <dlfcn.h>
#include <elf.h>
#include <fcntl.h>
#include <fstream>
#include <limits.h>
#include <signal.h>
#include <string>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/ptrace.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>
#ifdef SURFACELAB_INPUT_RELAY
#include "sf_input_service.h"
#endif
#ifdef __aarch64__
#include <asm/ptrace.h>
#endif

namespace {
struct Mapping {
    uintptr_t start, end, offset;
    unsigned long long inode;
    std::string device, path;
    bool executable;
};
std::vector<Mapping> ReadMaps(pid_t pid) {
    std::ifstream input("/proc/" + std::to_string(pid) + "/maps");
    std::vector<Mapping> result;
    for (std::string line; std::getline(input, line);) {
        unsigned long long start, end, offset, inode;
        char permissions[5]{}, device[32]{};
        int position = 0;
        if (sscanf(line.c_str(), "%llx-%llx %4s %llx %31s %llu %n",
                   &start, &end, permissions, &offset, device, &inode, &position) != 6)
            continue;
        std::string path = line.substr(position);
        if (path.empty() || path[0] != '/') continue;
        result.push_back({static_cast<uintptr_t>(start), static_cast<uintptr_t>(end),
                          static_cast<uintptr_t>(offset), inode, device, path, permissions[2] == 'x'});
    }
    return result;
}
uintptr_t RemoteAddress(const std::vector<Mapping> &local, const std::vector<Mapping> &remote, void *function) {
    const auto address = reinterpret_cast<uintptr_t>(function);
    for (const auto &source : local) {
        if (address < source.start || address >= source.end || !source.executable) continue;
        const auto offset = source.offset + address - source.start;
        for (const auto &target : remote) {
            const bool sameFile = source.path == target.path ||
                (source.inode != 0 && source.inode == target.inode && source.device == target.device);
            if (sameFile && target.executable && offset >= target.offset &&
                offset - target.offset < target.end - target.start)
                return target.start + offset - target.offset;
        }
    }
    return 0;
}
bool IsSurfaceFlinger(pid_t pid) {
    char path[64]{}, executable[PATH_MAX]{};
    snprintf(path, sizeof(path), "/proc/%d/exe", pid);
    const auto count = readlink(path, executable, sizeof(executable) - 1);
    const char *name = strrchr(executable, '/');
    return count > 0 && name && strcmp(name + 1, "surfaceflinger") == 0;
}
pid_t FindSurfaceFlinger() {
    DIR *directory = opendir("/proc");
    if (!directory) return -1;
    pid_t result = -1;
    while (auto *entry = readdir(directory)) {
        char *end = nullptr;
        const long value = strtol(entry->d_name, &end, 10);
        if (!end || *end || value <= 0 || value > INT_MAX) continue;
        if (IsSurfaceFlinger(static_cast<pid_t>(value))) {
            if (result > 0) { result = -1; break; }
            result = static_cast<pid_t>(value);
        }
    }
    closedir(directory);
    return result;
}
bool IsArm64Library(const char *path) {
    std::ifstream file(path, std::ios::binary);
    Elf64_Ehdr header{};
    if (!file.read(reinterpret_cast<char *>(&header), sizeof(header)) ||
        memcmp(header.e_ident, ELFMAG, SELFMAG) || header.e_ident[EI_CLASS] != ELFCLASS64 ||
        header.e_ident[EI_DATA] != ELFDATA2LSB || header.e_type != ET_DYN ||
        header.e_machine != EM_AARCH64 || header.e_phentsize != sizeof(Elf64_Phdr)) return false;
    file.seekg(header.e_phoff);
    for (size_t index = 0; index < header.e_phnum; ++index) {
        Elf64_Phdr program{};
        if (!file.read(reinterpret_cast<char *>(&program), sizeof(program)) || program.p_type == PT_INTERP)
            return false;
    }
    return header.e_phnum != 0;
}
#ifdef SURFACELAB_EMBED_PAYLOAD
extern "C" const unsigned char AYCPU_PayloadStart[];
size_t EmbeddedPayloadSize();
#endif

std::string DefaultLibrary() {
#ifdef SURFACELAB_EMBED_PAYLOAD
    // Name each build separately; DeployPayload still compares every byte.
    static const std::string path = [] {
        unsigned long long fingerprint = 14695981039346656037ULL;
        for (size_t i = 0; i < EmbeddedPayloadSize(); ++i) {
            fingerprint ^= AYCPU_PayloadStart[i];
            fingerprint *= 1099511628211ULL;
        }
        char name[96]{};
        snprintf(name, sizeof(name), "/data/system/aycpu/libsurface_lab_%016llx.so", fingerprint);
        return std::string(name);
    }();
    return path;
#else
    char executable[PATH_MAX]{};
    if (readlink("/proc/self/exe", executable, sizeof(executable) - 1) <= 0) return {};
    char *name = strrchr(executable, '/');
    if (!name) return {};
    name[1] = 0;
    return std::string(executable) + "libsurface_lab.so";
#endif
}

// Serialize replacement through readiness. The input helper must close its
// inherited copy after fork, otherwise it would keep this lock forever.
class LaunchLock {
    int descriptor_{-1};
public:
    bool Acquire(const char *path) {
        if (descriptor_ >= 0) { errno = EALREADY; return false; }
        const int fd = open(path, O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd < 0) return false;
        struct stat info {};
        if (fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) ||
            info.st_uid != geteuid() || info.st_nlink != 1 || (info.st_mode & 0022)) {
            close(fd);
            errno = EACCES;
            return false;
        }
        if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
            const int error = errno;
            close(fd);
            errno = error;
            return false;
        }
        descriptor_ = fd;
        return true;
    }
    int Descriptor() const { return descriptor_; }
    ~LaunchLock() { if (descriptor_ >= 0) close(descriptor_); }
    LaunchLock() = default;
    LaunchLock(const LaunchLock &) = delete;
    LaunchLock &operator=(const LaunchLock &) = delete;
};

std::string MappedLibraryPath(std::string path) {
    constexpr char deleted[] = " (deleted)";
    if (path.size() >= sizeof(deleted) - 1 &&
        path.compare(path.size() - (sizeof(deleted) - 1), sizeof(deleted) - 1, deleted) == 0)
        path.resize(path.size() - (sizeof(deleted) - 1));
    return path;
}

bool HasDemoPayloadPrefix(const std::string &path, const std::string &prefix) {
    if (path == std::string(prefix) + ".so") return true;
    const size_t offset = prefix.size();
    if (path.size() != offset + 1 + 16 + 3 || path.compare(0, offset, prefix) != 0 ||
        path[offset] != '_' || path.compare(path.size() - 3, 3, ".so") != 0) return false;
    for (size_t i = offset + 1; i < offset + 1 + 16; ++i)
        if (!((path[i] >= '0' && path[i] <= '9') || (path[i] >= 'a' && path[i] <= 'f'))) return false;
    return true;
}

// The runtime directory and C ABI are retained to replace pre-rename releases safely.
bool IsDemoPayloadPath(const std::string &path) {
    return HasDemoPayloadPrefix(path, "/data/system/aycpu/libsurface_lab") ||
           HasDemoPayloadPrefix(path, "/data/system/aycpu/libAYCPU_sf");
}

std::vector<std::string> DemoPayloads(const std::vector<Mapping> &maps, const char *current) {
    std::vector<std::string> paths;
    for (const auto &mapping : maps) {
        if (!mapping.executable) continue;
        const auto path = MappedLibraryPath(mapping.path);
        if (IsDemoPayloadPath(path) || (current && path == current)) paths.push_back(path);
    }
    std::sort(paths.begin(), paths.end());
    paths.erase(std::unique(paths.begin(), paths.end()), paths.end());
    return paths;
}

class InputPermissionGuard {
    struct Entry {
        std::string path;
        mode_t mode;
    };
    std::string directory;
    std::vector<Entry> entries;
public:
    explicit InputPermissionGuard(const char *path = "/dev/input") : directory(path) {}
    void Relax() {
        Restore();
        DIR *input = opendir(directory.c_str());
        if (!input) return;
        while (auto *entry = readdir(input)) {
            if (strncmp(entry->d_name, "event", 5) != 0) continue;
            const std::string path = directory + "/" + entry->d_name;
            struct stat info {};
            if (stat(path.c_str(), &info) != 0) continue;
            const mode_t original = info.st_mode & 07777;
            if ((original & S_IROTH) != 0) continue;
            if (chmod(path.c_str(), original | S_IROTH) == 0)
                entries.push_back({path, original});
        }
        closedir(input);
    }
    void Restore() {
        for (auto it = entries.rbegin(); it != entries.rend(); ++it)
            chmod(it->path.c_str(), it->mode);
        entries.clear();
    }
    ~InputPermissionGuard() { Restore(); }
};

#ifdef SURFACELAB_EMBED_PAYLOAD
extern "C" const unsigned char AYCPU_PayloadStart[];
extern "C" const unsigned char AYCPU_PayloadEnd[];

size_t EmbeddedPayloadSize() {
    return static_cast<size_t>(AYCPU_PayloadEnd - AYCPU_PayloadStart);
}

bool IsPayloadArm64(const unsigned char *bytes, size_t size) {
    Elf64_Ehdr header{};
    if (size < sizeof(header)) return false;
    memcpy(&header, bytes, sizeof(header));
    if (memcmp(header.e_ident, ELFMAG, SELFMAG) || header.e_ident[EI_CLASS] != ELFCLASS64 ||
        header.e_ident[EI_DATA] != ELFDATA2LSB || header.e_type != ET_DYN ||
        header.e_machine != EM_AARCH64 || header.e_phentsize != sizeof(Elf64_Phdr) ||
        header.e_phnum == 0 || header.e_phoff > size ||
        header.e_phnum > (size - header.e_phoff) / sizeof(Elf64_Phdr)) return false;
    for (size_t index = 0; index < header.e_phnum; ++index) {
        Elf64_Phdr program{};
        memcpy(&program, bytes + header.e_phoff + index * sizeof(program), sizeof(program));
        if (program.p_type == PT_INTERP) return false;
    }
    return true;
}

bool IsEmbeddedPayloadArm64() {
    return IsPayloadArm64(AYCPU_PayloadStart, EmbeddedPayloadSize());
}

bool PayloadMatches(const char *path, const unsigned char *bytes, size_t size) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto end = file.tellg();
    if (end < 0 || static_cast<uint64_t>(end) != size) return false;
    file.seekg(0);
    std::array<unsigned char, 16384> buffer{};
    size_t offset = 0;
    while (offset < size) {
        const auto count = std::min(buffer.size(), size - offset);
        if (!file.read(reinterpret_cast<char *>(buffer.data()), count)) return false;
        if (memcmp(buffer.data(), bytes + offset, count) != 0) return false;
        offset += count;
    }
    return true;
}

bool SetSystemFileContext(const char *path) {
    const pid_t child = fork();
    if (child < 0) return false;
    if (child == 0) {
        execl("/system/bin/chcon", "chcon", "u:object_r:system_file:s0", path,
              static_cast<char *>(nullptr));
        _exit(127);
    }
    int status = 0;
    pid_t waited;
    do { waited = waitpid(child, &status, 0); } while (waited < 0 && errno == EINTR);
    return waited == child && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

bool DeployPayload(const char *path, const unsigned char *bytes, size_t size, bool &changed) {
    changed = false;
    if (PayloadMatches(path, bytes, size)) return true;

    if (mkdir("/data/system/aycpu", 0755) != 0 && errno != EEXIST) {
        fprintf(stderr, "Cannot create payload directory: %s\n", strerror(errno));
        return false;
    }
    const std::string staging = std::string(path) + ".tmp." + std::to_string(getpid());
    const int fd = open(staging.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    if (fd < 0) {
        fprintf(stderr, "Cannot create staged payload: %s\n", strerror(errno));
        return false;
    }
    bool ok = true;
    size_t offset = 0;
    while (offset < size) {
        const auto count = write(fd, bytes + offset, size - offset);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) { ok = false; break; }
        offset += static_cast<size_t>(count);
    }
    if (fchown(fd, 0, 0) != 0 || fchmod(fd, 0644) != 0 || fsync(fd) != 0) ok = false;
    if (close(fd) != 0) ok = false;
    if (ok && !SetSystemFileContext(staging.c_str())) ok = false;
    if (ok && rename(staging.c_str(), path) != 0) ok = false;
    if (!ok) {
        const int error = errno;
        unlink(staging.c_str());
        fprintf(stderr, "Cannot deploy embedded payload safely: %s\n", strerror(error));
        return false;
    }
    changed = true;
    printf("Embedded payload deployed atomically: %s (%zu bytes)\n", path, size);
    return true;
}

bool DeployEmbeddedPayload(const char *path, bool &changed) {
    return DeployPayload(path, AYCPU_PayloadStart, EmbeddedPayloadSize(), changed);
}


bool LibraryIsMapped(pid_t pid, const std::string &path) {
    for (const auto &mapping : ReadMaps(pid))
        if (mapping.path == path || mapping.path == path + " (deleted)") return true;
    return false;
}
#endif
#ifdef __aarch64__
class Trace {
    pid_t pid;
    bool attached = false, stopped = false, saved = false, healthy = true;
    user_pt_regs original{};
    std::array<unsigned char, 4096> floating{};
    std::array<unsigned char, 65536> sve{};
    size_t floatingSize = 0, sveSize = 0;

    bool Registers(int operation, user_pt_regs &registers) {
        iovec vector{&registers, sizeof(registers)};
        return ptrace(operation, pid, reinterpret_cast<void *>(NT_PRSTATUS), &vector) == 0;
    }
    bool Wait(int timeoutMilliseconds, int &status) {
        for (int elapsed = 0; elapsed < timeoutMilliseconds; elapsed += 10) {
            const pid_t waited = waitpid(pid, &status, __WALL | WNOHANG);
            if (waited == pid) {
                stopped = WIFSTOPPED(status);
                return stopped;
            }
            if (waited < 0 && errno != EINTR) return false;
            usleep(10000);
        }
        return false;
    }
    bool Restore() {
        if (!saved || !stopped) return false;
        bool ok = Registers(PTRACE_SETREGSET, original);
        iovec floatingVector{floating.data(), floatingSize};
        ok = ptrace(PTRACE_SETREGSET, pid, reinterpret_cast<void *>(NT_PRFPREG), &floatingVector) == 0 && ok;
        if (sveSize) {
            iovec sveVector{sve.data(), sveSize};
            ok = ptrace(PTRACE_SETREGSET, pid, reinterpret_cast<void *>(0x405), &sveVector) == 0 && ok;
        }
        return ok;
    }
public:
    explicit Trace(pid_t target) : pid(target) {}
    ~Trace() {
        if (!attached) return;
        if (!stopped) {
            int status = 0;
            ptrace(PTRACE_INTERRUPT, pid, nullptr, nullptr);
            Wait(500, status);
        }
        if (stopped) {
            Restore();
            ptrace(PTRACE_DETACH, pid, nullptr, nullptr);
        }
    }
    bool Attach() {
        if (!IsSurfaceFlinger(pid) || ptrace(PTRACE_SEIZE, pid, nullptr, nullptr) != 0) return false;
        attached = true;
        if (ptrace(PTRACE_INTERRUPT, pid, nullptr, nullptr) != 0) return false;
        int status = 0;
        if (!Wait(5000, status) || !Registers(PTRACE_GETREGSET, original)) return false;
        iovec floatingVector{floating.data(), floating.size()};
        if (ptrace(PTRACE_GETREGSET, pid, reinterpret_cast<void *>(NT_PRFPREG), &floatingVector) != 0)
            return false;
        floatingSize = floatingVector.iov_len;
        iovec sveVector{sve.data(), sve.size()};
        if (ptrace(PTRACE_GETREGSET, pid, reinterpret_cast<void *>(0x405), &sveVector) == 0) {
            uint32_t requiredSize = 0;
            memcpy(&requiredSize, sve.data(), sizeof(requiredSize));
            if (requiredSize > sve.size()) return false;
            sveSize = sveVector.iov_len;
        }
        saved = true;
        return true;
    }
    bool Read(uintptr_t address, void *output, size_t size) {
        auto *bytes = static_cast<unsigned char *>(output);
        for (size_t offset = 0; offset < size; offset += sizeof(long)) {
            errno = 0;
            const long word = ptrace(PTRACE_PEEKDATA, pid, reinterpret_cast<void *>(address + offset), nullptr);
            if (word == -1 && errno) return false;
            const auto count = size - offset < sizeof(long) ? size - offset : sizeof(long);
            memcpy(bytes + offset, &word, count);
        }
        return true;
    }
    bool Write(uintptr_t address, const void *input, size_t size) {
        const auto *bytes = static_cast<const unsigned char *>(input);
        for (size_t offset = 0; offset < size; offset += sizeof(long)) {
            long word = 0;
            const auto count = size - offset < sizeof(long) ? size - offset : sizeof(long);
            if (count != sizeof(long) && !Read(address + offset, &word, sizeof(word))) return false;
            memcpy(&word, bytes + offset, count);
            if (ptrace(PTRACE_POKEDATA, pid, reinterpret_cast<void *>(address + offset),
                       reinterpret_cast<void *>(word)) != 0) return false;
        }
        return true;
    }
    bool Call(uintptr_t function, uint64_t &result, std::array<uint64_t, 6> arguments = {}) {
        if (!healthy || !function || !saved || !stopped) return false;
        user_pt_regs registers = original;
        for (size_t index = 0; index < arguments.size(); ++index) registers.regs[index] = arguments[index];
        registers.pc = function;
        registers.regs[30] = 0; // A return to unmapped address zero stops only this traced thread.
        if (!Registers(PTRACE_SETREGSET, registers) || ptrace(PTRACE_CONT, pid, nullptr, nullptr) != 0)
            return false;
        stopped = false;
        int status = 0;
        if (!Wait(10000, status) || WSTOPSIG(status) != SIGSEGV ||
            !Registers(PTRACE_GETREGSET, registers) || registers.pc != 0) {
            fprintf(stderr, "Remote call failed or timed out; restoring the traced thread.\n");
            healthy = false;
            return false;
        }
        result = registers.regs[0];
        if (!Restore()) { healthy = false; return false; }
        return true;
    }
};
#endif // __aarch64__: the protocol below is also exercised by host fixtures.

struct PayloadControl {
    uintptr_t statusEntry{};
    bool inputStarted{};
};

bool ValidPayloadState(int state, uint64_t raw) {
    if (state >= -4095 && state <= 3) return true;
    fprintf(stderr, "Invalid payload state: %d (raw=0x%llx).\n",
            state, static_cast<unsigned long long>(raw));
    return false;
}

// Keep the linker operation and the startup decision in one transaction. In
// particular, a normal launch never uses RTLD_NOLOAD as a prerequisite to load.
template<class Tracer>
int LoadWithTrace(pid_t pid, const char *library, bool stop, bool queryOnly,
                  int *stateOut = nullptr, bool quiet = false,
                  PayloadControl *controlOut = nullptr
#ifdef SURFACELAB_INPUT_RELAY
                  , const surface_lab::InputConfig *inputConfig = nullptr
#endif
                  ) {
    if (stateOut) *stateOut = -1;
    if (controlOut) *controlOut = {};
    const auto local = ReadMaps(getpid()), remote = ReadMaps(pid);
    const auto open = RemoteAddress(local, remote, reinterpret_cast<void *>(&dlopen));
    const auto symbol = RemoteAddress(local, remote, reinterpret_cast<void *>(&dlsym));
    const auto error = RemoteAddress(local, remote, reinterpret_cast<void *>(&dlerror));
    const auto allocate = RemoteAddress(local, remote, reinterpret_cast<void *>(&mmap));
    const auto release = RemoteAddress(local, remote, reinterpret_cast<void *>(&munmap));
    if (!open || !symbol || !error || !allocate || !release) {
        fprintf(stderr, "Cannot match libc/libdl mappings in SF; no injection attempted.\n");
        return 1;
    }
    Tracer trace(pid);
    if (!trace.Attach()) {
        fprintf(stderr, "Cannot trace SF: %s. Check root/ptrace policy; SELinux was not changed.\n", strerror(errno));
        return 1;
    }
    uint64_t memory = 0, ignored = 0;
    if (!trace.Call(allocate, memory, {0, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, UINT64_MAX, 0}) ||
        memory == UINT64_MAX || memory == 0) return 1;
    const int outcome = [&]() -> int {
        if (strlen(library) >= 4096 || !trace.Write(memory, library, strlen(library) + 1)) return 1;
        uint64_t handle = 0;
        const int flags = RTLD_NOW | RTLD_NODELETE | ((stop || queryOnly) ? RTLD_NOLOAD : 0);
        if (!trace.Call(open, handle, {memory, static_cast<uint64_t>(flags)})) return 1;
        if (!handle) {
            char message[256]{};
            uint64_t text = 0;
            if (trace.Call(error, text) && text) {
                for (size_t index = 0; index + 1 < sizeof(message); ++index)
                    if (!trace.Read(text + index, message + index, 1) || !message[index]) break;
            }
            fprintf(stderr, "SF dlopen failed: %s\n", message[0] ? message : "unknown error");
            if (stop || queryOnly)
                fprintf(stderr, "No matching payload is currently loaded in SF; this command does not start it.\n");
            return 1;
        }
        const auto findEntry = [&](const char *name, uint64_t &callback) {
            if (trace.Write(memory, name, strlen(name) + 1) &&
                trace.Call(symbol, callback, {handle, memory}) && callback) return true;
            fprintf(stderr, "Payload entry missing or failed: %s\n", name);
            return false;
        };
        uint64_t statusEntry = 0, status = 0;
        if (!findEntry("AYCPU_SF_Status", statusEntry) || !trace.Call(statusEntry, status)) return 1;
        int state = static_cast<int>(status);
        if (!ValidPayloadState(state, status)) return 1;
        if (controlOut) controlOut->statusEntry = statusEntry;
        if (stop) {
            uint64_t callback = 0;
            if (!findEntry("AYCPU_SF_Stop", callback) || !trace.Call(callback, ignored)) return 1;
            if (stateOut) *stateOut = state;
            printf("Stop requested in SF pid=%d; the library remains pinned for process lifetime safety.\n", pid);
            printf("After the worker reaches state 3, normal execution can restart it without restarting SF.\n");
            return 0;
        }
        // An active worker owns its existing input lease. Do not replace its
        // configuration or retain a new helper that the worker will never use.
        const bool alreadyActive = state == 1 || state == 2;
        if (!queryOnly && !alreadyActive) {
            if (state != 0 && state != 3) {
                if (stateOut) *stateOut = state;
                fprintf(stderr, "The loaded payload is in error state %d; inspect logcat -s SurfaceLab.SF.\n", state);
                return 1;
            }
#ifdef SURFACELAB_INPUT_RELAY
            if (inputConfig) {
                uint64_t callback = 0, configured = 0;
                if (!findEntry("AYCPU_SF_ConfigureInput", callback) ||
                    !trace.Write(memory, inputConfig, sizeof(*inputConfig)) ||
                    !trace.Call(callback, configured, {memory}) || configured != 0) {
                    fprintf(stderr, "Input relay configuration failed; an older payload may still be resident in SF.\n");
                    return 1;
                }
            }
#endif
            uint64_t callback = 0, started = 0;
            if (!findEntry("AYCPU_SF_Start", callback) || !trace.Call(callback, started)) return 1;
            const int startResult = static_cast<int>(started);
            if (startResult != 0 && startResult != EALREADY) {
                fprintf(stderr, "Payload start failed: %s (%d).\n", strerror(startResult), startResult);
                return 1;
            }
#ifdef SURFACELAB_INPUT_RELAY
            if (controlOut) controlOut->inputStarted = inputConfig && startResult == 0;
#endif
            if (!trace.Call(statusEntry, status)) return 1;
            state = static_cast<int>(status);
            if (!ValidPayloadState(state, status)) return 1;
        }
        if (stateOut) *stateOut = state;
        if (!quiet) {
            printf("%s in surfaceflinger pid=%d; worker state=%d (1=starting, 2=drawing, 3=stopped, negative=error).\n",
                   queryOnly ? "Payload" : (alreadyActive ? "Already active" : "Loaded"), pid, state);
            printf("Verify rendering with: logcat -s SurfaceLab.SF\n");
        }
        return state == 1 || state == 2 ? 0 : 1;
    }();
    if (!trace.Call(release, ignored, {memory, 4096})) {
        fprintf(stderr, "Cannot release remote loader scratch memory; startup verification stopped.\n");
        return 1;
    }
    return outcome;
}

template<class Tracer>
int ReadPayloadState(pid_t pid, uintptr_t callback, int &state) {
    // This address came from dlsym on the handle opened during this launch.
    // NODELETE keeps it valid; still reject an address absent from current maps.
    bool executable = false;
    for (const auto &mapping : ReadMaps(pid))
        executable |= mapping.executable && callback >= mapping.start && callback < mapping.end;
    if (!callback || !executable) {
        fprintf(stderr, "The payload status entry is no longer mapped in SF.\n");
        return 1;
    }
    Tracer trace(pid);
    uint64_t status = 0;
    if (!trace.Attach() || !trace.Call(callback, status)) {
        fprintf(stderr, "Cannot query the loaded payload status in SF.\n");
        return 1;
    }
    const int value = static_cast<int>(status);
    if (!ValidPayloadState(value, status)) return 1;
    state = value;
    return state == 1 || state == 2 ? 0 : 1;
}

// Only call the existing cooperative stop/status exports. NOLOAD is deliberate
// here: stopping an old version must never load or start another copy of it.
template<class Tracer>
bool StopPreviousPayloads(pid_t pid, const std::vector<std::string> &libraries) {
    for (const auto &library : libraries) {
        int state = -1;
        PayloadControl control;
        printf("Checking previous SurfaceLab/demo overlay: %s\n", library.c_str());
        if (LoadWithTrace<Tracer>(pid, library.c_str(), true, false, &state, true, &control) != 0) {
            fprintf(stderr, "Cannot verify or stop the previous demo: %s. New startup cancelled to prevent duplicate overlays.\n",
                    library.c_str());
            return false;
        }
        for (int attempt = 0; attempt < 300 && (state == 1 || state == 2); ++attempt) {
            usleep(50000);
            int next = INT_MAX;
            ReadPayloadState<Tracer>(pid, control.statusEntry, next);
            if (next == INT_MAX) {
                fprintf(stderr, "Cannot confirm previous overlay cleanup. New startup cancelled.\n");
                return false;
            }
            state = next;
        }
        if (state == 1 || state == 2) {
            fprintf(stderr, "Previous SurfaceLab/demo overlay did not stop within 15 seconds (state=%d). New startup cancelled.\n", state);
            return false;
        }
        printf("Previous SurfaceLab/demo overlay stopped: %s (state=%d).\n", library.c_str(), state);
    }
    return true;
}

#ifdef SURFACELAB_INPUT_RELAY
template<class Tracer, class Helper>
int RunHostedOverlay(pid_t pid, const char *library, bool stop, bool query, int launchLockFd = -1) {
    Helper inputHelper;
    const surface_lab::InputConfig *inputConfig = nullptr;
    if (!stop && !query) {
        if (inputHelper.Start(pid, launchLockFd)) {
            inputConfig = &inputHelper.config;
            printf("Root input helper ready: pid=%d; authenticated read-only relay.\n", inputHelper.config.helperPid);
        } else {
            fprintf(stderr, "Root input helper unavailable: %s; direct input will be attempted.\n", strerror(errno));
        }
    }
    int state = -1;
    PayloadControl control;
    int result = LoadWithTrace<Tracer>(pid, library, stop, query, &state, false, &control, inputConfig);
    if (!stop && !query) {
        for (int attempt = 0; attempt < 300 && result == 0 && state == 1; ++attempt) {
            usleep(50000);
            result = ReadPayloadState<Tracer>(pid, control.statusEntry, state);
        }
        if (result == 0 && state == 2) {
            if (control.inputStarted) inputHelper.Retain();
        } else {
            fprintf(stderr, "SF overlay startup did not complete (state=%d); logcat -d -s SurfaceLab.SF:V '*:S'\n", state);
            result = 1;
        }
    }
    return result;
}

template<class Tracer, class Helper>
int ReplaceHostedOverlay(pid_t pid, const char *library,
                         const std::vector<std::string> &previous, int launchLockFd = -1) {
    // Complete every old worker's cleanup before creating a new touch helper.
    if (!StopPreviousPayloads<Tracer>(pid, previous)) return 1;
    return RunHostedOverlay<Tracer, Helper>(pid, library, false, false, launchLockFd);
}
#endif

} // namespace

int main(int argc, char **argv) {
    if (argc == 2 && !strcmp(argv[1], "--version")) {
        printf("SurfaceLab %s\n", surface_lab::Version);
        return 0;
    }
    if (argc > 1 && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h"))) {
        printf("SurfaceLab %s\n", surface_lab::Version);
        printf("Usage: %s [--check|--status|--stop] [libsurface_lab.so]\n", argv[0]);
        printf("       %s --version | --help\n", argv[0]);
#ifdef SURFACELAB_EMBED_PAYLOAD
        printf("Default: deploy the embedded ARM64 library atomically and load it into SurfaceFlinger.\n");
#else
        printf("Default: load the sibling library into ARM64 SurfaceFlinger.\n");
#endif
        printf("Normal execution stops previous SurfaceLab/demo overlay workers before starting this build.\n");
        printf("Root and compatible ptrace/file policy required. --stop leaves the library pinned; normal execution can restart the stopped worker.\n");
        return 0;
    }
    const bool check = argc > 1 && !strcmp(argv[1], "--check");
    const bool stop = argc > 1 && !strcmp(argv[1], "--stop");
    const bool query = argc > 1 && !strcmp(argv[1], "--status");
    const bool option = check || stop || query;
    const int pathIndex = option ? 2 : 1;
    if (argc > pathIndex + 1 || (argc > 1 && argv[1][0] == '-' && !option)) {
        fprintf(stderr, "Invalid arguments. Use --help.\n");
        return 2;
    }
    const bool external = argc > pathIndex;
    const auto requested = external ? std::string(argv[pathIndex]) : DefaultLibrary();
    const auto pid = FindSurfaceFlinger();
    if (pid <= 0) {
        fprintf(stderr, "A single visible surfaceflinger process is required.\n");
        return 1;
    }
    if (geteuid() != 0) {
        fprintf(stderr, "Run this loader with root; SF pid=%d.\n", pid);
        return 1;
    }

#ifdef SURFACELAB_EMBED_PAYLOAD
    if (!external && !IsEmbeddedPayloadArm64()) {
        fprintf(stderr, "The embedded payload is not a valid ARM64 shared library.\n");
        return 1;
    }
#endif

    char library[PATH_MAX]{};
    if (check) {
        if (external && (!realpath(requested.c_str(), library) || !IsArm64Library(library))) {
            fprintf(stderr, "Not a readable ARM64 shared library: %s\n", requested.c_str());
            return 1;
        }
        if (!external) snprintf(library, sizeof(library), "%s", requested.c_str());
        printf("SF pid=%d, library=%s; no ptrace or process modifications performed.\n", pid, library);
#ifdef SURFACELAB_EMBED_PAYLOAD
        if (!external) printf("Embedded ARM64 payload checked: %zu bytes; no deployment performed.\n",
                              EmbeddedPayloadSize());
#endif
        printf("Root and library format checked. ptrace, linker namespace, input policy and rendering still require a real load.\n");
        return 0;
    }

#ifdef SURFACELAB_DEMO_AUTH
    if (!external && !stop && !query) {
        printf("\n  SurfaceLab %s | Overlay playground\n\n", surface_lab::Version);
        printf("请输入卡密（演示模式，任意内容均可）：");
        fflush(stdout);
        char card[256]{};
        if (!fgets(card, sizeof(card), stdin)) {
            fprintf(stderr, "\n未读取到卡密输入，已取消启动。\n");
            return 1;
        }
        if (!strchr(card, '\n')) {
            int character = 0;
            while ((character = getchar()) != '\n' && character != EOF) {}
        }
        // Demo only: every input is accepted and the entered text is never printed or stored.
        printf("演示卡密验证成功，正在启动悬浮窗...\n");
        fflush(stdout);
    }
#endif

#ifdef __aarch64__
    LaunchLock launchLock;
    if (mkdir("/data/system/aycpu", 0755) != 0 && errno != EEXIST) {
        fprintf(stderr, "Cannot create the demo runtime directory: %s\n", strerror(errno));
        return 1;
    }
    if (!launchLock.Acquire("/data/system/aycpu/start.lock")) {
        if (errno == EWOULDBLOCK || errno == EAGAIN)
            fprintf(stderr, "Another SurfaceLab launch/stop is already in progress; retry after it finishes.\n");
        else fprintf(stderr, "Cannot lock the SurfaceLab lifecycle: %s\n", strerror(errno));
        return 1;
    }
#endif

    if (!external && (stop || query)) {
        snprintf(library, sizeof(library), "%s", requested.c_str());
    } else {
#ifdef SURFACELAB_EMBED_PAYLOAD
        if (!external) {
            const bool wasMapped = LibraryIsMapped(pid, requested);
            bool changed = false;
            if (!DeployEmbeddedPayload(requested.c_str(), changed)) return 1;
            if (changed && wasMapped) {
                fprintf(stderr, "A different payload remains mapped in SF pid=%d. Restart SF before loading the new file.\n", pid);
                return 1;
            }
        }
#endif
        if (!realpath(requested.c_str(), library) || !IsArm64Library(library)) {
            fprintf(stderr, "Not a readable ARM64 shared library: %s\n", requested.c_str());
            return 1;
        }
    }
#ifdef __aarch64__
#ifdef SURFACELAB_INPUT_RELAY
    const int result = !stop && !query
        ? ReplaceHostedOverlay<Trace, surface_lab::InputHelper>(pid, library, DemoPayloads(ReadMaps(pid), library), launchLock.Descriptor())
        : RunHostedOverlay<Trace, surface_lab::InputHelper>(pid, library, stop, query, launchLock.Descriptor());
#else
    InputPermissionGuard inputPermissions;
    if (!external && !stop && !query) inputPermissions.Relax();
    int state = -1;
    PayloadControl control;
    int result = LoadWithTrace<Trace>(pid, library, stop, query, &state, false, &control);
    if (!external && !stop && !query) {
        // State 2 is published only after Touch::Init has opened its input descriptors.
        for (int attempt = 0; attempt < 100 && result == 0 && state == 1; ++attempt) {
            usleep(50000);
            result = ReadPayloadState<Trace>(pid, control.statusEntry, state);
        }
        inputPermissions.Restore();
    }
#endif
    return result;
#else
    fprintf(stderr, "Injection is supported only by the ARM64 Android build.\n");
    return 1;
#endif
}
