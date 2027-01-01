#include "SpriteMetadata.h"
#include "MapEffects.h"
#include "GameUtil.h"
#include <kys/map_effects/sprite.hpp>
#include <glaze/glaze.hpp>
#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <optional>
#include <set>
#include <unordered_map>

namespace SpriteMetadata
{
constexpr int scale = 4;
struct Head
{
    int id = -1;
    std::map<std::string, std::string> portraits;
};
struct FighterAnchor
{
    int id = -1, width = 0, height = 0, scale = 4;
    std::optional<FootContacts> feet;
};
using Accent = kys::map_effects::EffectAccent;
struct EffectFrame { int id = -1; Accent accent; };
struct Clip { int id = -1, count = 0, start = 0; };
struct Effects { std::vector<EffectFrame> sprites; std::vector<Clip> clips; };
template<class T> struct Index { std::vector<T> sprites; };

template<class T> static T read(const std::string& data, const std::string& name)
{
    T result;
    if (data.empty()) { return {}; }
    if (auto error = glz::read<glz::opts{ .error_on_unknown_keys = false }>(result, data))
    {
        LOG("Ignoring invalid Dragon art metadata {}\n", name);
        return {};
    }
    return result;
}

struct Art
{
    std::map<std::string, TextureWarpper> variants;
    std::unordered_map<int, Head> heads;
    std::set<std::string> loaded;
    std::unordered_map<const TextureWarpper*, FighterAnchor> anchors;
    std::unordered_map<std::string, std::vector<Accent>> effects;
    void loadEffects();
};

static Art& art()
{
    static Art data;
    return data;
}

bool enabled()
{
    static const bool active = GameUtil::getInstance()->getInt("game", "dragon_art", 0) != 0
        && GameUtil::getInstance()->getInt("game", "tile_scale", 1) == scale;
    return active;
}

static TextureWarpper* portraitVariant(TextureWarpper* base, const std::string& key, const std::string& image)
{
    if (key.empty() || key.size() > 48 || key.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") != std::string::npos)
    {
        return base;
    }
    auto relative = std::format("variants/{}-{}{}", base->num_, key, image.ends_with(".webp") ? ".webp" : ".png");
    if (image != "head/" + relative) { return base; }
    auto [it, inserted] = art().variants.try_emplace(image);
    auto& other = it->second;
    if (inserted)
    {
        auto bytes = TextureManager::getInstance()->getTextureGroup("head")->getFileContent(relative);
        if (bytes.empty()) { return base; }
        auto texture = Engine::getInstance()->loadImageFromMemory(bytes);
        if (!texture) { return base; }
        other.setTex(texture);
        other.group_info_ = base->group_info_;
        other.num_ = base->num_;
        other.h = other.h * 160 / other.w;
        other.w = 160;
        LOG("Dragon variant {}\n", image);
    }
    return other.getTexture() ? &other : base;
}

TextureWarpper* portrait(int role, int head)
{
    auto tm = TextureManager::getInstance();
    auto base = tm->getTexture("head", head);
    if (!base || !enabled()) { return base; }
    auto key = GameUtil::getInstance()->getString("dragon_role_portraits", std::format("R{}", role), "");
    if (key.empty()) { return base; }
    auto& data = art();
    if (data.loaded.insert("head").second)
    {
        auto index = read<Index<Head>>(tm->getTextureGroup("head")->getFileContent("index.json"), "head");
        for (auto& row : index.sprites) { data.heads.emplace(row.id, std::move(row)); }
    }
    auto row = data.heads.find(head);
    if (row == data.heads.end()) { return base; }
    auto file = row->second.portraits.find(key);
    return file == row->second.portraits.end() ? base : portraitVariant(base, key, file->second);
}

void loadFighterAnchors(const std::string& path)
{
    if (!enabled()) { return; }
    auto& data = art();
    if (!data.loaded.insert(path).second) { return; }
    auto group = TextureManager::getInstance()->getTextureGroup(path);
    auto index = read<Index<FighterAnchor>>(group->getFileContent("anchors.json"), path);
    auto before = data.anchors.size();
    for (auto& anchor : index.sprites)
    {
        if (anchor.id < 0 || anchor.id >= group->getTextureCount() || anchor.scale != scale
            || !anchor.feet || anchor.feet->size() > 2) { continue; }
        if (!std::ranges::all_of(*anchor.feet, [](const auto& p) { return std::abs(p[0]) <= 64 && std::abs(p[1]) <= 64; }))
        {
            continue;
        }
        auto texture = group->group_[anchor.id];
        if (!texture->numbered) { continue; }
        data.anchors.emplace(texture, std::move(anchor));
    }
    if (data.anchors.size() != before) { LOG("Dragon foot anchors: {} in {}\n", data.anchors.size() - before, path); }
}

const FootContacts* fighterFeet(const TextureWarpper& texture, const kys::map_effects::HdSample& sample)
{
    const auto& anchors = art().anchors;
    auto it = anchors.find(&texture);
    if (it == anchors.end() || !sample.image) { return nullptr; }
    const auto& anchor = it->second;
    // A different crop invalidates the contacts alone. The frame still has depth.
    const int divisor = scale / sample.scale;
    if ((anchor.width || anchor.height) && (anchor.width != sample.source.w * divisor
        || anchor.height != sample.source.h * divisor)) { return nullptr; }
    return &*anchor.feet;
}

void Art::loadEffects()
{
    if (!loaded.insert("eft").second) { return; }
    auto bytes = TextureManager::getInstance()->getTextureGroup("eft")->getFileContent("index.json");
    auto index = read<Effects>(bytes, "eft");
    if (!index.clips.empty()) { LOG("Dragon effect accents: {} clips\n", index.clips.size()); }
    std::unordered_map<int, Accent> byId;
    for (auto& s : index.sprites) { byId.emplace(s.id, s.accent); }
    for (auto& clip : index.clips)
    {
        if (clip.id < 0 || clip.start < 0 || clip.start > 65535 || clip.count <= 0 || clip.count > 1024) { continue; }
        auto& frames = effects[std::format("eft{:03}", clip.id)];
        for (int i = 0; i < clip.count; ++i) { frames.push_back(byId[clip.start + i]); }
    }
}

void effect(TextureWarpper* texture, int x, int y, int alpha)
{
    if (!enabled() || !texture || !texture->group_info_) { return; }
    auto& data = art();
    data.loadEffects();
    const auto& path = texture->group_info_->path;
    auto it = data.effects.find(path.substr(path.find_last_of('/') + 1));
    if (it == data.effects.end() || texture->num_ < 0 || texture->num_ >= it->second.size()) { return; }
    MapEffects::effect(it->second[texture->num_], x, y, alpha);
}
}
