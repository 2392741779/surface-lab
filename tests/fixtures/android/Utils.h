#pragma once
#include <cstring>
#include <string>
#include <algorithm>
#include <cstdint>
#include <sys/ioctl.h>
inline void genRandomString(char *text, int length) {
    if (length > 0) { memset(text, 'T', length - 1); text[length - 1] = 0; }
}
