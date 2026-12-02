#include <cassert>
#include <poll.h>
#define main LoaderMainForTest
#include "src/sf_loader.cpp"
#undef main

static void ReadSignal(int fd) {
    pollfd input{fd, POLLIN, 0};
    assert(poll(&input, 1, 2000) == 1);
    char value{};
    assert(read(fd, &value, 1) == 1 && value == 1);
}
static void Signal(int fd) { const char value = 1; assert(write(fd, &value, 1) == 1); }
int main() {
    char temporary[] = "/tmp/aycpu-launch-lock-XXXXXX";
    assert(mkdtemp(temporary));
    const std::string directory(temporary), path = directory + "/start.lock";
    int childReady[2], parentReleased[2];
    assert(pipe2(childReady, O_CLOEXEC) == 0 && pipe2(parentReleased, O_CLOEXEC) == 0);
    pid_t child = -1;
    {
        LaunchLock first, second;
        assert(first.Acquire(path.c_str()));
        assert(fcntl(first.Descriptor(), F_GETFD) & FD_CLOEXEC);
        assert(!second.Acquire(path.c_str()) && (errno == EWOULDBLOCK || errno == EAGAIN));
        child = fork();
        assert(child >= 0);
        if (!child) {
            // Same ownership rule used by the real input helper's fork branch.
            close(first.Descriptor());
            close(childReady[0]); close(parentReleased[1]);
            LaunchLock contender;
            assert(!contender.Acquire(path.c_str()) && (errno == EWOULDBLOCK || errno == EAGAIN));
            Signal(childReady[1]);
            ReadSignal(parentReleased[0]);
            assert(contender.Acquire(path.c_str()));
            Signal(childReady[1]);
            _exit(0);
        }
        close(childReady[1]); close(parentReleased[0]);
        ReadSignal(childReady[0]);
    }
    Signal(parentReleased[1]);
    ReadSignal(childReady[0]);
    int status{};
    assert(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    close(childReady[0]); close(parentReleased[1]);
    { LaunchLock reacquired; assert(reacquired.Acquire(path.c_str())); }
    const std::string link = directory + "/link";
    assert(symlink(path.c_str(), link.c_str()) == 0);
    { LaunchLock refused; assert(!refused.Acquire(link.c_str())); }
    assert(unlink(link.c_str()) == 0);
    assert(chmod(path.c_str(), 0666) == 0);
    { LaunchLock refused; assert(!refused.Acquire(path.c_str()) && errno == EACCES); }
    assert(chmod(path.c_str(), 0600) == 0);
    assert(linkat(AT_FDCWD, path.c_str(), AT_FDCWD, link.c_str(), 0) == 0);
    { LaunchLock refused; assert(!refused.Acquire(path.c_str()) && errno == EACCES); }
    assert(unlink(link.c_str()) == 0 && unlink(path.c_str()) == 0 && rmdir(directory.c_str()) == 0);
    puts("PASS launch lock: competing processes serialized, release/reacquire, CLOEXEC and unsuitable lock file rejection");
}
