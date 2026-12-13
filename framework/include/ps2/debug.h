// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#pragma once

namespace endgame {

// Prints the failure and halts. There is no debugger attached on hardware, so a loud stop beats a
// silent hang. On the host the tests supply their own definition.
[[noreturn]] void fail(
    const char *file,
    int line,
    const char *what);

} // namespace endgame

#define PS2_ASSERT(cond)                                \
    do                                                  \
    {                                                   \
        if (!(cond))                                    \
            ::endgame::fail(__FILE__, __LINE__, #cond); \
    } while (0)
