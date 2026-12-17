// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "graphics/memory_manager.h"

#include "core/debug.h"

#include <cstdio>
#include <utility>

namespace eg::graphics {

namespace {

uint32_t countBits(const uint64_t *map)
{
    uint32_t count = 0;
    for (uint32_t word = 0; word < GS_PAGES / 64; ++word)
        count += (uint32_t)__builtin_popcountll(map[word]);
    return count;
}

} // namespace

void SurfaceDeleter::operator()(Surface *surface) const
{
    EG_ASSERT(manager != nullptr);
    manager->release(surface);
}

TextureMemory::TextureMemory(TextureMemory &&other) noexcept
    : m_manager(
          std::exchange(
              other.m_manager,
              nullptr))
    , m_page(other.m_page)
    , m_pages(other.m_pages)
    , m_clut(other.m_clut)
{
}

TextureMemory &TextureMemory::operator=(TextureMemory &&other) noexcept
{
    if (this != &other)
    {
        release();
        m_manager = std::exchange(other.m_manager, nullptr);
        m_page = other.m_page;
        m_pages = other.m_pages;
        m_clut = other.m_clut;
    }
    return *this;
}

TextureMemory::~TextureMemory() { release(); }

void TextureMemory::release()
{
    if (m_manager != nullptr)
        m_manager->release(*this);
    m_manager = nullptr;
}

MemoryManager::~MemoryManager()
{
    // Whatever was made from this memory has to have gone back before it does.
    EG_ASSERT(m_liveSurfaces == 0 && m_liveTextures == 0);
}

void MemoryManager::mark(
    uint64_t *map,
    uint32_t page,
    uint32_t pages,
    bool value)
{
    EG_ASSERT(page + pages <= GS_PAGES);
    for (uint32_t i = page; i < page + pages; ++i)
    {
        const uint64_t bit = (uint64_t)1 << (i % 64);
        if (value)
            map[i / 64] |= bit;
        else
            map[i / 64] &= ~bit;
    }
}

uint32_t MemoryManager::lowestRun(uint32_t pages) const
{
    uint32_t run = 0;
    for (uint32_t page = 0; page < GS_PAGES; ++page)
    {
        run = used(page) ? 0 : run + 1;
        if (run == pages)
            return page + 1 - pages;
    }
    return NONE;
}

uint32_t MemoryManager::highestRun(uint32_t pages) const
{
    uint32_t run = 0;
    for (uint32_t page = GS_PAGES; page-- > 0;)
    {
        run = used(page) ? 0 : run + 1;
        if (run == pages)
            return page;
    }
    return NONE;
}

SurfacePtr MemoryManager::allocateSurface(
    Extent extent,
    uint32_t psm)
{
    // FRAME.FBW has 6 bits and the scissor 11, and a texture is 1024 texels a side at most.
    EG_ASSERT(extent.width >= 1 && extent.width <= 1024 && extent.height >= 1 && extent.height <= 1024);
    EG_ASSERT(gs::isBufferFormat(psm));

    uint32_t slot = 0;
    while (slot < MAX_SURFACES && m_surfaceLive[slot])
        ++slot;
    EG_ASSERT(slot < MAX_SURFACES);

    const uint32_t pages = bufferPages(extent, gs::bufferBits(psm));
    const uint32_t page = highestRun(pages);
    if (page == NONE)
        return SurfacePtr(nullptr, SurfaceDeleter{this});
    mark(m_used, page, pages, true);

    Surface &surface = m_surfaces[slot];
    surface.m_extent = extent;
    surface.m_page = page;
    surface.m_pages = pages;
    surface.m_width64 = (extent.width + 63) / 64;
    surface.m_psm = psm;
    m_surfaceLive[slot] = true;
    m_surfacePages += pages;
    ++m_liveSurfaces;
    return SurfacePtr(&surface, SurfaceDeleter{this});
}

void MemoryManager::release(Surface *surface)
{
    const uint32_t slot = (uint32_t)(surface - m_surfaces);
    EG_ASSERT(slot < MAX_SURFACES && m_surfaceLive[slot]);
    mark(m_pending, surface->m_page, surface->m_pages, true);
    m_surfaceLive[slot] = false;
    m_surfacePages -= surface->m_pages;
    --m_liveSurfaces;
}

uint32_t MemoryManager::allocateClut()
{
    // A slot in a page that has one to spare, or else in a new page: the highest free one, out of
    // the way of the textures.
    ClutPage *spare = nullptr;
    for (ClutPage &entry : m_clutPages)
    {
        if (entry.active && entry.used != 0xFF)
        {
            spare = &entry;
            break;
        }
    }
    if (spare == nullptr)
    {
        for (ClutPage &entry : m_clutPages)
        {
            if (!entry.active)
            {
                spare = &entry;
                break;
            }
        }
        if (spare == nullptr)
            return NONE;
        const uint32_t page = highestRun(1);
        if (page == NONE)
            return NONE;
        mark(m_used, page, 1, true);
        *spare = ClutPage{true, page, 0, 0};
    }

    uint32_t slot = 0;
    while (spare->used >> slot & 1)
        ++slot;
    spare->used |= (uint8_t)(1u << slot);
    return spare->page * BLOCKS_PER_PAGE + slot * CLUT_BLOCKS;
}

TextureMemory MemoryManager::allocateTexture(
    uint32_t pages,
    bool clut)
{
    EG_ASSERT(pages >= 1 && pages <= GS_PAGES);
    TextureMemory memory;
    const uint32_t page = lowestRun(pages);
    if (page == NONE)
        return memory;
    mark(m_used, page, pages, true);

    uint32_t block = TextureMemory::NO_CLUT;
    if (clut)
    {
        block = allocateClut();
        if (block == NONE)
        {
            // Nothing has been sent to these pages: they are free again at once.
            mark(m_used, page, pages, false);
            return memory;
        }
    }

    memory.m_manager = this;
    memory.m_page = page;
    memory.m_pages = pages;
    memory.m_clut = block;
    m_texturePages += pages;
    ++m_liveTextures;
    return memory;
}

void MemoryManager::release(const TextureMemory &texture)
{
    EG_ASSERT(texture.m_manager == this && m_liveTextures > 0);
    mark(m_pending, texture.m_page, texture.m_pages, true);
    m_texturePages -= texture.m_pages;
    --m_liveTextures;

    if (texture.hasClut())
    {
        const uint32_t page = texture.m_clut / BLOCKS_PER_PAGE;
        const uint32_t slot = texture.m_clut % BLOCKS_PER_PAGE / CLUT_BLOCKS;
        for (ClutPage &entry : m_clutPages)
        {
            if (entry.active && entry.page == page)
            {
                EG_ASSERT(entry.used >> slot & 1);
                entry.pending |= (uint8_t)(1u << slot);
                return;
            }
        }
        EG_ASSERT(!"the CLUT is in no page of this manager's");
    }
}

void MemoryManager::collect()
{
    for (uint32_t word = 0; word < GS_PAGES / 64; ++word)
    {
        m_used[word] &= ~m_pending[word];
        m_pending[word] = 0;
    }
    // A CLUT page with no CLUT left in it is an ordinary free page again.
    for (ClutPage &entry : m_clutPages)
    {
        if (!entry.active)
            continue;
        entry.used &= (uint8_t)~entry.pending;
        entry.pending = 0;
        if (entry.used == 0)
        {
            mark(m_used, entry.page, 1, false);
            entry.active = false;
        }
    }
}

uint32_t MemoryManager::clutPages() const
{
    uint32_t count = 0;
    for (const ClutPage &entry : m_clutPages)
        count += entry.active ? 1 : 0;
    return count;
}

uint32_t MemoryManager::pendingPages() const { return countBits(m_pending); }

uint32_t MemoryManager::freePages() const { return GS_PAGES - countBits(m_used); }

uint32_t MemoryManager::largestFreeRun() const
{
    uint32_t longest = 0;
    uint32_t run = 0;
    for (uint32_t page = 0; page < GS_PAGES; ++page)
    {
        run = used(page) ? 0 : run + 1;
        if (run > longest)
            longest = run;
    }
    return longest;
}

uint32_t MemoryManager::surfaceFloor() const
{
    uint32_t floor = GS_PAGES;
    for (uint32_t slot = 0; slot < MAX_SURFACES; ++slot)
    {
        if (m_surfaceLive[slot] && m_surfaces[slot].m_page < floor)
            floor = m_surfaces[slot].m_page;
    }
    return floor;
}

void MemoryManager::print(const char *prefix) const
{
    std::printf(
        "%s: GS memory: %u pages in %u surfaces, %u in %u textures, %u of CLUTs, %u handed back, %u free (longest "
        "run %u)\n",
        prefix, (unsigned)m_surfacePages, (unsigned)m_liveSurfaces, (unsigned)m_texturePages, (unsigned)m_liveTextures,
        (unsigned)clutPages(), (unsigned)pendingPages(), (unsigned)freePages(), (unsigned)largestFreeRun());
}

} // namespace eg::graphics
