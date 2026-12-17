// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// The GS's 4 MB of memory and who has which of its 512 pages ([t102]). The Foundry has the one
// MemoryManager there is (Foundry::memory()).
//
//   surfaces  from the top of memory down: the front, back and Z buffers, and those drawn into
//             off screen, which come and go
//   textures  from the bottom up, each a run of whole pages
//   CLUTs     in slots of four blocks, eight to a page; their pages come from the top
//
// The pages no surface has are the textures' to use, so what an off-screen surface hands back is
// theirs again. Nothing is ever moved: a run that is handed back is free for whatever fits it, and
// the application decides what to drop and what to load again.
//
// What is handed back is not free at once. A frame the GS is still drawing may read it, so it
// waits for collect(), which the Presenter calls when the GS has finished everything sent to it.
//
// This is bookkeeping only and touches no hardware, so the host tests run it.

#pragma once

#include "graphics/surface.h"

#include <cstdint>
#include <memory>

namespace eg::graphics {

class MemoryManager;

// Hands a surface back to the MemoryManager that made it.
struct SurfaceDeleter final
{
    MemoryManager *manager = nullptr;
    void operator()(Surface *surface) const;
};

// A surface and the right to it: its pages go back when this does.
using SurfacePtr = std::unique_ptr<Surface, SurfaceDeleter>;

// Where a texture sits: its texels' pages and, if it has one, its CLUT's slot. The pages and the
// slot go back to the MemoryManager when this is destroyed. Empty when it was not given any.
class TextureMemory final
{
public:
    TextureMemory() = default;
    TextureMemory(TextureMemory &&other) noexcept;
    TextureMemory &operator=(TextureMemory &&other) noexcept;
    ~TextureMemory();

    TextureMemory(const TextureMemory &) = delete;
    TextureMemory &operator=(const TextureMemory &) = delete;

    explicit operator bool() const { return m_manager != nullptr; }

    uint32_t page() const { return m_page; }
    uint32_t pages() const { return m_pages; }
    uint32_t tbp() const { return m_page * BLOCKS_PER_PAGE; } // TEX0.TBP0, BITBLTBUF.DBP: 64-word blocks

    bool hasClut() const { return m_clut != NO_CLUT; }
    uint32_t cbp() const { return m_clut; } // TEX0.CBP, in 64-word blocks

private:
    friend class MemoryManager;
    static constexpr uint32_t NO_CLUT = ~0u;

    void release();

    MemoryManager *m_manager = nullptr;
    uint32_t m_page = 0;
    uint32_t m_pages = 0;
    uint32_t m_clut = NO_CLUT;
};

class MemoryManager
{
public:
    static constexpr uint32_t MAX_SURFACES = 8;
    static constexpr uint32_t MAX_CLUT_PAGES = 16;
    // A CLUT is a 16 by 16 PSMCT32 image at most, which is four blocks; a 16-colour one is 8 by 2
    // and sits in the first block of its slot.
    static constexpr uint32_t CLUT_BLOCKS = 4;
    static constexpr uint32_t CLUTS_PER_PAGE = BLOCKS_PER_PAGE / CLUT_BLOCKS;

    MemoryManager() = default;
    ~MemoryManager();

    MemoryManager(const MemoryManager &) = delete;
    MemoryManager &operator=(const MemoryManager &) = delete;

    // A surface of that size and storage mode (a colour or a Z mode, not a CLUT index mode), in
    // the highest pages that are free. Empty if there is no run of pages for it.
    SurfacePtr allocateSurface(
        Extent extent,
        uint32_t psm);

    // A run of pages for a texture's texels, the lowest that is free, and a CLUT slot with it if
    // asked for. Empty if there is no room for either.
    TextureMemory allocateTexture(
        uint32_t pages,
        bool clut);

    // Makes everything handed back since the last call free. Only when the GS has finished all
    // that was sent to it: the Presenter calls it once a frame has raised FINISH.
    void collect();

    // Pages by what has them. A page that was handed back counts as pending until collect().
    uint32_t surfacePages() const { return m_surfacePages; }
    uint32_t texturePages() const { return m_texturePages; }
    uint32_t clutPages() const;
    uint32_t pendingPages() const;
    uint32_t freePages() const;

    // The longest run of free pages: the largest texture or surface there is room for now.
    uint32_t largestFreeRun() const;

    // The lowest page a surface has, 512 with none: the textures have the pages below it, and
    // any free ones above.
    uint32_t surfaceFloor() const;

    uint32_t surfaces() const { return m_liveSurfaces; }
    uint32_t textures() const { return m_liveTextures; }

    void print(const char *prefix) const;

private:
    friend struct SurfaceDeleter;
    friend class TextureMemory;

    struct ClutPage final
    {
        bool active = false;
        uint32_t page = 0;
        uint8_t used = 0;    // one bit a slot
        uint8_t pending = 0; // slots handed back and not collected
    };

    static constexpr uint32_t NONE = ~0u;

    bool used(uint32_t page) const { return m_used[page / 64] >> (page % 64) & 1; }
    void mark(
        uint64_t *map,
        uint32_t page,
        uint32_t pages,
        bool value);
    uint32_t lowestRun(uint32_t pages) const;
    uint32_t highestRun(uint32_t pages) const;
    uint32_t allocateClut();

    void release(Surface *surface);
    void release(const TextureMemory &texture);

    uint64_t m_used[GS_PAGES / 64]{};    // allocated, or handed back and not collected
    uint64_t m_pending[GS_PAGES / 64]{}; // handed back and not collected
    Surface m_surfaces[MAX_SURFACES];
    bool m_surfaceLive[MAX_SURFACES]{};
    ClutPage m_clutPages[MAX_CLUT_PAGES];
    uint32_t m_surfacePages = 0;
    uint32_t m_texturePages = 0;
    uint32_t m_liveSurfaces = 0;
    uint32_t m_liveTextures = 0;
};

} // namespace eg::graphics
