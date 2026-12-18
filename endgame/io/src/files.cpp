// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "io/files.h"

#include "core/debug.h"

namespace eg::io {

std::span<const uint8_t> EmbeddedFiles::read(std::string_view name)
{
    for (const Entry &entry : m_table)
    {
        if (name != entry.name)
            continue;
        EG_ASSERT((reinterpret_cast<uintptr_t>(entry.start) & 15) == 0 && entry.end >= entry.start);
        return {entry.start, (size_t)(entry.end - entry.start)};
    }
    return {};
}

} // namespace eg::io
