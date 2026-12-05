#include "SpriteAtlas.h"
#include "TextureUpload.h"

#include <algorithm>
#include <limits>

namespace
{
constexpr int ShelfHeightSlack = 16;

bool tryPlaceInPage(int pageW, int pageH, int& nextShelfY, auto& shelves, int allocW, int allocH, SDL_Rect& out)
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
        out = {shelf.cursorX, shelf.y, allocW, allocH};
        shelf.cursorX += allocW;
        return true;
    }
    if (nextShelfY + allocH <= pageH && allocW <= pageW)
    {
        shelves.push_back({nextShelfY, allocH, allocW});
        out = {0, nextShelfY, allocW, allocH};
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
        std::vector<Uint8> zeros(static_cast<std::size_t>(size) * size, 0);
        if (!SDL_UpdateTexture(texture, nullptr, zeros.data(), size))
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
        std::vector<Uint8> zeros(static_cast<std::size_t>(size) * size * 4, 0);
        if (!SDL_UpdateTexture(texture, nullptr, zeros.data(), size * 4))
        {
            SDL_DestroyTexture(texture);
            return nullptr;
        }
    }

    pages.push_back(Page{texture, size, size, 0, {}});
    return &pages.back();
}

SpriteAtlas::Slot SpriteAtlas::allocateSlot(SDL_Renderer* renderer, std::vector<Page>& pages,
    bool indexedMask, int w, int h)
{
    const int allocW = w + Padding * 2;
    const int allocH = h + Padding * 2;
    for (auto it = pages.rbegin(); it != pages.rend(); ++it)
    {
        SDL_Rect cell{};
        if (tryPlaceInPage(it->width, it->height, it->nextShelfY, it->shelves, allocW, allocH, cell))
        {
            return {&*it, {cell.x + Padding, cell.y + Padding, w, h}};
        }
    }
    if (auto* page = createPage(renderer, pages, indexedMask))
    {
        SDL_Rect cell{};
        if (tryPlaceInPage(page->width, page->height, page->nextShelfY, page->shelves, allocW, allocH, cell))
        {
            return {page, {cell.x + Padding, cell.y + Padding, w, h}};
        }
    }
    return {};
}

SpriteAtlasRegion SpriteAtlas::packRgba(SDL_Renderer* renderer, const SDL_Surface& rgbaSurface)
{
    if (!renderer || rgbaSurface.format != SDL_PIXELFORMAT_RGBA32 || SDL_MUSTLOCK(&rgbaSurface)) return {};
    if (!canPack(rgbaSurface.w, rgbaSurface.h)) return {};

    const auto slot = allocateSlot(renderer, color_pages_, false, rgbaSurface.w, rgbaSurface.h);
    if (!slot.page) return {};
    if (!SDL_UpdateTexture(slot.page->texture, &slot.rect, rgbaSurface.pixels, rgbaSurface.pitch))
        return {};
    return {slot.page->texture, slot.rect, true};
}

SpriteAtlasRegion SpriteAtlas::packWhiteMask(SDL_Renderer* renderer, int w, int h,
    const Uint8* alphaData, int alphaPitch)
{
    if (!renderer || !alphaData || !canPack(w, h)) return {};

    if (indexed_mask_supported_)
    {
        const auto slot = allocateSlot(renderer, mask_pages_, true, w, h);
        if (slot.page)
        {
            if (SDL_UpdateTexture(slot.page->texture, &slot.rect, alphaData, alphaPitch))
                return {slot.page->texture, slot.rect, true};
        }
        else if (mask_pages_.empty())
        {
            indexed_mask_supported_ = false;
        }
    }

    // 若後端不支援 INDEX8 調色盤紋理，改封裝進 RGBA32 圖集頁。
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
    if (!SDL_UpdateTexture(slot.page->texture, &slot.rect, scratch_rgba_.data(), w * 4))
        return {};
    return {slot.page->texture, slot.rect, true};
}

void SpriteAtlas::clear()
{
    for (auto& page : color_pages_) SDL_DestroyTexture(page.texture);
    color_pages_.clear();
    for (auto& page : mask_pages_) SDL_DestroyTexture(page.texture);
    mask_pages_.clear();
    indexed_mask_supported_ = true;
}
