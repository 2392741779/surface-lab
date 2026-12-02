#include <unistd.h>
bool sf_test_static_ready = false;
static struct LateInit { LateInit() { usleep(30000); sf_test_static_ready = true; } } late;
