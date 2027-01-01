#include "MapEffects.h"
#include "GameUtil.h"
#include "GrpIdxFile.h"
#include "TextureManager.h"
#include <kys/map_effects/cli.hpp>
#include <kys/map_effects/resource.hpp>
#include "filefunc.h"
#include <SDL3_image/SDL_image.h>
#include <charconv>
#include <cstdio>
#include <cstring>
#include <stdexcept>

// No new game, save conversion, scripts or UI. Read the same numbered
// resources as the player and call the normal map renderer at a fixed time.
namespace MapEffects
{
namespace
{
int number(std::string_view text, int limit)
{
    int n = 0;
    auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), n);
    if (error != std::errc{} || end != text.data() + text.size() || n < 0 || n > limit)
    {
        throw std::runtime_error("Out of range or invalid number: " + std::string(text));
    }
    return n;
}

void readWorld()
{
    constexpr int side = MAINMAP_COORD_COUNT;
    MapSquareInt earth(side), cover(side), buildings(side), x(side), y(side);
    auto read = [](const char* name, MapSquareInt& grid)
    {
        auto file = GameUtil::PATH() + "resource/" + name + ".002";
        int bytes = grid.squareSize() * sizeof(MAP_INT);
        if (GrpIdxFile::readFile(file, &grid.data(0), bytes) != bytes) { throw std::runtime_error("Invalid " + file); }
    };
    read("earth", earth);
    read("surface", cover);
    read("building", buildings);
    read("buildx", x);
    read("buildy", y);
    setWorld(earth, cover, buildings, x, y);
}

}

void readInitialScene(int id, SubMapInfo& map)
{
    auto path = GameUtil::PATH() + "save/";
    ZipFile2 zip;
    zip.openRead(path + "0.zip");
    auto copy = [&](const char* name, const char* loose, void* data, size_t length)
    {
        auto bytes = zip.opened() ? zip.readFile(name) : filefunc::readFileToString(path + loose);
        if (bytes.size() / length <= size_t(id)) { throw std::runtime_error("Missing initial scene in " + std::string(name)); }
        std::memcpy(data, bytes.data() + length * id, length);
    };
    copy("s1.grp", "allsin.grp", &map.LayerData(0, 0, 0), SUBMAP_LAYER_COUNT * SUBMAP_COORD_COUNT * SUBMAP_COORD_COUNT * sizeof(MAP_INT));
    copy("d1.grp", "alldef.grp", map.Event(0), SUBMAP_EVENT_COUNT * sizeof(SubMapEvent));
}

namespace
{
bool drawBattle(int id, int x, int y)
{
    auto base = GameUtil::PATH() + "resource/warfld.";
    auto offsets = filefunc::readFileToString(base + "idx");
    auto bytes = filefunc::readFileToString(base + "grp");
    static_assert(sizeof(int) == 4);
    int start = 0, end = 0;
    if (offsets.size() / 4 <= size_t(id)) { throw std::runtime_error("No such battle map"); }
    if (id) { std::memcpy(&start, offsets.data() + (id - 1) * 4, 4); }
    std::memcpy(&end, offsets.data() + id * 4, 4);
    constexpr int size = SUBMAP_COORD_COUNT * SUBMAP_COORD_COUNT * sizeof(MAP_INT);
    if (start < 0 || size_t(end) > bytes.size() || end - start < size * 2) { throw std::runtime_error("Invalid battle map"); }
    MapSquareInt ground(SUBMAP_COORD_COUNT), buildings(SUBMAP_COORD_COUNT);
    std::memcpy(&ground.data(0), bytes.data() + start, size);
    std::memcpy(&buildings.data(0), bytes.data() + start + size, size);
    return battle(ground, buildings, x, y, std::nullopt);
}
}

int capture(int argc, char** argv)
{
    namespace fx = kys::map_effects;
    try
    {
        if (argc < 5) { throw std::runtime_error("See kys --help for --capture-map arguments"); }
        const std::string output = argv[1], mode = argv[2];
        if (!output.ends_with(".png") || filefunc::fileExist(output)) { throw std::runtime_error("Use a new .png output path"); }
        if (mode != "scene" && mode != "world" && mode != "battle") { throw std::runtime_error("Unknown map type"); }
        int i = 3, actor = mode == "world" ? 2508 : -1;
        int id = mode == "world" ? -1 : number(argv[i++], 32767);
        const int limit = (mode == "world" ? MAINMAP_COORD_COUNT : SUBMAP_COORD_COUNT) - 1;
        if (argc < i + 2) { throw std::runtime_error("Missing X Y coordinates"); }
        int x = number(argv[i++], limit), y = number(argv[i++], limit);
        int w = 1280, h = 720;
        fx::EnvironmentOptions opts;
        for (; i < argc; ++i)
        {
            std::string_view key(argv[i]);
            if (key == "--actor" && i + 1 < argc && mode != "battle") { actor = number(argv[++i], 16383); }
            else if (key == "--size" && i + 1 < argc)
            {
                std::string_view size(argv[++i]);
                auto split = size.find('x');
                if (split == size.npos) { throw std::runtime_error("Use --size WIDTHxHEIGHT"); }
                w = number(size.substr(0, split), 7680);
                h = number(size.substr(split + 1), 4320);
                if (w < 320 || 9 * w != 16 * h) { throw std::runtime_error("Use a 16:9 capture size"); }
            }
            else if (!(key == "--light" || key == "--weather" || key == "--at-ms" || key == "--no-details"
                || key == "--no-reflections") || !fx::cli::parse(opts, i, argc, argv))
            {
                throw std::runtime_error("Unknown map option: " + std::string(key));
            }
        }
        auto game = GameUtil::getInstance();
        auto set = [&](const char* key, int value) { game->setKey("game", key, std::to_string(value)); };
        set("dragon_environment", 1);
        set("dragon_weather", int(opts.weather));
        set("time_mode", opts.light == fx::Sunlight::Cycle ? 0 : opts.light == fx::Sunlight::Golden ? 3 : int(opts.light));
        set("dragon_at_ms", int(opts.fixedTime.value_or(0)));
        set("dragon_reflections", opts.reflections);
        set("dragon_details", opts.details);
        if (!enabled()) { throw std::runtime_error("Enable tile_scale=4, dragon_art=1 and install biomes/"); }
        TextureManager::getInstance()->setLoadFromPath(game->getInt("game", "png_from_path", 0));
        if (!SDL_Init(SDL_INIT_VIDEO)) { throw std::runtime_error(SDL_GetError()); }
        fx::WindowHandle window;
        window = SDL_CreateWindow("KYS map", w, h, SDL_WINDOW_HIDDEN);
        if (!window) { throw std::runtime_error(SDL_GetError()); }
        fx::RendererHandle device;
#ifdef _WIN32
        device = SDL_CreateRenderer(window, "direct3d11");
#endif
        if (!device) { device = SDL_CreateRenderer(window, nullptr); }
        if (!device) { throw std::runtime_error(SDL_GetError()); }
        fx::TextureHandle target;
        target = SDL_CreateTexture(device, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, w, h);
        if (!target || !SDL_SetRenderTarget(device, target)) { throw std::runtime_error(SDL_GetError()); }
        struct Session { ~Session() { shutdown(); } } session;
        captureDevice(device);
        bool drawn;
        if (mode == "world")
        {
            readWorld();
            drawn = world({ x, y, actor });
        }
        else if (mode == "scene")
        {
            SubMapInfo map{};
            readInitialScene(id, map);
            drawn = scene(map, id, { x, y, actor }, x, y, map.BuildingHeight(x, y));
        }
        else { drawn = drawBattle(id, x, y); }
        if (!drawn) { throw std::runtime_error("Map could not be rendered"); }
        fx::SurfaceHandle pixels;
        pixels = SDL_RenderReadPixels(device, nullptr);
        if (!pixels || !IMG_SavePNG(pixels, output.c_str())) { throw std::runtime_error(SDL_GetError()); }
        std::printf("Captured %s with %s\n", output.c_str(), SDL_GetRendererName(device));
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "Map capture failed: %s\n", error.what());
        return 2;
    }
}
}
