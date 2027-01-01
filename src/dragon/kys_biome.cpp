#include "kys_biome.h"
#include "kys_pixels.h"

#include "kys_assets.h"
#include "kys_hd_pack.h"
#include "kys_resource_handle.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <glaze/glaze.hpp>
#include <stdexcept>

// Early v1 kits included placement overrides. Keep their wall lighting only.
template <> struct glz::meta<kysppc::biome::Mount>
{
    static constexpr auto value = glz::object("limit", glz::skip{ }, "on", glz::skip{ });
};

namespace kysppc::biome
{
struct KitIndex
{
    int version{ };
    std::array<int, 2> tile{ }, lotusPivot{ };
    std::vector<std::string> materials;
    std::vector<int> rims;
    std::vector<Material> world, scene, battle;
};

struct Interior
{
    int id = -1;
    uint64_t source = UINT64_MAX;
    std::string finish;
    int slope{ };
};

struct InteriorIndex
{
    int version{ };
    std::vector<Interior> scene, battle;
    bool basalt{ };
    RoomLighting roomLighting;
};

struct SurfaceIndex
{
    int version{ }, density{ };
    std::vector<Surface> scene, battle, world;
};

namespace
{
template <class Index> void readIndex(const std::string& path, Index& index)
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file || file.tellg() < 1 || file.tellg() > 8 * 1024 * 1024)
    {
        throw std::runtime_error("Cannot read biome index: " + path);
    }
    std::string raw(size_t(file.tellg()), '\0');
    if (!file.seekg(0).read(raw.data(), raw.size()) || glz::read_json(index, raw) || index.version != 1)
    {
        throw std::runtime_error("Invalid biome index: " + path);
    }
}

Image readImage(const std::string& file, int width, int height)
{
    SurfaceHandle input;
    input = loadSurfaceFromFile(file);
    if (!input || input->w != width || input->h < 1 || input->h > 8192 || (height && input->h != height))
    {
        throw std::runtime_error("Missing or invalid biome image: " + file);
    }
    Image output(SDL_ConvertSurface(input, SDL_PIXELFORMAT_ARGB8888), SDL_DestroySurface);
    if (!output) { throw std::runtime_error(SDL_GetError()); }
    return output;
}

constexpr std::array<std::string_view, 11> finishes{ "", "stone", "wood", "carpet", "hearth", "ochre", "slate",
    "ochreFace", "slateFace", "paper", "grille" };

void addFinishes(const std::vector<Interior>& input, std::vector<Binding>& bank)
{
    for (const auto& item : input)
    {
        const auto found = std::ranges::find(finishes, item.finish);
        if (found == finishes.end()) { throw std::runtime_error("Unknown interior finish: " + item.finish); }
        const Finish finish = Finish(found - finishes.begin());
        if (size_t(item.id) >= bank.size() || finish == Finish::Plain)
        {
            throw std::runtime_error("Invalid interior binding");
        }
        auto& b = bank[item.id];
        const int kind = pane(finish) ? Wall : caveFloor(finish) || caveFace(finish) ? Cave : Floor;
        if (b.id != item.id || b.kind != kind || b.mask[2] || b.finish != Finish::Plain
            || (pane(finish) ? (!b.window || (item.slope != 1 && item.slope != -1)) : item.slope != 0))
        {
            throw std::runtime_error("Mismatched or duplicate interior binding");
        }
        b.finish = finish;
        b.slope = item.slope;
    }
}
}    // namespace

template <class Channel> void Fields::load(const std::string& path, std::vector<Channel>& field, int height)
{
    auto image = readImage(path, T, height);
    field.resize(T * height);
    for (int y = 0; y < height; ++y)
    {
        const auto* src = argbRow(image.get(), y);
        for (int x = 0; x < T; ++x) { field[y * T + x] = Channel(src[x]); }
    }
}

const Binding* Kit::get(const HdRecord* record, MapKind map) const
{
    // A dedicated battle table replaces the shared scene table as a whole.
    const auto& bank = map == MapKind::World ? world : map == MapKind::Battle && !battle.empty() ? battle : scene;
    if (!record || size_t(record->id) >= bank.size()) { return nullptr; }
    const auto& b = bank[record->id];
    if (b.id != record->id || (!record->numberedTile && b.source != record->source)) { return nullptr; }
    const auto fits = [&](int w, int h)
    {
        return !w || (w * record->scale == K * record->width && h * record->scale == K * record->height);
    };
    if ((b.mask[2] && (b.mask[2] != record->width || b.mask[3] != record->height)) || !fits(b.relief[2], b.relief[3])
        || !fits(b.surface.size[0], b.surface.size[1]))
    {
        return nullptr;
    }
    return &b;
}

void Kit::bind(const std::vector<Material>& input, std::vector<Binding>& output, MapKind map)
{
    const bool worldMap = map == MapKind::World;
    for (const auto& item : input)
    {
        const auto& [x, y, w, h] = item.mask;
        const auto& [rx, ry, rw, rh] = item.relief;
        if (item.id < 0 || item.id > 16383 || item.kind < 0 || item.kind >= Count || x < 0 || y < 0 || w < 0 || h < 0
            || x > masks->w - w || y > masks->h - 1 - h || ((w == 0) != (h == 0)) || (!w && (x || y)) || rx < 0
            || ry < 0 || rw < 0 || rh < 0 || ((rw == 0) != (rh == 0)) || (!rw && (rx || ry))
            || (rw
                && (!relief || !worldMap || rx > relief->w - rw || ry > relief->h - rh
                    || (item.kind != Object && item.kind != Tree) || w))
            || (item.pond && (item.kind != Water || w)) || (item.aquatic && (item.pond || w)) || item.lantern < 0
            || item.lantern > atlas::accentSide || item.radius < 0 || item.radius > 256 || item.power < 0
            || item.power > 255 || (item.sconce && (worldMap || !item.radius || item.lantern))
            || (item.iceBank && (!worldMap || !w)) || (item.flat && (!worldMap || item.kind != Object))
            || (item.dune && (!worldMap || item.kind != Object || item.flat))
            || (item.bridge && (!worldMap || item.kind != Road)) || item.lightX < -512 || item.lightX > 512
            || item.lights.size() > 32 || item.settlement == item.lights.empty()
            || (item.settlement && (!worldMap || item.kind != Object || item.dune))
            || !std::ranges::all_of(item.lights,
                [](auto xy)
                {
                    return xy[0] >= -512 && xy[0] <= 512 && xy[1] >= -512 && xy[1] <= 512;
                })
            || item.lightY < -512 || item.lightY > 512)
        {
            throw std::runtime_error("Invalid material binding");
        }
        if (output.size() <= size_t(item.id)) { output.resize(item.id + 1); }
        if (output[item.id].id != -1) { throw std::runtime_error("Duplicate material binding"); }
        auto& b = output[item.id];
        b = Binding{ item };
        b.hasWater = item.kind == Water;
        for (int v = 0; v < h && !b.hasWater; ++v)
        {
            const auto* line = argbRow(masks.get(), y + v) + x;
            b.hasWater = std::any_of(line, line + w,
                [](uint32_t c)
                {
                    return (c & 255) == Water;
                });
        }
    }
}

void Kit::addSurfaces(std::vector<Surface>& input, std::vector<Binding>& bank)
{
    for (auto& s : input)
    {
        if (size_t(s.id) >= bank.size()) { throw std::runtime_error("Missing material for surface"); }
        auto& b = bank[s.id];
        const auto [w, h] = s.size;
        const auto [x, y, pw, ph] = s.pane;
        const auto [start, rise] = s.face;
        if (b.id != s.id || b.surface.id >= 0 || s.family.empty() || w < 0 || w > 8192 || h < 0 || h > 8192
            || (!w) != (!h) || (w ? s.sole < 0 || s.sole >= h : s.sole != -1)
            || (s.gloss && b.kind != Floor && b.kind != Paving) || (s.opening && !pane(b.finish))
            || (s.petals && b.kind != Tree) || (s.mount && (b.kind != Object || b.radius)))
        {
            throw std::runtime_error("Invalid or duplicate surface for picture " + std::to_string(s.id));
        }
        if ((w && b.kind == Wall && s.contact.empty())
            || (!s.contact.empty()
                && (s.contact.size() != size_t(w)
                    || !std::ranges::all_of(s.contact,
                        [h](int v)
                        {
                            return v >= -1 && v < h;
                        })))
            || (rise ?
                    b.kind != Wall || start < 0 || start > w - wallSpan || rise < 0 || rise >= h || s.contact.empty() :
                    start != 0))
        {
            throw std::runtime_error("Invalid contact profile for picture " + std::to_string(s.id));
        }
        if (pw ? b.finish != Finish::Paper || !panes || pw != w || ph != h || x < 0 || y < 0 || x > panes->w - w
                    || y > panes->h - h :
                 x || y || ph || ((w || s.opening) && b.finish == Finish::Paper))
        {
            throw std::runtime_error("Invalid pane for picture " + std::to_string(s.id));
        }
        if (s.family == "marshGround" && (b.kind == Soil || b.kind == Grass || b.kind == Rock))
        {
            b.finish = Finish::Marsh;
        }
        if (rise && !b.slope) { b.slope = s.contact[start + wallSpan - 1] > s.contact[start] ? 1 : -1; }
        b.surface = std::move(s);
    }
}

Kit::Kit(std::string root)
{
    if (!root.ends_with('/') && !root.ends_with('\\')) { root += '/'; }
    KitIndex index;
    readIndex(root + "biome.json", index);
    if (index.tile != std::array{ iso::tileWidth, iso::tileHeight } || !std::ranges::equal(index.materials, kinds)
        || index.rims.size() != 47 || index.rims[0] != 0
        || !std::ranges::all_of(index.lotusPivot,
            [](int x)
            {
                return x >= -64 && x <= 64;
            }))
    {
        throw std::runtime_error("Invalid Dragon biome index: " + root);
    }
    pivot = index.lotusPivot;
    for (size_t i = 1; i < index.rims.size(); ++i)
    {
        int bits = index.rims[i];
        if (bits < 1 || bits > 255 || slots[bits] || ((bits & 16) && (bits & 5)) || ((bits & 32) && (bits & 9))
            || ((bits & 64) && (bits & 6)) || ((bits & 128) && (bits & 10)))
        {
            throw std::runtime_error("Invalid pond rim code");
        }
        slots[bits] = int(i);
    }
    masks = readImage(root + "masks.png", atlas::maskWidth, 0);
    if (std::ranges::any_of(index.world,
            [](const auto& item)
            {
                return item.relief[2] != 0;
            }))
    {
        relief = readImage(root + "relief.png", atlas::maskWidth, 0);
    }
    const auto* codes = argbRow(masks.get(), masks->h - 1);
    for (int i = 0; i < Count; ++i)
    {
        if (codes[i] != (0xff000000u | uint32_t(i * 0x10101)))
        {
            throw std::runtime_error("The biome material PNG was changed by the image decoder");
        }
    }
    for (int y = 0; y < masks->h - 1; ++y)
    {
        const auto* line = argbRow(masks.get(), y);
        for (int x = 0; x < masks->w; ++x)
        {
            if ((line[x] & 255) >= Count || (line[x] & 0xffffff) != (line[x] & 255) * 0x10101)
            {
                throw std::runtime_error("Invalid material code in the biome atlas");
            }
        }
    }
    rims = readImage(root + "rims.png", atlas::rimCols * atlas::rimWidth, atlas::rimRows * atlas::rimHeight);
    lotus = readImage(root + "lotus.png", atlas::lotusSide * atlas::lotusWidth, atlas::lotusSide * atlas::lotusHeight);
    constexpr int accentWidth = atlas::accentSide * atlas::accentSize;
    accents = readImage(root + "accents.png", accentWidth, accentWidth);
    bind(index.world, world, MapKind::World);
    bind(index.scene, scene, MapKind::Scene);
    bind(index.battle, battle, MapKind::Battle);
    fields.load(root + "meadow.png", fields.meadow);
    fields.load(root + "dunes.png", fields.dunes);
    fields.load(root + "powder.png", fields.powder);
    fields.load(root + "waves.png", fields.waves);
    fields.load(root + "canopy.png", fields.canopy);
    fields.load(root + "cloud.png", fields.cloud);
    fields.load(root + "glints.png", fields.glints);
    fields.load(root + "mist.png", fields.mist);
    fields.load(root + "ridges.png", fields.ridges);
    fields.load(root + "frost.png", fields.frost);
    fields.load(root + "foam.png", fields.foam);
    fields.load(root + "puddles.png", fields.puddles);
    if (std::filesystem::exists(root + "interiors.json"))
    {
        InteriorIndex interiors;
        readIndex(root + "interiors.json", interiors);
        roomLighting = interiors.roomLighting;
        addFinishes(interiors.scene, scene);
        addFinishes(interiors.battle, battle);
        fields.load(root + "embers.png", fields.embers);
        fields.load(root + "slate.png", fields.slate);
        fields.load(root + "ochre.png", fields.ochre);
        fields.load(root + "crag.png", fields.crag);
        if (interiors.basalt) { fields.load(root + "basalt.png", fields.basalt, 208); }
    }
    if (std::filesystem::exists(root + "surfaces.json"))
    {
        SurfaceIndex surfaces;
        readIndex(root + "surfaces.json", surfaces);
        if (surfaces.density != K) { throw std::runtime_error("Invalid biome surface density"); }
        const auto hasPane = [](const Surface& s)
        {
            return s.pane[2] != 0;
        };
        if (std::ranges::any_of(surfaces.scene, hasPane) || std::ranges::any_of(surfaces.battle, hasPane))
        {
            panes = readImage(root + "panes.png", atlas::maskWidth, 0);
        }
        addSurfaces(surfaces.scene, scene);
        addSurfaces(surfaces.battle, battle);
        addSurfaces(surfaces.world, world);
    }
}
}    // namespace kysppc::biome
