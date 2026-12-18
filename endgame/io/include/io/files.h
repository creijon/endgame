// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// Files read by name ([t005]).
// - EmbeddedFiles: files linked into the ELF by io/embed.inc's macros.
// - Reading from a device (host:, cdrom0:, mass:) is to come. PCSX2 needs HostFs on for host:.

#pragma once

#include <cstdint>
#include <span>
#include <string_view>

namespace eg::io {

class Files
{
public:
    virtual ~Files() = default;

    // A whole file, or no bytes if there is none of that name. The bytes start on a 16-byte
    // boundary, so that DMA can read them in place, and last as long as this object.
    virtual std::span<const uint8_t> read(std::string_view name) = 0;
};

class EmbeddedFiles final : public Files
{
public:
    // A row of the table eg_embed writes: three words.
    struct Entry final
    {
        const char *name;
        const uint8_t *start;
        const uint8_t *end;
    };

    // The table io/embed.inc's macros put in the ELF.
    EmbeddedFiles();
    explicit EmbeddedFiles(std::span<const Entry> table)
        : m_table(table)
    {
    }

    std::span<const uint8_t> read(std::string_view name) override;

private:
    std::span<const Entry> m_table;
};

} // namespace eg::io

extern "C" {
// Made by eg_embed_begin and eg_embed_end. Only an ELF that embeds files has them.
extern const eg::io::EmbeddedFiles::Entry eg_embedded_files[];
extern const eg::io::EmbeddedFiles::Entry eg_embedded_files_end[];
}

// Inline, so that only a program that uses the linked table needs it.
inline eg::io::EmbeddedFiles::EmbeddedFiles()
    : m_table(
          eg_embedded_files,
          (size_t)(eg_embedded_files_end - eg_embedded_files))
{
}
