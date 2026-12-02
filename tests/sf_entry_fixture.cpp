#include <cassert>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <unistd.h>
#include "sf_input_service.h"
int main(int argc, char **argv) {
    assert(argc == 4);
    setenv("SF_TEST_FAIL", argv[3], 1);
    void *module = dlopen(argv[1], RTLD_NOW);
    if (!module) { fprintf(stderr, "%s\n", dlerror()); return 1; }
    auto start = reinterpret_cast<int (*)()>(dlsym(module, "AYCPU_SF_Start"));
    auto status = reinterpret_cast<int (*)()>(dlsym(module, "AYCPU_SF_Status"));
    auto stop = reinterpret_cast<void (*)()>(dlsym(module, "AYCPU_SF_Stop"));
    assert(start && status && stop);
    auto configure=reinterpret_cast<int (*)(const surface_lab::InputConfig*)>(dlsym(module,"AYCPU_SF_ConfigureInput"));
    assert(configure && status()==0);
    surface_lab::InputConfig config{};
    assert(configure(nullptr)==EINVAL && configure(&config)==EINVAL);
    config.helperPid=getpid();config.secret[0]=17;
    strcpy(config.socketName,"aycpu.sf.input.fixture");
    assert(configure(&config)==0);
    const int expected = atoi(argv[2]);
    if(expected!=0) assert(start()==0);
    if (expected == 0) {
        assert(status() == 0 && start() == EPERM);
    } else {
        for (int index = 0; index < 3000 && status() == 1; ++index) usleep(1000);
        assert(status() == expected);
        assert(start() == EALREADY);
        assert(configure(&config)==EBUSY);
        if (expected == 2) {
            stop();
            for (int index = 0; index < 3000 && status() == 2; ++index) usleep(1000);
            assert(status() == 3);
            assert(configure(&config)==0);
            assert(start() == 0);
            for (int index = 0; index < 3000 && status() == 1; ++index) usleep(1000);
            assert(status() == 2);
            assert(start() == EALREADY);
            stop();
            for (int index = 0; index < 3000 && status() == 2; ++index) usleep(1000);
            assert(status() == 3);
        }
    }
    dlclose(module);
    printf("PASS SF relay bootstrap: explicit start, config ordering, executable guard, mode=%s, expected=%d, duplicate start, stop and restart\n", argv[3], expected);
}
