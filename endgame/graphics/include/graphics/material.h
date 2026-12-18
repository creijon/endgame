// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// A material: its shader, and a chain that sends the shader's material constants ([t006]).
// - Built at load. The shader decides what the chain holds.
// - A dispatch list calls it when the material changes.

#pragma once

#include "core/debug.h"
#include "graphics/packet_buffer.h"
#include "graphics/shader.h"

#include <cstdint>
#include <memory>

namespace eg::graphics {

class Material final
{
public:
    // A material whose shader takes nothing from it.
    explicit Material(Shader &shader)
        : m_shader(&shader)
    {
    }

    // A material with a chain of chainQwords, written into chainPacket(), ending in ret.
    Material(
        Shader &shader,
        uint32_t chainQwords)
        : m_shader(&shader)
        , m_chain(std::make_unique<PacketBuffer>(chainQwords))
    {
    }

    Shader &shader() const { return *m_shader; }

    // Null when there is no chain.
    const Qword *chain() const { return m_chain ? m_chain->packet().data() : nullptr; }
    Packet &chainPacket()
    {
        EG_ASSERT(m_chain);
        return m_chain->packet();
    }

private:
    Shader *m_shader;
    std::unique_ptr<PacketBuffer> m_chain;
};

} // namespace eg::graphics
