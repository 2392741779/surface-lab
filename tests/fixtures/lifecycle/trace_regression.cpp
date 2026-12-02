#include <array>
#include <cassert>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <dlfcn.h>
#include <elf.h>
#include <fstream>
#include <limits.h>
#include <signal.h>
#include <string>
#include <sys/mman.h>
#include <sys/ptrace.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>
#include <asm/ptrace.h>
static user_pt_regs machine{}, original{};
static std::array<unsigned char, 4096> floating{}, originalFloating{};
static std::array<unsigned char, 64> scalable{}, originalScalable{};
static std::array<unsigned char, 128> memory{};
static bool useSve, denied, attached, timedOut, badSignal;
static int pendingSignal, slept, continues;
static constexpr pid_t target = 4242;
static ssize_t TestReadlink(const char *path, char *output, size_t count) {
    if (strcmp(path, "/proc/4242/exe") == 0) {
        const char *name = "/system/bin/surfaceflinger";
        const size_t length = strlen(name);
        assert(length <= count);
        memcpy(output, name, length);
        return length;
    }
    return readlink(path, output, count);
}
static int TestUsleep(useconds_t) { ++slept; return 0; }
static pid_t TestWaitpid(pid_t pid, int *status, int) {
    assert(pid == target);
    if (!pendingSignal) return 0;
    *status = (pendingSignal << 8) | 0x7f;
    pendingSignal = 0;
    return target;
}
static long TestPtrace(int operation, pid_t pid, void *address, void *data) {
    assert(pid == target);
    if (operation == PTRACE_SEIZE) {
        if (denied) { errno = EPERM; return -1; }
        attached = true;
        return 0;
    }
    assert(attached);
    if (operation == PTRACE_INTERRUPT) { pendingSignal = SIGTRAP; return 0; }
    if (operation == PTRACE_DETACH) { attached = false; return 0; }
    if (operation == PTRACE_GETREGSET || operation == PTRACE_SETREGSET) {
        const auto number = reinterpret_cast<uintptr_t>(address);
        auto &vector = *static_cast<iovec *>(data);
        void *registers = nullptr;
        size_t size = 0;
        if (number == NT_PRSTATUS) { registers = &machine; size = sizeof(machine); }
        if (number == NT_PRFPREG) { registers = floating.data(); size = 528; }
        if (number == 0x405) {
            if (!useSve) { errno = EINVAL; return -1; }
            registers = scalable.data(); size = scalable.size();
        }
        assert(registers && vector.iov_len >= size);
        if (operation == PTRACE_GETREGSET) memcpy(vector.iov_base, registers, size);
        else memcpy(registers, vector.iov_base, size);
        vector.iov_len = size;
        return 0;
    }
    if (operation == PTRACE_CONT) {
        ++continues;
        assert(machine.pc == 0x1000 && machine.regs[30] == 0);
        assert(machine.regs[0] == 11 && machine.regs[1] == 22 && machine.regs[2] == 33);
        machine.regs[0] = 0xabcd;
        machine.pc = badSignal ? 0x2222 : 0;
        floating.fill(0xee);
        if (useSve) scalable.fill(0xdd);
        pendingSignal = timedOut ? 0 : (badSignal ? SIGILL : SIGSEGV);
        return 0;
    }
    if (operation == PTRACE_PEEKDATA || operation == PTRACE_POKEDATA) {
        const uintptr_t offset = reinterpret_cast<uintptr_t>(address) - 0x4000;
        if (offset + sizeof(long) > memory.size()) { errno = EFAULT; return -1; }
        long value = 0;
        if (operation == PTRACE_PEEKDATA) { memcpy(&value, memory.data() + offset, sizeof(value)); return value; }
        value = reinterpret_cast<long>(data);
        memcpy(memory.data() + offset, &value, sizeof(value));
        return 0;
    }
    assert(false);
    return -1;
}
#define __aarch64__ 1
#define ptrace TestPtrace
#define waitpid TestWaitpid
#define usleep TestUsleep
#define readlink TestReadlink
#define main LoaderMainForTest
#include "src/sf_loader.cpp"
#undef main
#undef readlink
#undef usleep
#undef waitpid
#undef ptrace
#undef __aarch64__
static void Reset(bool sve) {
    useSve = sve;
    denied = attached = timedOut = badSignal = false;
    pendingSignal = slept = continues = 0;
    for (int index = 0; index < 31; ++index) original.regs[index] = 0x500 + index;
    original.sp = 0x10000;
    original.pc = 0x2000;
    original.pstate = 0x60000000;
    machine = original;
    originalFloating.fill(0xaa); floating = originalFloating;
    originalScalable.fill(0xbb);
    uint32_t size = 64;
    memcpy(originalScalable.data(), &size, sizeof(size));
    scalable = originalScalable;
    memory.fill(0xcc);
}
static void CheckRestored() {
    assert(!attached && memcmp(&machine, &original, sizeof(machine)) == 0);
    assert(memcmp(floating.data(), originalFloating.data(), 528) == 0);
    if (useSve) assert(scalable == originalScalable);
}
int main() {
    for (bool sve : {false, true}) {
        Reset(sve);
        {
            Trace trace(target);
            assert(trace.Attach());
            const char text[] = "abc";
            assert(trace.Write(0x4000, text, sizeof(text)));
            assert(memory[4] == 0xcc);
            char read[4]{};
            assert(trace.Read(0x4000, read, sizeof(read)) && memcmp(text, read, sizeof(text)) == 0);
            assert(!trace.Read(0x8000, read, sizeof(read)));
            uint64_t result = 0;
            assert(trace.Call(0x1000, result, {11, 22, 33}) && result == 0xabcd);
            assert(memcmp(&machine, &original, sizeof(machine)) == 0);
        }
        CheckRestored();
    }
    Reset(true);
    {
        Trace trace(target);
        assert(trace.Attach());
        badSignal = true;
        uint64_t result = 0;
        assert(!trace.Call(0x1000, result, {11, 22, 33}));
        assert(!trace.Call(0x1000, result, {11, 22, 33}) && continues == 1);
    }
    CheckRestored();
    Reset(false);
    {
        Trace trace(target);
        assert(trace.Attach());
        timedOut = true;
        uint64_t result = 0;
        assert(!trace.Call(0x1000, result, {11, 22, 33}));
        assert(slept == 1000);
    }
    CheckRestored();
    Reset(false);
    {
        Trace trace(target);
        denied = true;
        assert(!trace.Attach() && continues == 0);
    }
    CheckRestored();
    puts("PASS ARM64 trace model: argument registers, partial writes, FP/SVE preservation, timeout/fault rollback and denied attach");
}
