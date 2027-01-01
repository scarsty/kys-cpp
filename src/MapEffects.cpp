#include "MapEffects.h"
#include "Font.h"
#include "GameUtil.h"
#include "SpriteMetadata.h"
#include <kys/map_effects.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <deque>
#include <filesystem>
#include <format>
#include <memory>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

namespace MapEffects
{
namespace
{
namespace fx = kys::map_effects;
constexpr int scale = 4;
constexpr std::array lights{ fx::Sunlight::Cycle, fx::Sunlight::Day, fx::Sunlight::Night, fx::Sunlight::Golden };

fx::ArtworkIO artworkIO()
{
    fx::ArtworkIO io;
    io.archive = [](const std::string& path) -> std::optional<std::string>
    {
        const auto root = GameUtil::PATH() + "resource/";
        if (!path.starts_with(root)) { return std::nullopt; }
        return TextureManager::getInstance()->readArchive(path.substr(root.size()));
    };
#ifdef __EMSCRIPTEN__
    io.request = [](const std::string& paths, bool)
    {
        EM_ASM({ Module['prefetchArtwork'](UTF8ToString($0)); }, paths.c_str());
        return fx::ArtworkStatus::Loading;
    };
    io.ready = [](const std::string& path)
    {
        return EM_ASM_INT({ return Module['artworkReady'](UTF8ToString($0)); }, path.c_str()) != 0;
    };
    io.readAhead = [] { return EM_ASM_INT({ return navigator.connection && navigator.connection.saveData ? 0 : 1; }) != 0; };
#endif
    return io;
}

int logicalOffset(int offset)
{
    return int(std::lround(double(offset) / scale)) - 1;
}

struct Preferences
{
    int light, weather;
    bool details, reflections;
};

Preferences readPreferences()
{
    auto game = GameUtil::getInstance();
    int legacy = game->getInt("game", "dynamic_day_night", 1) ? 0 : 1;
    return { std::clamp(game->getInt("game", "time_mode", legacy), 0, 3),
        std::clamp(game->getInt("game", "dragon_weather", 0), 0, 6),
        game->getInt("game", "dragon_details", 1) != 0,
        game->getInt("game", "dragon_reflections", 1) != 0 };
}

// KYS-CPP decides which group and files exist. Biomes use the numeric ID
// within that group. A sidecar can add masks but cannot redirect a tile.
struct Bank
{
    fx::SpriteGroup sprites;
    // Most numbered files use the pack's record directly. Only host-specific
    // offsets, missing metadata and animations need mutable storage.
    std::deque<fx::HdRecord> overrides;
    struct Sequence
    {
        int id, count, frame;
        fx::HdRecord* record;
        std::string prefix, extension;
    };
    std::vector<Sequence> sequences;
    uint64_t lastTick = 0;

    void load(fx::HdPack& art, fx::MapKind kind, const std::string& directory, uint64_t tick)
    {
        if (!sprites.empty()) { return; }
        auto group = TextureManager::getInstance()->getTextureGroup(directory);
        auto count = group->group_.size();
        sprites.resize(count);
        auto prefix = (art.hasBase() ? "" : GameUtil::PATH() + "resource/") + directory + "/";
        const auto& ext = group->info_.ext_;
        for (int id = 0; id < int(count); ++id)
        {
            auto texture = group->group_[id];
            if (!texture || (!texture->numbered && !texture->numbered_frames)) { continue; }
            const auto* meta = art.numberedTile(kind, id);
            const int x = logicalOffset(texture->dx);
            const int y = logicalOffset(texture->dy);
            auto path = prefix + std::to_string(id);
            if (meta && !texture->numbered_frames && meta->scale == scale && meta->x == x && meta->y == y
                && meta->image == path + ext)
            {
                sprites[id].hd = meta;
                continue;
            }
            auto& record = overrides.emplace_back();
            if (meta) { record = *meta; }
            record.numberedTile = true;
            record.id = id;
            record.scale = scale;
            // Convert one-based physical offsets to zero-based logical pivots.
            record.x = x;
            record.y = y;
            if (int n = texture->numbered_frames)
            {
                int frame = int(tick % n);
                if (n > 1) { sequences.push_back({ id, n, frame, &record, path + "_", ext }); }
                path += "_" + std::to_string(frame);
                // A missing base image cannot supply dimensions or a variation grid.
                record.width = record.height = 0;
                record.grid.clear();
            }
            record.image = path + ext;
            sprites[id].hd = &record;
        }
    }

    void animate(fx::Renderer& scroll, uint64_t tick)
    {
        if (tick == lastTick) { return; }
        lastTick = tick;
        bool changed = false;
        for (const auto& seq : sequences)
        {
            if (int(tick % seq.count) != seq.frame && scroll.usesSprite(sprites[seq.id])) { changed = true; break; }
        }
        if (!changed) { return; }
        // Join any in-flight page before changing the frame its records point to.
        scroll.reset();
        for (auto& seq : sequences)
        {
            seq.frame = int(tick % seq.count);
            seq.record->image = seq.prefix + std::to_string(seq.frame) + seq.extension;
        }
    }
};

SDL_Renderer* device = nullptr;

fx::Point shift(const Camera& c)
{
    return { int(std::lround(double(c.shift.x) / scale)), int(std::lround(double(c.shift.y) / scale)) };
}

struct View
{
    fx::HdPack art{ artworkIO() };
    Bank mmap, smap, battle;
    fx::Environment environment;
    fx::EnvironmentOptions options;
    fx::TerrainCache terrain;
    fx::scene::Tiles tiles{};
    fx::battle::Terrain field{};
    fx::scene::EventTable events{};
    int layout = -1, viewWidth = 0, viewHeight = 0;
    Point battleOrigin;
    fx::DosPalette palette{};
    fx::SdlMapTarget target;
    fx::Renderer scroll; // Stop pending work before releasing its inputs.

    explicit View(SDL_Renderer& output) : target(output)
    {
        options.gpuLayers = true;
        options.directory = GameUtil::PATH() + "biomes";
        environment.open(options);
        art.open(GameUtil::PATH());
        configure();
    }

    void configure()
    {
        auto preferences = readPreferences();
        options.light = lights[preferences.light];
        options.weather = fx::Weather(preferences.weather);
        options.reflections = preferences.reflections;
        options.details = preferences.details;
        int fixed = GameUtil::getInstance()->getInt("game", "dragon_at_ms", -1);
        options.fixedTime.reset();
        if (fixed >= 0 && fixed <= 86400000) { options.fixedTime = fixed; }
        scroll.reset();
        layout = -1;
        environment.setOptions(options);
        LOG("Dragon map: light {}, weather {}, reflections {}, details {}\n",
            sunlightName(options.light), weatherName(options.weather), options.reflections, options.details);
    }

    fx::RenderContext context(const Bank& bank)
    {
        return { bank.sprites, art, environment, options, target };
    }

    int begin(int width, int height, Bank& bank, fx::MapKind kind, const char* directory)
    {
        if (viewWidth != width || viewHeight != height)
        {
            layout = -1;
            viewWidth = width;
            viewHeight = height;
        }
        int w, h;
        if (!SDL_GetCurrentRenderOutputSize(&target.renderer(), &w, &h))
        {
            throw fx::Error(fx::ErrorCode::RenderFailed, SDL_GetError());
        }
        target.output = { 0, 0, float(w), float(h) };
        const int density = (w <= width * 2 && h <= height * 2) || scroll.reduceTerrainDensity() ? 2 : 4;
        art.setDensity(density);
        art.trim();
        const auto tick = options.fixedTime.value_or(SDL_GetTicks()) / 100;
        bank.load(art, kind, directory, tick);
        bank.animate(scroll, tick);
        return density;
    }

    fx::HdSample fighter(const TextureWarpper& texture)
    {
        const auto& group = *texture.group_info_;
        auto folder = std::string_view(group.path).substr(group.path.find_last_of('/') + 1);
        fx::HdRecord record;
        record.scale = scale;
        record.x = logicalOffset(texture.dx);
        record.y = logicalOffset(texture.dy);
        record.image = std::format("fight/{}/{}{}", folder, texture.num_, group.ext_);
        if (!art.hasBase()) { record.image = GameUtil::PATH() + "resource/" + record.image; }
        return art.sample(record);
    }

    fx::SpriteDraw actor(int x, int y)
    {
        fx::SpriteDraw draw;
        if (!scroll.bindBattleDepth(draw)) { return draw; }
        draw.x = int(std::lround((x - target.output.x) / scale));
        draw.y = int(std::lround((y - target.output.y) / scale));
        draw.clip = { 0, 0, viewWidth, viewHeight };
        auto [i, j] = fx::iso::cell((x - battleOrigin.x) / scale, (y - battleOrigin.y) / scale);
        draw.depth = fx::scene::depth(i, j);
        return draw;
    }
};

std::unique_ptr<View> renderer;
std::unique_ptr<fx::WorldMap> content;
bool failed = false;
uint64_t statusUntil = 0;
std::string status;

template <typename F> bool render(F draw)
{
    if (!enabled()) { return false; }
    try
    {
        if (!renderer)
        {
            auto output = device ? device : Engine::getInstance()->getRenderer();
            if (!output) { return false; }
            renderer = std::make_unique<View>(*output);
        }
        return draw(*renderer);
    }
    catch (const fx::Error& error)
    {
        LOG("Map effects disabled ({} {}), using numbered graphics: {}\n",
            error.code().category().name(), error.code().value(), error.what());
        renderer.reset();
        failed = true;
        return false;
    }
}
}

bool available()
{
    static const bool present = [] {
        std::error_code ec;
        return SpriteMetadata::enabled() && std::filesystem::is_regular_file(GameUtil::PATH() + "biomes/biome.json", ec);
    }();
    return present && !failed;
}

bool enabled()
{
    return available() && GameUtil::getInstance()->getInt("game", "dragon_environment", 1) != 0;
}

SDL_Point travelSize(int baseWidth)
{
    // Fit the reference view, then reveal more tiles on the longer axis.
    // Camera and mouse projection must agree in resized and ultrawide windows.
    const int baseHeight = baseWidth * 9 / 16;
    if (device) { return { baseWidth, baseHeight }; }
    int w, h;
    Engine::getInstance()->getUISize(w, h);
    if (w <= 0 || h <= 0) { return { baseWidth, baseHeight }; }
    const double k = std::max(double(baseWidth) / w, double(baseHeight) / h);
    return { 2 * int(std::lround(w * k / 2)), 2 * int(std::lround(h * k / 2)) };
}

void configure()
{
    if (renderer)
    {
        if (enabled()) { renderer->configure(); }
        else { renderer.reset(); }
    }
}

void shutdown()
{
    renderer.reset();
    content.reset();
    device = nullptr;
}

void captureDevice(SDL_Renderer* target) { device = target; }

void setWorld(MapSquareInt& ground, MapSquareInt& surface, MapSquareInt& buildings, MapSquareInt& x, MapSquareInt& y)
{
    static_assert(MAINMAP_COORD_COUNT == fx::world::side);
    if (!available()) { return; }
    content = std::make_unique<fx::WorldMap>();
    // Same row-major words in both engines. Only the coordinate names
    // and the two landmark-owner planes need to be exchanged.
    std::memcpy(content->earth, &ground.data(0), sizeof(content->earth));
    std::memcpy(content->surface, &surface.data(0), sizeof(content->surface));
    std::memcpy(content->building, &buildings.data(0), sizeof(content->building));
    std::memcpy(content->buildX, &y.data(0), sizeof(content->buildX));
    std::memcpy(content->buildY, &x.data(0), sizeof(content->buildY));
}

bool world(Camera camera)
{
    if (!content) { return false; }
    return render([&](View& r)
    {
        r.layout = -1;
        auto [w, h] = travelSize(640);
        int density = r.begin(w, h, r.mmap, fx::MapKind::World, "mmap");
        auto result = r.scroll.drawWorld(*content, r.context(r.mmap),
            { camera.y, camera.x, w, h, density, shift(camera) }, camera.image);
        if (result != fx::DrawResult::Ready) { return false; }
        if (r.options.weather == fx::Weather::Auto && !r.options.fixedTime)
        {
            r.environment.leaveScene(r.scroll.forecast());
        }
        return true;
    });
}

bool scene(SubMapInfo& map, int id, Camera camera, int playerX, int playerY, int elevation)
{
    static_assert(SUBMAP_COORD_COUNT == fx::scene::side && SUBMAP_LAYER_COUNT == int(fx::scene::PlaneCount));
    return render([&](View& r)
    {
        auto [w, h] = travelSize(800);
        int density = r.begin(w, h, r.smap, fx::MapKind::Scene, "smap");
        bool changed = r.layout != id;
        for (int layer = 0; layer < SUBMAP_LAYER_COUNT; ++layer)
        {
            auto& dest = r.tiles[layer];
            auto src = &map.LayerData(layer, 0, 0);
            if (std::memcmp(dest, src, sizeof(dest)) == 0) { continue; }
            std::memcpy(dest, src, sizeof(dest));
            changed = true;
        }
        if (changed)
        {
            r.terrain.configure(w, h, 2);
            r.terrain.buildScene(r.tiles, id, r.smap.sprites, r.art, r.environment);
            r.layout = id;
        }
        for (int i = 0; i < fx::scene::eventSlots; ++i)
        {
            auto event = map.Event(i);
            r.events[i][fx::scene::EventPicture] = event ? event->CurrentPic : 0;
        }
        r.terrain.updateEvents(r.smap.sprites, r.events);
        std::optional<fx::Point> actor;
        if (camera.image < 0 || playerX != camera.x || playerY != camera.y)
        {
            actor = fx::Point{ playerY, playerX };
        }
        return r.scroll.drawScene({ r.terrain, r.palette }, r.context(r.smap),
            { camera.y, camera.x, w, h, density, shift(camera) },
            { camera.image, fx::scene::depth(playerY, playerX), elevation, actor }) == fx::DrawResult::Ready;
    });
}

bool battle(MapSquareInt& ground, MapSquareInt& buildings, int x, int y, std::optional<Point> origin)
{
    if (ground.size() != fx::scene::side || buildings.size() != fx::scene::side) { return false; }
    return render([&](View& r)
    {
        const bool shared = TextureManager::getInstance()->getTextureGroupCount("battle") == 0;
        auto& bank = shared ? r.smap : r.battle;
        const auto target = SDL_GetRenderTarget(&r.target.renderer());
        if (origin && !target) { return false; }
        // Keep positions in the same target as the battle cursor and effects.
        int w = origin ? std::max(640, (target->w / 8 + 48) * 2) : 800;
        int h = origin ? std::max(360, (target->h / 8 + 24) * 2) : 450;
        int density = r.begin(w, h, bank, shared ? fx::MapKind::Scene : fx::MapKind::Battle,
            shared ? "smap" : "battle");
        if (origin)
        {
            r.battleOrigin = *origin;
            r.target.output = { float(origin->x + (x - y) * 72 - w * 2), float(origin->y + (x + y) * 36 - h * 2),
                float(w * 4), float(h * 4) };
        }
        constexpr auto size = sizeof(fx::scene::Grid);
        if (r.layout != -2 || std::memcmp(r.field[0], &ground.data(0), size)
            || std::memcmp(r.field[1], &buildings.data(0), size))
        {
            std::memcpy(r.field[0], &ground.data(0), size);
            std::memcpy(r.field[1], &buildings.data(0), size);
            r.terrain.configure(w, h, 2);
            r.terrain.buildBattle(r.field, bank.sprites, r.art, r.environment);
            r.layout = -2;
        }
        return r.scroll.drawBattle({ r.terrain, r.palette }, r.context(bank),
            { y, x, w, h, density }) == fx::DrawResult::Ready;
    });
}

bool hasContactShadow(const TextureWarpper* texture)
{
    if (!renderer || renderer->layout != -2 || !renderer->scroll.hasBattleDepth()) { return false; }
    if (!texture || !texture->numbered) { return false; }
    return render([&](View& view) { return SpriteMetadata::fighterFeet(*texture, view.fighter(*texture)) != nullptr; });
}

bool drawFighter(const TextureWarpper* texture, int x, int y, const TextureRenderInfo& info)
{
    if (!renderer || renderer->layout != -2 || info.angle != 0 || !texture || !texture->numbered) { return false; }
    return render([&](View& view)
    {
        auto actor = view.actor(x, y);
        if (!actor.blocks) { return false; }
        actor.hd = view.fighter(*texture);
        if (!actor.hd.image) { return false; }
        actor.alpha = 75;
        actor.mixAlpha = info.white * 100 / 255;
        actor.mixColor = 0xffffffff;
        if (auto feet = SpriteMetadata::fighterFeet(*texture, actor.hd))
        {
            view.scroll.addBattleFighter(actor, *feet);
        }
        view.target.drawFighter(actor, info.c, info.alpha);
        return true;
    });
}

void effect(const fx::EffectAccent& accent, int x, int y, int alpha)
{
    if (!renderer || renderer->layout != -2 || !accent.radius) { return; }
    auto draw = renderer->actor(x, y);
    if (!draw.blocks) { return; }
    draw.accent = &accent;
    render([&](View& view)
    {
        view.scroll.addBattleEffect(draw.x, draw.y, accent);
        view.target.drawAccent(draw, uint8_t(std::clamp(alpha, 0, 255)));
        return true;
    });
}

bool shortcut(const SDL_Event& event)
{
    if (event.type != SDL_EVENT_KEY_DOWN || event.key.repeat
        || (event.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI))) { return false; }
    if (event.key.key != SDLK_LEFTBRACKET && event.key.key != SDLK_RIGHTBRACKET && event.key.key != SDLK_BACKSLASH)
    {
        return false;
    }
    return switchEffect(event.key.key, true);
}

bool switchEffect(SDL_Keycode key, bool save)
{
    if (!available()) { return false; }
    auto game = GameUtil::getInstance();
    auto p = readPreferences();
    auto set = [&](const char* name, int value)
    {
        if (save) { game->setPlayerPreference("game", name, std::to_string(value), true); }
        else { game->setKey("game", name, std::to_string(value)); }
    };
    switch (key)
    {
    case SDLK_LEFTBRACKET:
        set("dragon_environment", 1);
        set("time_mode", (p.light + 1) % int(std::size(lightLabels)));
        break;
    case SDLK_RIGHTBRACKET:
        set("dragon_environment", 1);
        set("dragon_weather", (p.weather + 1) % int(std::size(weatherLabels)));
        break;
    case SDLK_BACKSLASH:
        set("dragon_environment", !enabled());
        break;
    case SDLK_R:
        set("dragon_environment", 1);
        set("dragon_reflections", !p.reflections);
        break;
    case SDLK_D:
        set("dragon_environment", 1);
        set("dragon_details", !p.details);
        break;
    default: return false;
    }
    configure();
    if (!save) { return true; }
    game->saveConfig();
    p = readPreferences();
    status = enabled() ? std::format("{}  ·  {}", lightLabels[p.light], weatherLabels[p.weather]) : "經典光影";
    statusUntil = SDL_GetTicks() + 1600;
    return true;
}

void drawStatus()
{
    if (SDL_GetTicks() < statusUntil)
    {
        auto engine = Engine::getInstance();
        const int width = Font::getTextDrawSize(status) * 11 + 32;
        const int x = (engine->getUIWidth() - width) / 2;
        engine->fillColor({ 12, 18, 24, 205 }, x, 18, width, 42);
        Font::getInstance()->draw(status, 22, x + 16, 27, { 255, 243, 204, 255 }, 255);
    }
}
}
