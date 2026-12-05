#include "SpriteAtlas.h"
#include "TextureUpload.h"

#include <algorithm>
#include <cstring>
#include <limits>

namespace
{
constexpr int ShelfHeightSlack = 16;

// 將來源影像複製至含 1 像素外推邊界（含四角）的目標矩形，使濾波取樣與獨立紋理 CLAMP_TO_EDGE 一致。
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
    // 優先選擇高度最接近的現有層架，減少浪費的垂直空間。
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
        shelves.push_back({nextShelfY, allocH, allocW, 0, {}});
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

SpriteAtlas::Page* SpriteAtlas::createPage(SDL_Renderer* renderer, std::vector<Page>& pages, bool indexedMask)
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
            || !SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_PIXELART))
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
            || !SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_PIXELART))
        {
            SDL_DestroyTexture(texture);
            return nullptr;
        }
    }

    pages.push_back(Page{texture, size, size, indexedMask ? 1 : 4, 0, {}, {}, false});
    return &pages.back();
}

SpriteAtlas::Slot SpriteAtlas::allocateSlot(SDL_Renderer* renderer, std::vector<Page>& pages,
    bool indexedMask, int w, int h)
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
        int shelfIndex = -1;
        SDL_Rect cell{};
        if (tryPlaceInPage(it->width, it->height, it->nextShelfY, it->shelves, allocW, allocH, shelfIndex, cell))
        {
            return {&*it, shelfIndex, cell, {cell.x + Padding, cell.y + Padding, w, h}};
        }
    }
    if (auto* page = createPage(renderer, pages, indexedMask))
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

bool SpriteAtlas::uploadOrQueue(Page& page, int shelfIndex, const SDL_Rect& cell,
    const Uint8* srcPixels, int srcPitch, int srcW, int srcH, int bpp)
{
    const int dstPitch = cell.w * bpp;
    const auto totalBytes = static_cast<std::size_t>(dstPitch) * cell.h;
    if (batch_depth_ > 0)
    {
        const std::size_t offset = page.batchBytes.size();
        page.batchBytes.resize(offset + totalBytes);
        copyExtrudedPixels(page.batchBytes.data() + offset, dstPitch, srcPixels, srcPitch, srcW, srcH, bpp);
        page.shelves[shelfIndex].pending.push_back({cell.x, cell.y, cell.w, cell.h, offset});
        page.dirty = true;
        return true;
    }

    scratch_upload_.resize(totalBytes);
    copyExtrudedPixels(scratch_upload_.data(), dstPitch, srcPixels, srcPitch, srcW, srcH, bpp);
    const bool ok = SDL_UpdateTexture(page.texture, &cell, scratch_upload_.data(), dstPitch);
    page.shelves[shelfIndex].dirtyStartX = page.shelves[shelfIndex].cursorX;
    return ok;
}

void SpriteAtlas::flushPage(Page& page)
{
    if (!page.dirty) return;
    const int bpp = page.bytesPerPixel;

    // 將多層從 x=0 起算的新增層架合併成單一連續區域一次上傳，減少 D3D 暫存紋理建立次數。
    std::size_t i = 0;
    while (i < page.shelves.size())
    {
        if (page.shelves[i].pending.empty())
        {
            ++i;
            continue;
        }
        if (page.shelves[i].dirtyStartX == 0)
        {
            std::size_t j = i;
            int maxX = 0;
            const int bandTop = page.shelves[i].y;
            int bandBottom = bandTop;
            while (j < page.shelves.size() && !page.shelves[j].pending.empty() && page.shelves[j].dirtyStartX == 0)
            {
                maxX = std::max(maxX, page.shelves[j].cursorX);
                bandBottom = page.shelves[j].y + page.shelves[j].height;
                ++j;
            }
            const int bandH = bandBottom - bandTop;
            const int pitch = maxX * bpp;
            scratch_upload_.assign(static_cast<std::size_t>(pitch) * bandH, 0);
            for (std::size_t k = i; k < j; ++k)
            {
                auto& shelf = page.shelves[k];
                for (const auto& w : shelf.pending)
                {
                    const int srcPitch = w.w * bpp;
                    const Uint8* src = page.batchBytes.data() + w.byteOffset;
                    for (int row = 0; row < w.h; ++row)
                    {
                        std::memcpy(
                            scratch_upload_.data() + static_cast<std::size_t>(w.y - bandTop + row) * pitch
                                + static_cast<std::size_t>(w.x) * bpp,
                            src + static_cast<std::size_t>(row) * srcPitch,
                            srcPitch);
                    }
                }
                shelf.pending.clear();
                shelf.dirtyStartX = shelf.cursorX;
            }
            const SDL_Rect rect{0, bandTop, maxX, bandH};
            SDL_UpdateTexture(page.texture, &rect, scratch_upload_.data(), pitch);
            i = j;
        }
        else
        {
            auto& shelf = page.shelves[i];
            const int spanX = shelf.dirtyStartX;
            const int spanW = shelf.cursorX - spanX;
            const int spanH = shelf.height;
            const int pitch = spanW * bpp;
            scratch_upload_.assign(static_cast<std::size_t>(pitch) * spanH, 0);
            for (const auto& w : shelf.pending)
            {
                const int srcPitch = w.w * bpp;
                const Uint8* src = page.batchBytes.data() + w.byteOffset;
                for (int row = 0; row < w.h; ++row)
                {
                    std::memcpy(
                        scratch_upload_.data() + static_cast<std::size_t>(w.y - shelf.y + row) * pitch
                            + static_cast<std::size_t>(w.x - spanX) * bpp,
                        src + static_cast<std::size_t>(row) * srcPitch,
                        srcPitch);
                }
            }
            const SDL_Rect rect{spanX, shelf.y, spanW, spanH};
            SDL_UpdateTexture(page.texture, &rect, scratch_upload_.data(), pitch);
            shelf.pending.clear();
            shelf.dirtyStartX = shelf.cursorX;
            ++i;
        }
    }
    page.batchBytes.clear();
    page.batchBytes.shrink_to_fit();
    page.dirty = false;
}

void SpriteAtlas::beginBatch()
{
    ++batch_depth_;
}

void SpriteAtlas::endBatch()
{
    if (batch_depth_ <= 0) return;
    --batch_depth_;
    if (batch_depth_ == 0) flush();
}

void SpriteAtlas::flush()
{
    for (auto& page : color_pages_) flushPage(page);
    for (auto& page : mask_pages_) flushPage(page);
}

SpriteAtlasRegion SpriteAtlas::packRgba(SDL_Renderer* renderer, const SDL_Surface& rgbaSurface)
{
    if (!renderer || rgbaSurface.format != SDL_PIXELFORMAT_RGBA32 || SDL_MUSTLOCK(&rgbaSurface)) return {};
    if (!canPack(rgbaSurface.w, rgbaSurface.h)) return {};

    const auto slot = allocateSlot(renderer, color_pages_, false, rgbaSurface.w, rgbaSurface.h);
    if (!slot.page) return {};
    if (!uploadOrQueue(*slot.page, slot.shelfIndex, slot.cell,
            static_cast<const Uint8*>(rgbaSurface.pixels), rgbaSurface.pitch,
            rgbaSurface.w, rgbaSurface.h, 4))
    {
        return {};
    }
    return {slot.page->texture, slot.rect, true};
}

SpriteAtlasRegion SpriteAtlas::packWhiteMask(SDL_Renderer* renderer, int w, int h,
    const Uint8* alphaData, int alphaPitch)
{
    if (!renderer || !alphaData || !canPack(w, h)) return {};

    if (rendererSupportsNativeIndex8(renderer))
    {
        const auto slot = allocateSlot(renderer, mask_pages_, true, w, h);
        if (slot.page)
        {
            if (uploadOrQueue(*slot.page, slot.shelfIndex, slot.cell, alphaData, alphaPitch, w, h, 1))
                return {slot.page->texture, slot.rect, true};
        }
    }

    // 若後端未宣告原生支援 INDEX8，直接封裝進 RGBA32 圖集頁，避免 SDL 軟體模擬整頁轉換。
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
    if (!uploadOrQueue(*slot.page, slot.shelfIndex, slot.cell, scratch_rgba_.data(), w * 4, w, h, 4))
        return {};
    return {slot.page->texture, slot.rect, true};
}

void SpriteAtlas::clear()
{
    for (auto& page : color_pages_) SDL_DestroyTexture(page.texture);
    color_pages_.clear();
    for (auto& page : mask_pages_) SDL_DestroyTexture(page.texture);
    mask_pages_.clear();
    batch_depth_ = 0;
}
