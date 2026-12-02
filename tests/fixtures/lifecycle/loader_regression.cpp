#include <cassert>
#define main LoaderMainForTest
#include "src/sf_loader.cpp"
#undef main
int main(int argc, char **argv) {
    assert(argc == 3);
    const auto maps = ReadMaps(getpid());
    assert(!maps.empty());
    for (auto address : {reinterpret_cast<void *>(&dlopen), reinterpret_cast<void *>(&mmap), reinterpret_cast<void *>(&munmap)})
        assert(RemoteAddress(maps, maps, address) == reinterpret_cast<uintptr_t>(address));
    assert(RemoteAddress(maps, maps, reinterpret_cast<void *>(1)) == 0);
    assert(ReadMaps(-1).empty());
    assert(!IsSurfaceFlinger(getpid()));
    assert(IsArm64Library(argv[1]));
    assert(!IsArm64Library(argv[2]));
    assert(!IsArm64Library("/dev/null"));
    char temporary[] = "/tmp/aycpu-input-XXXXXX";
    assert(mkdtemp(temporary));
    const std::string directory(temporary);
    const std::string event = directory + "/event0";
    const int fd = open(event.c_str(), O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
    assert(fd >= 0);
    close(fd);
    assert(chmod(event.c_str(), 0640) == 0);
    InputPermissionGuard permissions(directory.c_str());
    permissions.Relax();
    struct stat info {};
    assert(stat(event.c_str(), &info) == 0 && (info.st_mode & 07777) == 0644);
    permissions.Restore();
    assert(stat(event.c_str(), &info) == 0 && (info.st_mode & 07777) == 0640);
    assert(unlink(event.c_str()) == 0 && rmdir(directory.c_str()) == 0);
    puts("PASS loader: mapping offsets, target guard, ARM64 validation and input permission restoration");
}
