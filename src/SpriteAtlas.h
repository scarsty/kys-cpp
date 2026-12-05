#pragma once

#include <SDL3/SDL.h>

#include <cstddef>
#include <vector>

struct SpriteAtlasRegion
{
    SDL_Texture* texture{};
    SDL_Rect rect{};
    bool packed{};
};

// 執行期 GPU 精靈圖集：將小型 RGBA32 與 INDEX8 白色光罩封裝進共用頁紋理，
// 降低 Direct3D/WebGL 的紋理建立成本、頁面對齊記憶體浪費與繪製批次斷裂。
class SpriteAtlas
{
public:
    static constexpr int DefaultPageSize = 2048;
    static constexpr int MaxSpriteSize = 512;
    static constexpr int Padding = 1;

    explicit SpriteAtlas(int pageSize = DefaultPageSize, int maxSpriteSize = MaxSpriteSize);
    ~SpriteAtlas();

    SpriteAtlas(const SpriteAtlas&) = delete;
    SpriteAtlas& operator=(const SpriteAtlas&) = delete;

    bool canPack(int w, int h) const;
    SpriteAtlasRegion packRgba(SDL_Renderer* renderer, const SDL_Surface& rgbaSurface);
    SpriteAtlasRegion packWhiteMask(SDL_Renderer* renderer, int w, int h, const Uint8* alphaData, int alphaPitch);

    void clear();
    std::size_t colorPageCount() const { return color_pages_.size(); }
    std::size_t maskPageCount() const { return mask_pages_.size(); }

private:
    struct Shelf
    {
        int y{};
        int height{};
        int cursorX{};
    };

    struct Page
    {
        SDL_Texture* texture{};
        int width{};
        int height{};
        int nextShelfY{};
        std::vector<Shelf> shelves;
    };

    struct Slot
    {
        Page* page{};
        SDL_Rect rect{};
    };

    int effectivePageSize(SDL_Renderer* renderer) const;
    Slot allocateSlot(SDL_Renderer* renderer, std::vector<Page>& pages, bool indexedMask, int w, int h);
    Page* createPage(SDL_Renderer* renderer, std::vector<Page>& pages, bool indexedMask);

    int preferred_page_size_{};
    int max_sprite_size_{};
    bool indexed_mask_supported_ = true;
    std::vector<Page> color_pages_;
    std::vector<Page> mask_pages_;
    std::vector<Uint8> scratch_rgba_;
};
