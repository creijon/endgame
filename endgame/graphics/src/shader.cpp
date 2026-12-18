// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "graphics/shader.h"

#include "core/debug.h"
#include "graphics/hw.h"
#include "graphics/material.h"

namespace eg::graphics {

namespace {

// Micro memory holds 2048 instructions, and one MPG carries 256 at most.
constexpr uint32_t MICRO_INSTRUCTIONS = 2048;
constexpr uint32_t MPG_INSTRUCTIONS = 256;

// The chain's qwords for a program: a cnt tag and the instructions for each MPG.
uint32_t mpgQwords(uint32_t instructions)
{
    uint32_t qwords = 0;
    for (uint32_t done = 0; done < instructions; done += MPG_INSTRUCTIONS)
    {
        const uint32_t chunk = instructions - done > MPG_INSTRUCTIONS ? MPG_INSTRUCTIONS : instructions - done;
        qwords += 1 + (chunk + 1) / 2;
    }
    return qwords;
}

void writeMpg(
    Packet &chain,
    std::span<const uint64_t> program,
    uint32_t index)
{
    const uint32_t instructions = (uint32_t)program.size();
    for (uint32_t done = 0; done < instructions;)
    {
        const uint32_t chunk = instructions - done > MPG_INSTRUCTIONS ? MPG_INSTRUCTIONS : instructions - done;
        // The MPG in the tag's last word, so the instructions start on the next qword (EE p.88).
        chain.qword(dma::tag((chunk + 1) / 2, dma::Id::cnt), dword(vif::nop(), vif::mpg(chunk, index + done)));
        chain.bytes(program.data() + done, chunk * 8);
        chain.alignQword(vif::nop());
        done += chunk;
    }
}

} // namespace

Shader::Shader(
    std::span<const uint64_t> plain,
    std::span<const uint64_t> clipped)
    : m_instructions((uint32_t)(plain.size() + clipped.size()))
    , m_clippedEntry(clipped.empty() ? PLAIN_ENTRY : (uint32_t)plain.size())
    , m_upload(mpgQwords((uint32_t)plain.size()) + mpgQwords((uint32_t)clipped.size()) + 1)
{
    EG_ASSERT(!plain.empty() && m_instructions <= MICRO_INSTRUCTIONS);
    Packet &chain = m_upload.packet();
    writeMpg(chain, plain, PLAIN_ENTRY);
    writeMpg(chain, clipped, m_clippedEntry);
    chain.qword(dma::tag(0, dma::Id::ret), dword(vif::nop(), vif::nop()));
}

void Shader::bindMaterial(
    FrameState &frame,
    const Material &material)
{
    if (const Qword *chain = material.chain())
        frame.call(chain);
}

} // namespace eg::graphics
