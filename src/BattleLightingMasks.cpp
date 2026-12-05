#include "BattleLightingMasks.h"

#include "BattleSceneRenderMath.h"
#include "TextureManager.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <functional>
#include <string_view>
#include <utility>

bool BattleLightingMasks::useAtlas(SDL_Renderer* renderer)
{
    const char* name = SDL_GetRendererName(renderer);
    return name && std::string_view(name) == "direct3d12";
}

void BattleLightingMasks::prepare(SDL_Renderer* renderer, std::span<TextureWarpper* const> sprites)
{
    assert(!renderer_ && useAtlas(renderer));
    renderer_ = renderer;
    constexpr int PageSize = 2048;
    const auto props = SDL_GetRendererProperties(renderer);
    pageSize_ = int(SDL_GetNumberProperty(props, SDL_PROP_RENDERER_MAX_TEXTURE_SIZE_NUMBER, PageSize));
    pageSize_ = pageSize_ > 0 ? std::min(pageSize_, PageSize) : PageSize;

    std::array<SDL_Color, 256> colors;
    for (std::size_t i = 0; i < colors.size(); ++i)
        colors[i] = {255, 255, 255, Uint8(i)};
    palette_.reset(SDL_CreatePalette(int(colors.size())));
    if (palette_ && !SDL_SetPaletteColors(palette_.get(), colors.data(), 0, int(colors.size())))
        palette_.reset();

    std::vector<Slot> packed;
    for (auto* sprite : sprites)
    {
        if (!sprite || !sprite->getTexture() || sprite->tex_white) continue;
        if (!palette_ || !sprite->alphaBounds())
        {
            separate_.push_back({sprite});
            continue;
        }
        const auto& bounds = *sprite->alphaBounds();
        if (bounds.w == 0 || bounds.h == 0) continue;
        // 頂點可落在可見範圍外一格，另保留線性濾波所需的透明像素。
        using namespace BattleSceneRenderMath;
        constexpr int margin = std::max(ClassicActorLightCellSize, PaperActorLightCellSize) + 2;
        const int left = std::max(0, bounds.x - margin);
        const int top = std::max(0, bounds.y - margin);
        const int width = std::min(sprite->w, bounds.x + bounds.w + margin) - left;
        const int height = std::min(sprite->h, bounds.y + bounds.h + margin) - top;
        if (width + 2 <= pageSize_ && height + 2 <= pageSize_)
            packed.push_back({sprite, {0, 0, width, height}, {left, top}});
        else
            separate_.push_back({sprite});
    }
    std::ranges::sort(packed, std::ranges::greater{}, [](const Slot& slot) { return slot.rect.h; });
    if (!packed.empty()) pages_.emplace_back();
    int x{}, y{}, shelfHeight{};
    for (auto slot : packed)
    {
        const int width = slot.rect.w + 2, height = slot.rect.h + 2;
        if (x + width > pageSize_)
        {
            x = 0;
            y += shelfHeight;
            shelfHeight = 0;
        }
        if (y + height > pageSize_)
        {
            pages_.emplace_back();
            x = y = shelfHeight = 0;
        }
        auto& page = pages_.back();
        slot.rect.x = x + 1;
        slot.rect.y = y + 1;
        page.slots.push_back(slot);
        shelfHeight = std::max(shelfHeight, height);
        page.height = y + shelfHeight;
        x += width;
        page.width = std::max(page.width, x);
    }
    // 大型戰鬥沿用按需載入，限制本次預載光罩的容量。
    constexpr std::size_t MaxPreloadBytes = 32 * 1024 * 1024;
    std::size_t allocated{};
    const auto overflow = std::ranges::find_if(pages_, [&](const Page& page) {
        const auto bytes = std::size_t(page.width) * page.height;
        if (bytes > MaxPreloadBytes - allocated) return true;
        allocated += bytes;
        return false;
    });
    pages_.erase(overflow, pages_.end());
    std::erase_if(separate_, [&](const SeparateMask& mask) {
        const auto bytes = std::size_t(mask.sprite->w) * mask.sprite->h * sizeof(SDL_Color);
        if (bytes > MaxPreloadBytes - allocated) return true;
        allocated += bytes;
        return false;
    });
    regions_.reserve(packed.size() + separate_.size());
    total_ = separate_.size();
    for (const auto& page : pages_) total_ += page.slots.size() + 1;
}

void BattleLightingMasks::uploadPage(Page& page)
{
    // 索引即 alpha，共用白色調色盤。每頁只上傳一次，戰鬥中只讀取。
    if (std::ranges::none_of(page.slots, &Slot::ready)) return;
    page.texture.reset(SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_INDEX8, SDL_TEXTUREACCESS_STATIC, page.width, page.height));
    if (!page.texture || !SDL_SetTexturePalette(page.texture.get(), palette_.get())
        || !SDL_SetTextureScaleMode(page.texture.get(), SDL_SCALEMODE_LINEAR)
        || !SDL_SetTextureBlendMode(page.texture.get(), SDL_BLENDMODE_BLEND)
        || !SDL_UpdateTexture(page.texture.get(), nullptr, pagePixels_.data(), page.width))
    {
        // 貼圖建立或上傳失敗時，保留相同的獨立光罩繪製路徑。
        page.texture.reset();
        return;
    }
    for (const auto& slot : page.slots)
        if (slot.ready)
            regions_.emplace(slot.sprite, Region{page.texture.get(),
                {slot.rect.x - slot.sourceOrigin.x, slot.rect.y - slot.sourceOrigin.y}});
}

void BattleLightingMasks::uploadNext()
{
    assert(completed_ < total());
    if (nextPage_ < pages_.size())
    {
        auto& page = pages_[nextPage_];
        if (nextSlot_ == 0) pagePixels_.assign(std::size_t(page.width) * page.height, 0);
        if (nextSlot_ < page.slots.size())
        {
            auto& slot = page.slots[nextSlot_++];
            slot.ready = slot.sprite->writeLightingAlpha(pagePixels_, page.width, slot.rect, slot.sourceOrigin);
        }
        else
        {
            uploadPage(page);
            nextSlot_ = 0;
            if (++nextPage_ == pages_.size()) std::vector<Uint8>().swap(pagePixels_);
        }
    }
    else
    {
        auto& mask = separate_[nextSeparate_++];
        mask.sprite->createWhiteTexture();
        mask.texture.reset(std::exchange(mask.sprite->tex_white, nullptr));
        if (mask.texture) regions_.emplace(mask.sprite, Region{mask.texture.get(), {0, 0}});
    }
    ++completed_;
}

const BattleLightingMasks::Region* BattleLightingMasks::find(const TextureWarpper& sprite) const
{
    const auto found = regions_.find(&sprite);
    return found == regions_.end() ? nullptr : &found->second;
}
