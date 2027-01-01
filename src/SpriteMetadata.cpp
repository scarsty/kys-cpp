#include "SpriteMetadata.h"
#include "MapEffects.h"
#include "GameUtil.h"
#include "filefunc.h"
#include <kys/map_effects/sprite.hpp>
#include <glaze/glaze.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <memory>
#include <optional>
#include <set>
#include <unordered_map>

namespace SpriteMetadata
{
using Feet = std::vector<std::array<float, 2>>;
constexpr int scale = 4;
struct Variant
{
    std::string image;
    int width = 0, height = 0, x = 0, y = 0, scale = 0;
    std::optional<Feet> feet;
};
struct Pose
{
    int id = -1, width = 0, height = 0, scale = 0;
    std::optional<Feet> feet;
    std::map<std::string, Variant> fighters;
    std::string file;
};
struct Head
{
    int id = -1;
    std::map<std::string, std::string> portraits;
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
    std::unordered_map<TextureWarpper*, Pose> poses;
    std::unordered_map<std::string, std::vector<Accent>> effects;
    void loadPoses(const std::string& path);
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

static TextureWarpper* variant(TextureWarpper* base, const std::string& group, const std::string& key,
    const std::string& image, const Variant* pose = nullptr)
{
    if (key.empty() || key.size() > 48 || key.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") != std::string::npos)
    {
        return base;
    }
    auto relative = std::format("variants/{}-{}{}", base->num_, key, pose ? ".png" : ".webp");
    if (image != group + "/" + relative) { return base; }
    auto [it, inserted] = art().variants.try_emplace(image);
    auto& other = it->second;
    if (inserted)
    {
        auto bytes = TextureManager::getInstance()->getTextureGroup(group)->getFileContent(relative);
        if (bytes.empty()) { return base; }
        auto texture = Engine::getInstance()->loadImageFromMemory(bytes);
        if (!texture) { return base; }
        if (pose && (pose->scale != scale || texture->w != pose->width || texture->h != pose->height
            || std::abs(double(pose->x)) > 4096 || std::abs(double(pose->y)) > 4096))
        {
            SDL_DestroyTexture(texture);
            return base;
        }
        other.setTex(texture);
        other.group_info_ = base->group_info_;
        other.num_ = base->num_;
        if (pose)
        {
            // Hit flashes need the same silhouette as the selected role.
            other.tex_white = Engine::getInstance()->loadImageFromMemory(bytes, 1);
            other.dx = (pose->x + 1) * scale;
            other.dy = (pose->y + 1) * scale;
            art().poses[&other] = { base->num_, other.w, other.h, scale, pose->feet, {}, image };
        }
        else
        {
            other.h = other.h * 160 / other.w;
            other.w = 160;
        }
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
    return file == row->second.portraits.end() ? base : variant(base, "head", key, file->second);
}

void Art::loadPoses(const std::string& path)
{
    if (!loaded.insert(path).second) { return; }
    auto tm = TextureManager::getInstance();
    bool stance = path == "battle";
    auto bytes = tm->getTextureGroup(path)->getFileContent(stance ? "index.json" : "anchors.json");
    auto index = read<Index<Pose>>(bytes, path);
    auto before = poses.size();
    for (auto& pose : index.sprites)
    {
        if (pose.scale != scale || !pose.feet) { continue; }
        auto texture = tm->getTexture(stance ? "battle/stances" : path, pose.id);
        if (texture)
        {
            pose.file = (stance ? "battle/stances" : path) + "/" + std::to_string(pose.id) + texture->group_info_->ext_;
            poses.emplace(texture, std::move(pose));
        }
    }
    if (poses.size() != before) { LOG("Dragon foot anchors: {} in {}\n", poses.size() - before, path); }
}

TextureWarpper* fighter(TextureWarpper* numbered, int role, int head)
{
    if (!numbered || !enabled()) { return numbered; }
    auto& data = art();
    auto path = numbered->group_info_->path.ends_with("/stances") ? "battle" : std::format("fight/fight{:03}", head);
    data.loadPoses(path);
    auto row = data.poses.find(numbered);
    if (row == data.poses.end() || row->second.fighters.empty()) { return numbered; }
    auto key = GameUtil::getInstance()->getString("dragon_role_fighters", std::format("R{}", role), "");
    auto choice = row->second.fighters.find(key);
    if (choice == row->second.fighters.end()) { return numbered; }
    return variant(numbered, path, key, choice->second.image, &choice->second);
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

static const Pose* poseFor(TextureWarpper* texture)
{
    const auto& poses = art().poses;
    auto it = poses.find(texture);
    if (it == poses.end()) { return nullptr; }
    const auto& pose = it->second;
    if (!pose.feet || pose.feet->size() > 2 || pose.width != texture->w || pose.height != texture->h) { return nullptr; }
    for (auto [fx, fy] : *pose.feet)
    {
        if (!(std::abs(fx) <= 64 && std::abs(fy) <= 64)) { return nullptr; }
    }
    return &pose;
}

bool hasContactShadow(TextureWarpper* texture)
{
    auto pose = poseFor(texture);
    return pose && MapEffects::canDrawFighter(*texture, pose->file);
}

bool drawFighter(TextureWarpper* texture, int x, int y, const TextureRenderInfo& info)
{
    const auto* pose = poseFor(texture);
    return pose && MapEffects::fighter(*texture, pose->file, *pose->feet, x, y, info);
}
}
