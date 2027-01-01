#pragma once
#include "kys_map_geometry.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct SDL_Surface;

namespace kysppc
{
struct HdRecord;

namespace biome
{
constexpr int K = 2;    // Material samples per logical pixel, independent of output density.
constexpr int T = 512;
constexpr int wallSpan = iso::stepX * K;    // Samples across one straight wall face.

// Atlas dimensions in source pixels. Loading and sampling use the same layout.
namespace atlas
{
constexpr int density = 4;
constexpr int rimCols = 8, rimRows = 6, rimWidth = iso::tileWidth * density, rimHeight = iso::tileHeight * density;
constexpr int lotusSide = 7, lotusWidth = 160, lotusHeight = 112;
constexpr int accentSide = 4, accentSize = 128;
constexpr int maskWidth = 2048;
}

inline uint32_t visualHash(uint32_t x)
{
    // A local integer mixer keeps density and timing independent of draw order.
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    return x ^ (x >> 16);
}

enum Kind : uint8_t
{
    None,
    Grass,
    Sand,
    Snow,
    Water,
    Soil,
    Paving,
    Floor,
    Cave,
    Wall,
    Tree,
    Object,
    Person,
    Rock,
    Road,
    Lily,
    Count
};

constexpr std::array<std::string_view, Count> kinds{ "none", "grass", "sand", "snow", "water", "soil", "paving",
    "floor", "cave", "wall", "tree", "object", "person", "rock", "road", "lily" };

constexpr bool ground(int kind) { return (kind >= Grass && kind <= Floor) || kind == Road; }

constexpr bool indoor(int kind) { return kind == Floor || kind == Cave || kind == None; }

enum class Finish : uint8_t
{
    Plain,
    Stone,
    Wood,
    Carpet,
    Hearth,
    Ochre,
    Slate,
    OchreFace,
    SlateFace,
    Paper,
    Grille,
    HotRock,
    Void,
    Marsh
};

constexpr bool caveFloor(Finish f) { return f == Finish::Ochre || f == Finish::Slate; }

constexpr bool caveFace(Finish f) { return f == Finish::OchreFace || f == Finish::SlateFace; }

constexpr bool pane(Finish f) { return f == Finish::Paper || f == Finish::Grille; }

constexpr bool cloth(Finish f) { return f == Finish::Carpet || f == Finish::Hearth; }

// Optional interiors.json overrides, in the same 0..255 units as lamp power.
struct RoomLighting
{
    uint8_t stone = 136, wood = 164, carpet = 188;
    uint8_t partition = 85;    // Fraction of warm light transmitted to another room.
};

struct Material
{
    int id = -1, kind = -1;
    uint64_t source = UINT64_MAX;
    std::array<int, 4> mask{ }, relief{ };
    int lightX{ }, lightY{ }, radius{ }, power{ 255 };
    bool aquatic{ }, pond{ }, window{ }, settlement{ }, dune{ }, sconce{ }, iceBank{ }, flat{ }, bridge{ };
    int lantern{ };
    std::vector<std::array<int, 2>> lights;
};

// Presence marks a wall decoration. Placement always comes from the map.
struct Mount
{
};

// Optional per-picture bake. Contacts and panes are measured from the
// canvas top left on the K grid, with -1 for transparent contact columns.
struct Surface
{
    int id = -1;
    uint64_t source = UINT64_MAX;
    std::string family;
    std::array<int, 2> size{ }, face{ };
    std::array<int, 4> pane{ };
    int sole = -1;
    uint8_t gloss{ }, opening{ };
    std::vector<int16_t> contact;
    std::optional<Mount> mount;
    bool petals{ };
};

struct Binding : Material
{
    Finish finish{ };
    int slope{ };
    bool hasWater{ };
    Surface surface;
};

using Image = std::shared_ptr<SDL_Surface>;

struct Fields
{
    std::vector<uint32_t> meadow, dunes, powder, waves, ridges, frost;
    std::vector<uint32_t> embers, slate, ochre, crag, basalt;
    std::vector<uint8_t> canopy, cloud, glints, mist, foam, puddles;

    static int at(int x, int y) { return (y & (T - 1)) * T + (x & (T - 1)); }

    int wetness(int u, int v) const
    {
        // The wet patches are anchored to the land. Clouds cross them.
        const int slope = cloud[at(u / 3 + v, v - u / 5)];
        const int local = puddles[at(u - v / 4 + slope / 6, 2 * v + u / 5 + slope / 9)];
        return std::max(0, local + slope / 4 - 96);
    }

    template <class Channel> void load(const std::string& path, std::vector<Channel>& field, int height = T);
};

struct Kit
{
    Fields fields;
    RoomLighting roomLighting;
    Image rims, masks, relief, lotus, accents, panes;
    std::array<int, 256> slots{ };
    std::array<int, 2> pivot{ };

    explicit Kit(std::string root);
    const Binding* get(const HdRecord* record, MapKind map) const;

private:
    std::vector<Binding> world, scene, battle;
    void bind(const std::vector<Material>& input, std::vector<Binding>& output, MapKind map);
    void addSurfaces(std::vector<Surface>& input, std::vector<Binding>& bank);
};
}    // namespace biome
}    // namespace kysppc
