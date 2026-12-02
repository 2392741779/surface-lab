#pragma once
#include <cstdint>
struct user_pt_regs { uint64_t regs[31], sp, pc, pstate; };
