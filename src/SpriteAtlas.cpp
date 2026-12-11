#include "SpriteAtlas.h"
#include "TextureUpload.h"

#include <algorithm>
#include <cassert>
#include <cstring>
#include <limits>
#include <optional>
#include <string_view>

namespace
{
constexpr int ShelfHeightSlack = 16;

// Copy source pixels with a 1 px extruded border (including corners) so filtered sampling matches CLAMP_TO_EDGE.
void copyExtrudedPixels(Uint8* dst, int dstPitch, const Uint8* src, int srcPitch, int w, int h, int bpp)
{
    const auto rowBytes = static_cast<std::size_t>(w) * bpp;
    auto writeExtrudedRow = [&](Uint8* outRow, const Uint8* inRow) {
        std::memcpy(outRow, inRow, bpp);
        std::memcpy(outRow + bpp, inRow, rowBytes);
        std::memcpy(outRow + bpp + rowBytes, inRow + rowBytes - bpp, bpp);
    };
    writeExtrudedRow(dst, src);
    for (int y = 0; y < h; ++y)
    {
        writeExtrudedRow(dst + static_cast<std::size_t>(y + 1) * dstPitch,
            src + static_cast<std::size_t>(y) * srcPitch);
    }
    writeExtrudedRow(dst + static_cast<std::size_t>(h + 1) * dstPitch,
        src + static_cast<std::size_t>(h - 1) * srcPitch);
}

bool tryPlaceInPage(int pageW, int pageH, int& nextShelfY, auto& shelves, int allocW, int allocH,
    int& outShelfIndex, SDL_Rect& outCell)
{
    // Prefer the existing shelf with the closest height to minimize vertical waste.
    int bestIndex = -1;
    int bestWaste = std::numeric_limits<int>::max();
    for (int i = 0; i < static_cast<int>(shelves.size()); ++i)
    {
        const auto& shelf = shelves[i];
        if (shelf.height >= allocH && shelf.height - allocH <= ShelfHeightSlack && shelf.cursorX + allocW <= pageW)
        {
            const int waste = shelf.height - allocH;
            if (waste < bestWaste)
            {
                bestWaste = waste;
                bestIndex = i;
                if (waste == 0) break;
            }
        }
    }
    if (bestIndex >= 0)
    {
        auto& shelf = shelves[bestIndex];
        outShelfIndex = bestIndex;
        outCell = {shelf.cursorX, shelf.y, allocW, allocH};
        shelf.cursorX += allocW;
        return true;
    }
    if (nextShelfY + allocH <= pageH && allocW <= pageW)
    {
        outShelfIndex = static_cast<int>(shelves.size());
        shelves.push_back({nextShelfY, allocH, allocW, 0, {}, {}});
        outCell = {0, nextShelfY, allocW, allocH};
        nextShelfY += allocH;
        return true;
    }
    return false;
}
}

SpriteAtlas::SpriteAtlas(int pageSize, int maxSpriteSize)
    : preferred_page_size_(pageSize), max_sprite_size_(maxSpriteSize)
{
}

SpriteAtlas::~SpriteAtlas()
{
    clear();
}

bool SpriteAtlas::canPack(int w, int h) const
{
    return w > 0 && h > 0 && w <= max_sprite_size_ && h <= max_sprite_size_
        && w + Padding * 2 <= preferred_page_size_ && h + Padding * 2 <= preferred_page_size_;
}

int SpriteAtlas::effectivePageSize(SDL_Renderer* renderer) const
{
    int limit = preferred_page_size_;
    if (auto props = SDL_GetRendererProperties(renderer))
    {
        const int maxSize = static_cast<int>(SDL_GetNumberProperty(props, SDL_PROP_RENDERER_MAX_TEXTURE_SIZE_NUMBER, 0));
        if (maxSize > 0) limit = std::min(limit, maxSize);
    }
    return limit;
}

SpriteAtlas::Page* SpriteAtlas::createPage(SDL_Renderer* renderer, std::vector<Page>& pages, bool indexedMask, SDL_ScaleMode scaleMode)
{
    const int size = effectivePageSize(renderer);
    if (size <= 0) return nullptr;

    SDL_Texture* texture{};
    if (indexedMask)
    {
        auto* palette = whiteAlphaPalette();
        if (!palette) return nullptr;
        texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_INDEX8, SDL_TEXTUREACCESS_STATIC, size, size);
        if (!texture) return nullptr;
        if (!SDL_SetTexturePalette(texture, palette)
            || !SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND)
            || !SDL_SetTextureScaleMode(texture, scaleMode))
        {
            SDL_DestroyTexture(texture);
            return nullptr;
        }
    }
    else
    {
        texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, size, size);
        if (!texture) return nullptr;
        if (!SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND)
            || !SDL_SetTextureScaleMode(texture, scaleMode))
        {
            SDL_DestroyTexture(texture);
            return nullptr;
        }
    }

    const char* rendererName = SDL_GetRendererName(renderer);
    const bool tightPackBandUpload = rendererName && std::string_view(rendererName) == "opengles2";
    pages.push_back(Page{texture, size, size, indexedMask ? 1 : 4, 0, {}, -1, 0, 0, {}, {}, {}, tightPackBandUpload, false, scaleMode});
    return &pages.back();
}

SpriteAtlas::Slot SpriteAtlas::allocateSlot(SDL_Renderer* renderer, std::vector<Page>& pages,
    bool indexedMask, int w, int h, SDL_ScaleMode scaleMode)
{
    const int allocW = w + Padding * 2;
    const int allocH = h + Padding * 2;
    const int pageLimit = effectivePageSize(renderer);
    if (pageLimit <= 0 || allocW > pageLimit || allocH > pageLimit)
    {
        return {};
    }
    for (auto it = pages.rbegin(); it != pages.rend(); ++it)
    {
        if (it->uploadedRows || it->scaleMode != scaleMode) continue;
        // Never interleave an unbatched upload into a page with an unflushed band from a paused batch.
        if (batch_depth_ == 0 && it->dirty) continue;
        int shelfIndex = -1;
        SDL_Rect cell{};
        if (tryPlaceInPage(it->width, it->height, it->nextShelfY, it->shelves, allocW, allocH, shelfIndex, cell))
        {
            return {&*it, shelfIndex, cell, {cell.x + Padding, cell.y + Padding, w, h}};
        }
    }
    if (auto* page = createPage(renderer, pages, indexedMask, scaleMode))
    {
        int shelfIndex = -1;
        SDL_Rect cell{};
        if (tryPlaceInPage(page->width, page->height, page->nextShelfY, page->shelves, allocW, allocH, shelfIndex, cell))
        {
            return {page, shelfIndex, cell, {cell.x + Padding, cell.y + Padding, w, h}};
        }
    }
    return {};
}

void SpriteAtlas::recycleBandBuffer(std::vector<Uint8>& buffer)
{
    buffer.clear();
    if (buffer.capacity() <= MaxReusableBandBytes && buffer.capacity() > reusable_band_.capacity())
    {
        reusable_band_.swap(buffer);
    }
    buffer.shrink_to_fit();
}

bool SpriteAtlas::uploadOrQueue(Page& page, int shelfIndex, const SDL_Rect& cell, const SpriteAtlasRegion& region,
    const Uint8* srcPixels, int srcPitch, int srcW, int srcH, int bpp,
    std::function<void(const SpriteAtlasRegion&)> onUploaded,
    std::function<void()> onDiscarded, bool optional)
{
    if (batch_depth_ > 0)
    {
        auto& shelf = page.shelves[shelfIndex];
        if (shelf.dirtyStartX == 0)
        {
            if (page.bandTopY < 0)
            {
                if (page.bandPixels.empty() && page.bandPixels.capacity() < reusable_band_.capacity())
                {
                    page.bandPixels.swap(reusable_band_);
                    page.bandPixels.clear();
                }
                page.bandTopY = shelf.y;
                page.bandBottomY = cell.y + cell.h;
                page.bandMaxX = cell.x + cell.w;
            }
            else
            {
                assert(cell.y >= page.bandTopY);
                page.bandBottomY = std::max(page.bandBottomY, cell.y + cell.h);
                page.bandMaxX = std::max(page.bandMaxX, cell.x + cell.w);
            }
            const int pagePitch = page.width * bpp;
            const auto requiredBytes = static_cast<std::size_t>(page.bandBottomY - page.bandTopY) * pagePitch;
            if (page.bandPixels.size() < requiredBytes)
            {
                page.bandPixels.resize(requiredBytes, 0);
            }
            Uint8* dst = page.bandPixels.data()
                + static_cast<std::size_t>(cell.y - page.bandTopY) * pagePitch
                + static_cast<std::size_t>(cell.x) * bpp;
            copyExtrudedPixels(dst, pagePitch, srcPixels, srcPitch, srcW, srcH, bpp);
            page.bandCommits.push_back({std::move(onUploaded), std::move(onDiscarded), region, optional});
        }
        else
        {
            const int dstPitch = cell.w * bpp;
            const auto totalBytes = static_cast<std::size_t>(dstPitch) * cell.h;
            const std::size_t offset = page.backfillBytes.size();
            page.backfillBytes.resize(offset + totalBytes);
            copyExtrudedPixels(page.backfillBytes.data() + offset, dstPitch, srcPixels, srcPitch, srcW, srcH, bpp);
            shelf.pending.push_back({cell.x, cell.y, cell.w, cell.h, offset});
            shelf.pendingCommits.push_back({std::move(onUploaded), std::move(onDiscarded), region, optional});
        }
        page.dirty = true;
        return true;
    }

    assert(!page.dirty);
    const int dstPitch = cell.w * bpp;
    const auto totalBytes = static_cast<std::size_t>(dstPitch) * cell.h;
    scratch_upload_.resize(totalBytes);
    copyExtrudedPixels(scratch_upload_.data(), dstPitch, srcPixels, srcPitch, srcW, srcH, bpp);
    const bool ok = upload_fn_(page.texture, &cell, scratch_upload_.data(), dstPitch);
    if (!ok)
    {
        // Roll back the shelf reservation so a failed immediate upload cannot leave a shelf
        // with dirtyStartX == 0 above a later batch's bandTopY.
        auto& shelf = page.shelves[shelfIndex];
        assert(shelf.cursorX == cell.x + cell.w);
        shelf.cursorX = cell.x;
        if (shelf.cursorX == 0 && shelfIndex + 1 == static_cast<int>(page.shelves.size()))
        {
            page.nextShelfY = shelf.y;
            page.shelves.pop_back();
        }
        return false;
    }
    page.shelves[shelfIndex].dirtyStartX = page.shelves[shelfIndex].cursorX;
    if (onUploaded) onUploaded(region);
    return true;
}

SpriteAtlas::FlushStatus SpriteAtlas::flushOneStepInPage(Page& page)
{
    if (!page.dirty) return FlushStatus::Idle;
    const int bpp = page.bytesPerPixel;

    constexpr int StripBytes = 256 * 1024;
    const auto finishStrip = [](auto& commits, bool uploaded, int bottom) {
        if (!uploaded)
        {
            if (std::ranges::any_of(commits, [](const PendingCommit& c) { return !c.optional; }))
                return FlushStatus::Failed;
            for (auto& commit : commits)
                if (commit.onDiscarded) commit.onDiscarded();
            commits.clear();
            return FlushStatus::DiscardedOptional;
        }
        std::erase_if(commits, [bottom](auto& commit) {
            const auto& rect = commit.region.rect;
            if (rect.y + rect.h + Padding > bottom) return false;
            if (commit.onUploaded) commit.onUploaded(commit.region);
            return true;
        });
        return FlushStatus::Uploaded;
    };
    if (page.bandTopY >= 0 && page.bandBottomY > page.bandTopY && page.bandMaxX > 0)
    {
        const int top = page.bandTopY + page.uploadedRows;
        const int bandH = std::min(page.bandBottomY - top, std::max(1, StripBytes / (page.bandMaxX * bpp)));
        const SDL_Rect rect{0, top, page.bandMaxX, bandH};
        const int pagePitch = page.width * bpp;
        bool ok = false;
        if (page.tightPackBandUpload && rect.w < page.width)
        {
            // SDL GLES2 allocates a temporary row-repack buffer when rect.w < pitch; repack tightly into reused scratch_upload_.
            const int tightPitch = rect.w * bpp;
            scratch_upload_.resize(static_cast<std::size_t>(tightPitch) * bandH);
            for (int row = 0; row < bandH; ++row)
            {
                std::memcpy(
                    scratch_upload_.data() + static_cast<std::size_t>(row) * tightPitch,
                    page.bandPixels.data() + static_cast<std::size_t>(page.uploadedRows + row) * pagePitch,
                    tightPitch);
            }
            ok = upload_fn_(page.texture, &rect, scratch_upload_.data(), tightPitch);
        }
        else
        {
            ok = upload_fn_(page.texture, &rect, page.bandPixels.data() + static_cast<std::size_t>(page.uploadedRows) * pagePitch, pagePitch);
        }

        const auto status = finishStrip(page.bandCommits, ok, top + bandH);
        if (status == FlushStatus::Failed) return status;
        if (ok && top + bandH < page.bandBottomY)
        {
            page.uploadedRows += bandH;
            return status;
        }
        page.uploadedRows = 0;
        for (auto& shelf : page.shelves)
        {
            if (shelf.dirtyStartX == 0 && shelf.y >= page.bandTopY)
            {
                shelf.dirtyStartX = shelf.cursorX;
            }
        }
        page.bandTopY = -1;
        page.bandBottomY = 0;
        page.bandMaxX = 0;
        recycleBandBuffer(page.bandPixels);
        page.dirty = std::ranges::any_of(page.shelves, [](const Shelf& s) { return !s.pending.empty(); });
        return status;
    }

    for (auto& shelf : page.shelves)
    {
        if (shelf.pending.empty()) continue;
        const int spanX = shelf.dirtyStartX;
        const int spanW = shelf.cursorX - spanX;
        const int pitch = spanW * bpp;
        const int spanH = std::min(shelf.height - page.uploadedRows, std::max(1, StripBytes / pitch));
        scratch_upload_.assign(static_cast<std::size_t>(pitch) * spanH, 0);
        for (const auto& w : shelf.pending)
        {
            const int srcPitch = w.w * bpp;
            const Uint8* src = page.backfillBytes.data() + w.byteOffset;
            for (int row = page.uploadedRows; row < std::min(w.h, page.uploadedRows + spanH); ++row)
            {
                std::memcpy(
                    scratch_upload_.data() + static_cast<std::size_t>(row - page.uploadedRows) * pitch
                        + static_cast<std::size_t>(w.x - spanX) * bpp,
                    src + static_cast<std::size_t>(row) * srcPitch,
                    srcPitch);
            }
        }
        const SDL_Rect rect{spanX, shelf.y + page.uploadedRows, spanW, spanH};
        const bool ok = upload_fn_(page.texture, &rect, scratch_upload_.data(), pitch);
        const auto status = finishStrip(shelf.pendingCommits, ok, rect.y + spanH);
        if (status == FlushStatus::Failed) return status;
        if (ok && rect.y + spanH < shelf.y + shelf.height)
        {
            page.uploadedRows += spanH;
            return status;
        }
        page.uploadedRows = 0;
        shelf.pending.clear();
        shelf.dirtyStartX = shelf.cursorX;
        const bool stillDirty = std::ranges::any_of(page.shelves, [](const Shelf& s) { return !s.pending.empty(); });
        if (!stillDirty)
        {
            page.backfillBytes.clear();
            page.backfillBytes.shrink_to_fit();
            page.dirty = false;
        }
        return status;
    }

    page.dirty = false;
    return FlushStatus::Idle;
}

void SpriteAtlas::beginBatch()
{
    ++batch_depth_;
}

void SpriteAtlas::endBatch()
{
    if (batch_depth_ <= 0) return;
    --batch_depth_;
    if (batch_depth_ == 0) flushAll();
}

void SpriteAtlas::endBatchWithoutFlush()
{
    if (batch_depth_ <= 0) return;
    --batch_depth_;
}

bool SpriteAtlas::hasPendingUploads() const
{
    auto anyDirty = [](const std::vector<Page>& pages) {
        return std::ranges::any_of(pages, [](const Page& p) { return p.dirty; });
    };
    return anyDirty(color_pages_) || anyDirty(mask_pages_);
}

std::size_t SpriteAtlas::pendingUploadBytes() const
{
    std::size_t total = 0;
    auto accumulate = [&](const std::vector<Page>& pages) {
        for (const auto& p : pages)
        {
            if (!p.dirty) continue;
            total += p.bandPixels.size() + p.backfillBytes.size();
        }
    };
    accumulate(color_pages_);
    accumulate(mask_pages_);
    return total;
}

SpriteAtlas::FlushStatus SpriteAtlas::flushOneStep()
{
    for (auto& page : color_pages_)
    {
        if (!page.dirty) continue;
        const auto status = flushOneStepInPage(page);
        if (status != FlushStatus::Idle) return status;
    }
    for (auto& page : mask_pages_)
    {
        if (!page.dirty) continue;
        const auto status = flushOneStepInPage(page);
        if (status != FlushStatus::Idle) return status;
    }
    return FlushStatus::Idle;
}

bool SpriteAtlas::flushPageFor(SDL_Texture* pageTexture)
{
    if (!pageTexture) return true;
    auto flushMatching = [&](std::vector<Page>& pages) -> std::optional<bool> {
        for (auto& page : pages)
        {
            if (page.texture != pageTexture) continue;
            while (page.dirty)
            {
                const auto status = flushOneStepInPage(page);
                if (status == FlushStatus::Failed) return false;
                if (status == FlushStatus::Idle) break;
            }
            return true;
        }
        return std::nullopt;
    };
    if (const auto result = flushMatching(color_pages_)) return *result;
    if (const auto result = flushMatching(mask_pages_)) return *result;
    return true;
}

bool SpriteAtlas::flushAll()
{
    for (;;)
    {
        const auto status = flushOneStep();
        if (status == FlushStatus::Idle) return true;
        if (status == FlushStatus::Failed) return false;
    }
}

void SpriteAtlas::releaseStagingMemory()
{
    std::vector<Uint8>().swap(reusable_band_);
    std::vector<Uint8>().swap(scratch_upload_);
    std::vector<Uint8>().swap(scratch_rgba_);
}

SpriteAtlasRegion SpriteAtlas::packRgba(SDL_Renderer* renderer, const SDL_Surface& rgbaSurface,
    std::function<void(const SpriteAtlasRegion&)> onUploaded,
    std::function<void()> onDiscarded, bool optional, SDL_ScaleMode scaleMode)
{
    if (!renderer || rgbaSurface.format != SDL_PIXELFORMAT_RGBA32 || SDL_MUSTLOCK(&rgbaSurface)) return {};
    if (!canPack(rgbaSurface.w, rgbaSurface.h)) return {};

    const auto slot = allocateSlot(renderer, color_pages_, false, rgbaSurface.w, rgbaSurface.h, scaleMode);
    if (!slot.page) return {};
    const SpriteAtlasRegion region{slot.page->texture, slot.rect, true};
    if (!uploadOrQueue(*slot.page, slot.shelfIndex, slot.cell, region,
            static_cast<const Uint8*>(rgbaSurface.pixels), rgbaSurface.pitch,
            rgbaSurface.w, rgbaSurface.h, 4, std::move(onUploaded), std::move(onDiscarded), optional))
    {
        return {};
    }
    return region;
}

SpriteAtlasRegion SpriteAtlas::packWhiteMask(SDL_Renderer* renderer, int w, int h,
    const Uint8* alphaData, int alphaPitch,
    std::function<void(const SpriteAtlasRegion&)> onUploaded,
    std::function<void()> onDiscarded, bool optional)
{
    if (!renderer || !alphaData || !canPack(w, h)) return {};

    if (rendererSupportsNativeIndex8(renderer))
    {
        const auto slot = allocateSlot(renderer, mask_pages_, true, w, h);
        if (slot.page)
        {
            const SpriteAtlasRegion region{slot.page->texture, slot.rect, true};
            if (uploadOrQueue(*slot.page, slot.shelfIndex, slot.cell, region, alphaData, alphaPitch, w, h, 1,
                    std::move(onUploaded), std::move(onDiscarded), optional))
                return region;
        }
    }

    // Pack directly into RGBA32 pages on backends without native INDEX8 support to avoid SDL software palette conversion.
    scratch_rgba_.resize(static_cast<std::size_t>(w) * h * 4);
    for (int y = 0; y < h; ++y)
    {
        const auto* src = alphaData + static_cast<std::size_t>(y) * alphaPitch;
        auto* dst = scratch_rgba_.data() + static_cast<std::size_t>(y) * w * 4;
        for (int x = 0; x < w; ++x)
        {
            dst[x * 4 + 0] = 255;
            dst[x * 4 + 1] = 255;
            dst[x * 4 + 2] = 255;
            dst[x * 4 + 3] = src[x];
        }
    }
    const auto slot = allocateSlot(renderer, color_pages_, false, w, h);
    if (!slot.page) return {};
    const SpriteAtlasRegion region{slot.page->texture, slot.rect, true};
    if (!uploadOrQueue(*slot.page, slot.shelfIndex, slot.cell, region, scratch_rgba_.data(), w * 4, w, h, 4,
            std::move(onUploaded), std::move(onDiscarded), optional))
        return {};
    return region;
}

void SpriteAtlas::clear()
{
    for (auto& page : color_pages_) SDL_DestroyTexture(page.texture);
    color_pages_.clear();
    for (auto& page : mask_pages_) SDL_DestroyTexture(page.texture);
    mask_pages_.clear();
    releaseStagingMemory();
    batch_depth_ = 0;
}
