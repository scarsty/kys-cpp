#include "DragonMaps.h"
#include "DragonArt.h"
#include "Font.h"
#include "GameUtil.h"
#include "filefunc.h"
#include "dragon/kys_hd_pack.h"
#include "dragon/kys_world.h"
#include "kys_content.h"
#include "kys_presenter.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <format>
#include <optional>

namespace DragonMaps
{
namespace
{
using namespace kysppc;
constexpr int scale = 4;
constexpr std::array lights{ Sunlight::Cycle, Sunlight::Day, Sunlight::Night, Sunlight::Golden };

struct Preferences
{
    int light, weather;
    bool details, reflections;
    bool operator==(const Preferences&) const = default;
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

struct Bank
{
    SpriteGroup sprites;
    std::vector<HdRecord> records;

    void load(HdPack& art, const char* name, const std::string& directory)
    {
        if (!sprites.empty()) { return; }
        auto group = TextureManager::getInstance()->getTextureGroup(directory);
        auto count = group->group_.size();
        sprites.resize(count);
        records.resize(count);
        // Metadata supplies dimensions, masks and optional variations. Only
        // the numbered entries in this bank can bind without an RLE archive.
        art.bind(name, std::vector<int>(count), {}, sprites);
        for (size_t id = 0; id < count; ++id)
        {
            auto texture = id < group->group_.size() ? group->group_[id] : nullptr;
            auto& sprite = sprites[id];
            if (!texture || !texture->numbered)
            {
                sprite.hd = nullptr;
                continue;
            }
            auto& record = records[id];
            if (sprite.hd) { record = *sprite.hd; }
            record.numberedTile = true;
            record.id = int(id);
            record.scale = scale;
            // KYS-CPP index.txt/ka carries physical, one-based offsets.
            record.x = int(std::lround(double(texture->dx) / scale)) - 1;
            record.y = int(std::lround(double(texture->dy) / scale)) - 1;
            record.image = (art.hasBase() ? "" : GameUtil::PATH() + "resource/")
                + directory + "/" + std::to_string(id) + group->info_.ext_;
            sprite.hd = &record;
        }
    }

    // With only numbered files and the standard offsets, masks and depth
    // sorting still need physical bounds. Decode each referenced ID once.
    void measure(HdPack& art, int id)
    {
        if (size_t(id) >= sprites.size() || !sprites[id].hd || sprites[id].hd->width) { return; }
        auto image = art.sample(sprites[id]);
        if (image.image)
        {
            records[id].width = image.source.w * scale / image.scale;
            records[id].height = image.source.h * scale / image.scale;
        }
    }

    template<class Grid> void measureLayer(HdPack& art, const Grid& grid)
    {
        for (const auto& row : grid)
            for (int word : row)
                if (word >= 0) { measure(art, word / 2); }
    }
};

int depth(int i, int j) { return (i + j) * 128 + j; }
SDL_Renderer* device = nullptr;
TPosition shift(const Camera& c)
{
    return { int(std::lround(double(c.shift.x) / scale)), int(std::lround(double(c.shift.y) / scale)) };
}

struct MapRenderer
{
    HdPack art;
    Bank mmap, smap, battle;
    Environment environment;
    EnvironmentOptions options;
    Preferences preferences{};
    TerrainCache terrain;
    kysppc::scene::Tiles tiles{};
    kysppc::scene::EventTable events{};
    int layout = -1, viewWidth = 0, viewHeight = 0;
    Point battleOrigin;
    DosPalette palette{};
    Presenter presenter;
    MapScroll scroll; // Last member so workers stop before their inputs disappear.

    MapRenderer()
    {
        presenter.device = device ? device : Engine::getInstance()->getRenderer();
        options.gpuLayers = true;
        options.directory = GameUtil::PATH() + "biomes";
        environment.open(options);
        art.open(GameUtil::PATH(), std::nullopt);
        configure();
    }

    void configure()
    {
        preferences = readPreferences();
        options.light = lights[preferences.light];
        options.weather = kysppc::Weather(preferences.weather);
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

    int begin(int width, int height)
    {
        if (viewWidth != width || viewHeight != height)
        {
            layout = -1;
            viewWidth = width;
            viewHeight = height;
        }
        int w, h;
        if (!SDL_GetCurrentRenderOutputSize(presenter.device, &w, &h))
        {
            throw std::runtime_error(SDL_GetError());
        }
        presenter.output = { 0, 0, float(w), float(h) };
        const int density = (w <= width * 2 && h <= height * 2) || scroll.reduceTerrainDensity() ? 2 : 4;
        art.setDensity(density);
        art.trim();
        return density;
    }

    void prepare(const kysppc::scene::Grid* source, int id, Bank& bank, int width, int height)
    {
        const bool combat = id == -2;
        const auto kind = combat ? MapKind::Battle : MapKind::Scene;
        const size_t size = combat ? sizeof(kysppc::battle::Terrain) : sizeof(tiles);
        if (layout == id && !std::memcmp(tiles, source, size)) { return; }
        layout = id;
        std::memcpy(tiles, source, size);
        if (combat) { std::memset(&tiles[2], 0, sizeof(tiles) - size); }
        const auto& sprites = bank.sprites;
        bank.measureLayer(art, tiles[kysppc::scene::Ground]);
        bank.measureLayer(art, tiles[kysppc::scene::Building]);
        if (!combat) { bank.measureLayer(art, tiles[kysppc::scene::Upper]); }
        terrain.configure(width, height, 2);
        terrain.begin(false);
        kysppc::scene::Grid extended;
        const GroundMode mode = expandGroundTiles(tiles, extended, !sprites.empty() && sprites[0].hd);
        const int pad = mode == GroundMode::Open ?
            terrain.width / (2 * iso::tileWidth) + terrain.height / (2 * iso::tileHeight) + 2 : 0;
        // Extend open floors only. The visual apron never changes movement,
        // events, cellar cutaways or the original grid passed to layout().
        for (int i = -pad; i <= kysppc::scene::last + pad; ++i)
            for (int j = -pad; j <= kysppc::scene::last + pad; ++j)
            {
                int num = extended[std::clamp(i, 0, kysppc::scene::last)][std::clamp(j, 0, kysppc::scene::last)] / 2;
                if (mode != GroundMode::Open && num <= 0)
                {
                    if (mode != GroundMode::Ceiling) { continue; }
                    for (int u = i; !num && u <= std::min(i + 3, kysppc::scene::last); ++u)
                        for (int v = j; !num && v <= std::min(j + 3, kysppc::scene::last); ++v)
                            if (tiles[kysppc::scene::Ground][u][v] > 1) { num = tiles[kysppc::scene::Ground][u][v] / 2; }
                    if (num <= 0) { continue; }
                }
                if ((!combat || num > 0) && size_t(num) < sprites.size())
                {
                    terrain.add({ &sprites[num], iso::x(i, j), iso::y(i, j), 0, false, false });
                }
            }
        if (combat)
        {
            for (int sum = 0; sum <= 2 * kysppc::scene::last; ++sum)
                for (int i = kysppc::scene::last; i >= 0; --i)
                {
                    int j = sum - i;
                    if (!kysppc::scene::valid(i, j)) { continue; }
                    int num = tiles[kysppc::scene::Building][i][j] / 2;
                    if (num > 0 && size_t(num) < sprites.size())
                    {
                        terrain.add({ &sprites[num], iso::x(i, j), iso::y(i, j), depth(i, j), true, true, DrawLayer::Building });
                    }
                }
        }
        else
        {
            // Match Dragon's diagonal traversal, including ordered event
            // slots and wall hangings which inherit the support's lighting.
            auto cell = [&](int i, int j)
            {
                int x = iso::x(i, j), y = iso::y(i, j), z = depth(i, j);
                auto add = [&](int num, int rise, DrawLayer layer, bool shifted)
                {
                    if (size_t(num) >= sprites.size()) { return; }
                    if (num == kysppc::scene::ceilingMarker) { num = 0; rise += kysppc::scene::ceilingLift; }
                    TerrainCache::Placement item{ &sprites[num], x, y - rise, z, false, true, layer };
                    if (shifted) { item.shiftedCell = kysppc::scene::index(i, j); }
                    terrain.add(item);
                };
                int rise = tiles[kysppc::scene::Elevation][i][j];
                if (rise > 0) { add(tiles[kysppc::scene::Ground][i][j] / 2, 0, DrawLayer::RaisedGround, false); }
                int wall = tiles[kysppc::scene::Building][i][j] / 2;
                if (tiles[kysppc::scene::Building][i][j] > 0) { add(wall, rise, DrawLayer::Building, rise != 0); }
                if (tiles[kysppc::scene::Upper][i][j] > 0)
                {
                    int upper = tiles[kysppc::scene::Upper][i][j] / 2;
                    bool mounted = wall > 0 && size_t(wall) < sprites.size() && size_t(upper) < sprites.size()
                        && environment.wallHanging(sprites[wall].hd, sprites[upper].hd);
                    add(upper, tiles[kysppc::scene::UpperElevation][i][j], mounted ? DrawLayer::Mounted : DrawLayer::Upper, true);
                }
                int event = tiles[kysppc::scene::Event][i][j];
                if (unsigned(event) < kysppc::scene::eventSlots) { terrain.addEvent(event, x, y - rise, z); }
            };
            for (int i = 0; i < kysppc::scene::side; ++i)
            {
                cell(i, i);
                for (int j = i + 1; j < kysppc::scene::side; ++j) { cell(j, i); cell(i, j); }
            }
        }
        terrain.selectTiles(art.tilesets(combat ? "battle" : "scene"), sprites, tiles, 0, 0, kind);
        environment.layout(tiles, sprites, kind, mode, combat ? -1 : id);
        terrain.finish();
    }
};

std::unique_ptr<MapRenderer> renderer;
std::unique_ptr<GameContent> content;
bool failed = false;
uint64_t statusUntil = 0;
std::string status;

template <typename F> bool render(F draw)
{
    if (!enabled()) { return false; }
    try
    {
        if (!renderer) { renderer = std::make_unique<MapRenderer>(); }
        return draw(*renderer);
    }
    catch (const std::exception& error)
    {
        LOG("Dragon map disabled, using standard numbered graphics: {}\n", error.what());
        renderer.reset();
        failed = true;
        return false;
    }
}
}

bool available()
{
    static const bool present = DragonArt::enabled() && filefunc::fileExist(GameUtil::PATH() + "biomes/biome.json");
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
    static_assert(MAINMAP_COORD_COUNT == kysppc::world::side);
    if (!available()) { return; }
    content = std::make_unique<GameContent>();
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
    return render([&](MapRenderer& r)
    {
        r.layout = -1;
        auto [w, h] = travelSize(640);
        int density = r.begin(w, h);
        if (r.mmap.sprites.empty())
        {
            r.mmap.load(r.art, "world", "mmap");
            r.mmap.measureLayer(r.art, content->earth);
            r.mmap.measureLayer(r.art, content->surface);
            r.mmap.measureLayer(r.art, content->building);
        }
        auto result = r.scroll.drawWorld(*content, r.mmap.sprites, r.art, r.environment, r.options,
            r.presenter, camera.y, camera.x, camera.image, shift(camera), w, h, density);
        if (result != MapScroll::WorldDraw::Ready) { return false; }
        if (r.options.weather == kysppc::Weather::Auto && !r.options.fixedTime)
        {
            r.environment.leaveScene(r.scroll.forecast());
        }
        return true;
    });
}

bool scene(SubMapInfo& map, int id, Camera camera, int playerX, int playerY, int elevation)
{
    static_assert(SUBMAP_COORD_COUNT == kysppc::scene::side && SUBMAP_LAYER_COUNT == int(kysppc::scene::PlaneCount));
    return render([&](MapRenderer& r)
    {
        r.smap.load(r.art, "scene", "smap");
        auto [w, h] = travelSize(800);
        int density = r.begin(w, h);
        // Copy each layer through its public accessor. The placement cache
        // survives changes of frame on an otherwise stationary event.
        kysppc::scene::Tiles tiles;
        for (int layer = 0; layer < kysppc::scene::PlaneCount; ++layer)
        {
            std::memcpy(tiles[layer], &map.LayerData(layer, 0, 0), sizeof(tiles[layer]));
        }
        r.prepare(tiles, id, r.smap, w, h);
        for (int i = 0; i < kysppc::scene::eventSlots; ++i)
        {
            auto e = map.Event(i);
            r.events[i][kysppc::scene::EventPicture] = e ? e->CurrentPic : 0;
            if (e && e->CurrentPic > 0) { r.smap.measure(r.art, e->CurrentPic / 2); }
        }
        r.terrain.updateEvents(r.smap.sprites, r.events);
        std::optional<TPosition> actor;
        if (camera.image < 0 || playerX != camera.x || playerY != camera.y)
        {
            actor = TPosition{ playerY, playerX };
        }
        return r.scroll.drawScene(r.terrain, r.smap.sprites, r.art, r.environment, r.options, r.presenter, {},
            r.palette, camera.y, camera.x, camera.image, depth(playerY, playerX), elevation, shift(camera),
            w, h, density, actor);
    });
}

bool battle(MapSquareInt& ground, MapSquareInt& buildings, int x, int y, std::optional<Point> origin)
{
    if (ground.size() != kysppc::scene::side || buildings.size() != kysppc::scene::side) { return false; }
    return render([&](MapRenderer& r)
    {
        // A hole in WMP is intentional. Importing the same numeric ID from
        // SMP there can put unrelated walls in the middle of a battlefield.
        const bool shared = TextureManager::getInstance()->getTextureGroupCount("battle") == 0;
        auto& bank = shared ? r.smap : r.battle;
        if (shared) { bank.load(r.art, "scene", "smap"); }
        else { bank.load(r.art, "battle", "battle"); }
        // Keep the host's pixel coordinates for fighters, range markers and
        // real-time movement. Crop the slightly larger page at the camera.
        const auto target = SDL_GetRenderTarget(r.presenter.device);
        if (origin && !target) { return false; }
        int w = origin ? std::max(640, (target->w / 8 + 48) * 2) : 800;
        int h = origin ? std::max(360, (target->h / 8 + 24) * 2) : 450;
        int density = r.begin(w, h);
        if (origin)
        {
            r.battleOrigin = *origin;
            r.presenter.output = { float(origin->x + (x - y) * 72 - w * 2), float(origin->y + (x + y) * 36 - h * 2),
                float(w * 4), float(h * 4) };
        }
        kysppc::battle::Terrain tiles;
        std::memcpy(tiles[0], &ground.data(0), sizeof(tiles[0]));
        std::memcpy(tiles[1], &buildings.data(0), sizeof(tiles[1]));
        r.prepare(tiles, -2, bank, w, h);
        return r.scroll.drawBattle(r.terrain, bank.sprites, r.art, r.environment, r.options, r.presenter,
            {}, r.palette, y, x, w, h, density);
    });
}

bool fighter(const TextureWarpper& texture, const std::string& file, std::span<const std::array<float, 2>> feet,
    int x, int y, const TextureRenderInfo& info)
{
    if (!renderer || renderer->layout != -2 || info.angle != 0) { return false; }
    auto& r = *renderer;
    auto z = r.scroll.battleDepth();
    if (!z.blocks) { return false; }

    HdRecord record;
    record.scale = scale;
    record.x = texture.dx / scale - 1;
    record.y = texture.dy / scale - 1;
    record.width = texture.w;
    record.height = texture.h;
    record.image = (r.art.hasBase() ? "" : GameUtil::PATH() + "resource/") + file;
    SpriteDraw actor;
    actor.hd = r.art.sample(record);
    if (!actor.hd.image) { return false; }
    actor.x = int(std::lround((x - r.presenter.output.x) / scale));
    actor.y = int(std::lround((y - r.presenter.output.y) / scale));
    actor.blockScale = z.scale;
    actor.blocks = z.blocks;
    actor.blockX = z.offset.x;
    actor.blockY = z.offset.y;
    actor.blockWidth = z.width;
    actor.blockHeight = z.height;
    auto [i, j] = iso::cell((x - r.battleOrigin.x) / scale, (y - r.battleOrigin.y) / scale);
    actor.depth = depth(i, j);
    actor.alpha = 75;
    actor.mixAlpha = info.white * 100 / 255;
    actor.mixColor = 0xffffffff;
    r.scroll.addBattleFighter(actor, feet);
    r.presenter.drawFighter(actor, info.c, info.alpha);
    return true;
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
