// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "endgame/debug.h"

#include <cstdio>

namespace endgame {

void fail(
    const char *file,
    int line,
    const char *what)
{
    std::printf("PS2_ASSERT failed: %s (%s:%d)\n", what, file, line);
    std::fflush(stdout);
    for (;;) {}
}

} // namespace endgame
