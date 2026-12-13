#include "TextureManager.h"
#include "BattleSceneRenderMath.h"
#include "BattleWugongVfx.h"
#include "BiomeKit.h"
#include "GameUtil.h"
#include "filefunc.h"
#include "strfunc.h"
#include <filesystem>

#ifdef __EMSCRIPTEN__
EM_JS(int, prepare_texture_fallback, (const char* path, int id, int retry, int looseOnly), {
    return Module.kysLazyAssets.prepareTextureFallback(UTF8ToString(path), id, retry, looseOnly);
});
EM_JS(void, prefetch_texture, (int encounter, const char* path, int id, int looseOnly), {
    Module.kysLazyAssets.prefetchTexture(encounter, UTF8ToString(path), id, looseOnly);
});
EM_JS(void, invalidate_texture_assets, (const char* path, int id, int looseOnly), {
    Module.kysLazyAssets.invalidateTexture(UTF8ToString(path), id, looseOnly);
});
#endif

namespace
{
std::string normalizeGroupFilename(const std::string& filename)
{
    auto normalized = strfunc::toLowerCase(filename);
    strfunc::replaceAllSubStringRef(normalized, "\\", "/");
    return normalized;
}

bool isRootGroupFile(const std::string& filename)
{
    return filename.find('/') == std::string::npos;
}

bool isSupportedTextureFile(const std::string& filename)
{
    const auto ext = filefunc::getFileExt(filename);
    return ext == "png" || ext == "webp";
}

bool hasRootFile(const std::vector<std::string>& files, const std::string& filename)
{
    const auto normalized_target = normalizeGroupFilename(filename);
    for (const auto& file : files)
    {
        const auto normalized = normalizeGroupFilename(file);
        if (isRootGroupFile(normalized) && normalized == normalized_target)
        {
            return true;
        }
    }
    return false;
}

std::vector<bool> textureIndices(const std::vector<std::string>& files)
{
    std::vector<bool> indices;
    for (const auto& file : files)
    {
        const auto normalized = normalizeGroupFilename(file);
        if (!isRootGroupFile(normalized) || !isSupportedTextureFile(normalized))
        {
            continue;
        }

        auto name = filefunc::getFileMainNameWithoutPath(normalized);
        auto numbers = strfunc::findNumbers<int>(name);
        if (!numbers.empty() && numbers.front() >= 0)
        {
            const auto index = static_cast<std::size_t>(numbers.front());
            if (index >= indices.size()) indices.resize(index + 1);
            indices[index] = true;
        }
    }
    return indices;
}

std::string readRootTextFile(const GroupInfo& info, const std::string& filename)
{
    if (info.zip.opened())
    {
        return info.zip.readFile(filename);
    }
    if (info.atlas.opened())
    {
        auto content = info.atlas.readFile(filename);
        if (!content.empty())
        {
            return content;
        }
    }
    return filefunc::readFileToString(info.path + "/" + filename);
}

std::vector<short> readRootIndexKa(const GroupInfo& info)
{
    std::vector<short> offset;
    if (info.zip.opened())
    {
        std::string index_ka = info.zip.readFile("index.ka");
        offset.resize(index_ka.size() / 2);
        memcpy(offset.data(), index_ka.data(), offset.size() * 2);
        return offset;
    }

    if (info.atlas.opened())
    {
        std::string index_ka = info.atlas.readFile("index.ka");
        if (!index_ka.empty())
        {
            offset.resize(index_ka.size() / 2);
            memcpy(offset.data(), index_ka.data(), offset.size() * 2);
            return offset;
        }
    }

    filefunc::readFileToVector((info.path + "/index.ka").c_str(), offset);
    return offset;
}

struct TextOffsetEntry
{
    int index = -1;
    int dx = 0;
    int dy = 0;
};

std::vector<TextOffsetEntry> parseIndexTxt(const std::string& content, int& max_index)
{
    std::vector<TextOffsetEntry> entries;
    max_index = -1;
    for (auto line : strfunc::splitString(content, "\n", false))
    {
        strfunc::replaceAllSubStringRef(line, "\r", "");
        auto numbers = strfunc::findNumbers<int>(line);
        if (numbers.size() < 3)
        {
            continue;
        }

        entries.push_back({numbers[0], numbers[1], numbers[2]});
        max_index = (std::max)(max_index, numbers[0]);
    }
    return entries;
}
}    // namespace

static void flushPendingPages(TextureWarpper& wrapper)
{
    auto& atlas = Engine::getInstance()->spriteAtlas();
    for (int slot = 0; slot < TextureWarpper::SUB_TEXTURE_COUNT; ++slot)
    {
        if (auto* page = wrapper.pendingColorPages[slot])
        {
            atlas.flushPageFor(page);
        }
    }
    if (auto* whitePage = wrapper.pendingWhitePage)
    {
        atlas.flushPageFor(whitePage);
    }
}

void TextureWarpper::setTex(Texture* t)
{
    if (isUploadPending())
    {
        flushPendingPages(*this);
    }
    destory();
    tex[0] = t;
    owns_tex[0] = t != nullptr;
    count = 1;
    loaded = true;
    hasImage = t != nullptr;
    pendingUploads = 0;
    for (auto*& page : pendingColorPages) page = nullptr;
    pendingWhitePage = nullptr;
    Engine::getInstance()->getTextureSize(t, w, h);
    pixelsPerUnit = 1;
    tex_rect[0] = {0, 0, w, h};
}

static bool trimIconGroup(const std::string& path)
{
    return path.ends_with("chess-preparation") || path.ends_with("chess-synergies");
}

static bool allowSpriteAtlasGroup(const std::string& path)
{
    // Biome ground frames use a separate linear-filtered atlas page at upload.
    return !path.ends_with("/cloud")
        && !path.contains("/sky/")
        && !path.contains("/kit-");
}

static bool needsShadowFootprintGroup(const std::string& path)
{
    return path.contains("/fight/")
        || path.contains("\\fight\\")
        || path.contains("/kit-")
        || path.contains("\\kit-")
        || path.ends_with("/smap")
        || path.ends_with("\\smap");
}

struct FrameSourceLookup
{
    std::optional<TextureWarpper::RawSource> source;
    bool foundEmptyEntry = false;
};

static int requiredMultiFrameCount(const GroupInfo& group, int num)
{
    if ((group.path.ends_with("/kit-mountain-sect") || group.path.ends_with("\\kit-mountain-sect"))
        && (num == KysChess::SectKitSprite::kWarBanner || num == KysChess::SectKitSprite::kWarBannerFlip))
    {
        return 6;
    }
    if ((group.path.ends_with("/kit-riverside") || group.path.ends_with("\\kit-riverside"))
        && num >= KysChess::RiversideKitSprite::kWaterMotionBase && num < KysChess::RiversideKitSprite::kWaterMotionEnd)
    {
        return 6;
    }
    return 1;
}

static FrameSourceLookup readFrameSourceWithStatus(GroupInfo& group, const std::string& base, bool fightSprite)
{
    FrameSourceLookup result;
    TextureWarpper::RawSource source;
    source.trimTransparent = trimIconGroup(group.path);
    source.pixelsPerUnit = group.pixelsPerUnit;
    source.fightSprite = fightSprite || source.pixelsPerUnit > 1;
    source.computeShadowFootprint = needsShadowFootprintGroup(group.path);

    auto appendArchive = [&](auto& archive) {
        for (const char* ext : {".webp", ".png"})
        {
            const std::string entryName = base + ext;
            if (!group.archiveEntries.contains(entryName))
            {
                continue;
            }
            auto bytes = archive.readFile(entryName);
            if (!bytes.empty())
            {
                source.candidates.push_back({std::move(bytes), {}});
            }
            else
            {
                result.foundEmptyEntry = true;
            }
        }
    };
    if (group.zip.opened())
    {
        appendArchive(group.zip);
    }
    else
    {
        if (group.atlas.opened()) appendArchive(group.atlas);
        for (const char* ext : {".webp", ".png"})
        {
            std::string filename = group.path + "/" + base + ext;
            if (filefunc::fileExist(filename))
            {
                source.candidates.push_back({{}, std::move(filename)});
            }
        }
    }
    if (!source.candidates.empty())
    {
        result.source = std::move(source);
    }
    return result;
}

static std::optional<TextureWarpper::RawSource> readFrameSource(GroupInfo& group, const std::string& base,
    bool fightSprite)
{
    return readFrameSourceWithStatus(group, base, fightSprite).source;
}

static void uploadWhiteMask(TextureWarpper& wrapper, const DecodedSpriteSurface& decoded, bool allowAtlas, bool optional,
    std::shared_ptr<TextureWarpper> keepAlive = {})
{
    auto* engine = Engine::getInstance();
    auto* renderer = engine->getRenderer();
    auto& atlas = engine->spriteAtlas();
    const auto& rgba = *decoded.rgba;
    bool whitePlaced = false;
    if (allowAtlas && !decoded.whiteAlpha.empty())
    {
        if (atlas.isBatching())
        {
            const auto maskRegion = atlas.packWhiteMask(
                renderer, rgba.w, rgba.h, decoded.whiteAlpha.data(), rgba.w,
                [&wrapper, keepAlive](const SpriteAtlasRegion& committed) {
                    wrapper.tex_white = committed.texture;
                    wrapper.tex_white_rect = committed.rect;
                    wrapper.owns_tex_white = false;
                    wrapper.pendingWhitePage = nullptr;
                    if (wrapper.pendingUploads > 0) --wrapper.pendingUploads;
                    if (wrapper.pendingUploads == 0 && wrapper.tex[0]) wrapper.loaded = true;
                },
                [&wrapper, keepAlive]() {
                    wrapper.pendingWhitePage = nullptr;
                    if (wrapper.pendingUploads > 0) --wrapper.pendingUploads;
                    if (wrapper.pendingUploads == 0) wrapper.loaded = true;
                },
                optional);
            if (maskRegion.packed)
            {
                ++wrapper.pendingUploads;
                wrapper.pendingWhitePage = maskRegion.texture;
                whitePlaced = true;
            }
        }
        else
        {
            const auto maskRegion = atlas.packWhiteMask(renderer, rgba.w, rgba.h,
                decoded.whiteAlpha.data(), rgba.w);
            if (maskRegion.packed)
            {
                wrapper.tex_white = maskRegion.texture;
                wrapper.tex_white_rect = maskRegion.rect;
                wrapper.owns_tex_white = false;
                whitePlaced = true;
            }
        }
    }
    if (!whitePlaced)
    {
        wrapper.tex_white = !decoded.whiteAlpha.empty()
            ? createWhiteMaskTextureFromAlpha(renderer, rgba.w, rgba.h, decoded.whiteAlpha.data(), rgba.w)
            : createWhiteMaskTextureFromSurface(renderer, decoded.rgba.get());
        if (wrapper.tex_white)
        {
            wrapper.tex_white_rect = {0, 0, rgba.w, rgba.h};
            wrapper.owns_tex_white = true;
        }
    }
}

static bool uploadDecodedFrame(TextureWarpper& wrapper, int slot, const DecodedSpriteSurface& decoded,
    bool allowAtlas, bool uploadWhite, bool optional, std::shared_ptr<TextureWarpper> keepAlive = {})
{
    if (!decoded.rgba) return false;
    auto* engine = Engine::getInstance();
    auto* renderer = engine->getRenderer();
    auto& atlas = engine->spriteAtlas();
    const bool batching = atlas.isBatching();
    const auto& rgba = *decoded.rgba;
    const bool biomeKit = wrapper.group_info_->path.contains("/kit-");
    const auto scaleMode = biomeKit || wrapper.pixelsPerUnit > 1 ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_PIXELART;
    // Only the 2x isometric ground footprint is submitted to the ground batcher.
    const bool biomeTile = biomeKit && rgba.w == 144 && rgba.h == 72;
    bool colorPlaced = false;
    if (allowAtlas || biomeTile)
    {
        if (batching)
        {
            const auto region = atlas.packRgba(
                renderer, rgba,
                [&wrapper, slot, keepAlive](const SpriteAtlasRegion& committed) {
                    wrapper.tex[slot] = committed.texture;
                    wrapper.tex_rect[slot] = committed.rect;
                    wrapper.owns_tex[slot] = false;
                    wrapper.pendingColorPages[slot] = nullptr;
                    if (wrapper.pendingUploads > 0) --wrapper.pendingUploads;
                    if (wrapper.pendingUploads == 0 && wrapper.tex[0]) wrapper.loaded = true;
                },
                [&wrapper, slot, keepAlive]() {
                    wrapper.pendingColorPages[slot] = nullptr;
                    if (wrapper.pendingUploads > 0) --wrapper.pendingUploads;
                    if (wrapper.pendingUploads == 0) wrapper.loaded = true;
                },
                optional, scaleMode);
            if (region.packed)
            {
                ++wrapper.pendingUploads;
                wrapper.pendingColorPages[slot] = region.texture;
                colorPlaced = true;
            }
        }
        else
        {
            const auto region = atlas.packRgba(renderer, rgba, {}, {}, false, scaleMode);
            if (region.packed)
            {
                wrapper.tex[slot] = region.texture;
                wrapper.tex_rect[slot] = region.rect;
                wrapper.owns_tex[slot] = false;
                colorPlaced = true;
            }
        }
    }
    if (!colorPlaced)
    {
        wrapper.tex[slot] = createNormalizedTextureFromSurface(renderer, decoded.rgba.get());
        if (!wrapper.tex[slot]) return false;
        Engine::setTextureBlendMode(wrapper.tex[slot]);
        if (scaleMode == SDL_SCALEMODE_LINEAR)
        {
            SDL_SetTextureScaleMode(wrapper.tex[slot], SDL_SCALEMODE_LINEAR);
        }
        wrapper.tex_rect[slot] = {0, 0, rgba.w, rgba.h};
        wrapper.owns_tex[slot] = true;
    }
    if (uploadWhite && !wrapper.tex_white)
    {
        uploadWhiteMask(wrapper, decoded, allowAtlas, optional, keepAlive);
    }
    return true;
}

int TextureWarpper::minimumFrames() const
{
    return requiredMultiFrameCount(*group_info_, num_);
}

std::optional<std::vector<TextureWarpper::RawSource>> TextureWarpper::readAnimationSources(bool whiteMask) const
{
    std::vector<RawSource> frames;
    const bool strict = minimumFrames() > 1;
    const bool fightSprite = group_info_->path.contains("/fight/");
    const auto prefix = std::to_string(num_) + "_";
    for (int i = 0; i < SUB_TEXTURE_COUNT; ++i)
    {
        auto entry = readFrameSourceWithStatus(*group_info_, prefix + std::to_string(i), fightSprite);
        if (entry.source)
        {
            if (i != static_cast<int>(frames.size())) return std::nullopt;
            frames.push_back(std::move(*entry.source));
        }
        else if (!strict) break;
        else if (entry.foundEmptyEntry) return std::nullopt;
    }
    if (static_cast<int>(frames.size()) < minimumFrames()) return std::nullopt;
    frames.front().extractWhiteAlpha = whiteMask && !strict;
    return frames;
}

std::shared_ptr<TextureWarpper> TextureWarpper::stageAnimation() const
{
    auto staged = std::shared_ptr<TextureWarpper>(new TextureWarpper, [](TextureWarpper* sprite) {
        sprite->destory();
        delete sprite;
    });
    staged->group_info_ = group_info_;
    staged->pixelsPerUnit = pixelsPerUnit;
    staged->setFrameAnchor(authoredAnchor_.x, authoredAnchor_.y);
    return staged;
}

void TextureWarpper::recordFrameGeometry(int slot, const DecodedSpriteSurface& decoded)
{
    shadow_footprints_[slot] = decoded.shadowFootprint;
    if (slot != 0) return;
    assert(decoded.rgba->w % pixelsPerUnit == 0 && decoded.rgba->h % pixelsPerUnit == 0);
    w = decoded.rgba->w / pixelsPerUnit;
    h = decoded.rgba->h / pixelsPerUnit;
    dx = authoredAnchor_.x - decoded.cropOrigin.x;
    dy = authoredAnchor_.y - decoded.cropOrigin.y;
    if (group_info_->path.contains("/fight/")) alpha_bounds_ = logicalBounds(decoded.alphaBounds);
}

bool TextureWarpper::stageFrame(const std::shared_ptr<TextureWarpper>& staged, int slot, const DecodedSpriteSurface& decoded, bool optional)
{
    if (!uploadDecodedFrame(*staged, slot, decoded, allowSpriteAtlasGroup(staged->group_info_->path),
        slot == 0 && !decoded.whiteAlpha.empty(), optional, staged)) return false;
    staged->recordFrameGeometry(slot, decoded);
    return true;
}

bool TextureWarpper::publishAnimation(TextureWarpper& staged, int frames, bool whiteMask)
{
    assert(!staged.isUploadPending());
    const auto end = std::find(staged.tex, staged.tex + frames, nullptr);
    const int readyFrames = static_cast<int>(end - staged.tex);
    if (readyFrames < minimumFrames() || (minimumFrames() > 1 && readyFrames != frames)) return false;
    if (readyFrames == 1 && whiteMask && !staged.tex_white) return false;
    frames = readyFrames;
    for (int i = 0; i < frames; ++i)
    {
        tex[i] = staged.tex[i];
        tex_rect[i] = staged.tex_rect[i];
        owns_tex[i] = std::exchange(staged.owns_tex[i], false);
        shadow_footprints_[i] = staged.shadow_footprints_[i];
    }
    alpha_bounds_ = staged.alpha_bounds_;
    tex_white = staged.tex_white;
    tex_white_rect = staged.tex_white_rect;
    owns_tex_white = std::exchange(staged.owns_tex_white, false);
    w = staged.w;
    h = staged.h;
    dx = staged.dx;
    dy = staged.dy;
    count = frames;
    loaded = true;
    return true;
}

std::optional<TextureWarpper::RawSource> TextureWarpper::readPrimarySource(bool whiteMask) const
{
    if (!group_info_) return std::nullopt;
    // Required multi-frame animated props must load through the multi-frame validator, never a single-frame shortcut.
    if (minimumFrames() > 1) return std::nullopt;
    const bool fightSprite = group_info_->path.contains("/fight/");
    auto source = readFrameSource(*group_info_, std::to_string(num_), fightSprite);
    if (source) source->extractWhiteAlpha = whiteMask;
    return source;
}

void TextureWarpper::applyPrimaryDecoded(const DecodedSpriteSurface& decoded, bool optional)
{
    if (!decoded.rgba) return;
    if (loaded || isUploadPending())
    {
        if ((tex[0] || pendingColorPages[0]) && !tex_white && !pendingWhitePage && !decoded.whiteAlpha.empty())
            uploadWhiteMask(*this, decoded, allowSpriteAtlasGroup(group_info_->path), optional);
        return;
    }
    const bool allowAtlas = allowSpriteAtlasGroup(group_info_->path);
    if (!uploadDecodedFrame(*this, 0, decoded, allowAtlas, !decoded.whiteAlpha.empty(), optional))
    {
        loaded = true;
        w = 0;
        h = 0;
        return;
    }
    count = 1;
    recordFrameGeometry(0, decoded);
    if (!isUploadPending()) loaded = true;
}

void TextureWarpper::load(bool optional, bool whiteMask)
{
    if (isUploadPending())
    {
        // Flush only the atlas page(s) holding this sprite's slots instead of draining every dirty page.
        flushPendingPages(*this);
        if (isUploadPending()) return;
    }
    if (!loaded)
    {
        auto base = std::to_string(num_);
        const bool fightSprite = group_info_->path.contains("/fight/");
        const bool allowAtlas = allowSpriteAtlasGroup(group_info_->path);

        auto uploadSlot = [&](const DecodedSpriteSurface& decoded, int slot, bool needsWhite) -> bool {
            if (!uploadDecodedFrame(*this, slot, decoded, allowAtlas, needsWhite, optional))
                return false;
            recordFrameGeometry(slot, decoded);
            return true;
        };

        const int minFrames = requiredMultiFrameCount(*group_info_, num_);
        if (minFrames <= 1)
        {
            if (auto singleSource = readFrameSource(*group_info_, base, fightSprite))
            {
                singleSource->extractWhiteAlpha = whiteMask;
                const auto decoded = decodeRawSource(*singleSource);
                if (decoded.rgba && uploadSlot(decoded, 0, whiteMask || fightSprite))
                {
                    count = 1;
                }
            }
        }
        if (count <= 1 && !tex[0] && !isUploadPending())
        {
            // Enforce all-or-nothing contiguous frame validation only for required multi-frame assets (e.g., war banners);
            // ordinary sprites preserve their valid leading frame prefix on a missing or corrupt later frame.
            const bool strictMultiFrame = (minFrames > 1);
            std::vector<DecodedSpriteSurface> decodedFrames;
            decodedFrames.reserve(TextureWarpper::SUB_TEXTURE_COUNT);
            if (auto sources = readAnimationSources(whiteMask))
            {
                for (const auto& source : *sources)
                {
                    auto decoded = decodeRawSource(source);
                    if (!decoded.rgba)
                    {
                        if (strictMultiFrame) decodedFrames.clear();
                        break;
                    }
                    decodedFrames.push_back(std::move(decoded));
                }
            }
            if (static_cast<int>(decodedFrames.size()) >= minFrames)
            {
                int uploadedCount = 0;
                for (int i = 0; i < static_cast<int>(decodedFrames.size()); ++i)
                {
                    const bool needsWhite = i == 0 && (fightSprite || (whiteMask && decodedFrames.size() == 1));
                    if (!uploadSlot(decodedFrames[static_cast<std::size_t>(i)], i, needsWhite))
                    {
                        break;
                    }
                    ++uploadedCount;
                }
                const bool allUploaded = (uploadedCount == static_cast<int>(decodedFrames.size()));
                if ((!strictMultiFrame && uploadedCount > 0) || (strictMultiFrame && allUploaded))
                {
                    count = uploadedCount;
                }
                else
                {
                    if (isUploadPending()) flushPendingPages(*this);
                    destory();
                }
            }
        }
        if (!tex[0] && !isUploadPending())
        {
            loaded = true;
            w = 0;
            h = 0;
            LOG("Failed to load texture {}/{}: {}\n", group_info_->path, num_, SDL_GetError());
            return;
        }
        if (!isUploadPending()) loaded = true;
    }
}

void TextureWarpper::createWhiteTexture()
{
    if (pendingWhitePage)
    {
        Engine::getInstance()->spriteAtlas().flushPageFor(pendingWhitePage);
    }
    if (tex_white == nullptr && group_info_)
    {
        auto source = readFrameSource(*group_info_, std::to_string(num_), false);
        if (!source && count == 1)
            source = readFrameSource(*group_info_, std::to_string(num_) + "_0", false);
        if (!source) return;
        source->extractWhiteAlpha = true;
        const auto decoded = decodeRawSource(*source);
        if (!decoded.rgba) return;
        uploadWhiteMask(*this, decoded, allowSpriteAtlasGroup(group_info_->path), false);
        if (pendingWhitePage) Engine::getInstance()->spriteAtlas().flushPageFor(pendingWhitePage);
    }
}

void TextureWarpper::destory()
{
    alpha_bounds_.reset();
    for (int i = 0; i < SUB_TEXTURE_COUNT; i++)
    {
        if (tex[i] && owns_tex[i])
        {
            Engine::destroyTexture(tex[i]);
        }
        tex[i] = nullptr;
        tex_rect[i] = {};
        owns_tex[i] = false;
        shadow_footprints_[i] = {};
    }
    if (tex_white && owns_tex_white)
    {
        Engine::destroyTexture(tex_white);
    }
    tex_white = nullptr;
    tex_white_rect = {};
    owns_tex_white = false;
    loaded = false;
    count = 1;
}

std::string TextureGroup::getFileContent(const std::string& filename)
{
    if (!inited_)
    {
        return "";
    }
    if (info_.zip.opened())
    {
        return info_.zip.readFile(filename);
    }
    else if (info_.atlas.opened())
    {
        auto content = info_.atlas.readFile(filename);
        if (!content.empty())
        {
            return content;
        }
    }
    else
    {
        return filefunc::readFileToString(info_.path + "/" + filename);
    }
    return filefunc::readFileToString(info_.path + "/" + filename);
}

static void syncArchiveEntries(GroupInfo& info)
{
    info.archiveEntries.clear();
    std::vector<std::string> archiveFiles;
    if (info.zip.opened())
    {
        archiveFiles = info.zip.getFileNames();
    }
    else if (info.atlas.opened())
    {
        archiveFiles = info.atlas.getFileNames();
    }
    info.archiveEntries.reserve(archiveFiles.size());
    for (const auto& entry : archiveFiles)
    {
        info.archiveEntries.insert(normalizeGroupFilename(entry));
    }
}

void TextureGroup::openZip(const std::string& filename, bool syncEntries)
{
    if (zipChecked_) return;
    const bool hadZip = info_.zip.opened();
    info_.zip.openRead(filename);
    const bool hasZip = info_.zip.opened();
    // Keep the entry cache synchronized with whichever archive is active after the open attempt,
    // including rebuilding from a still-open atlas if a ZIP reopen fails.
    if (syncEntries && (hasZip || hadZip))
    {
        syncArchiveEntries(info_);
    }
    zipChecked_ = true;
}

void TextureGroup::reopenZip(const std::string& filename)
{
    zipChecked_ = false;
    openZip(filename, true);
}

void TextureGroup::populateMetadata(const std::string& path, int load_from_path)
{
    info_.path = path;
    info_.archiveEntries.clear();
    if (!load_from_path)
    {
        openZip(path + ".zip", false);
        if (!info_.zip.opened())
        {
            info_.atlas.openRead(path);
        }
    }

    std::vector<std::string> files;
    if (info_.zip.opened())
    {
        files = info_.zip.getFileNames();
        info_.archiveEntries.reserve(files.size());
        for (const auto& entry : files)
        {
            info_.archiveEntries.insert(normalizeGroupFilename(entry));
        }
    }
    else
    {
        if (info_.atlas.opened())
        {
            files = info_.atlas.getFileNames();
            info_.archiveEntries.reserve(files.size());
            for (const auto& entry : files)
            {
                info_.archiveEntries.insert(normalizeGroupFilename(entry));
            }
        }
        // Root entries already carry their filename and cached type from directory enumeration.
        if (std::filesystem::is_directory(info_.path))
            for (const auto& entry : std::filesystem::directory_iterator(info_.path))
                if (!entry.is_directory()) files.push_back(entry.path().filename().string());
    }
    const bool has_index_txt = hasRootFile(files, "index.txt");
    const bool has_index_ka = hasRootFile(files, "index.ka");
    info_.pixelsPerUnit = info_.path.contains("/fight/") && hasRootFile(files, "sprites@2x") ? 2 : 1;

    const auto indices = textureIndices(files);
    int max_index_num = -1;
    std::vector<TextOffsetEntry> text_offsets;
    std::vector<short> binary_offsets;

    if (has_index_txt)
    {
        text_offsets = parseIndexTxt(readRootTextFile(info_, "index.txt"), max_index_num);
    }
    else if (has_index_ka)
    {
        binary_offsets = readRootIndexKa(info_);
        max_index_num = static_cast<int>(binary_offsets.size() / 2) - 1;
    }

    const std::size_t requiredSize = std::max(indices.size(), static_cast<std::size_t>(max_index_num + 1));
    if (requiredSize > group_.size())
    {
        const std::size_t oldSize = group_.size();
        group_.resize(requiredSize);
        for (std::size_t i = oldSize; i < requiredSize; ++i)
        {
            group_[i] = new TextureWarpper();
            group_[i]->group_info_ = &info_;
            group_[i]->num_ = static_cast<int>(i);
        }
    }
    for (std::size_t i = 0; i < group_.size(); ++i)
    {
        if (group_[i]->tex[0] || group_[i]->isUploadPending())
        {
            continue;
        }
        group_[i]->setFrameAnchor(0, 0);
        group_[i]->pixelsPerUnit = info_.pixelsPerUnit;
        group_[i]->hasImage = i < indices.size() && indices[i];
        group_[i]->loaded = false;
    }

    if (has_index_txt)
    {
        for (const auto& entry : text_offsets)
        {
            if (entry.index < 0 || entry.index >= group_.size())
            {
                continue;
            }
            if (group_[entry.index]->tex[0] || group_[entry.index]->isUploadPending())
            {
                continue;
            }
            group_[entry.index]->setFrameAnchor(entry.dx, entry.dy);
        }
    }
    else
    {
        const int n = (std::min)(static_cast<int>(group_.size()), static_cast<int>(binary_offsets.size() / 2));
        for (int i = 0; i < n; i++)
        {
            if (group_[i]->tex[0] || group_[i]->isUploadPending())
            {
                continue;
            }
            group_[i]->setFrameAnchor(binary_offsets[i * 2], binary_offsets[i * 2 + 1]);
        }
    }
}

void TextureGroup::refresh(int load_from_path)
{
    if (!inited_)
    {
        return;
    }
    zipChecked_ = false;
    needsZipReopen_ = false;
    populateMetadata(info_.path, load_from_path);
}

void TextureGroup::init(const std::string& path, int load_from_path)
{
    // Initialize texture group metadata
    if (!inited_)
    {
        inited_ = 1;
        populateMetadata(path, load_from_path);

        if (info_.zip.opened())
        {
            LOG("Load texture group from file: {}.zip, {} textures\n", info_.path, group_.size());
        }
        else if (info_.atlas.opened())
        {
            LOG("Load texture group from atlas: {}.atlas, {} textures\n", info_.path, group_.size());
        }
        else
        {
            LOG("Load texture group from path: {}, {} textures\n", info_.path, group_.size());
        }
    }
}

TextureManager::TextureManager()
{
    path_ = GameUtil::PATH() + "resource/";
}

TextureManager::~TextureManager()
{
    for (auto& m : map_)
    {
        for (auto& t : m.second.group_)
        {
            delete t;
        }
    }
}

TextureManager::Availability TextureManager::prepareTexture(const std::string& group, int id, bool retry)
{
#ifdef __EMSCRIPTEN__
    const auto found = map_.find(group);
    auto* initialized = found != map_.end() && found->second.inited_ ? &found->second : nullptr;
    if (initialized && (retry || !initialized->needsZipReopen_))
    {
        if (!retry && initialized->info_.zip.opened()) return Availability::Ready;
        const auto* cached = findTexture(group, id);
        if (cached && cached->tex[0]) return Availability::Ready;
    }

    const auto path = path_ + group;
    if (retry)
    {
        // Invalidate previously downloaded bytes so Retry refetches a replaced archive after decode failure.
        invalidate_texture_assets(path.c_str(), id, load_from_path_);
        if (initialized) initialized->needsZipReopen_ = true;
    }
    if ((!initialized || initialized->needsZipReopen_) && !load_from_path_)
    {
        const auto archive = path + ".zip";
        const auto readiness = GameUtil::prepareAssetFile(archive, retry);
        if (readiness == AssetReadiness::Loading) return Availability::Loading;
        if (readiness == AssetReadiness::Failed) return Availability::Failed;
        if (readiness == AssetReadiness::Ready)
        {
            auto& pending = map_[group];
            if (pending.inited_)
            {
                // Reopen only the ZIP first; if libzip rejects the replacement archive, wait for
                // prepare_texture_fallback before refreshing atlas or loose metadata files.
                pending.reopenZip(archive);
                if (pending.info_.zip.opened())
                {
                    pending.refresh(load_from_path_);
                    return Availability::Ready;
                }
            }
            else
            {
                pending.openZip(archive);
                if (pending.info_.zip.opened()) return Availability::Ready;
            }
        }
    }
    const auto fallback = static_cast<Availability>(prepare_texture_fallback(path.c_str(), id, retry, load_from_path_));
    if (fallback == Availability::Ready && initialized && initialized->needsZipReopen_)
    {
        initialized->refresh(load_from_path_);
    }
    return fallback;
#endif
    return Availability::Ready;
}

TextureManager::Availability TextureManager::prepareTexture(const TextureWarpper& texture, bool retry, bool needsSource) const
{
#ifdef __EMSCRIPTEN__
    if ((!texture.tex[0] || needsSource) && !texture.group_info_->zip.opened())
    {
        if (retry)
        {
            invalidate_texture_assets(texture.group_info_->path.c_str(), texture.num_, load_from_path_);
        }
        return static_cast<Availability>(prepare_texture_fallback(texture.group_info_->path.c_str(), texture.num_, retry, load_from_path_));
    }
#endif
    return Availability::Ready;
}

void TextureManager::prefetchTexture(int encounter, const std::string& group, int id) const
{
#ifdef __EMSCRIPTEN__
    prefetch_texture(encounter, (path_ + group).c_str(), id, load_from_path_);
#endif
}

int TextureManager::cyclicFrameIndex(const TextureWarpper& tex, double timeSeconds, int phaseOffset)
{
    const int idx = BattleSceneRenderMath::cyclicPropFrameIndex(tex.count, timeSeconds, phaseOffset);
    return (idx >= 0 && idx < tex.count && tex.tex[idx]) ? idx : 0;
}

void TextureManager::renderTexture(TextureWarpper* tex, int x, int y, const RenderInfo& info, int w, int h)
{
    if (tex == nullptr) { return; }
    auto* engine = Engine::getInstance();
    tex->load();
    if (tex->tex[0] == nullptr) { return; }

    int rw = w;
    int rh = h;
    if (rw < 0)
    {
        rw = int(tex->w * info.zoom_x);
    }
    if (rh < 0)
    {
        rh = int(tex->h * info.zoom_y);
    }

    int i = 0;
    if (tex->count > 1)
    {
        if (info.animationPhase)
        {
            i = cyclicFrameIndex(*tex, static_cast<double>(engine->presentedTicks()) * 0.001, *info.animationPhase);
        }
        else
        {
            const int now = int(engine->presentedTicks() * 60.0 / 1000.0);
            if (now == tex->prev_show)
            {
                i = rand() % tex->count;
            }
            else
            {
                i = now % tex->count;
            }
            tex->prev_show = now;
        }
    }
    if (i < 0 || !tex->tex[i])
    {
        i = 0;
    }

    Color c = info.c;
    c.a = info.alpha;
    Rect src = tex->sourceRect(i);
    Rect dst = { x - tex->dx, y - tex->dy, rw, rh };
    if (info.color_v.empty() && info.brightness_v.empty())
    {
        engine->setColor(tex->tex[i], c);
        engine->renderTexture(tex->tex[i], &src, &dst, info.angle);
    }
    else
    {
        engine->setColor(tex->tex[i], { 255, 255, 255, info.alpha });
        engine->renderTextureLight(tex->tex[i], &src, &dst, info.color_v, info.brightness_v, info.angle);
    }

    if (info.white)
    {
        tex->createWhiteTexture();
        if (tex->tex_white)
        {
            Rect whiteSrc = tex->whiteSourceRect();
            engine->setColor(tex->tex_white, { 255, 255, 255, info.white });
            engine->renderTexture(tex->tex_white, &whiteSrc, &dst, info.angle);
        }
    }
}

void TextureManager::renderTexture(const std::string& path, int num, int x, int y, const RenderInfo& info, int w, int h)
{
    renderTexture(getTexture(path, num), x, y, info, w, h);
}

TextureWarpper* TextureManager::getTexture(const std::string& path, int num)
{
    auto* group = getTextureGroup(path);
    if (num < 0 || num >= group->group_.size())
    {
        return nullptr;
    }
    return group->group_[num];
}

TextureWarpper* TextureManager::findTexture(const std::string& path, int num) const
{
    const auto* group = findTextureGroup(path);
    if (!group || num < 0 || num >= group->group_.size()) return nullptr;
    return group->group_[num];
}

const TextureGroup* TextureManager::findTextureGroup(const std::string& path) const
{
    const auto found = map_.find(path);
    return found != map_.end() && found->second.inited_ ? &found->second : nullptr;
}

int TextureManager::getTextureGroupCount(const std::string& path)
{
    return static_cast<int>(getTextureGroup(path)->group_.size());
}

TextureGroup* TextureManager::getTextureGroup(const std::string& path)
{
    auto& v = getInstance()->map_[path];
    if (!v.inited_)
    {
        v.init(path_ + path, load_from_path_);
    }
    return &v;
}

void TextureManager::refreshGroupForRetry(const std::string& path)
{
    const auto found = map_.find(path);
    if (found == map_.end())
    {
        return;
    }
    found->second.refresh(load_from_path_);
    invalidateBattleVfxGroup(path);
}
