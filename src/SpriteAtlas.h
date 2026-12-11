#ifndef KYS_SRC_SPRITE_ATLAS_H
#define KYS_SRC_SPRITE_ATLAS_H

#include <SDL3/SDL.h>

#include <cstddef>
#include <functional>
#include <vector>

struct SpriteAtlasRegion
{
    SDL_Texture* texture{};
    SDL_Rect rect{};
    bool packed{};
};

// Runtime GPU sprite atlas packing small RGBA32 sprites and native INDEX8 white masks into shared pages,
// with 1 px extruded gutters to preserve CLAMP_TO_EDGE filtering and incremental budgeted uploads with retry.
class SpriteAtlas
{
public:
    static constexpr int DefaultPageSize = 2048;
    static constexpr int MaxSpriteSize = 512;
    static constexpr int Padding = 1;
    static constexpr std::size_t MaxReusableBandBytes = 4 * 1024 * 1024;

    using UploadFn = bool(*)(SDL_Texture*, const SDL_Rect*, const void*, int);

    enum class FlushStatus
    {
        Idle,
        Uploaded,
        DiscardedOptional,
        Failed,
    };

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
    SpriteAtlasRegion packRgba(SDL_Renderer* renderer, const SDL_Surface& rgbaSurface,
        std::function<void(const SpriteAtlasRegion&)> onUploaded = {},
        std::function<void()> onDiscarded = {}, bool optional = false,
        SDL_ScaleMode scaleMode = SDL_SCALEMODE_PIXELART);
    SpriteAtlasRegion packWhiteMask(SDL_Renderer* renderer, int w, int h, const Uint8* alphaData, int alphaPitch,
        std::function<void(const SpriteAtlasRegion&)> onUploaded = {},
        std::function<void()> onDiscarded = {}, bool optional = false);

    bool isBatching() const { return batch_depth_ > 0; }
    void beginBatch();
    void endBatch();
    void endBatchWithoutFlush();
    bool hasPendingUploads() const;
    std::size_t pendingUploadBytes() const;
    FlushStatus flushOneStep();
    bool flushPageFor(SDL_Texture* pageTexture);
    bool flushAll();
    void flush() { flushAll(); }
    void releaseStagingMemory();

    void setUploadFnForTesting(UploadFn fn) { upload_fn_ = fn ? fn : SDL_UpdateTexture; }
    std::size_t reusableBandCapacityForTesting() const { return reusable_band_.capacity(); }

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

    struct PendingCommit
    {
        std::function<void(const SpriteAtlasRegion&)> onUploaded;
        std::function<void()> onDiscarded;
        SpriteAtlasRegion region{};
        bool optional{};
    };

    struct Shelf
    {
        int y{};
        int height{};
        int cursorX{};
        int dirtyStartX{};
        std::vector<PendingWrite> pending;
        std::vector<PendingCommit> pendingCommits;
    };

    struct Page
    {
        SDL_Texture* texture{};
        int width{};
        int height{};
        int bytesPerPixel{};
        int nextShelfY{};
        std::vector<Shelf> shelves;
        // New shelves (dirtyStartX == 0) stage directly at full page pitch into bandPixels; commits run after upload succeeds.
        int bandTopY = -1;
        int bandBottomY{};
        int bandMaxX{};
        std::vector<Uint8> bandPixels;
        std::vector<PendingCommit> bandCommits;
        // Staging buffer for backfills into previously flushed shelves (dirtyStartX > 0).
        std::vector<Uint8> backfillBytes;
        bool tightPackBandUpload{};
        bool dirty{};
        SDL_ScaleMode scaleMode{};
        int uploadedRows{};
    };

    struct Slot
    {
        Page* page{};
        int shelfIndex = -1;
        SDL_Rect cell{};
        SDL_Rect rect{};
    };

    int effectivePageSize(SDL_Renderer* renderer) const;
    Slot allocateSlot(SDL_Renderer* renderer, std::vector<Page>& pages, bool indexedMask, int w, int h,
        SDL_ScaleMode scaleMode = SDL_SCALEMODE_PIXELART);
    Page* createPage(SDL_Renderer* renderer, std::vector<Page>& pages, bool indexedMask, SDL_ScaleMode scaleMode);
    bool uploadOrQueue(Page& page, int shelfIndex, const SDL_Rect& cell, const SpriteAtlasRegion& region,
        const Uint8* srcPixels, int srcPitch, int srcW, int srcH, int bpp,
        std::function<void(const SpriteAtlasRegion&)> onUploaded,
        std::function<void()> onDiscarded, bool optional);
    FlushStatus flushOneStepInPage(Page& page);
    void recycleBandBuffer(std::vector<Uint8>& buffer);

    int preferred_page_size_{};
    int max_sprite_size_{};
    int batch_depth_{};
    UploadFn upload_fn_ = SDL_UpdateTexture;
    std::vector<Page> color_pages_;
    std::vector<Page> mask_pages_;
    std::vector<Uint8> reusable_band_;
    std::vector<Uint8> scratch_rgba_;
    std::vector<Uint8> scratch_upload_;
};

#endif // KYS_SRC_SPRITE_ATLAS_H
