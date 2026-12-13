#ifndef KYS_SRC_TEXTURE_MANAGER_H
#define KYS_SRC_TEXTURE_MANAGER_H

#include "AtlasManager.h"
#include "Engine.h"
#include "TextureUpload.h"
#ifdef __EMSCRIPTEN__
#include "InMemZipReader.h"
#else
#include "ZipFile.h"
#endif
#include <map>
#include <optional>
#include <unordered_set>
#include <vector>

// Image texture manager indexed by group name and numeric ID.
// A texture entry can hold up to 10 sub-textures, rendered randomly/cyclically for animation effects.
// Per-group image offsets are stored as int16[n][2]; UI element images should keep zero offset to simplify mouse hit-testing.

struct GroupInfo
{
#ifdef __EMSCRIPTEN__
    InMemZipReader zip;
#else
    ZipFile zip;
#endif
    AtlasManager atlas;
    std::string path;
    int pixelsPerUnit = 1;
    // Normalized lowercase filenames from the active zip or atlas, cached once per open/refresh for O(1) lookup.
    std::unordered_set<std::string> archiveEntries;
};

struct RenderInfo
{
    Color c{ 255, 255, 255, 255 };
    uint8_t alpha = 255;
    double zoom_x = 1;
    double zoom_y = 1;
    double angle = 0;
    uint8_t white = 0;
    std::vector<Color> color_v{ };
    std::vector<float> brightness_v{ };
    std::optional<int> animationPhase;
};

struct TextureWarpper
{
    enum
    {
        SUB_TEXTURE_COUNT = 10,
    };

    Texture* tex[SUB_TEXTURE_COUNT] = { nullptr };
    Texture* tex_white = nullptr;
    Rect tex_rect[SUB_TEXTURE_COUNT]{};
    Rect tex_white_rect{};
    bool owns_tex[SUB_TEXTURE_COUNT]{};
    bool owns_tex_white{};
    // Layout and anchors use game units. Atlas rectangles and shadow footprints use texels.
    int w = 0, h = 0, dx = 0, dy = 0;
    int pixelsPerUnit = 1;
    void setFrameAnchor(int x, int y)
    {
        authoredAnchor_ = {x, y};
        dx = x;
        dy = y;
    }
    bool loaded = false;
    bool hasImage{};
    uint8_t pendingUploads{};
    Texture* pendingColorPages[SUB_TEXTURE_COUNT]{};
    Texture* pendingWhitePage{};
    int count = 1;
    int prev_show = -1;
    void setTex(Texture* t);

    bool isUploadPending() const { return pendingUploads > 0; }
    Texture* getTexture(int i = 0) { return tex[i]; }
    Rect sourceRect(int i = 0) const { return tex_rect[i].w > 0 ? tex_rect[i] : Rect{0, 0, w, h}; }
    FPoint sourceOrigin(int i = 0) const { return {static_cast<float>(tex_rect[i].x), static_cast<float>(tex_rect[i].y)}; }
    Rect whiteSourceRect() const { return tex_white_rect.w > 0 ? tex_white_rect : Rect{0, 0, w, h}; }
    FPoint whiteSourceOrigin() const { return {static_cast<float>(tex_white_rect.x), static_cast<float>(tex_white_rect.y)}; }
    Rect logicalBounds(Rect pixels) const
    {
        const int x = pixels.x / pixelsPerUnit;
        const int y = pixels.y / pixelsPerUnit;
        // Round outwards so a partially covered edge still contributes to the silhouette.
        return {x, y, (pixels.x + pixels.w + pixelsPerUnit - 1) / pixelsPerUnit - x,
            (pixels.y + pixels.h + pixelsPerUnit - 1) / pixelsPerUnit - y};
    }
    Rect sourceCrop(Rect logical, int i = 0) const
    {
        const auto src = sourceRect(i);
        return {src.x + logical.x * pixelsPerUnit, src.y + logical.y * pixelsPerUnit,
            logical.w * pixelsPerUnit, logical.h * pixelsPerUnit};
    }

    GroupInfo* group_info_ = nullptr;
    int num_ = -1;

    using RawCandidate = SpriteRawCandidate;
    using RawSource = SpriteRawSource;

    int minimumFrames() const;
    std::optional<std::vector<RawSource>> readAnimationSources(bool whiteMask) const;
    std::shared_ptr<TextureWarpper> stageAnimation() const;
    static bool stageFrame(const std::shared_ptr<TextureWarpper>& staged, int slot, const DecodedSpriteSurface& decoded, bool optional);
    bool publishAnimation(TextureWarpper& staged, int frames, bool whiteMask);

    // Read all ordered frame candidates on the main thread (webp->png, archive/atlas->loose file) for thread-safe decoding.
    std::optional<RawSource> readPrimarySource(bool whiteMask = false) const;
    static DecodedSpriteSurface decodeRawSource(const RawSource& source) { return decodeSpriteCandidates(source); }
    void applyPrimaryDecoded(const DecodedSpriteSurface& decoded, bool optional = false);

    void load(bool optional = false, bool whiteMask = false);
    void createWhiteTexture();
    const std::optional<Rect>& alphaBounds() const { return alpha_bounds_; }
    const SpriteShadowFootprint& shadowFootprint(int i = 0) const
    {
        return shadow_footprints_[i >= 0 && i < SUB_TEXTURE_COUNT ? i : 0];
    }

private:
    SDL_Point authoredAnchor_{};
    void recordFrameGeometry(int slot, const DecodedSpriteSurface& decoded);
    void destory();
    std::optional<Rect> alpha_bounds_;
    SpriteShadowFootprint shadow_footprints_[SUB_TEXTURE_COUNT]{};
};

struct TextureGroup
{
    friend class TextureManager;

public:
    std::vector<TextureWarpper*> group_;
    int inited_ = 0;
    GroupInfo info_;
    //ZipFile zip_;
    //ZipFile* getZip() { return &zip_; }
    //std::string path_;
    //const std::string& getPath() { return path_; }
    std::string getFileContent(const std::string& filename);

    int getTextureCount() const { return static_cast<int>(group_.size()); }

protected:
    void init(const std::string& path, int load_from_path);
    void populateMetadata(const std::string& path, int load_from_path);
    void refresh(int load_from_path);
    //void loadTexture(int num, Texture* t);
    //void loadTextureWhite(int num, Texture* t);

private:
    void openZip(const std::string& filename, bool syncEntries = true);
    void reopenZip(const std::string& filename);
    bool zipChecked_{};
    bool needsZipReopen_{};
};

class TextureManager
{
public:
    using RenderInfo = RenderInfo;
    enum class Availability
    {
        Failed = -1,
        Loading,
        Ready
    };

    // On WebAssembly, ensure lazy archives or loose files are downloaded before initializing a group or decoding.
    Availability prepareTexture(const std::string& group, int id, bool retry = false);
    Availability prepareTexture(const TextureWarpper& texture, bool retry, bool needsSource = false) const;
    void prefetchTexture(int encounter, const std::string& group, int id) const;

    static int cyclicFrameIndex(const TextureWarpper& tex, double timeSeconds, int phaseOffset = 0);

    static TextureManager* getInstance()
    {
        static TextureManager tm;
        return &tm;
    }

    void renderTexture(TextureWarpper* tex, int x, int y, const RenderInfo& info = { }, int w = -1, int h = -1);
    void renderTexture(const std::string& path, int num, int x, int y, const RenderInfo& info = { }, int w = -1, int h = -1);

    TextureWarpper* getTexture(const std::string& path, int num);
    // Cache lookup only; does not initialize groups or load textures.
    TextureWarpper* findTexture(const std::string& path, int num) const;
    const TextureGroup* findTextureGroup(const std::string& path) const;
    int getTextureGroupCount(const std::string& path);
    TextureGroup* getTextureGroup(const std::string& path);
    // Reopen archive handles and rescan metadata for unloaded wrappers on Retry without invalidating live GPU textures.
    void refreshGroupForRetry(const std::string& path);

    void setLoadFromPath(int l) { load_from_path_ = l; }

private:
    TextureManager();
    virtual ~TextureManager();
    std::string path_;
    int load_from_path_ = 0;    // 0: try zip/atlas first, fall back to directory; 1: load directly from directory
    std::map<const std::string, TextureGroup> map_;
};

#endif // KYS_SRC_TEXTURE_MANAGER_H
