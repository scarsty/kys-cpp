#include "TextureManager.h"
#include "GameUtil.h"
#include "filefunc.h"
#include "strfunc.h"

#ifdef __EMSCRIPTEN__
EM_JS(int, prepare_texture_fallback, (const char* path, int id, int retry, int looseOnly, int loadAll), {
    return Module.kysLazyAssets.prepareTextureFallback(UTF8ToString(path), id, retry, looseOnly, loadAll);
});
EM_JS(void, prefetch_texture, (int encounter, const char* path, int id, int looseOnly), {
    Module.kysLazyAssets.prefetchTexture(encounter, UTF8ToString(path), id, looseOnly);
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

std::vector<std::string> collectGroupFiles(const GroupInfo& info)
{
    if (info.zip.opened())
    {
        return info.zip.getFileNames();
    }

    std::vector<std::string> files;
    if (info.atlas.opened())
    {
        files = info.atlas.getFileNames();
    }

    auto disk_files = filefunc::getFilesInPath(info.path);
    files.insert(files.end(), disk_files.begin(), disk_files.end());
    return files;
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

void TextureWarpper::setTex(Texture* t)
{
    destory();
    tex[0] = t;
    owns_tex[0] = t != nullptr;
    count = 1;
    loaded = true;
    hasImage = t != nullptr;
    Engine::getInstance()->getTextureSize(t, w, h);
    tex_rect[0] = {0, 0, w, h};
}

static bool trimIconGroup(const std::string& path)
{
    return path.ends_with("chess-preparation") || path.ends_with("chess-synergies");
}

static bool allowSpriteAtlasGroup(const std::string& path)
{
    // 天空與雲朵維持獨立紋理以保留線性取樣與超大尺寸；其餘小型精靈與特效皆封裝入 GPU 圖集。
    return !path.ends_with("/cloud") && !path.contains("/sky/") && !path.ends_with("/battle-earth");
}

static std::optional<TextureWarpper::RawSource> readFrameSource(GroupInfo& group, const std::string& base,
    bool fightSprite)
{
    TextureWarpper::RawSource source;
    source.trimTransparent = trimIconGroup(group.path);
    source.fightSprite = fightSprite;

    auto appendArchive = [&](auto& archive) {
        for (const char* ext : {".webp", ".png"})
        {
            auto bytes = archive.readFile(base + ext);
            if (!bytes.empty())
                source.candidates.push_back({std::move(bytes), {}});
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
                source.candidates.push_back({{}, std::move(filename)});
        }
    }
    if (source.candidates.empty()) return std::nullopt;
    return source;
}

static bool uploadDecodedFrame(const DecodedSpriteSurface& decoded, bool allowAtlas, bool uploadWhite,
    Texture*& outTex, Rect& outRect, bool& outOwned,
    Texture*& outWhite, Rect& outWhiteRect, bool& outWhiteOwned)
{
    if (!decoded.rgba) return false;
    auto* engine = Engine::getInstance();
    auto* renderer = engine->getRenderer();
    const auto& rgba = *decoded.rgba;
    if (allowAtlas)
    {
        const auto region = engine->spriteAtlas().packRgba(renderer, rgba);
        if (region.packed)
        {
            outTex = region.texture;
            outRect = region.rect;
            outOwned = false;
        }
    }
    if (!outTex)
    {
        outTex = createNormalizedTextureFromSurface(renderer, decoded.rgba.get());
        if (!outTex) return false;
        Engine::setTextureBlendMode(outTex);
        outRect = {0, 0, rgba.w, rgba.h};
        outOwned = true;
    }
    if (uploadWhite && !outWhite)
    {
        if (allowAtlas && !decoded.whiteAlpha.empty())
        {
            const auto maskRegion = engine->spriteAtlas().packWhiteMask(
                renderer, rgba.w, rgba.h, decoded.whiteAlpha.data(), rgba.w);
            if (maskRegion.packed)
            {
                outWhite = maskRegion.texture;
                outWhiteRect = maskRegion.rect;
                outWhiteOwned = false;
            }
        }
        if (!outWhite)
        {
            outWhite = !decoded.whiteAlpha.empty()
                ? createWhiteMaskTextureFromAlpha(renderer, rgba.w, rgba.h, decoded.whiteAlpha.data(), rgba.w)
                : createWhiteMaskTextureFromSurface(renderer, decoded.rgba.get());
            if (outWhite)
            {
                outWhiteRect = {0, 0, rgba.w, rgba.h};
                outWhiteOwned = true;
            }
        }
    }
    return true;
}

std::optional<TextureWarpper::RawSource> TextureWarpper::readPrimarySource() const
{
    if (!group_info_) return std::nullopt;
    const bool fightSprite = group_info_->path.contains("/fight/");
    return readFrameSource(*group_info_, std::to_string(num_), fightSprite);
}

DecodedSpriteSurface TextureWarpper::decodeRawSource(const RawSource& source)
{
    for (const auto& candidate : source.candidates)
    {
        DecodedSpriteSurface decoded = !candidate.bytes.empty()
            ? decodeSpriteFromMemory(candidate.bytes, source.trimTransparent, source.fightSprite, source.fightSprite)
            : decodeSpriteFromFile(candidate.filename, source.trimTransparent, source.fightSprite, source.fightSprite);
        if (decoded.rgba) return decoded;
    }
    return {};
}

void TextureWarpper::applyPrimaryDecoded(const DecodedSpriteSurface& decoded)
{
    if (loaded || !decoded.rgba) return;
    loaded = true;
    const bool fightSprite = group_info_->path.contains("/fight/");
    const bool allowAtlas = allowSpriteAtlasGroup(group_info_->path);
    if (fightSprite) alpha_bounds_ = decoded.alphaBounds;
    if (!uploadDecodedFrame(decoded, allowAtlas, fightSprite,
            tex[0], tex_rect[0], owns_tex[0], tex_white, tex_white_rect, owns_tex_white))
    {
        w = 0;
        h = 0;
        return;
    }
    count = 1;
    w = decoded.rgba->w;
    h = decoded.rgba->h;
}

void TextureWarpper::load()
{
    if (!loaded)
    {
        loaded = true;
        auto base = std::to_string(num_);
        const bool fightSprite = group_info_->path.contains("/fight/");
        const bool allowAtlas = allowSpriteAtlasGroup(group_info_->path);

        auto loadSlot = [&](const std::string& name, int slot, bool captureMeta) -> bool {
            const auto source = readFrameSource(*group_info_, name, captureMeta && fightSprite);
            if (!source) return false;
            const auto decoded = decodeRawSource(*source);
            if (!decoded.rgba) return false;
            if (captureMeta && fightSprite) alpha_bounds_ = decoded.alphaBounds;
            if (!uploadDecodedFrame(decoded, allowAtlas, captureMeta && fightSprite,
                    tex[slot], tex_rect[slot], owns_tex[slot], tex_white, tex_white_rect, owns_tex_white))
                return false;
            if (slot == 0)
            {
                w = decoded.rgba->w;
                h = decoded.rgba->h;
            }
            return true;
        };

        if (loadSlot(base, 0, true))
        {
            count = 1;
        }
        else
        {
            for (int i = 0; i < TextureWarpper::SUB_TEXTURE_COUNT; i++)
            {
                auto sub = base + "_" + std::to_string(i);
                if (!loadSlot(sub, i, i == 0))
                {
                    count = i;
                    break;
                }
            }
        }
        if (!tex[0])
        {
            w = 0;
            h = 0;
            LOG("Failed to load texture {}/{}: {}\n", group_info_->path, num_, SDL_GetError());
            return;
        }
    }
}

void TextureWarpper::createWhiteTexture()
{
    if (tex_white == nullptr && group_info_)
    {
        const auto source = readFrameSource(*group_info_, std::to_string(num_), true);
        if (!source) return;
        const auto decoded = decodeRawSource(*source);
        if (!decoded.rgba) return;
        auto* engine = Engine::getInstance();
        auto* renderer = engine->getRenderer();
        const bool allowAtlas = allowSpriteAtlasGroup(group_info_->path);
        if (allowAtlas && !decoded.whiteAlpha.empty())
        {
            const auto maskRegion = engine->spriteAtlas().packWhiteMask(
                renderer, decoded.rgba->w, decoded.rgba->h, decoded.whiteAlpha.data(), decoded.rgba->w);
            if (maskRegion.packed)
            {
                tex_white = maskRegion.texture;
                tex_white_rect = maskRegion.rect;
                owns_tex_white = false;
                return;
            }
        }
        tex_white = !decoded.whiteAlpha.empty()
            ? createWhiteMaskTextureFromAlpha(renderer, decoded.rgba->w, decoded.rgba->h,
                decoded.whiteAlpha.data(), decoded.rgba->w)
            : createWhiteMaskTextureFromSurface(renderer, decoded.rgba.get());
        if (tex_white)
        {
            tex_white_rect = {0, 0, decoded.rgba->w, decoded.rgba->h};
            owns_tex_white = true;
        }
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

void TextureGroup::openZip(const std::string& filename)
{
    if (zipChecked_) return;
    info_.zip.openRead(filename);
    zipChecked_ = true;
}

void TextureGroup::init(const std::string& path, int load_from_path, int load_all)
{
    //纹理组信息
    if (!inited_)
    {
        inited_ = 1;
        info_.path = path;
        if (!load_from_path)
        {
            openZip(path + ".zip");
            if (!info_.zip.opened())
            {
                info_.atlas.openRead(path);
            }
        }

        const auto files = collectGroupFiles(info_);
        const bool has_index_txt = hasRootFile(files, "index.txt");
        const bool has_index_ka = hasRootFile(files, "index.ka");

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

        group_.resize(std::max(indices.size(), static_cast<std::size_t>(max_index_num + 1)));
        for (int i = 0; i < group_.size(); i++)
        {
            group_[i] = new TextureWarpper();
            group_[i]->dx = 0;
            group_[i]->dy = 0;
            group_[i]->group_info_ = &info_;
            group_[i]->num_ = i;
            group_[i]->hasImage = i < indices.size() && indices[i];
        }

        if (has_index_txt)
        {
            for (const auto& entry : text_offsets)
            {
                if (entry.index < 0 || entry.index >= group_.size())
                {
                    continue;
                }
                group_[entry.index]->dx = entry.dx;
                group_[entry.index]->dy = entry.dy;
            }
        }
        else
        {
            const int n = (std::min)(static_cast<int>(group_.size()), static_cast<int>(binary_offsets.size() / 2));
            for (int i = 0; i < n; i++)
            {
                group_[i]->dx = binary_offsets[i * 2];
                group_[i]->dy = binary_offsets[i * 2 + 1];
            }
        }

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
    if (load_all)
    {
        for (int i = 0; i < group_.size(); i++)
        {
            group_[i]->load();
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
    const auto* initialized = findTextureGroup(group);
    if (initialized)
    {
        if (initialized->info_.zip.opened()) return Availability::Ready;
        const auto* cached = findTexture(group, id);
        if (cached && cached->tex[0]) return Availability::Ready;
    }

    const auto path = path_ + group;
    if (!initialized && !load_from_path_)
    {
        const auto archive = path + ".zip";
        const auto readiness = GameUtil::prepareAssetFile(archive, retry);
        if (readiness == AssetReadiness::Loading) return Availability::Loading;
        if (readiness == AssetReadiness::Failed) return Availability::Failed;
        if (readiness == AssetReadiness::Ready)
        {
            auto& pending = map_[group];
            pending.openZip(archive);
            if (pending.info_.zip.opened()) return Availability::Ready;
        }
    }
    const bool loadAll = load_all_ && !initialized;
    return static_cast<Availability>(prepare_texture_fallback(path.c_str(), id, retry, load_from_path_, loadAll));
#endif
    return Availability::Ready;
}

TextureManager::Availability TextureManager::prepareTexture(const TextureWarpper& texture, bool retry) const
{
#ifdef __EMSCRIPTEN__
    if (!texture.tex[0] && !texture.group_info_->zip.opened())
        return static_cast<Availability>(prepare_texture_fallback(texture.group_info_->path.c_str(), texture.num_, retry, load_from_path_, false));
#endif
    return Availability::Ready;
}

void TextureManager::prefetchTexture(int encounter, const std::string& group, int id) const
{
#ifdef __EMSCRIPTEN__
    prefetch_texture(encounter, (path_ + group).c_str(), id, load_from_path_);
#endif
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
    if (i < 0)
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
    auto p = path_ + path;
    auto& v = getInstance()->map_[path];
    //纹理组信息
    if (getTextureGroupCount(path) == 0)
    {
        return nullptr;
    }
    //纹理信息
    if (num < 0 || num >= v.group_.size())
    {
        return nullptr;
    }
    auto& t = v.group_[num];
    return t;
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
    auto& v = getInstance()->map_[path];
    if (!v.inited_)
    {
        v.init(path_ + "/" + path, load_from_path_, load_all_);
    }
    return v.group_.size();
}

TextureGroup* TextureManager::getTextureGroup(const std::string& path)
{
    auto& v = getInstance()->map_[path];
    if (!v.inited_)
    {
        v.init(path_ + "/" + path, load_from_path_, load_all_);
    }
    return &v;
}
