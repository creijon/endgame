// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "eg/core/debug.h"

#include <cstdio>

namespace eg {

void fail(
    const char *file,
    int line,
    const char *what)
{
    std::printf("EG_ASSERT failed: %s (%s:%d)\n", what, file, line);
    std::fflush(stdout);
    for (;;) {}
}

} // namespace eg
