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

// 執行期 GPU 精靈圖集：將小型 RGBA32 與原生 INDEX8 白色光罩封裝進共用頁紋理，
// 並外推 1 像素邊緣至邊界溝槽以維持 CLAMP_TO_EDGE 過濾語意；預載期間批次上傳以減少 D3D 暫存配置。
class SpriteAtlas
{
public:
    static constexpr int DefaultPageSize = 2048;
    static constexpr int MaxSpriteSize = 512;
    static constexpr int Padding = 1;

    class ScopedBatch
    {
    public:
        explicit ScopedBatch(SpriteAtlas& atlas) : atlas_(&atlas) { atlas_->beginBatch(); }
        ~ScopedBatch() { if (atlas_) atlas_->endBatch(); }
        ScopedBatch(const ScopedBatch&) = delete;
        ScopedBatch& operator=(const ScopedBatch&) = delete;

    private:
        SpriteAtlas* atlas_{};
    };

    explicit SpriteAtlas(int pageSize = DefaultPageSize, int maxSpriteSize = MaxSpriteSize);
    ~SpriteAtlas();

    SpriteAtlas(const SpriteAtlas&) = delete;
    SpriteAtlas& operator=(const SpriteAtlas&) = delete;

    bool canPack(int w, int h) const;
    SpriteAtlasRegion packRgba(SDL_Renderer* renderer, const SDL_Surface& rgbaSurface);
    SpriteAtlasRegion packWhiteMask(SDL_Renderer* renderer, int w, int h, const Uint8* alphaData, int alphaPitch);

    void beginBatch();
    void endBatch();
    void flush();

    void clear();
    std::size_t colorPageCount() const { return color_pages_.size(); }
    std::size_t maskPageCount() const { return mask_pages_.size(); }

private:
    struct PendingWrite
    {
        int x{};
        int y{};
        int w{};
        int h{};
        std::size_t byteOffset{};
    };

    struct Shelf
    {
        int y{};
        int height{};
        int cursorX{};
        int dirtyStartX{};
        std::vector<PendingWrite> pending;
    };

    struct Page
    {
        SDL_Texture* texture{};
        int width{};
        int height{};
        int bytesPerPixel{};
        int nextShelfY{};
        std::vector<Shelf> shelves;
        // 新層架（dirtyStartX == 0）直接以整頁寬度步距寫入 bandPixels，批次送出時單次拷貝上傳。
        int bandTopY = -1;
        int bandBottomY{};
        int bandMaxX{};
        std::vector<Uint8> bandPixels;
        // 回填既有層架（dirtyStartX > 0）時使用的暫存緩衝區。
        std::vector<Uint8> backfillBytes;
        bool dirty{};
    };

    struct Slot
    {
        Page* page{};
        int shelfIndex = -1;
        SDL_Rect cell{};
        SDL_Rect rect{};
    };

    int effectivePageSize(SDL_Renderer* renderer) const;
    Slot allocateSlot(SDL_Renderer* renderer, std::vector<Page>& pages, bool indexedMask, int w, int h);
    Page* createPage(SDL_Renderer* renderer, std::vector<Page>& pages, bool indexedMask);
    bool uploadOrQueue(Page& page, int shelfIndex, const SDL_Rect& cell, const Uint8* srcPixels, int srcPitch,
        int srcW, int srcH, int bpp);
    void flushPage(Page& page);

    int preferred_page_size_{};
    int max_sprite_size_{};
    int batch_depth_{};
    std::vector<Page> color_pages_;
    std::vector<Page> mask_pages_;
    std::vector<Uint8> scratch_rgba_;
    std::vector<Uint8> scratch_upload_;
};
