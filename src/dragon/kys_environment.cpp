#include "kys_environment.h"
#include "kys_pixels.h"
#include "kys_biome.h"
#include "kys_interiors.h"
#include "kys_map_overlap.h"
#include "kys_bands.h"
#include "kys_assets.h"
#include "kys_content.h"
#include "kys_hd_pack.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <vector>

namespace kysppc
{
using namespace biome;

struct CaveField
{
    enum Source : uint8_t
    {
        Sky,
        Spring,
        Flame,
        Lava
    };

    struct Sample
    {
        uint8_t power{ }, phase{ };
        Source source{ };
        uint8_t shadow{ };
    };

    struct Cell
    {
        int x, y;
        std::array<Sample, 4> corners;
    };

    static constexpr int step = 4;
    bool details{ }, selfLit{ };
    std::vector<Cell> cells;
};

namespace
{
constexpr std::array<std::string_view, 7> weathers{ "auto", "clear", "rain", "storm", "snow", "mist", "dust" };
constexpr std::array<std::string_view, 4> lights{ "golden", "day", "night", "cycle" };

template <class T, size_t N> T option(std::string_view input, const std::array<std::string_view, N>& names)
{
    const auto it = std::ranges::find(names, input);
    if (it == names.end()) throw std::runtime_error("Unknown environment option: " + std::string(input));
    return T(it - names.begin());
}
}

std::string_view weatherName(Weather weather) { return weathers.at(size_t(weather)); }

std::string_view sunlightName(Sunlight light) { return lights.at(size_t(light)); }

bool EnvironmentOptions::parse(int& i, int argc, char** argv)
{
    std::string_view arg(argv[i]);
    auto next = [&]() -> std::string_view
    {
        if (++i == argc || !argv[i][0] || std::string_view(argv[i]).starts_with("--"))
            throw std::runtime_error("Missing value for " + std::string(arg));
        return argv[i];
    };
    if (arg == "--biomes" || arg == "--no-biomes")
    {
        if (!directory.empty() || !enabled) throw std::runtime_error("Choose one biome kit or --no-biomes");
        if (arg == "--no-biomes")
            enabled = false;
        else
            directory = next();
    }
    else if (arg == "--weather")
        weather = option<Weather>(next(), weathers);
    else if (arg == "--light")
    {
        light = option<Sunlight>(next(), lights);
        explicitLight = true;
    }
    else if (arg == "--no-reflections")
        reflections = false;
    else if (arg == "--no-details")
        details = false;
    else if (arg == "--battle-biomes" || arg == "--no-battle-biomes")
    {
        if (battleLighting.has_value()) throw std::runtime_error("Choose one battle lighting setting");
        battleLighting = arg == "--battle-biomes";
    }
    else if (arg == "--at-ms")
    {
        const auto value = next();
        uint64_t n{ };
        auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), n);
        if (error != std::errc{ } || end != value.data() + value.size() || n > 86400000)
            throw std::runtime_error("Use --at-ms with an integer from 0 to 86400000");
        fixedTime = n;
    }
    else
        return false;
    return true;
}

void EnvironmentOptions::discover(const std::string& mod, bool hasBase)
{
    // A kit belongs to its game. Never pick up another mod's assets from
    // the process working directory, or implicitly load art in Classic mode.
    if (!directory.empty() && !hasBase) throw std::runtime_error("A biome kit requires HD artwork");
    if (enabled && hasBase && directory.empty())
    {
        const auto kit = std::filesystem::path(mod) / "biomes";
        if (std::filesystem::is_regular_file(kit / "biome.json")) directory = kit.generic_string();
    }
}

void EnvironmentOptions::validate() const
{
    if (directory.empty()
        && (weather != Weather::Auto || explicitLight || light != defaultLight || !reflections || !details
            || battleLighting.has_value() || fixedTime))
        throw std::runtime_error("Environment controls require an installed biome kit or --biomes DIRECTORY");
}

namespace
{
constexpr float fighterShadowStrength = .42f;

constexpr float characterShadowOpacity(float fraction) { return 1.f - .45f * fraction; }

constexpr int shadowRise(int bearing) { return 4 + std::abs(bearing); }

constexpr float fullTerrainShadow = 196.f;
constexpr int ovalBehindFeet = 6;    // Maximum sunward reach in logical pixels.

float ellipse(float u, float v)
{
    const float f = std::max(0.f, 1.f - u * u - v * v);
    return f * f;
}

// The smaller altitude of the projected sprite measures how much of its
// silhouette survives. Keep one layer at full weight during the MAX blend.
// All distances here are logical pixels, independent of the display density.
struct ShadowShape
{
    float silhouette = 1, oval{ };
    float cx{ }, cy{ }, ax{ }, ay{ }, length{ }, radius{ };

    ShadowShape(int bearing, float w, float h, float x, float y, float lift = 0)
    {
        const float bx = bearing / 8.f, by = shadowRise(bearing) / 32.f;
        const float scale = std::hypot(bx, by);
        const float thickness = by * std::min(h, w / scale);
        const float full = std::max(9.f, .16f * std::min(w, h));
        if (thickness >= full || h <= 0 || w <= 0) return;
        const float t = std::max(0.f, (thickness - 3.f) / (full - 3.f));
        silhouette = std::min(1.f, 2 * t);
        oval = std::min(1.f, 2 * (1 - t));
        ax = bx / scale;
        ay = by / scale;
        // Extend slightly behind planted feet, but never fill a leap's gap.
        const float behind = lift > 0 ? 0.f : std::min(.24f, ovalBehindFeet / h);
        cx = x + bx * (lift + h * (1 - behind) * .5f);
        cy = y + by * (lift + h * (1 - behind) * .5f);
        length = scale * h * (1 + behind) * .5f;
        radius = std::min({ 12.f, w * .45f, h * .32f });
    }

    float coverage(float x, float y) const
    {
        const float dx = x - cx, dy = y - cy;
        return oval * ellipse((dx * ax + dy * ay) / length, (dy * ax - dx * ay) / radius);
    }

    float halfWidth() const { return std::abs(ax) * length + ay * radius; }

    float halfHeight() const { return ay * length + std::abs(ax) * radius; }
};

ShadowShape fighterShadow(int bearing, const Environment::BattleFighter& actor)
{
    const auto [x, y] = actor.center();
    return { bearing, float(actor.image.source.w) / actor.image.scale, actor.reach() - actor.lift(), x, y,
        actor.lift() };
}

// The GPU projects these strips forward. The software renderer inverts
// the same geometry per scanline. Keep the shoes rigid up to the shins.
struct Stance
{
    float depth, span, sign, shoe, knee;

    explicit Stance(const std::array<std::array<float, 2>, 2>& feet) :
        depth(feet[0][1] - feet[1][1]),
        span(std::abs(feet[1][0] - feet[0][0])),
        sign(feet[1][0] < feet[0][0] ? -1.f : 1.f),
        shoe(std::min(3.f, .38f * span)),
        knee(std::max(13.f, depth + 8.f))
    {
    }
};

inline int clamp8(int x) { return std::clamp(x, 0, 255); }

inline int red(uint32_t v) { return int(v >> 16 & 255); }

inline int green(uint32_t v) { return int(v >> 8 & 255); }

inline int blue(uint32_t v) { return int(v & 255); }

inline uint32_t rgb(int r, int g, int b)
{
    // Most lit texels are already in range. Any negative channel or
    // overflow sets a bit above the low byte, even after the OR.
    if (unsigned(r | g | b) > 255)
    {
        r = clamp8(r);
        g = clamp8(g);
        b = clamp8(b);
    }
    return 0xff000000u | uint32_t(r << 16 | g << 8 | b);
}

inline int lerp8(int a, int b, int w) { return a + ((b - a) * w >> 8); }

inline uint32_t blend(uint32_t a, uint32_t b, int w)
{ return rgb(lerp8(red(a), red(b), w), lerp8(green(a), green(b), w), lerp8(blue(a), blue(b), w)); }

}    // namespace

// Keep the finished distance field alive with the visible frame while
// the material raster is being reused for the next page.
struct WorldCoast
{
    int x{ }, y{ }, width{ }, height{ };
    std::vector<uint8_t> distances;

    // A dry page still covers the actor's patch but has no distance field.
    const uint8_t* at(int u, int v) const
    { return distances.empty() ? nullptr : distances.data() + (v - y) * width + (u - x); }
};

namespace
{

double sunAngle(uint64_t ms) { return double(ms % 720000) * 6.283185307 / 720000 - 1.1; }

// Quantize only shadow projection, keeping illumination continuous. Rebuild
// the cached penumbra when the sun crosses the next bearing, never per tick.
int shadowBearing(const EnvironmentOptions& options, bool world)
{
    switch (options.light)
    {
    case Sunlight::Day: return 2;
    case Sunlight::Night: return -3;
    case Sunlight::Cycle: return int(std::lround(std::sin(sunAngle(options.fixedTime.value_or(SDL_GetTicks()))) * 8));
    default: return world ? 8 : -8;
    }
}

// A vertical pixel above a foot projects to (run, drop) on the ground.
// Looking back up the same ray adds the original pixel of height.
constexpr float shaftSlope(int bearing) { return 4.f * bearing / (32 + shadowRise(bearing)); }

// Retained samples must survive an in-place scroll. New samples are
// initialized once by the band that stamps them, or by copyMapArea.
struct Receiver
{
    uint32_t mirror, detail;
    uint8_t kind, shadow, distance, substrate;    // Water distance or packed turf joint.
    uint8_t lamp, beam, stone, lit, glimmer, glow, gloss, mirrorLight, pool;
    bool shelter : 1, pond : 1, fixture : 1, mirrorActor : 1, mirrorWall : 1, dune : 1, iceBank : 1, surfBelow : 1;
    uint8_t rimLight, apron, lake, sconce, deckShade;
    Finish finish;
    uint8_t shaft, skylight, heat, clearance;

    bool polished() const { return kind == Floor && gloss && !cloth(finish); }

    int reflectance(int rain) const { return kind == Paving && gloss ? std::min(255, gloss + (rain >> 2)) : gloss; }

    // Paving only needs a longer traveller patch where the actor can
    // obscure reflected window light. Test the terrain before stamping it.
    bool reflectsTraveller() const
    {
        return kind == Water || polished() || (kind == Cave && !caveFace(finish))
            || (kind == Paving && gloss && mirrorLight);
    }

    bool reflectsFighters(int rain) const
    { return kind == Water || caveFloor(finish) || polished() || (kind == Paving && gloss && rain); }

    // Use the same receiver for the GPU contact mask and software mirror.
    int fighterReflection(int power, int rain, const Fields& fields, int u, int v) const
    {
        if (kind == Water) return power;
        if (kind == Paving)
            power = power * rain >> 8;
        else if (caveFloor(finish))
            return power * std::min(128, fields.wetness(u + 12, v - 9)) >> 7;
        return power * reflectance(rain) / 255;
    }
};

bool carriesSurf(int k) { return k == Water || k == Lily || k == Road; }

bool raised(int k) { return k == Wall || k == Tree || k == Object || k == Person; }

// Both the GPU mask and the software pass subtract the same coverage.
// Only sunlit ochre receives a directional cast below ground.
float coveredSun(const Receiver& p, int shadow)
{
    const float cover = shadow / fullTerrainShadow;
    if (!p.shelter && !indoor(p.kind)) return cover;
    if (p.kind == Cave && p.finish == Finish::Ochre) return std::max(cover, 1.f - p.skylight / 255.f);
    return 1.f;
}

struct Imprint
{
    HdSample image;
    int x{ }, y{ }, kind{ }, rim{ };
    const Binding* binding{ };
    const CachedSprite* legacy{ };
    SDL_Rect bounds{ };
    bool sheltered{ }, fixture{ }, mounted{ }, naturalWater{ };
    Finish finish{ };
    WindowLight window;
    int order = -1, sole = -1, maskStep{ };
    uint8_t footLight{ }, footHeat{ }, roomLight{ };
    const Surface* profile{ };
    std::vector<int16_t> frameContact;

    // Sample the center of a material cell, even for a downscaled atlas.
    int texel(int i) const { return (2 * i + 1) * image.scale / (2 * K); }

    const uint32_t* scanline(int v) const
    { return argbRow(image.image.get(), image.source.y + texel(v)) + image.source.x; }

    const uint32_t* maskRow(const Kit& kit, int v) const
    {
        if (!binding || !binding->mask[2]) return nullptr;
        const auto [x, y, w, h] = binding->mask;
        return argbRow(kit.masks.get(), y + v * h / bounds.h) + x;
    }

    int materialAt(const uint32_t* mask, int u) const
    {
        if (!mask) return kind;
        return blue(mask[maskStep ? u * maskStep : u * binding->mask[2] / bounds.w]);
    }

    bool shelters(int k) const { return indoor(k) || (raised(kind) && (sheltered || k == Wall)); }

    bool covered(int u, int v) const { return legacy->coverage[(v / K) * legacy->surface->w + u / K]; }

    // Actors and animated events change silhouette from frame to frame.
    // Only wide events need individual columns. People share a single sole.
    void frameFootprint(bool world)
    {
        const int w = bounds.w, h = bounds.h;
        const int threshold = std::max(1, image.source.w / 66);
        for (sole = h - 1; sole > 0; --sole)
        {
            const auto* line = scanline(sole);
            int hits = 0;
            for (int i = 0; i < image.source.w && hits < threshold; ++i) hits += (line[i] >> 24) >= 155;
            if (hits >= threshold) break;
        }
        if (kind != Object || (!world && w <= h)) return;
        frameContact.assign(w, -1);
        for (int u = 0; u < w; ++u)
        {
            const int sx = texel(u);
            for (int v = h - 1; v >= 0; --v)
                if ((scanline(v)[sx] >> 24) >= 127)
                {
                    frameContact[u] = std::min(baseline(), v + 3 * K);
                    break;
                }
        }
    }

    int baseline() const { return std::max(0, sole - std::min(bounds.h / 16, 4 * K)); }

    bool locate(bool world)
    {
        if (legacy)
        {
            const auto* base = legacy->surface.get();
            if (!base || legacy->coverage.size() != size_t(base->w) * base->h) return false;
            const int adjust = base->format == SDL_PIXELFORMAT_INDEX8;
            if (adjust && base->w <= 1 && base->h <= 1) return false;
            bounds
                = { (x - legacy->anchorX + adjust) * K, (y - legacy->anchorY + adjust) * K, base->w * K, base->h * K };
            return true;
        }
        bounds = { (x - image.x) * K, (y - image.y) * K, image.source.w * K / image.scale,
            image.source.h * K / image.scale };
        if (bounds.w < 1 || bounds.h < 1) return false;
        // Registered art normally samples one or two mask texels per cell.
        // Connected variants can require fractional remapping.
        if (binding && binding->mask[2] && binding->mask[2] % bounds.w == 0) maskStep = binding->mask[2] / bounds.w;
        if (mounted || !raised(kind) || (binding && (binding->flat || binding->dune))) return true;
        if (binding && binding->surface.sole >= 0)
        {
            // A cropped frame cannot index the full canvas contact or pane.
            if (binding->surface.size == std::array{ bounds.w, bounds.h })
            {
                profile = &binding->surface;
                sole = profile->sole;
            }
            else
                window = { };
        }
        else if (kind == Person || (kind == Object && binding && binding->surface.family == "events"))
            frameFootprint(world);
        return true;
    }

    // The same authored mask drives the visible paper and its mirror.
    uint8_t transmitted(const Kit& kit, int u, int v) const
    {
        if (window.source != WindowSource::Room || !profile) return 0;
        const auto& mask = profile->pane;
        const int value = blue(argbRow(kit.panes.get(), mask[1] + v)[mask[0] + u]);
        return uint8_t(value * window.power / 255);
    }
};

struct Grid
{
    int width{ }, height{ }, originX{ }, originY{ };
    int first{ }, last{ }, firstX{ }, lastX{ };
    int bearing{ };
    bool world{ }, details{ };
    std::span<Receiver> pixels;
    std::span<uint32_t> terrain;

    bool inside(int x, int y) const { return x >= firstX && x < lastX && y >= first && y < last; }

    Receiver& pixel(int x, int y) { return pixels[y * width + x]; }

    const Receiver& pixel(int x, int y) const { return pixels[y * width + x]; }

    // Stamp only onto surviving pixels of the intended material. Any
    // subsequent foreground draw owns the pixel and clears its decoration.
    void accent(const Kit& kit, int index, int cx, int cy, int size, int on)
    {
        const int left = cx - size / 2, top = cy - size / 2;
        const int start = std::max(firstX - left, 0), end = std::min(lastX - left, size);
        if (start >= end) return;
        for (int v = std::max(0, first - top); v < std::min(size, last - top); ++v)
        {
            const int y = top + v;
            const auto* src
                = argbRow(kit.accents.get(),
                      (index / atlas::accentSide) * atlas::accentSize + (2 * v + 1) * (atlas::accentSize / 2) / size)
                + (index % atlas::accentSide) * atlas::accentSize;
            for (int u = start; u < end; ++u)
            {
                const int x = left + u;
                auto& p = pixel(x, y);
                const bool mounted = on == Wall || on == Object;
                if (p.kind != on && !(on == Object && ground(p.kind) && !p.shelter)) continue;
                if (p.stone || (p.shelter && !mounted) || p.fixture) continue;
                if (on == Soil && p.finish == Finish::Marsh) continue;    // No dry gravel on the water.
                auto color = src[(2 * u + 1) * (atlas::accentSize / 2) / size];
                if ((color >> 24) > 16)
                {
                    p.detail = color;
                    p.fixture = uint8_t(mounted);
                }
            }
        }
    }

    // Candidate positions live on a jittered grid in projected world space.
    // Evaluate the full extent of a decal even if its center is off screen.
    void scatter(const Kit& kit)
    {
        const int size = world ? 22 : 33;
        const int spacing = size * 3;
        // Keep the jitter grid anchored in map space. A thin exposed
        // strip only needs nearby candidates, including one cell of jitter.
        const int x0 = ((originX + firstX) / spacing - 2) * spacing, y0 = ((originY + first) / spacing - 2) * spacing;
        for (int y = y0; y < originY + last + size; y += spacing)
            for (int x = x0; x < originX + lastX + size; x += spacing)
            {
                const uint32_t seed = visualHash(uint32_t(x) * 35969u + uint32_t(y) * 571u);
                const int cx = x + int((seed & 255) * spacing / 256) - originX;
                const int cy = y + int(((seed >> 8) & 255) * spacing / 256) - originY;
                if (cx < firstX - size || cx >= lastX + size || cy < first - size || cy >= last + size) continue;
                const int choice = int(seed >> 24);
                if (choice < 171) accent(kit, 8 + int((seed >> 18) % 6), cx, cy, size + int((seed >> 17) % 13), Grass);
                // At world scale the gray gravel breaks into isolated
                // pixels above the dunes. Keep it in sandy courtyards.
                if (!world && choice < 45) accent(kit, 14, cx, cy, size, Sand);
                if (choice > 222) accent(kit, 15, cx, cy, size, Snow);
                if (choice > 167) accent(kit, 14, cx, cy, size + 7, Soil);
            }
    }

    void emitter(int cx, int cy, int r, int foot, bool lantern, int power = 255, bool sconce = false)
    {
        for (int y = std::max(first, cy - r); y < std::min(last, cy + r); ++y)
            for (int x = std::max(firstX, cx - r); x < std::min(lastX, cx + r); ++x)
            {
                const float dd = float((x - cx) * (x - cx) + (y - cy) * (y - cy)) / (r * r);
                if (dd > 1) continue;
                auto& p = pixel(x, y);
                // A mounted torch casts across adjoining wall pieces even
                // when those pictures come later in the original sort.
                auto& level = lantern ? p.glow : sconce ? p.sconce : p.lamp;
                const int energy = int(254 * (1 - dd) * (1 - dd) / (1 + 6 * dd)) * power / 255;
                // Neighbouring flames overlap without turning whole rows of
                // votives into a single solid band of clipped color.
                level = uint8_t(lantern ? clamp8(level + energy) : level + (255 - level) * energy / 255);
            }
        // Isometric ground foreshortens the pool beneath the flame. Defer
        // the receiver test until all foreground objects have been placed.
        const int floor = foot - 3 * K;
        for (int y = std::max(first, floor - r / 2); y < std::min(last, floor + r / 2); ++y)
            for (int x = std::max(firstX, cx - r); x < std::min(lastX, cx + r); ++x)
            {
                const float d = float((x - cx) * (x - cx) + 4 * (y - floor) * (y - floor)) / (r * r);
                if (d >= 1) continue;
                auto& p = pixel(x, y);
                const float energy = lantern ? 200.f : 126.f;
                p.pool = uint8_t(clamp8(p.pool + int(energy * (1 - d) * (1 - d) / (1 + 6 * d)) * power / 255));
            }
        // A lamp's specular image is a broken vertical column on water and
        // polished floors. Strength falls off around the mirrored flame.
        const int reflected = foot + std::max(0, foot - cy);
        for (int y = std::max(first, foot); y < std::min(last, reflected + r * 2); ++y)
            for (int x = std::max(firstX, cx - r / 3); x < std::min(lastX, cx + r / 3); ++x)
            {
                const float u = float(x - cx) / r, v = float(y - reflected) / r;
                const float d = u * u * 12 + v * v * .32f;
                if (d >= 1) continue;
                auto& p = pixel(x, y);
                p.glimmer = uint8_t(std::max(int(p.glimmer), int(254 * (1 - d) / (1 + 10 * d)) * power / 255));
            }
    }

    void projectPane(const Imprint& pane, const Fields& f)
    {
        const bool warm = pane.window.source == WindowSource::Room;
        const int cx = pane.x * K, cy = (pane.y - 6) * K, slope = pane.binding->slope;
        const int span = std::min(89 + std::abs(bearing) * 3, pane.window.reach + 7) * K;
        const int side = std::clamp(160 - 13 * slope * bearing, 44, 256);
        const int power = side * pane.window.power / 256;
        if (!warm && !power) return;
        const int halfWidth = warm ? 14 * K + span / 4 : iso::stepY * K;
        // Work back from the receiver into the panel's two isometric
        // axes. Neighbouring windows meet every 18 by 9 logical pixels.
        for (int y = std::max(first, cy - halfWidth / 2); y < std::min(last, cy + (span + halfWidth + 1) / 2); ++y)
        {
            const int down = 2 * (y - cy);
            for (int twice = -2 * halfWidth; twice < 2 * halfWidth; ++twice)
            {
                const int along = twice >> 1;
                const int depth = down - along;
                if (depth < 0 || depth >= span) continue;
                const int x = cx + slope * (twice - down);
                if (!inside(x, y)) continue;
                auto& p = pixel(x, y);
                if (warm)
                {
                    // A diffuse projection broadens away from the sill.
                    // Feather the ends, preserving a continuous pool where
                    // adjacent bays overlap.
                    const int width = 6 * K + depth / 4;
                    const int t = std::clamp(256 * (8 * K + width - std::abs(along)) / width, 0, 256);
                    const int edge = t * t * (768 - 2 * t) >> 16;
                    const int spill = (pane.window.power * edge >> 8) * (span - depth) / span;
                    p.pool = uint8_t(std::max(int(p.pool), spill));
                    continue;
                }
                if (depth < 3 * K) continue;
                const int u = x + originX, v = y + originY;
                const int fade = std::min({ 226, (depth - 3 * K) * 6, (span - depth) * 3 });
                const int bars = std::min(halfWidth - std::abs(along), std::abs(along));
                const int rail = std::abs(depth % (23 * K) - 11 * K);
                const int paneLight = std::min({ 236, 51 + bars * 43, 107 + rail * 24 });
                const int cloud = f.cloud[Fields::at((u + 2 * slope * v) / 2, v + u / 5)];
                const int leaf = f.canopy[Fields::at(u + v, v - u / 3)];
                const int light = (paneLight * fade >> 8) * (power * clamp8(cloud + leaf / 2 + 26) >> 8) >> 8;
                p.beam = uint8_t(std::max(int(p.beam), light));
            }
        }
    }

    // Break each opening into a sloping pool on the floor and a narrower
    // bundle of rays above it. Cache coverage, not the sun color or time.
    void skylight(const Opening& source, const Fields& f)
    {
        const int cx = iso::x(source.i, source.j) * K - originX;
        const int cy = (iso::y(source.i, source.j) + iso::groundCenterY) * K - originY;
        const int radius = std::min(142, 26 + source.radius * 14) * K;
        if (cy - radius * 2 >= last || cy + radius <= first || cx + radius * 2 < 0 || cx - radius * 2 >= width) return;
        const uint32_t seed = visualHash(source.i * 217 + source.j);
        const float slope = shaftSlope(bearing);
        const int power = std::min(255, 60 + source.radius * 36);
        const bool slate = source.floor == Finish::Slate;
        const auto face = slate ? Finish::SlateFace : Finish::OchreFace;
        // Follow the shaft upwards from its pool. A second passage can be
        // visible immediately beyond a narrow strip of black ceiling. It
        // belongs to another chamber, even when both floors use the same ID.
        int length = std::min(208 * K, radius * 2);
        for (int d = std::max(0, cy - height + 1); d < length && d <= cy; ++d)
        {
            const int x = cx - int(std::lround(d * slope));
            if (unsigned(x) >= unsigned(width)) continue;
            const auto kind = pixel(x, cy - d).kind;
            if (kind == None || kind == Wall) length = d;
        }
        const float inv = 1.f / radius;
        for (int y = std::max(first, cy - length); y < std::min(last, cy + radius); ++y)
        {
            const int dy = y - cy;
            const int half = std::max(12 * K, radius / 2 + dy / 6);
            const int axis = cx + int(std::lround(dy * slope));
            for (int x = std::max(0, cx - radius * 2); x < std::min(width, cx + radius * 2); ++x)
            {
                auto& p = pixel(x, y);
                if (p.finish != source.floor && p.finish != face) continue;
                const int dx = x - cx, u = x + originX, v = y + originY;
                const float a = dx * inv, b = (2 * dy - dx * slope * .62f) * inv;
                const float footprint = 1 - a * a - 2.5f * b * b;
                const float broad = 1 - .50f * a * a - 1.04f * b * b;
                if (broad > 0)
                {
                    const int cloud = f.cloud[Fields::at(u / 2 + v, v - u / 4)];
                    const int patch = f.canopy[Fields::at(u / 2 + v, v * 2 + u / 2)];
                    const float core = std::max(0.f, footprint);
                    const int energy = int(power * (broad * broad * .31f + core * core * .85f));
                    const int value = energy * std::clamp(cloud + patch + 72, 112, 302) >> 8;
                    p.skylight = uint8_t(std::max(int(p.skylight), clamp8(value)));
                }
                // Damp slate chambers collect spring light at ground level.
                // No vertical cone, even where the wet stone catches the sky.
                if (slate || dy > radius / 8 || std::abs(x - axis) >= half) continue;
                const int line = int((dx - dy * slope) * 128 / half);
                const int split = f.cloud[Fields::at(2 * line + int(seed & 255), v / 8)];
                const int fine = f.mist[Fields::at(6 * line, v / 5)];
                const int edge = std::max(0, 256 - line * line / 64);
                const int taper = std::min({ 256, (length + dy) * 6, (radius / 8 - dy) * 3 });
                const int scatter = clamp8(48 + split + fine / 2);
                const int ray = ((edge * edge >> 8) * taper >> 8) * scatter * power >> 16;
                p.shaft = uint8_t(std::max(int(p.shaft), ray));
            }
        }
    }

    void villageLight(int cx, int cy)
    {
        emitter(cx, cy, 21 * K, cy + 9 * K, true);
        for (int v = -3; v <= 3; ++v)
            for (int u = -2; u <= 2; ++u)
            {
                const int x = cx + u, y = cy + v;
                if (!inside(x, y)) continue;
                auto& p = pixel(x, y);
                if (p.kind != Object) continue;
                const int opacity = std::max(0, 300 - 36 * u * u - 18 * v * v);
                p.lit = uint8_t(clamp8(u == 0 || v == 0 ? opacity / 2 : opacity));
            }
    }

    // A dune is a sloping landform. Sweep its footprint down-sun with
    // decreasing strength, avoiding disconnected upright sprite shadows.
    void duneShadow(const Imprint& item)
    {
        const auto [left, top, w, h] = item.bounds;
        // The lee of a wide ridge can extend farther than its height.
        const int margin = (w + h) / 3;
        if (top >= last || top + h + margin / 3 < first || left >= lastX + margin || left + w + margin < firstX) return;
        for (int v = 0; v < h; ++v)
        {
            const auto* line = item.scanline(v);
            int start = 0, end = w;
            while (start < end && (line[item.texel(start)] >> 24) < 128) ++start;
            while (end > start && (line[item.texel(end - 1)] >> 24) < 128) --end;
            if (end == start) continue;
            const int slope = 2 * std::min(v, h - v);
            const int span = end - start;
            const int reach = (slope + span) / 3;
            // Only the lee of the dune is in shadow. Starting at its
            // outline would leave a dark ring on the sun-facing sand.
            const int crest = span * std::abs(bearing) / 18;
            const int first = start + (bearing > 0 ? crest : 0);
            const int last = end - (bearing < 0 ? crest : 0);
            const int strength = std::min({ 236, slope * 10, span * 6 });
            for (int step = 0; step <= 12; ++step)
            {
                const int dx = reach * bearing * step / 96, dy = reach * step / 36;
                const int y = top + v + dy;
                if (y < this->first || y >= this->last) continue;
                const int shade = strength * (207 - step * step) >> 8;
                for (int x = std::max(firstX, left + first + dx); x < std::min(lastX, left + last + dx); ++x)
                {
                    auto& p = pixel(x, y);
                    const int fromCrest = (bearing < 0 ? left + last + dx - x : x - left - first - dx);
                    p.shadow = uint8_t(std::max(shade * std::min(14, fromCrest) / 14, int(p.shadow)));
                }
            }
        }
    }

    void projectPerson(const Imprint& item)
    {
        const auto [left, top, w, h] = item.bounds;
        const int foot = item.sole, base = top + foot;
        const int rise = shadowRise(bearing), reach = foot * bearing / 8;
        const int rows = foot * rise / 32 + 1;
        if (!foot) return;
        const ShadowShape shape(bearing, float(w) / K, float(foot) / K, float(w) / (2 * K), 0);
        const int pad = shape.oval ? ovalBehindFeet * K : 0;
        const int above = shape.oval ? int(std::ceil(K * (shape.halfHeight() - shape.cy))) : 0;
        const int below = shape.oval ? std::max(rows, int(std::ceil(K * (shape.cy + shape.halfHeight())))) : rows;
        if (base + below + 2 <= first || base - above - 2 >= last) return;

        // NPCs and world travellers go through the page's 7 x 5 filter.
        // A scene player arrives after that pass. Filter only its silhouette
        // in sprite space so clipping the patch cannot change an edge.
        const bool moving = !item.binding;
        const int origin = left + std::min(0, reach) - pad, pitch = w + std::abs(reach) + 2 * pad;
        std::vector<uint8_t> mask;
        if (moving) mask.resize(size_t(pitch) * (above + below));
        auto deposit = [&](int x, int y, uint8_t value)
        {
            auto& shade = moving ? mask[(y - base + above) * pitch + x - origin] : pixel(x, y).shadow;
            shade = std::max(shade, value);
        };
        if (shape.oval)
            for (int v = -above; v < below; ++v)
                for (int u = 0; u < pitch; ++u)
                {
                    if (!moving && !inside(origin + u, base + v)) continue;
                    const float alpha = shape.coverage((origin + u - left + .5f) / K, (v + .5f) / K);
                    if (alpha > 0) deposit(origin + u, base + v, uint8_t(fullTerrainShadow * alpha));
                }
        for (int z = 0; shape.silhouette && z <= foot; ++z)
        {
            const int y = base + z * rise / 32, x = left + z * bearing / 8;
            if (!moving && (y < first || y >= last)) continue;
            const auto* src = item.scanline(foot - z);
            const float opacity
                = fullTerrainShadow / 255.f * shape.silhouette * characterShadowOpacity(float(z) / foot);
            const int start = moving ? 0 : std::max(0, firstX - x);
            const int end = moving ? w : std::min(w, lastX - x);
            for (int u = start; u < end; ++u)
            {
                const auto alpha = src[item.texel(u)] >> 24;
                deposit(x + u, y, uint8_t(alpha * opacity));
            }
        }
        if (!moving) return;
        for (int y = std::max(first, base - above - 2); y < std::min(last, base + below + 2); ++y)
        {
            const int begin = std::max(0, y - base + above - 2), end = std::min(above + below, y - base + above + 3);
            int sum = 0;
            for (int u = -3; u < pitch + 3; ++u)
            {
                for (int v = begin; v < end; ++v)
                {
                    if (u + 3 < pitch) sum += mask[v * pitch + u + 3];
                    if (u >= 4) sum -= mask[v * pitch + u - 4];
                }
                if (!inside(origin + u, y)) continue;
                auto& shade = pixel(origin + u, y).shadow;
                shade = std::max(shade, uint8_t(sum / 35));
            }
        }
    }

    // A diagonal step across both axes leaves a one-pixel gap along a wall.
    void cast(int x, int y, uint8_t shade, bool bridge)
    {
        if (inside(x, y)) pixel(x, y).shadow = std::max(pixel(x, y).shadow, shade);
        if (bridge && inside(x, y - 1)) pixel(x, y - 1).shadow = std::max(pixel(x, y - 1).shadow, shade);
    }

    void project(const Imprint& item, const Kit& kit)
    {
        const auto* binding = item.binding;
        const auto [left, top, w, h] = item.bounds;
        if (top >= last || top + 3 * h < first || left >= lastX + h || left + w + h < firstX) return;
        const int kind = item.kind;
        const auto& contact = item.profile ? item.profile->contact : item.frameContact;
        const bool wall = kind == Wall, broad = kind == Object && !contact.empty();
        if (kind == Person) projectPerson(item);
        // The cached shadow filter softens this short, directionless footprint.
        // The moving player also needs contact on rocks outside a sunbeam.
        if (item.sheltered && item.sole && (kind == Person || (binding && kind == Object)))
        {
            const int cx = left + w / 2, cy = top + item.sole;
            const int rx = std::min(w / 2, kind == Person ? 11 * K : 22 * K);
            const int ry = std::min({ rx / 2, h / 2, 5 * K });
            if (ry)
                for (int y = std::max(first, cy - ry); y < std::min(last, cy + ry); ++y)
                    for (int x = std::max(firstX, cx - rx); x < std::min(lastX, cx + rx); ++x)
                    {
                        auto& p = pixel(x, y);
                        if (p.kind != Floor && p.kind != Cave) continue;
                        if (!binding && !caveFloor(p.finish)) continue;
                        const int dx = x - cx, dy = y - cy;
                        const int shade = 164 - 164 * dx * dx / (rx * rx) - 164 * dy * dy / (ry * ry);
                        p.shadow = uint8_t(std::max(int(p.shadow), shade));
                    }
        }
        const bool longShadow = kind == Person || kind == Tree || wall;
        // Include off-strip columns only on the side that can cast
        // shadows into this band. Reflections stay in their own column.
        const int reach = h * bearing / (longShadow ? 8 : 10);
        const int u0 = std::max(0, firstX - left - std::max(0, reach));
        const int uniformFoot = item.baseline();
        const int u1 = std::min(w, lastX - left - std::min(0, reach));
        const auto [faceStart, faceHeight] = item.profile ? item.profile->face : std::array<int, 2>{ };
        if (faceHeight)
        {
            // Project a straight 18x9 wall bay solely from its front baseline so
            // overhanging roof eaves and hidden side returns never double-shade
            // adjacent bays or drop phantom roof shadows behind the wall.
            constexpr int span = wallSpan;
            const int base0 = contact[faceStart];
            const int sign = contact[faceStart + span - 1] > base0 ? 1 : -1;
            const int rise = shadowRise(bearing);
            const int minBase = top + std::min(base0, base0 + (sign * span) / 2);
            const int maxBase = top + std::max(base0, base0 + (sign * span) / 2);
            const int begin = std::max(1, ((first - maxBase) * 32 + rise - 1) / rise);
            const int end = std::min(faceHeight, ((last - minBase + 1) * 32 - 1) / rise);
            for (int elevation = begin; elevation <= end; ++elevation)
            {
                const int dx = elevation * bearing / 8, dy = elevation * rise / 32;
                const bool bridge = dx != (elevation - 1) * bearing / 8 && dy != (elevation - 1) * rise / 32;
                const uint8_t shade = uint8_t(std::max(64, 158 - elevation / 4));
                const bool checkHole = elevation < faceHeight - 9 * K;
                const int xBase = left + faceStart + dx;
                const int i0 = std::max(0, firstX - xBase);
                const int i1 = std::min(span, lastX - 1 - xBase);
                for (int i = i0; i <= i1; ++i)
                {
                    if (checkHole)
                    {
                        const int ui = faceStart + std::clamp(i, 1, span - 2);
                        const int rowY = contact[ui] - elevation;
                        if (rowY < 0) continue;
                        if ((item.scanline(rowY)[item.texel(ui)] >> 24) < 127) continue;
                    }
                    cast(xBase + i, top + base0 + (sign * i) / 2 + dy, shade, bridge);
                }
            }
        }
        for (int u = u0; u < u1; ++u)
        {
            const int base = contact.empty() ? uniformFoot : contact[u], x = left + u, level = top + base;
            if (base < 1 || level >= last || level + (wall ? 2 * base + 1 : base) < first) continue;
            const int sx = item.texel(u);
            if (!faceHeight && kind != Person)
            {
                const int rise = shadowRise(bearing), run = broad ? 48 : 32;
                const int begin = std::max(1, ((first - level) * run + rise - 1) / rise);
                const int end = std::min(base, ((last - level + 1) * run - 1) / rise);
                const int denom = longShadow ? 8 : 10;
                for (int elevation = begin; elevation <= end; ++elevation)
                {
                    if ((item.scanline(base - elevation)[sx] >> 24) < 127) continue;
                    const int dx = elevation * bearing / denom;
                    const int dy = elevation * rise / run;
                    const uint8_t shade = uint8_t(std::max(
                        wall ? 64 : 78, wall ? 158 - elevation / 4 : (world && broad ? 177 : 196) - elevation / 3));
                    const bool bridge
                        = wall && dx != (elevation - 1) * bearing / denom && dy != (elevation - 1) * rise / run;
                    cast(x + dx, level + dy, shade, bridge);
                }
            }
            if (x < firstX || x >= lastX) continue;
            const int from = std::max(1, wall ? (first - level) / 2 : first - level);
            const int to = std::min(base, last - level - 1);
            for (int elevation = from; elevation <= to; ++elevation)
            {
                const uint32_t color = item.scanline(base - elevation)[sx];
                if ((color >> 24) < 127) continue;
                // A polished floor returns a short, muted reflection. The
                // sloping bank permits a longer image in the water. Fill the
                // projected interval to avoid a comb pattern on slanted walls.
                const int y = top + base + elevation;
                const int strength = std::max(85, 248 - elevation / 2);
                const uint32_t mirror = (color & 0xffffffu) | (uint32_t(strength) << 24);
                auto reflect = [&](Receiver& p)
                {
                    p.mirror = mirror;
                    p.mirrorLight = item.transmitted(kit, u, base - elevation);
                    p.mirrorActor = kind == Person;
                    p.mirrorWall = wall;
                };
                if (y >= first && y < last)
                {
                    auto& p = pixel(x, y);
                    if (!p.stone && (!wall || p.kind != Water)) reflect(p);
                }
                if (wall)
                    for (int j = std::max(first, y + elevation); j < std::min(last, y + elevation + 2); ++j)
                    {
                        auto& p = pixel(x, j);
                        if (p.kind == Water) reflect(p);
                    }
            }
        }
    }

    void stampSurface(const Imprint& item, const Kit& kit)
    {
        const auto [left, top, w, h] = item.bounds;
        const auto* binding = item.binding;
        const int reach = binding && binding->bridge ? 6 * K : 0;
        // A plank outside a strip can still cast into it. Read the
        // source pixel and clip writes to the owned rectangle.
        const int side = reach ? std::abs(bearing / 2) : 0;
        const int x0 = std::max(left, firstX - side), x1 = std::min(left + w, lastX + side);
        const int y0 = std::max(top, first - reach), y1 = std::min(top + h, last);
        if (x0 >= x1 || y0 >= y1) return;
        const auto& image = item.image;
        const int kind = item.kind;
        const bool relief = world && binding && binding->relief[2] == w && binding->relief[3] == h;
        const uint8_t gloss = binding ? binding->surface.gloss : 0;
        for (int y = y0; y < y1; ++y)
        {
            const int sy = image.source.y + item.texel(y - top);
            const auto* src = argbRow(image.image.get(), sy) + image.source.x;
            const auto* response
                = relief ? argbRow(kit.relief.get(), binding->relief[1] + y - top) + binding->relief[0] : nullptr;
            const auto* mask = item.maskRow(kit, y - top);
            auto* out = y < first ? nullptr : &pixel(0, y);
            for (int x = x0; x < x1; ++x)
            {
                const int u = item.texel(x - left);
                const uint32_t c = src[u];
                if ((c >> 24) < (kind == None ? 1u : 128u)) continue;
                if (reach)
                {
                    // A plank can cast into the following band. Sample its
                    // upstream pixels but only write to our own destination.
                    const int dx = x + bearing / 2;
                    for (int offset : { 2 * K, 4 * K, 6 * K })
                        if (inside(dx, y + offset))
                        {
                            auto& level = pixel(dx, y + offset).deckShade;
                            if (level < 3) ++level;
                        }
                    if (y < first || x < firstX || x >= lastX) continue;
                }
                const int k = item.materialAt(mask, x - left);
                auto& p = out[x];
                // Some of the contour pieces contain opaque black ceiling
                // beside real rock. Inspect only the registered source
                // sample, never the composited screen or an actor's pixels.
                if (caveFace(item.finish) && std::max({ red(c), green(c), blue(c) }) <= 4)
                {
                    p = { };
                    continue;
                }
                // A traveller can hide land or water. Its silhouette
                // must not move the shoreline underneath it.
                if (world && k == Person && p.kind != Person) p.surfBelow = carriesSurf(p.kind);
                p.kind = uint8_t(k < Count ? k : None);
                p.finish = item.finish;
                if (!binding && k == Person)
                {
                    p.skylight = item.footLight;
                    p.heat = item.footHeat;
                }
                // Solid walls drawn in front block diffuse light from the
                // lamps behind them. A torch mounted later still lights its
                // own wall. Window transmission is tracked separately.
                if (k == Wall && !world) p.lamp = 0;
                if (ground(k))
                {
                    p.substrate = p.kind;
                    if (world) terrain[y * width + x] = c;
                }
                p.pond = binding && binding->pond && !item.naturalWater && k == Water;
                p.dune = binding && binding->dune;
                p.iceBank = k == Rock && binding && binding->iceBank;
                p.stone = 0;
                p.detail = 0;
                p.fixture = 0;
                // Room fill belongs only to the surviving surface sample.
                // Lamp spill (glow) deliberately survives later draw calls.
                p.lit = item.roomLight ? uint8_t(item.roomLight * std::min(256, green(c) + 72) >> 10) : 0;
                p.gloss = gloss;
                p.rimLight = p.apron = p.lake = 0;
                if (!world && k == Person && item.sheltered)
                {
                    // A one-pixel step toward the opening picks up exposed
                    // shoulders and hair without tracing a full outline.
                    const int dx = u - int(std::lround(shaftSlope(bearing) * image.scale));
                    const int above = sy - image.scale;
                    p.rimLight = above < image.source.y || unsigned(dx) >= unsigned(image.source.w) ?
                        255 :
                        255 - (argbRow(image.image.get(), above)[image.source.x + dx] >> 24);
                }
                if (response)
                {
                    const auto channels = response[x - left];
                    p.rimLight = uint8_t(red(channels));
                    p.lake = uint8_t(blue(channels));
                    if (p.substrate == Grass || p.substrate == Snow || p.substrate == Sand)
                        p.apron = uint8_t(green(channels));
                }
                if (item.window.source == WindowSource::Room)
                    p.lit = std::max(p.lit, item.transmitted(kit, x - left, y - top));
                p.shelter = !world && item.shelters(k);
            }
        }
    }

    void stamp(const Imprint& item, const Kit& kit)
    {
        const auto [left, top, w, h] = item.bounds;
        // A classic sprite can still hide the HD ground behind it.
        if (item.legacy)
        {
            for (int y = std::max(first, top); y < std::min(last, top + h); ++y)
                for (int x = std::max(firstX, left); x < std::min(lastX, left + w); ++x)
                    if (item.covered(x - left, y - top)) pixel(x, y) = { };
            return;
        }
        const auto* binding = item.binding;
        const int px = item.x, py = item.y, kind = item.kind;
        if (binding && binding->dune)
            duneShadow(item);
        else if (item.sole >= 0)
            project(item, kit);
        if (binding && binding->radius && (!binding->lantern || item.fixture))
            emitter((px + binding->lightX) * K, (py + binding->lightY) * K, binding->radius * K, py * K,
                binding->lantern != 0, binding->power, binding->sconce);
        if (item.window.source != WindowSource::Blocked) projectPane(item, kit.fields);
        stampSurface(item, kit);
        if (item.fixture)
            accent(kit, binding->lantern - 1, (px + binding->lightX) * K, (py + binding->lightY) * K,
                (kind == Object ? 21 : 26) * K, kind == Object ? Object : Wall);
        if (world && binding && binding->settlement)
            for (auto [dx, dy] : binding->lights) villageLight((px + dx) * K, (py + dy) * K);
        if (item.rim) rim(kit, item.rim, px, py);
    }

    void rim(const Kit& kit, int slot, int px, int py)
    {
        static_assert(atlas::density % K == 0);
        constexpr int stride = atlas::density / K;
        const int left = (px - iso::groundAnchorX) * K, top = (py - iso::groundAnchorY) * K;
        const int start = std::max(0, firstX - left), end = std::min(iso::tileWidth * K, lastX - left);
        if (start >= end) return;
        for (int v = std::max(0, first - top); v < std::min(iso::tileHeight * K, last - top); ++v)
        {
            const auto* src
                = argbRow(kit.rims.get(), (slot / atlas::rimCols) * atlas::rimHeight + v * stride + stride / 2)
                + (slot % atlas::rimCols) * atlas::rimWidth;
            for (int u = start; u < end; ++u)
            {
                const uint32_t color = src[u * stride + stride / 2];
                if (!(color >> 24)) continue;
                auto& p = pixel(left + u, top + v);
                p.stone = uint8_t(color >> 24);
                p.mirror = color;
                p.kind = Paving;
                p.pond = 0;
            }
        }
    }
};

struct Region : Grid
{
    // Absolute logical coordinates survive underlay copies and actor crops.
    struct Halo
    {
        int x, y, radius, power;
        bool flame;
    };

    // Keep the single traveller's sole in material coordinates. Relighting a
    // cached page can cross dusk without restamping or growing the pixel grid.
    SDL_Rect traveller{ };

    void rememberTraveller(const Imprint& actor)
    {
        traveller = actor.bounds;
        traveller.h = actor.sole;
    }

    std::vector<Halo> halos;
    bool blossoms{ }, autumn{ };
    Interiors interiors;
    std::shared_ptr<const CaveField> cave;
    std::unique_ptr<Receiver[]> material;
    size_t materialCapacity{ };
    std::vector<uint8_t> blur, clearance;

    void sizeMaterial()
    {
        static_assert(std::is_trivially_default_constructible_v<Receiver>);
        const size_t count = size_t(width) * height;
        if (count > materialCapacity)
        {
            material = std::make_unique_for_overwrite<Receiver[]>(count);
            materialCapacity = count;
        }
        pixels = { material.get(), count };
    }

    // Distance in the high nibble, nearest material in the low nibble.
    // Keep both sides until the vertical sweep resolves the nearest joint.
    struct Turf
    {
        // Bank low bit distinguishes open water from pond rims. Track
        // natural shore separately so surf fades continuously past a pier.
        uint8_t grass, other, bank, natural = 255;

        void extend(Turf from, int cost = 1)
        {
            grass = uint8_t(std::min(int(grass), from.grass + 16));
            other = uint8_t(std::min(int(other), from.other + 16));
            bank = uint8_t(std::min(int(bank), from.bank + 2));
            natural = uint8_t(std::min(int(natural), from.natural + cost));
        }
    };

    std::vector<Turf> turf;
    std::shared_ptr<WorldCoast> coast;
    std::vector<uint32_t> soil;
    std::vector<Imprint> items, previous;

    struct Filter
    {
        uint8_t shadow, distance;
    };

    std::vector<Filter> filtered;
    bool retain{ };
    SDL_Point shift{ };
    SDL_Rect overlap{ };
    std::vector<SDL_Rect> changed;

    uint8_t shadowAt(int x, int y) const
    {
        // Scrolling terrain retains the raw stamps separately from the
        // penumbra. A cropped underlay already has it in the receiver.
        return filtered.empty() ? pixel(x, y).shadow : filtered[y * width + x].shadow;
    }

    void copyLighting(const Region& src)
    {
        bearing = src.bearing;
        details = src.details;
        halos = src.halos;
        blossoms = src.blossoms;
        autumn = src.autumn;
        interiors.cavern = src.interiors.cavern;
        interiors.rockVoid = src.interiors.rockVoid;
        interiors.underground = src.interiors.underground;
    }

    void copyForeground(Receiver* dst, int x, int y, int count) const
    {
        const int offset = y * width + x;
        std::copy_n(pixels.data() + offset, count, dst);
        if (filtered.empty()) return;
        const auto* line = filtered.data() + offset;
        for (int i = 0; i < count; ++i)
        {
            dst[i].shadow = line[i].shadow;
            dst[i].distance = line[i].distance;
            if (filters.rooms) dst[i].clearance = clearance[offset + i];
        }
    }

    int rasterRow{ };

    struct Filters
    {
        int offset{ };
        bool started{ }, rooms{ }, water{ };
    } filters;

    void clipChanges(SDL_Rect area, int dx = 0, int dy = 0)
    {
        size_t kept = 0;
        for (auto r : changed)
        {
            r.x -= dx;
            r.y -= dy;
            SDL_Rect part;
            if (SDL_GetRectIntersection(&area, &r, &part)) changed[kept++] = part;
        }
        changed.resize(kept);
    }

    // The raw receivers survive all three filter passes. If a prediction
    // was interrupted, its already-shifted rows also survive. Carry just
    // the missing parts of the exposed strips and changed stamps forward.
    void unfinishedRows()
    {
        const SDL_Rect remaining{ 0, rasterRow, width, height - rasterRow };
        const auto [x, y, w, h] = overlap;
        // The rasterizer merges intervals per band. Keep the original
        // footprints here so that distant lamps do not fill the entire
        // rectangle between two newly exposed strips. Bound the work on
        // repeated cancellations to one full pair of stamp lists.
        if (!w || changed.size() > 2 * items.size() + 2)
        {
            changed.assign(1, remaining);
            return;
        }
        changed.push_back({ 0, y ? 0 : h, width, height - h });
        changed.push_back({ x ? 0 : w, y, width - w, h });
        clipChanges(remaining);
    }

    void reset(int w, int h, int x, int y, bool worldMap, const EnvironmentOptions& options, bool scrolling = false)
    {
        const int direction = shadowBearing(options, worldMap);
        const bool reuse = scrolling && retain && worldMap == world && w * K == width && h * K == height
            && bearing == direction && details == options.details;
        const SDL_Point delta{ x * K - originX, y * K - originY };
        if (reuse && !rasterRow && !previous.empty())
        {
            // Cancelled during the color pass, before slide() touched
            // anything. The input grid still belongs to the earlier page.
            shift.x += delta.x;
            shift.y += delta.y;
        }
        else
        {
            previous.clear();
            if (reuse && rasterRow && rasterRow < height)
                unfinishedRows();
            else
                changed.clear();
            if (reuse && rasterRow)
            {
                shift = delta;
                previous.swap(items);
            }
        }
        overlap = { };
        // A skylight or thermal spill can depend on a distant occluder.
        retain = scrolling && (worldMap || interiors.openings.empty());
        width = lastX = w * K;
        height = last = h * K;
        originX = x * K;
        originY = y * K;
        world = worldMap;
        traveller = { };
        details = options.details;
        bearing = direction;
        cave.reset();
        items.clear();
        halos.clear();
        blossoms = autumn = false;
        rasterRow = 0;
        filters = { };
        sizeMaterial();
        soil.resize(worldMap ? pixels.size() : 0);
        terrain = soil;
    }

    // Only an object's mounting point and shelter probe can depend on a
    // different band. Resolve those sparse reads in the original paint order.
    int sampleBelow(int x, int y, bool shelter, const Kit& kit) const
    {
        if (!inside(x, y)) return 0;
        for (auto it = items.rbegin(); it != items.rend(); ++it)
        {
            const auto& d = *it;
            const int u = x - d.bounds.x, v = y - d.bounds.y;
            if (unsigned(u) >= unsigned(d.bounds.w) || unsigned(v) >= unsigned(d.bounds.h)) continue;
            if (d.legacy)
            {
                if (d.covered(u, v)) return 0;
                continue;
            }
            const auto color = d.scanline(v)[d.texel(u)];
            if ((color >> 24) < (d.kind == None ? 1u : 128u)) continue;
            const int k = d.materialAt(d.maskRow(kit, v), u);
            if (shelter) return d.shelters(k);
            if (ground(k)) return k;
        }
        return 0;
    }

    void queue(Imprint d, const Kit& kit, int order)
    {
        if (!d.locate(world)) return;
        d.order = order;
        if (world && d.kind == Person) rememberTraveller(d);
        if (d.finish == Finish::HotRock) retain = false;
        // Resolve probes in placement order, before concurrent strip replay.
        if (!world && raised(d.kind)) d.sheltered = sampleBelow(d.x * K, (d.y - 5) * K, true, kit) != 0;
        if (details && d.binding)
        {
            const auto& b = *d.binding;
            if (b.lantern)
            {
                const int below = sampleBelow(d.x * K, d.y * K, false, kit);
                d.fixture = d.kind != Object || below == Grass || below == Paving;
            }
            const int x = d.x + originX / K, y = d.y + originY / K;
            if (b.radius && (!b.lantern || d.fixture))
                halos.push_back({ x + b.lightX, y + b.lightY, std::clamp(b.radius / 2, 9, 24), b.power, !b.lantern });
            if (world && b.settlement)
                for (auto [dx, dy] : b.lights) halos.push_back({ x + dx, y + dy, 10, 195, false });
            if (d.kind == Tree && b.surface.petals) blossoms = true;
            if (!world && d.kind == Tree && b.surface.family == "autumn") autumn = true;
        }
        items.push_back(std::move(d));
    }

    // Compare everything which influences the material grid, including
    // shelter probes that may fall outside the moving viewport.
    SDL_Rect slide()
    {
        const auto [dx, dy] = shift;
        const SDL_Rect area{ 0, 0, width, height }, old{ -dx, -dy, width, height };
        SDL_Rect both;
        if (previous.empty() || !SDL_GetRectIntersection(&area, &old, &both)) return { };
        clipChanges(both, dx, dy);
        const auto same = [&](const Imprint& a, const Imprint& b)
        {
            return a.legacy == b.legacy && a.binding == b.binding && a.kind == b.kind && a.rim == b.rim
                && a.sheltered == b.sheltered && a.fixture == b.fixture && a.mounted == b.mounted
                && a.finish == b.finish && a.window == b.window && a.naturalWater == b.naturalWater
                && a.roomLight == b.roomLight && a.x * K - dx == b.x * K && a.y * K - dy == b.y * K
                && a.image.image == b.image.image && a.image.scale == b.image.scale && a.image.x == b.image.x
                && a.image.y == b.image.y && SDL_RectsEqual(&a.image.source, &b.image.source);
        };
        const auto affected = [&](const Imprint& item, bool old, const Imprint* other)
        {
            auto r = item.bounds;
            if (old)
            {
                r.x -= dx;
                r.y -= dy;
            }
            const auto* b = item.binding;
            if (b && b->dune)
            {
                const int reach = (r.w + r.h) / 3;
                if (bearing < 0) r.x -= reach;
                r.w += reach;
                r.h += reach / 3;
                return r;
            }
            if (b && b->bridge)
            {
                r.x -= 4;
                r.w += 8;
                r.h += 6 * K;
            }
            if (item.sole >= 0)
            {
                // Projected shadow and the longer reflection of a wall.
                const int reach = (std::abs(bearing) * r.h + 7) / 8;
                if (bearing < 0) r.x -= reach;
                r.w += reach;
                // The soft oval also extends toward the sun.
                if (item.kind == Person)
                {
                    if (bearing > 0) r.x -= ovalBehindFeet * K;
                    r.w += ovalBehindFeet * K;
                }
                r.h *= item.kind == Wall ? 3 : 2;
            }
            if (b && b->settlement)
                for (const auto& [x, y] : b->lights)
                {
                    const int u = (item.x + x) * K - (old ? dx : 0), v = (item.y + y) * K - (old ? dy : 0);
                    // The furthest reflected village light reaches 60px below its source.
                    const SDL_Rect glow{ u - 21 * K, v - 21 * K, 42 * K, 81 * K };
                    SDL_Rect joined;
                    if (SDL_GetRectUnion(&r, &glow, &joined)) r = joined;
                }
            if (item.rim || (b && (b->window || b->lantern || b->radius)))
            {
                const int u = item.x * K - (old ? dx : 0), v = item.y * K - (old ? dy : 0);
                // An animated flame can change the sprite without moving
                // the light. The ordinary emitter depends only on these
                // parameters and its draw order. Windows and lanterns also
                // depend on their image or mounting point.
                const auto* match = other ? other->binding : nullptr;
                if (!item.rim && b && b->radius && !b->window && !b->lantern && match && !match->window
                    && !match->lantern && u == other->x * K - (old ? 0 : dx) && v == other->y * K - (old ? 0 : dy)
                    && b->radius == match->radius && b->power == match->power && b->sconce == match->sconce
                    && b->lightX == match->lightX && b->lightY == match->lightY)
                    return r;
                int reach = 20 * K;
                if (b && b->window) reach = std::max(144 * K, item.bounds.h + 66 * K);
                if (b) reach = std::max(reach, (std::abs(b->lightX) + std::abs(b->lightY) + 2 * b->radius + 16) * K);
                const SDL_Rect halo{ u - reach, v - reach, reach * 2, reach * 2 };
                SDL_Rect joined;
                if (SDL_GetRectUnion(&r, &halo, &joined)) r = joined;
            }
            return r;
        };
        // A lamp on the left and a newly exposed wall on the right need
        // not invalidate the room between them. Keep their spans separate.
        mapChanges(previous, items, both, same, affected,
            [&](SDL_Rect r)
            {
                changed.push_back(r);
            });
        std::ranges::sort(changed, { }, &SDL_Rect::x);
        if (dx || dy)
            for (int i = 0; i < both.h; ++i)
            {
                const int y = both.y + (dy < 0 ? both.h - i - 1 : i);
                const int dst = y * width + both.x, src = dst + dy * width + dx;
                std::memmove(pixels.data() + dst, pixels.data() + src, both.w * sizeof(Receiver));
                if (world) std::memmove(terrain.data() + dst, terrain.data() + src, both.w * sizeof(uint32_t));
            }
        return both;
    }

    bool rasterize(const Kit& kit, int rows)
    {
        if (rasterRow >= height) return true;
        if (rows <= 0) return false;
        const bool small = !retain && pixels.size() <= 131072;
        if (!rasterRow)
        {
            if (retain) overlap = slide();
            previous.clear();
        }
        const int count = std::min(rows, height - rasterRow);
        const auto paint = [&](int left, int right, int begin, int end)
        {
            if (begin >= end || left >= right) return;
            Grid strip = *this;
            strip.first = begin;
            strip.last = end;
            strip.firstX = left;
            strip.lastX = right;
            for (int y = begin; y < end; ++y)
            {
                std::fill_n(pixels.data() + y * width + left, right - left, Receiver{ });
                if (world) std::fill_n(terrain.data() + y * width + left, right - left, 0u);
            }
            for (const auto& item : items) strip.stamp(item, kit);
            // The last decoration only reads and writes this band's receivers.
            // The centers still come from the same absolute grid on both sides.
            if (details) strip.scatter(kit);
        };
        auto band = [&](int begin, int end)
        {
            begin += rasterRow;
            end += rasterRow;
            if (!overlap.w) return paint(0, width, begin, end);
            // Within the overlap's rows at most one side was exposed.
            const int top = std::clamp(overlap.y, begin, end);
            const int bottom = std::clamp(overlap.y + overlap.h, begin, end);
            if (top < bottom && !changed.empty())
            {
                int left = 0, right = 0;
                for (const auto& r : changed)
                {
                    if (r.y >= bottom || r.y + r.h <= top) continue;
                    if (r.x > right)
                    {
                        paint(left, right, top, bottom);
                        left = r.x;
                    }
                    right = std::max(right, r.x + r.w);
                }
                paint(left, right, top, bottom);
            }
            paint(0, width, begin, top);
            paint(0, overlap.x, top, bottom);
            paint(overlap.x + overlap.w, width, top, bottom);
            paint(0, width, bottom, end);
        };
        if (small)
            band(0, count);
        else
            rasterBands(count, 40, band);
        rasterRow += count;
        if (rasterRow < height) return false;
        // The shaft's center line can cross several raster bands. Read
        // completed silhouettes and write lighting only in the owned rows.
        if (!world && !interiors.openings.empty())
            rasterBands(height, 40,
                [&](int begin, int end)
                {
                    Grid strip = *this;
                    strip.first = begin;
                    strip.last = end;
                    for (const auto& light : interiors.openings) strip.skylight(light, kit.fields);
                });
        return true;
    }

    // Only active pits need this pass. Carry heat across visible slate,
    // stopping at partitions, black ceiling and foreground sprites.
    void thermalSpill(SDL_Rect hot)
    {
        // A source has strength 255 and loses two units per sample. No
        // influence can reach more than 127 samples beyond the last tile.
        const int left = std::max(0, hot.x - 127), right = std::min(width, hot.x + hot.w + 127);
        const int top = std::max(0, hot.y - 127), bottom = std::min(height, hot.y + hot.h + 127);
        if (left >= right || top >= bottom) return;
        auto advance = [](Receiver& p, int glow)
        {
            const auto f = p.finish;
            if (f == Finish::HotRock)
                glow = 255;
            else if (f == Finish::SlateFace || f == Finish::Slate)
                glow = std::max(int(p.heat), glow - 2);
            else
                glow = 0;
            p.heat = uint8_t(glow);
            return glow;
        };
        rasterBands(bottom - top, 32,
            [&](int begin, int end)
            {
                for (int y = top + begin; y < top + end; ++y)
                {
                    int glow = 0;
                    for (int x = left; x < right; ++x) glow = advance(pixel(x, y), glow);
                    glow = 0;
                    for (int x = right - 1; x >= left; --x) glow = advance(pixel(x, y), glow);
                }
            });
        rasterBands(right - left, 96,
            [&](int begin, int end)
            {
                for (int y = top + 1; y < bottom; ++y)
                    for (int x = left + begin; x < left + end; ++x) advance(pixel(x, y), pixel(x, y - 1).heat);
                for (int y = bottom - 2; y >= top; --y)
                    for (int x = left + begin; x < left + end; ++x) advance(pixel(x, y), pixel(x, y + 1).heat);
            });
    }

    void startFilters(const Kit& kit, const WorldCoast* reuse)
    {
        auto& rooms = filters.rooms;
        auto& water = filters.water;
        SDL_Rect hot{ };
        const SDL_Rect area{ 0, 0, width, height };
        if (!reuse)
            for (const auto& item : items)
            {
                // Mixed material masks may include water even on dry land.
                if (!water && (item.kind == Water || (item.binding && item.binding->hasWater)))
                    water = SDL_HasRectIntersection(&item.bounds, &area);
                if (world) continue;
                rooms |= item.finish != Finish::Plain && (item.kind == Floor || caveFloor(item.finish));
                if (item.finish == Finish::HotRock)
                {
                    SDL_Rect joined;
                    if (SDL_GetRectUnion(&hot, &item.bounds, &joined)) hot = joined;
                }
            }
        rasterize(kit, height);
        // A sliced material pass may have finished before we inspected
        // the room, shoreline and heat sources above.
        if (hot.w) thermalSpill(hot);
        // Replay the same alpha cutouts in draw order. A second NPC can
        // show through a transparent corner of the first one's rectangle.
        // Even an unlit foreground actor must replace the light behind it.
        if (!world && (hot.w || !interiors.openings.empty()))
            for (const auto& item : items)
            {
                if (item.kind != Person || item.sole <= 0) continue;
                const auto [x, y, w, h] = item.bounds;
                const int u = x + w / 2, v = y + item.sole + K;
                const auto floor = inside(u, v) && pixel(u, v).kind == Cave ? pixel(u, v) : Receiver{ };
                for (int j = std::max(0, y); j < std::min(height, y + h); ++j)
                {
                    const auto* src = item.scanline(j - y);
                    for (int i = std::max(0, x); i < std::min(width, x + w); ++i)
                    {
                        auto& p = pixel(i, j);
                        if (p.kind != Person || (src[item.texel(i - x)] >> 24) < 128) continue;
                        p.heat = floor.heat;
                        p.skylight = floor.skylight;
                        p.finish = floor.finish;
                    }
                }
            }
        if (!retain) items.clear();
        // The shoreline metric is |dx|+2|dy|, capped at 255. Compute the
        // same distance in two separable sweeps on bytes, alongside the
        // horizontal and vertical box filters for the shadow penumbra.
        blur.resize(pixels.size());
        if (water || (world && !reuse))
        {
            if (coast.use_count() != 1) coast = std::make_shared<WorldCoast>();
            coast->x = originX;
            coast->y = originY;
            coast->width = width;
            coast->height = height;
            coast->distances.resize(water ? pixels.size() : 0);
        }
        if (rooms) clearance.resize(pixels.size());
        if (!world) turf.resize(pixels.size());
        // On both kinds of scrolling map, keep the stamped pixels intact
        // for the next slide. Only the small foreground copy needs the
        // filtered values in place when projecting the actor's shadow.
        filtered.resize(world || retain ? pixels.size() : 0);
    }

    // Each sweep reads only the completed preceding sweep. A caller with
    // a frame budget can yield between independent rows (or columns).
    bool finish(const Kit& kit, const WorldCoast* reuse = nullptr, int lines = 0)
    {
        if (!filters.started)
        {
            startFilters(kit, reuse);
            filters.started = true;
            if (lines) return false;
        }
        const bool small = !retain && pixels.size() <= 131072;
        const bool rooms = filters.rooms, water = filters.water;
        const auto sweep = [&](int start, int count, int grain, const auto& process)
        {
            if (filters.offset >= start + count) return true;
            const int first = filters.offset - start;
            const int n = lines ? std::min(lines, count - first) : count - first;
            if (small)
                process(first, first + n);
            else
                rasterBands(n, grain,
                    [&](int a, int b)
                    {
                        process(first + a, first + b);
                    });
            filters.offset += n;
            return first + n == count;
        };
        if (!sweep(0, height, 16,
                [&](int first, int last)
                {
                    for (int y = first; y < last; ++y)
                    {
                        const auto* src = &pixel(0, y);
                        auto* dist = water ? coast->distances.data() + y * width : nullptr;
                        auto* shade = blur.data() + y * width;
                        auto* edge = rooms ? clearance.data() + y * width : nullptr;
                        int sum = 0, d = 255, gap = 255;
                        for (int x = -3; x < width; ++x)
                        {
                            if (x + 3 < width) sum += src[x + 3].shadow;
                            if (x >= 4) sum -= src[x - 4].shadow;
                            if (x < 0) continue;
                            shade[x] = uint8_t(sum / 7);
                            const auto k = src[x].kind;
                            // Leaves, boats and people are transparent to the surf.
                            if (dist)
                            {
                                const bool wet = k == Person ? (!world || src[x].surfBelow) : carriesSurf(k);
                                d = wet ? std::min(255, d + 1) : 0;
                                dist[x] = uint8_t(d);
                            }
                            if (edge)
                            {
                                const auto f = src[x].finish;
                                gap = k == Floor || (k == Cave && (caveFloor(f) || f == Finish::HotRock)) ?
                                    std::min(255, gap + 1) :
                                    0;
                                edge[x] = uint8_t(gap);
                            }
                        }
                        if (dist)
                            for (int x = width - 2; x >= 0; --x)
                                dist[x] = uint8_t(std::min(int(dist[x]), dist[x + 1] + 1));
                        if (edge)
                            for (int x = width - 2; x >= 0; --x)
                                edge[x] = uint8_t(std::min(int(edge[x]), edge[x + 1] + 1));
                        if (!world)
                        {
                            auto* row = turf.data() + y * width;
                            Turf nearest{ 255, 255, 255 };
                            for (int x = 0; x < width; ++x)
                            {
                                const auto k = src[x].kind;
                                const bool lake = k == Water && !src[x].pond;
                                Turf seed = k == Grass ? Turf{ Grass, 255, 255 } :
                                                         Turf{ 255, k,
                                                             uint8_t(lake                       ? 0 :
                                                                     k == Water || src[x].stone ? 1 :
                                                                                                  255) };
                                if (!carriesSurf(k) && k != Person && k != Floor && k != Paving && k != Wall
                                    && k != Object)
                                    seed.natural = 0;
                                seed.extend(nearest);
                                row[x] = nearest = seed;
                            }
                            for (int x = width - 2; x >= 0; --x) row[x].extend(row[x + 1]);
                        }
                    }
                }))
            return false;
        if (!sweep(height, width, 96,
                [&](int first, int last)
                {
                    auto vertical = [&](uint8_t* data)
                    {
                        for (int y = 1; y < height; ++y)
                        {
                            auto* line = data + y * width;
                            for (int x = first; x < last; ++x)
                                line[x] = uint8_t(std::min(int(line[x]), line[x - width] + 2));
                        }
                        for (int y = height - 2; y >= 0; --y)
                        {
                            auto* line = data + y * width;
                            for (int x = first; x < last; ++x)
                                line[x] = uint8_t(std::min(int(line[x]), line[x + width] + 2));
                        }
                    };
                    if (water) vertical(coast->distances.data());
                    if (rooms) vertical(clearance.data());
                    if (!world)
                    {
                        for (int y = 1; y < height; ++y)
                            for (int x = first; x < last; ++x) turf[y * width + x].extend(turf[(y - 1) * width + x], 2);
                        for (int y = height - 2; y >= 0; --y)
                            for (int x = first; x < last; ++x) turf[y * width + x].extend(turf[(y + 1) * width + x], 2);
                    }
                }))
            return false;
        if (!sweep(height + width, height, 16,
                [&](int first, int last)
                {
                    for (int y = first; y < last; ++y)
                    {
                        auto* dst = &pixel(0, y);
                        const auto* distance = reuse ? reuse->at(originX, originY + y) :
                            water                    ? coast->distances.data() + y * width :
                                                       nullptr;
                        if (y >= 2 && y + 2 < height)
                        {
                            auto* out = filtered.empty() ? nullptr : filtered.data() + y * width;
                            const auto* line = blur.data() + y * width;
                            for (int x = 0; x < width; ++x)
                            {
                                const int sum = line[x - 2 * width] + line[x - width] + line[x] + line[x + width]
                                    + line[x + 2 * width];
                                if (out)
                                    out[x] = { uint8_t(sum / 5), distance ? distance[x] : uint8_t{ } };
                                else
                                {
                                    dst[x].shadow = uint8_t(sum / 5);
                                    if (distance) dst[x].distance = distance[x];
                                    if (rooms) dst[x].clearance = clearance[y * width + x];
                                }
                            }
                        }
                        else
                            for (int x = 0; x < width; ++x)
                            {
                                int sum = 0;
                                for (int r = std::max(0, y - 2); r < std::min(height, y + 3); ++r)
                                    sum += blur[r * width + x];
                                if (!filtered.empty())
                                {
                                    filtered[y * width + x] = { uint8_t(sum / 5), distance ? distance[x] : uint8_t{ } };
                                    continue;
                                }
                                dst[x].shadow = uint8_t(sum / 5);
                                if (distance) dst[x].distance = distance[x];
                                if (rooms) dst[x].clearance = clearance[y * width + x];
                            }
                        // Rebuild across the entire stamped overlap too. A new strip
                        // can introduce a closer neighbor on either side of the join.
                        if (!world)
                            for (int x = 0; x < width; ++x)
                            {
                                const int i = y * width + x, k = dst[x].kind;
                                auto& code = filtered.empty() ? dst[x].distance : filtered[i].distance;
                                if (k == Water)
                                {
                                    if (!dst[x].pond && code < turf[i].natural)
                                    {
                                        // Deposit contact in the filtered shadow, never the
                                        // retained stamp. Limit it at mixed bank corners.
                                        if (code < 8 * K)
                                        {
                                            auto& shadow = filtered.empty() ? dst[x].shadow : filtered[i].shadow;
                                            const int contact = std::min(8 * K - code, turf[i].natural - code);
                                            shadow = uint8_t(clamp8(shadow + contact * 15));
                                        }
                                        code = turf[i].natural;
                                    }
                                    continue;
                                }
                                const int bank = turf[i].bank >> 1;
                                if ((k == Floor || k == Paving) && !(turf[i].bank & 1) && bank <= 2 * K)
                                {
                                    code = uint8_t(bank * 16 + Water);
                                    if (rooms && k == Floor)
                                    {
                                        auto& gap = filtered.empty() ? dst[x].clearance : clearance[i];
                                        gap = std::max(gap, uint8_t(12 * (2 * K + 1 - bank)));
                                    }
                                    continue;
                                }
                                const auto joint = k == Grass ? turf[i].other : turf[i].grass;
                                // Mixed water masks include a narrow painted earth lip.
                                const int near = joint & 15;
                                const bool lawn
                                    = k == Grass && (near == Sand || near == Soil || near == Wall || near == Floor);
                                code = (lawn || k == Sand || k == Soil || k == Paving) && bank > 3 * K
                                        && joint < 7 * 16 ?
                                    joint :
                                    0;
                            }
                    }
                }))
            return false;
        if (!world && interiors.cavern) collectCaveLight();
        return true;
    }

    void collectCaveLight()
    {
        // A sparse, map-anchored mesh adds only the moving part of the
        // illumination. Keep the fine penumbra and hard cutouts in the page.
        auto field = std::make_shared<CaveField>();
        field->details = details;
        constexpr int step = CaveField::step;
        const int ox = originX / K, oy = originY / K;
        const auto sample = [&](int x, int y) -> CaveField::Sample
        {
            const int i = (x - ox) * K, j = (y - oy) * K;
            const auto& p = pixel(i, j);
            if (p.kind != Cave && p.kind != Wall) return { };
            const uint8_t phase = uint8_t(x * 2 + y);
            if (p.heat > 12 || p.finish == Finish::HotRock)
                return { p.finish == Finish::HotRock ? uint8_t(220) : p.heat, phase, CaveField::Lava };
            const auto flame = std::max({ p.lamp, p.sconce, p.pool });
            if (flame > 8) return { flame, phase, CaveField::Flame };
            if (!p.skylight && !p.shaft) return { };
            const auto shadow = shadowAt(i, j);
            const int pool = p.skylight * (256 - shadow) >> 8;
            if (p.finish == Finish::Slate || p.finish == Finish::SlateFace)
            {
                float distance = 256;
                for (const auto& o : interiors.openings)
                    distance = std::min(distance,
                        std::hypot(float(x - iso::x(o.i, o.j)), 2.f * (y - iso::y(o.i, o.j) - iso::groundCenterY)));
                return { uint8_t(pool), uint8_t(int(distance)), CaveField::Spring, shadow };
            }
            // Every point along a ray shares a phase, so the bright
            // filaments can drift across the shaft without sliding uphill.
            return { uint8_t(std::max(pool / 2, int(p.shaft))), uint8_t(int((x - y * shaftSlope(bearing)) * 4)),
                CaveField::Sky, shadow };
        };
        // Reject a cell if even a thin foreground cutout crosses it.
        const auto clear = [&](int x, int y)
        {
            for (int j = 0; j < step * K; ++j)
                for (int i = 0; i < step * K; ++i)
                {
                    const auto k = pixel(x + i, y + j).kind;
                    if (k != Cave && k != Wall) return false;
                }
            return true;
        };
        const auto align = [](int x)
        {
            return x + (step - x % step) % step;
        };
        for (int y = align(oy); y + step < oy + height / K; y += step)
        {
            const int start = align(ox);
            if (start + step >= ox + width / K) continue;
            auto a = sample(start, y), c = sample(start, y + step);
            for (int x = start; x + step < ox + width / K; x += step)
            {
                const auto b = sample(x + step, y), d = sample(x + step, y + step);
                if (a.power && b.power && c.power && d.power && clear((x - ox) * K, (y - oy) * K))
                {
                    field->cells.push_back({ x, y, { a, b, c, d } });
                    field->selfLit |= a.source != CaveField::Sky || b.source != CaveField::Sky
                        || c.source != CaveField::Sky || d.source != CaveField::Sky;
                }
                a = b;
                c = d;
            }
        }
        if (!field->cells.empty()) cave = std::move(field);
    }
};

// The opening strike is fixed for captures. Later slots can be silent or
// contain a second, more distant bolt. Neither depends on gameplay RNG.
int lightning(uint64_t ms, uint32_t& seed)
{
    const auto slot = uint32_t(ms / 13000);
    seed = visualHash(slot);
    const auto pattern = visualHash(seed + 73);
    if (slot && pattern % 100 < 27) return 0;
    int age = int(ms % 13000) - 4500 - int(seed % 3001);
    int power = slot ? 55 + int((pattern >> 8) % 46) : 100;
    if (slot && age >= 3000 && (pattern >> 16) % 100 < 23)
    {
        age -= 3000 + int(visualHash(seed + 17) % 1001);
        seed = visualHash(seed + 97);
        power = power * 2 / 3;
    }
    auto pulse = [](int t, int duration, int peak)
    {
        if (t < -32 || t >= duration) return 0;
        if (t < 0) return (t + 32) * peak / 32;
        return peak * (duration - t) * (duration - t) / (duration * duration);
    };
    return (pulse(age, 120, 96) + pulse(age - 120, 160, 72)) * power / 100;
}

struct Daylight
{
    int sun{ }, night{ }, warm{ }, haze{ }, rain{ }, storm{ }, pulse{ }, flash{ };
    uint64_t tick{ };
    uint32_t strikeSeed{ };

    int caveSun() const { return (sun + 2 * (256 - night)) / 3; }

    explicit Daylight(const EnvironmentOptions& options, Forecast weather)
    {
        tick = options.fixedTime.value_or(SDL_GetTicks()) % 86400000;
        if (options.light == Sunlight::Night)
            night = 256;
        else if (options.light == Sunlight::Golden)
            warm = 256;
        else if (options.light == Sunlight::Cycle)
        {
            // A twelve-minute presentation loop independent of gameplay time.
            const double noon = std::cos(sunAngle(tick));
            night = clamp8(int((.15 - noon) * 520));
            warm = clamp8(int((.55 - std::abs(noon - .22)) * 650));
        }

        struct Sky
        {
            int strength, haze;
        };

        auto sky = [](Weather w) -> Sky
        {
            switch (w)
            {
            case Weather::Storm: return { 8, 78 };
            case Weather::Rain: return { 24, 62 };
            case Weather::Snow: return { 138, 49 };
            case Weather::Dust: return { 175, 88 };
            case Weather::Mist: return { 156, 96 };
            default: return { 255, 0 };
            }
        };
        const auto a = sky(weather.previous), b = sky(weather.next);
        const int strength = lerp8(a.strength, b.strength, weather.mix);
        haze = lerp8(a.haze, b.haze, weather.mix);
        storm = weather.weight(Weather::Storm);
        rain = storm + weather.weight(Weather::Rain);
        if (storm > 192) flash = lightning(tick, strikeSeed) * (storm - 192) / 64;
        sun = strength * (256 - night) / 256;
        warm = warm * sun / 256;
        if (options.motionTime) tick = *options.motionTime % 86400000;
        pulse = int(18 * std::sin(tick * .0027) + 8 * std::sin(tick * .0073));
    }
};

// Mud and duckweed are fixed in map space. Only the broken sky reflection
// moves. A continuous surface keeps the submerged route hidden at every zoom.
uint32_t marshColor(const Fields& f, int u, int v, int wave, bool reflect, bool details)
{
    const int silt = f.cloud[Fields::at(u / 2 + v / 3, v - u / 5)];
    const int drift = f.mist[Fields::at(u + v / 5 + silt / 3, v * 2 - u / 7 + silt / 5)];
    const int depth = clamp8(silt + drift / 2 + 32);
    const int grain = (green(f.waves[Fields::at(u + drift / 8, v * 2)]) - 117) / 4;
    const auto water = blend(0xff644a30, 0xff1c4040, depth);
    const int speck = f.foam[Fields::at(u * 2 + v, v * 3)];
    const int weed = details ? clamp8((drift + speck / 3 - silt / 3 - 90) * 5) : 0;
    const auto surface = blend(water, 0xff708539, weed);
    const int sky = reflect ? (f.glints[Fields::at(u + wave / 3, v * 2 - wave / 7)] * depth * (256 - weed) >> 18) : 0;
    return rgb(red(surface) + grain + sky, green(surface) + grain + sky, blue(surface) + grain + sky);
}

void cavernColor(const Receiver& p, const Fields& f, const Daylight& light, int u, int v, int cloud, int shadow,
    int clearance, bool details, bool reflect, int& r, int& g, int& b)
{
    const auto finish = p.finish;
    const int grain = f.cloud[Fields::at(u / 2 + v, v - u / 3)];
    const int tx = (u + 2 * v) * 3 / 4 + grain / 9, ty = (2 * v - u) * 3 / 4;
    if (finish == Finish::HotRock)
    {
        // Paint a single connected crust over the patch, keeping the
        // emissive lines still while heat and their reflected light vary.
        const auto c = f.embers[Fields::at(u + 2 * v + grain / 12, 2 * v - u)];
        const int edge = std::max(0, red(c) - green(c) - 9);
        const int ember = edge * (224 + light.pulse + cloud / 4) >> 8;
        const int heat = std::max(0, red(c) - 55);
        r = red(c) + ember + heat / 3 + grain / 11;
        g = green(c) + ember / 2 + heat / 7 - 4;
        b = blue(c) * 4 / 5 - ember / 12;
        return;
    }
    const bool face = caveFace(finish);
    const bool slate = finish == Finish::Slate || finish == Finish::SlateFace;
    int level = (r + 2 * g + b) >> 2;
    const int occlusion = face ? 0 : (66 - std::min(64, clearance)) * 5 / 4;
    int relief = level;
    if (details)
    {
        const auto c
            = face ? f.crag[Fields::at(u + v / 7, v + grain / 24)] : (slate ? f.slate : f.ochre)[Fields::at(tx, ty)];
        relief = green(c);
        if (face)
        {
            // Compress the original ledge highlights before adding painted
            // facets in map space. A long run often repeats one short tile.
            const int rock = std::max(0, relief * 5 / 4 - 16);
            const int strength = std::clamp(level * 3, 0, 172);
            r = lerp8(r, slate ? rock * 3 / 4 : rock * 4 / 3, strength);
            g = lerp8(g, slate ? rock : rock * 7 / 8, strength);
            b = lerp8(b, slate ? rock * 9 / 8 : rock / 2, strength);
            level = (r + 2 * g + b) >> 2;
        }
        else
        {
            const int weight = slate ? 197 : 179;
            r = lerp8(r, red(c), weight);
            g = lerp8(g, green(c), weight);
            b = lerp8(b, blue(c), weight);
        }
    }
    // The opening lights only the visible rock. Cast silhouettes take
    // direct light out of the pool, leaving the cool indirect fill intact.
    const int albedo = std::clamp((level + relief) * 2 - 39, 38, 316);
    const int daylight = slate ? 182 : light.caveSun();
    const int key = ((p.skylight * daylight >> 8) * (256 - shadow)) >> 8;
    const int beam = p.shaft * daylight >> 8;
    const int mineral = std::max(0, grain + cloud / 3 - 153) / 3;
    const int floor = face ? 131 : 150;
    const int shade = std::max(45, floor + grain / 3 - occlusion - (shadow >> 2) - light.night / 9);
    const int reflected = reflect ? std::max(0, relief - 63) * (key + mineral + 22) >> 8 : 0;
    const int bounce = (mineral + key) * albedo >> 8;
    if (slate)
    {
        r = (r * (shade - 10) >> 8) + bounce / 14;
        g = (g * (shade + 14) >> 8) + bounce * 5 / 12;
        b = (b * (shade + 35) >> 8) + bounce / 2;
    }
    else
    {
        const int glow = bounce * 203 >> 8;
        const int fill = shade / 12;
        r = (r * (shade - 27) >> 8) + glow * 9 / 10 + beam / 3;
        g = (g * (shade - 2) >> 8) + glow * 2 / 3 + beam / 4 + fill / 3;
        b = (b * (shade + 42) >> 8) + glow * 2 / 5 + beam / 6 + fill + light.night / 32;
    }
    if (reflect)
    {
        const int wet = face ? std::max(0, relief + level - 100) : f.wetness(u + 12, v - 9);
        const int value = reflected + (wet * (key + mineral + 23) * (cloud + 108) >> 17);
        r += value * 3 / 4;
        g += value;
        b += slate ? value : value / 2;
        if (!face && p.mirror && wet)
        {
            const int amount = std::min(wet, 116) * int(p.mirror >> 24) >> 9;
            r = lerp8(r, red(p.mirror), amount);
            g = lerp8(g, green(p.mirror), amount);
            b = lerp8(b, blue(p.mirror), amount);
        }
    }
    if (p.heat)
    {
        const int glow = (p.heat * p.heat >> 8) * (210 + light.pulse + grain / 4) >> 8;
        int amber = glow * albedo >> 8;
        if (face && !f.basalt.empty())
        {
            // Four contiguous bays. Project the painted ember line from
            // the nearest visible hot edge, fading back into cold slate.
            const int foot = std::max(0, 207 - (255 - p.heat) * 3 / 2);
            const auto c = f.basalt[Fields::at(2 * u + v / 3, foot)];
            const int weight = std::min(227, int(p.heat));
            r = lerp8(r, red(c), weight);
            g = lerp8(g, green(c), weight);
            b = lerp8(b, blue(c), weight);
            amber = glow * (albedo / 3 + std::max(0, red(c) - green(c))) >> 8;
        }
        r += amber;
        g += amber * 3 / 8;
        b = std::max(0, b - (glow * b >> 9));
    }
}

struct PlayerPatch
{
    SpriteDraw draw;
    SDL_Rect bounds{ };
    std::vector<Receiver> saved;
    const Region* landscape{ };
    SDL_Surface* litPage{ };
    SDL_Rect area{ }, cutout{ }, tight{ };

    struct Span
    {
        int left, right;
    };

    std::vector<Span> spans;

    // Only the cutout, its projected shadow and its mirror can change
    // the lit landscape. The complete actor rectangle includes faint
    // alpha missed by material sampling. Keep room for displaced water
    // taps and the particle strokes whose centres touch the actor.
    void measure(const Region& map, bool reflect)
    {
        const auto [x, y, w, height] = cutout;
        spans.resize(area.h * K);
        const int sx = landscape ? draw.blockX * K : 0, sy = landscape ? draw.blockY * K : 0;
        int minX = area.w * K, maxX = 0, minY = area.h * K, maxY = 0;
        for (int v = 0; v < area.h * K; ++v)
        {
            int first = area.w * K, last = 0;
            if (v >= y - 4 * K && v < y + height + 4 * K)
            {
                first = x;
                last = x + w;
            }
            const auto* current = &map.pixel(sx, sy + v);
            const int start = landscape ?
                (map.originY + sy + v - landscape->originY) * landscape->width + map.originX + sx - landscape->originX :
                0;
            const auto* old = landscape ? landscape->pixels.data() + start : nullptr;
            bool rowWater = false;
            if (old && reflect)
            {
                const int w0 = std::max(0, sx - 12), w1 = std::min(map.width, sx + area.w * K + 12);
                const auto* rowPixels = &map.pixel(0, sy + v);
                for (int i = w0; i < w1; ++i)
                    if (rowPixels[i].kind == Water)
                    {
                        rowWater = true;
                        break;
                    }
            }
            for (int i = 0; i < area.w * K; ++i)
            {
                const auto& p = current[i];
                if (old)
                {
                    const bool mirrorMatters = reflect && (rowWater || old[i].reflectsTraveller());
                    if (p.shadow == old[i].shadow
                        && (!mirrorMatters
                            || (p.mirror == old[i].mirror && p.mirrorLight == old[i].mirrorLight
                                && p.mirrorActor == old[i].mirrorActor && p.mirrorWall == old[i].mirrorWall)))
                        continue;
                }
                // World stamps are depth-sorted around the traveller. The
                // immutable page carries no material copy, so conservatively
                // include every nonzero filtered shadow in the nearby area.
                else if (!(reflect && p.mirrorActor) && !map.filtered[v * map.width + i].shadow)
                    continue;
                first = std::min(first, i);
                last = std::max(last, i + 1);
            }
            if (last <= first)
                spans[v] = { };
            else
            {
                const int l = std::clamp(first - 6 * K, 0, area.w * K), r = std::clamp(last + 6 * K, 0, area.w * K);
                spans[v] = { l, r };
                minX = std::min(minX, l);
                maxX = std::max(maxX, r);
                minY = std::min(minY, v);
                maxY = std::max(maxY, v + 1);
            }
        }
        if (maxX <= minX || maxY <= minY)
            tight = { };
        else
            tight = { minX / K, minY / K, (maxX + K - 1) / K - minX / K, (maxY + K - 1) / K - minY / K };
    }

    void keepLandscape(SDL_Surface* out, int scale) const
    {
        // Copy after depositing rain, snow and motes so unchanged pixels
        // keep the original particles exactly once.
        SDL_Rect clip;
        SDL_GetSurfaceClipRect(out, &clip);
        const int end = clip.x + clip.w;
        for (int y = clip.y; y < clip.y + clip.h; ++y)
        {
            const auto [l, r] = spans[y * K / scale];
            const int left = std::clamp(l * scale / K, clip.x, end), right = std::clamp(r * scale / K, clip.x, end);
            const auto* src = argbRow(litPage, area.y * scale + y) + area.x * scale;
            auto* dst = argbRow(out, y);
            std::copy_n(src + clip.x, left - clip.x, dst + clip.x);
            std::copy_n(src + right, end - right, dst + right);
        }
    }

    void apply(Region& map, const Kit& kit)
    {
        bounds = { };
        if (!draw.sprite) return;
        const int x = draw.x + draw.blockX, y = draw.y + draw.blockY;
        Imprint actor{ draw.hd, x, y, Person };
        if (!draw.hd.image) actor.legacy = draw.sprite;
        if (!actor.locate(map.world)) return;
        SDL_Rect rect = actor.bounds, screen{ 0, 0, map.width, map.height };
        if (!actor.legacy)
        {
            constexpr int margin = ovalBehindFeet * K + 3;    // Oval behind the feet and horizontal filter.
            rect.x -= (map.bearing < 0 ? rect.h : 0) + margin;
            rect.y -= 2;
            rect.w += rect.h + 2 * margin;
            rect.h = 2 * rect.h + 5;
        }
        if (!SDL_GetRectIntersection(&rect, &screen, &bounds)) return;
        if (!landscape)
        {
            saved.resize(size_t(bounds.w) * bounds.h);
            for (int v = 0; v < bounds.h; ++v)
                std::copy_n(&map.pixel(bounds.x, bounds.y + v), bounds.w, saved.data() + v * bounds.w);
        }
        if (!actor.legacy)
        {
            actor.sheltered = map.inside(x * K, (y - 5) * K) && map.pixel(x * K, (y - 5) * K).shelter;
            // A tall sprite must sample its landing, not the shaft painted
            // on the distant cliff behind its head. Do this before stamping.
            const int footX = actor.bounds.x + actor.bounds.w / 2, footY = actor.bounds.y + actor.sole;
            const bool cave = map.inside(footX, footY) && map.pixel(footX, footY).kind == Cave;
            if (cave)
            {
                const auto& floor = map.pixel(footX, footY);
                actor.footLight = floor.skylight;
                actor.footHeat = floor.heat;
                actor.finish = floor.finish;
            }
        }
        map.rememberTraveller(actor);
        map.stamp(actor, kit);
        // Mirror executeSprite's block comparison at each material sample.
        // A partially revealed actor is visible, so decals cannot cover it.
        if (!draw.blocks || draw.alpha < 100) return;
        for (int v = 0; v < bounds.h; ++v)
            for (int u = 0; u < bounds.w; ++u)
            {
                const int bx = ((bounds.x + u) * 2 + 1) * draw.blockScale / (2 * K);
                const int by = ((bounds.y + v) * 2 + 1) * draw.blockScale / (2 * K);
                if (bx < draw.blockWidth && by < draw.blockHeight
                    && draw.blocks[by * draw.blockWidth + bx] > draw.depth)
                {
                    auto& dst = map.pixel(bounds.x + u, bounds.y + v);
                    if (landscape)
                        landscape->copyForeground(&dst, bounds.x + u + map.originX - landscape->originX,
                            bounds.y + v + map.originY - landscape->originY, 1);
                    else
                        dst = saved[v * bounds.w + u];
                }
            }
    }

    void restore(Region& map)
    {
        map.traveller = { };
        if (!landscape)
            for (int v = 0; v < bounds.h; ++v)
                std::copy_n(saved.data() + v * bounds.w, bounds.w, &map.pixel(bounds.x, bounds.y + v));
        landscape = nullptr;
        litPage = nullptr;
        draw = { };
        bounds = { };
    }
};

}    // namespace

struct Environment::Impl
{
    std::shared_ptr<const Kit> resources;
    const Kit& kit;
    EnvironmentOptions options;
    WorldWeather directWeather;
    Weather outside = Weather::Auto, biome = Weather::Clear;

    struct Visit
    {
        int scene = -1;
        Weather sky = Weather::Auto;
    } visit;

    Region map;
    PlayerPatch player;

    std::vector<BattleFighter> fighters;
    std::vector<BattlePool> pools;
    Image backdrop;
    bool captured{ }, usesPalette{ };
    int viewX{ }, viewY{ };
    static inline std::atomic<uint64_t> nextTerrainId{ };
    uint64_t terrainId{ };
    int lastActor = -1;
    bool ready{ }, collecting{ }, combat{ };
    std::array<const Binding*, scene::cells> groundIds{ };
    SDL_Rect mapView{ }, mapCanvas{ };
    std::vector<int> columns;    // Reuse scalar sampling scratch across frames and slices.

    explicit Impl(const EnvironmentOptions& settings, std::shared_ptr<const Kit> shared = { }) :
        resources(shared ? std::move(shared) : std::make_shared<Kit>(settings.directory)),
        kit(*resources),
        options(settings)
    {
    }

    MapKind mapKind() const { return map.world ? MapKind::World : combat ? MapKind::Battle : MapKind::Scene; }

    const Binding* cell(int i, int j) const
    {
        if (!scene::valid(i, j)) return nullptr;
        return groundIds[scene::index(i, j)];
    }

    int rimSlot(int i, int j) const
    {
        const auto grass = [&](int x, int y)
        {
            auto* b = cell(x, y);
            return b && b->kind == Grass && !b->mask[2];
        };
        int code
            = int(grass(i - 1, j)) | int(grass(i + 1, j)) << 1 | int(grass(i, j - 1)) << 2 | int(grass(i, j + 1)) << 3;
        for (int u = 0; u < 2; ++u)
            for (int v = 0; v < 2; ++v)
                if (!(code & ((1 << u) | (4 << v))) && grass(i + 2 * u - 1, j + 2 * v - 1)) code |= 16 << (2 * u + v);
        return kit.slots[code];
    }

    Forecast climate() const;
    void contacts(
        SDL_Surface* target, float sx, float sy, const Daylight& light, const SDL_Rect& clip, bool transparent);
    void lightPools(SDL_Surface* target, float sx, float sy, const Daylight& light, const SDL_Rect& clip);
    void render(SDL_Surface* target, float sx, float sy, Forecast weather, SDL_Surface* source = nullptr,
        const SDL_Rect* strip = nullptr, LightningPath* lightning = nullptr, RainMask* mask = nullptr,
        NightLights* lights = nullptr, bool coveredByPage = false);
    void strike(SDL_Surface* target, float sx, float sy, SDL_Rect clip, const Daylight& light, LightningPath& path);
    void particles(SDL_Surface* target, float sx, float sy, Weather weather, const Daylight& light, int weight,
        bool ambient, NightLights* lights, bool coveredByPage);
};

Environment::Environment() = default;
Environment::~Environment() = default;

void Environment::open(const EnvironmentOptions& options)
{
    options.validate();
    if (!options.directory.empty())
        impl = std::make_unique<Impl>(options);
    else
        impl.reset();
}

bool Environment::active() const { return impl && impl->options.enabled; }

int Environment::worldGround(const GameContent& content, const SpriteGroup& sprites, int x, int y) const
{
    const int id = mapPicture::decode(content.earth[x][y]);
    // MMAP 0 is also the blue filler buried under some mountains. A
    // translucent HD grass edge can expose it as a strip of moving surf.
    // Only extend dry ground under a linked, opaque original landmark.
    if (id || !active() || content.surface[x][y] > 0) return id;
    const int bx = content.buildX[x][y], by = content.buildY[x][y];
    if (bx <= 0 || bx >= world::side || unsigned(by) >= world::side) return id;
    const int object = mapPicture::decode(content.building[bx][by]);
    if (object <= 0 || size_t(object) >= sprites.size()) return id;
    const auto& sprite = sprites[object];
    const auto* feature = impl->kit.get(sprite.hd, MapKind::World);
    const auto* filler = impl->kit.get(sprites[0].hd, MapKind::World);
    if (!feature || feature->kind != Object || !filler || filler->kind != Water) return id;
    // Compact packs store just the covered diamond centres relative to the owner.
    if (sprite.hd && sprite.hd->world)
    {
        if (!std::ranges::contains(sprite.hd->world->coveredCells, std::array{ x - bx, y - by })) return id;
    }
    else
    {
        if (!sprite.surface) return id;
        const int u = iso::x(x - bx, y - by) + sprite.anchorX, v = iso::y(x - bx, y - by) + sprite.anchorY - 8;
        const int w = sprite.surface->w, h = sprite.surface->h;
        if (unsigned(u) >= unsigned(w) || unsigned(v) >= unsigned(h) || sprite.coverage.size() != size_t(w) * h
            || !sprite.coverage[v * w + u])
            return id;
    }
    int foundation = id;
    for (auto [i, j] : { TPosition{ x + 1, y }, { x, y + 1 }, { x - 1, y }, { x, y - 1 } })
    {
        if (unsigned(i) >= world::side || unsigned(j) >= world::side) continue;
        const int n = mapPicture::decode(content.earth[i][j]);
        if (n <= 0 || size_t(n) >= sprites.size()) continue;
        const auto* land = impl->kit.get(sprites[n].hd, MapKind::World);
        // A cliff at a mapped shoreline should still meet the water.
        if (!land) continue;
        if (land->kind == Water) return id;
        if (!foundation && !land->mask[2] && (land->kind == Grass || land->kind == Snow || land->kind == Sand))
            foundation = n;
    }
    return foundation;
}

void Environment::invalidate()
{
    if (impl) impl->ready = false;
}

void Environment::setOptions(const EnvironmentOptions& options)
{
    if (!impl) return;
    if (options.weather != impl->options.weather || options.fixedTime != impl->options.fixedTime)
        impl->directWeather = { };
    if (options.enabled != impl->options.enabled || options.details != impl->options.details
        || options.battles() != impl->options.battles())
        invalidate();
    impl->options = options;
}

void Environment::shareKit(const Environment& source, MapKind kind)
{
    if (!source.impl)
    {
        impl.reset();
        return;
    }
    impl = std::make_unique<Impl>(source.impl->options, source.impl->resources);
    // Only a full scene/battle invalidation changes this layout. Workers must
    // never consult the mutable game tiles while preparing the next page.
    if (kind != MapKind::World)
    {
        impl->visit = source.impl->visit;
        impl->biome = source.impl->biome;
        impl->outside = source.impl->outside;
        impl->groundIds = source.impl->groundIds;
        impl->map.interiors = source.impl->map.interiors;
        impl->combat = kind == MapKind::Battle;
    }
}

void Environment::beginMapArea(SDL_Rect bounds, const EnvironmentOptions& settings, MapKind kind, bool scrolling)
{
    impl->terrainId = ++Impl::nextTerrainId;
    impl->options = settings;
    impl->viewX = impl->viewY = 0;
    impl->collecting = true;
    impl->ready = false;
    impl->combat = kind == MapKind::Battle;
    const bool world = kind == MapKind::World;
    impl->map.reset(bounds.w, bounds.h, bounds.x, bounds.y, world, settings, scrolling);
}

void Environment::copyMapArea(const Environment& landscape, SDL_Rect area)
{
    const auto& src = landscape.impl->map;
    auto& dst = impl->map;
    if (&src == &dst || area.w <= 0 || area.h <= 0 || area.x < src.originX / K || area.y < src.originY / K
        || area.x + int64_t(area.w) > (src.originX + src.width) / K
        || area.y + int64_t(area.h) > (src.originY + src.height) / K)
        throw std::out_of_range("Actor crop outside the source terrain");
    const auto kind = landscape.impl->mapKind();
    beginMapArea(area, landscape.impl->options, kind);
    dst.copyLighting(src);
    dst.cave = src.cave;
    dst.filtered.clear();
    // World actors cast shadows before the penumbra filter. Scene and battle
    // actors are projected onto already filtered pixels, after testing depth.
    const int x = dst.originX - src.originX, y = dst.originY - src.originY;
    rasterBands(dst.height, 96,
        [&](int first, int last)
        {
            for (int i = first; i < last; ++i)
            {
                const int start = (y + i) * src.width + x;
                auto* out = dst.pixels.data() + i * dst.width;
                if (src.world)
                {
                    std::copy_n(src.pixels.data() + start, dst.width, out);
                    std::copy_n(src.terrain.data() + start, dst.width, dst.terrain.data() + i * dst.width);
                }
                else
                    src.copyForeground(out, x, y + i, dst.width);
            }
        });
    dst.rasterRow = dst.height;
    if (kind == MapKind::Battle) impl->ready = true;
}

void Environment::beginWorldPatch(
    const Environment& landscape, SDL_Rect area, const EnvironmentOptions& settings, const HdDraw& actor)
{
    copyMapArea(landscape, area);
    impl->options = settings;
    auto& dst = impl->map;
    place(actor);
    for (const auto& item : dst.items) dst.stamp(item, impl->kit);
}

void Environment::beginScenePatch(const Environment& landscape, SDL_Rect area, SpriteDraw draw)
{
    const auto& src = landscape.impl->map;
    // Reflected color can come from eleven material samples away. Keep
    // its two neighbours as well and clamp only at the actual page edge.
    constexpr int guard = 8;
    const int x = std::max(0, area.x - guard), y = std::max(0, area.y - guard);
    const int w = std::min(src.width / K, area.x + area.w + guard) - x;
    const int h = std::min(src.height / K, area.y + area.h + guard) - y;
    copyMapArea(landscape, { src.originX / K + x, src.originY / K + y, w, h });

    // The mask retains its full page pitch. Only its starting address
    // and the actor's local origin move to the copied rectangle.
    draw.blocks += (y * draw.blockWidth + x) * draw.blockScale;
    draw.blockX -= x;
    draw.blockY -= y;
    impl->ready = true;
    beginView(draw.blockX, draw.blockY);
    player(draw);
    impl->player.landscape = &src;
}

bool Environment::reusableMap(const EnvironmentOptions& settings) const
{
    return impl->ready && impl->map.details == settings.details
        && impl->map.bearing == shadowBearing(settings, impl->map.world);
}

std::shared_ptr<const WorldCoast> Environment::worldCoast() const { return impl->map.coast; }

bool Environment::canReuseCoast(const WorldCoast& coast, const HdDraw& actor, SDL_Rect area) const
{
    if (!actor.sprite) return false;
    const auto* binding = impl->kit.get(actor.sprite->hd, MapKind::World);
    if (!binding || binding->kind != Person || binding->mask[2]) return false;
    return area.x * K >= coast.x && area.y * K >= coast.y && (area.x + area.w) * K <= coast.x + coast.width
        && (area.y + area.h) * K <= coast.y + coast.height;
}

int Environment::shadowReach(const EnvironmentOptions& settings, int height, MapKind kind)
{
    const int bearing = shadowBearing(settings, kind == MapKind::World);
    return (height * bearing + (bearing < 0 ? -7 : 7)) / 8;
}

Weather Environment::shadeMap(SDL_Surface* target, int scale, SDL_Rect viewport, SDL_Rect canvas,
    const EnvironmentOptions& settings, SDL_Surface* source, const SDL_Rect* strip, LightningPath* lightning,
    RainMask* rain, NightLights* lights)
{
    impl->options = settings;
    impl->mapView = viewport;
    impl->mapCanvas = canvas;
    const auto weather = impl->climate();
    if (impl->player.draw.sprite) impl->player.apply(impl->map, impl->kit);
    if (impl->player.litPage) impl->player.measure(impl->map, settings.reflections);
    if (lightning) *lightning = { };
    if (rain)
        rain->bounds = { (impl->map.originX + impl->viewX) / K, (impl->map.originY + impl->viewY) / K,
            target->w / scale, target->h / scale };
    impl->render(target, float(scale), float(scale), weather, source, strip, lightning, rain, lights);
    if (impl->player.litPage) impl->player.keepLandscape(target, scale);
    if (impl->player.draw.sprite) impl->player.restore(impl->map);
    return weather.next;
}

SDL_Rect Environment::shadePatch(SDL_Surface* target, int scale, SDL_Rect viewport, SDL_Rect canvas,
    const EnvironmentOptions& settings, SDL_Surface* litPage, const HdDraw& actor, LightningPath lightning,
    RainMask* rain, bool deferredLights)
{
    auto& patch = impl->player;
    const int x = (impl->map.originX + impl->viewX) / K, y = (impl->map.originY + impl->viewY) / K;
    patch.area = { x - canvas.x, y - canvas.y, target->w / scale, target->h / scale };
    const auto& h = actor.hd;
    patch.cutout
        = { (actor.x - h.x - x) * K, (actor.y - h.y - y) * K, h.source.w * K / h.scale, h.source.h * K / h.scale };
    SDL_Rect origClip;
    SDL_GetSurfaceClipRect(target, &origClip);
    if ((scale == 2 || scale == 4) && patch.area.x >= 0 && patch.area.y >= 0 && patch.area.x + patch.area.w <= canvas.w
        && patch.area.y + patch.area.h <= canvas.h)
        patch.litPage = litPage;
    impl->options = settings;
    impl->mapView = viewport;
    impl->mapCanvas = canvas;
    const auto weather = impl->climate();
    if (patch.draw.sprite) patch.apply(impl->map, impl->kit);
    SDL_Rect active = origClip;
    if (patch.litPage)
    {
        patch.measure(impl->map, settings.reflections);
        const SDL_Rect tight{ patch.tight.x * scale, patch.tight.y * scale, patch.tight.w * scale,
            patch.tight.h * scale };
        if (!SDL_GetRectIntersection(&origClip, &tight, &active)) active = { origClip.x, origClip.y, 0, 0 };
        SDL_SetSurfaceClipRect(target, &active);
    }
    if (active.w > 0 && active.h > 0)
    {
        if (rain) rain->bounds = { x + active.x / scale, y + active.y / scale, active.w / scale, active.h / scale };
        // The terrain batch covers the whole view, including this patch.
        impl->render(
            target, float(scale), float(scale), weather, nullptr, nullptr, &lightning, rain, nullptr, deferredLights);
        if (patch.litPage) patch.keepLandscape(target, scale);
    }
    if (patch.draw.sprite) patch.restore(impl->map);
    patch.litPage = nullptr;
    return active;
}

bool Environment::hasReflections(SDL_Rect area) const
{
    const auto& m = impl->map;
    const int x0 = std::max(0, area.x * K - m.originX), y0 = std::max(0, area.y * K - m.originY);
    const int x1 = std::min(m.width, (area.x + area.w) * K - m.originX);
    const int y1 = std::min(m.height, (area.y + area.h) * K - m.originY);
    for (int y = y0; y < y1; ++y)
    {
        const auto* line = &m.pixel(0, y);
        for (int x = x0; x < x1; ++x)
            if (line[x].reflectsTraveller()) return true;
    }
    return false;
}

void Environment::beginWorld(int width, int height, int cx, int cy, int actor, int shiftX, int shiftY)
{
    if (!active()) return;
    auto& m = impl->map;
    if (!m.world) impl->directWeather = { };
    // The direct renderer has no padded scroll page. Include material
    // outside the visible edge for the 7 × 5 shadow filter (K = 2).
    constexpr int guard = 2;
    const int ox = iso::x(cx, cy) - width / 2 - shiftX - guard, oy = iso::y(cx, cy) - height / 2 - shiftY - guard;
    impl->mapView = { ox + guard, oy + guard, width, height };
    impl->mapCanvas = { };
    width += 2 * guard;
    height += 2 * guard;
    impl->collecting = !impl->ready || !m.world || impl->lastActor != actor
        || m.bearing != shadowBearing(impl->options, true) || m.width != width * K || m.height != height * K
        || m.originX != ox * K || m.originY != oy * K;
    impl->lastActor = actor;
    impl->combat = false;
    clearFighters();
    impl->viewX = impl->viewY = guard * K;
    impl->player.draw = { };
    if (impl->collecting)
    {
        impl->captured = impl->usesPalette = false;
        m.reset(width, height, ox, oy, true, impl->options);
    }
}

void Environment::paletteChanged()
{
    if (impl && impl->usesPalette) impl->captured = false;
}

SDL_Surface* Environment::worldBackdrop(int width, int height) const
{
    if (!active() || !impl->map.world || !impl->captured || impl->collecting) return nullptr;
    auto* image = impl->backdrop.get();
    return image && image->w == width && image->h == height ? image : nullptr;
}

bool Environment::rasterMapRows(int rows)
{ return !active() || !impl->collecting || impl->map.rasterize(impl->kit, rows * K); }

bool Environment::finishMap(const WorldCoast* coast, int lines)
{
    if (!active() || !impl->collecting) return true;
    if (!impl->map.finish(impl->kit, coast, lines)) return false;
    impl->collecting = false;
    impl->ready = true;
    return true;
}

bool Environment::collectingWorld() const { return active() && impl->collecting && impl->map.world; }

namespace
{
constexpr uint64_t forecastPeriod = 240000, forecastFade = 12000;

Weather classifyTerrain(int count, int snow, int sand, int trees)
{
    return snow * 5 > count ? Weather::Snow :
        sand * 2 > count    ? Weather::Dust :
        trees * 5 > count   ? Weather::Mist :
                              Weather::Clear;
}

Weather forecastAt(Weather biome, uint32_t phase, bool world, uint32_t seed = 0)
{
    if (!phase) return biome;
    // World forests share precipitation with nearby grassland.
    const auto roll = visualHash(seed + phase * 4u
                          + (biome == Weather::Snow                ? 1u :
                                  biome == Weather::Dust           ? 2u :
                                  biome == Weather::Mist && !world ? 3u :
                                                                     0u))
        % 100;
    if (biome == Weather::Snow) return roll < 65 ? Weather::Snow : Weather::Clear;
    if (biome == Weather::Dust) return roll < 60 ? Weather::Dust : Weather::Clear;
    if (biome == Weather::Mist && !world)
        return roll < 40 ? Weather::Mist : roll < 70 ? Weather::Clear : roll < 90 ? Weather::Rain : Weather::Storm;
    return roll < (biome == Weather::Mist ? 32 : 58) ? Weather::Clear :
        roll < 72                                    ? Weather::Mist :
        roll < 92                                    ? Weather::Rain :
                                                       Weather::Storm;
}

Weather sceneSky(Weather outside, Weather biome, int scene, uint64_t tick)
{
    if (outside == Weather::Auto)
        return forecastAt(biome, uint32_t(tick / forecastPeriod), false, visualHash(uint32_t(scene)));
    if (biome == Weather::Snow && (outside == Weather::Rain || outside == Weather::Storm)) return Weather::Snow;
    if (biome == Weather::Dust)
    {
        if (outside == Weather::Storm || outside == Weather::Mist) return Weather::Dust;
        if (outside == Weather::Rain || outside == Weather::Snow) return Weather::Clear;
    }
    return outside;
}
}

void Environment::leaveScene(Forecast outside)
{
    if (!impl) return;
    impl->visit = { };
    // Pick the dominant sky actually on screen, even during a world fade.
    impl->outside = outside.mix < 128 ? outside.previous : outside.next;
}

void Environment::layout(
    const scene::Grid* tiles, const SpriteGroup& sprites, MapKind mapKind, GroundMode mode, int sceneId)
{
    // F6 can be off while the user enters a different room.
    if (!impl) return;
    impl->directWeather = { };
    const bool battle = mapKind == MapKind::Battle;
    impl->combat = battle;
    auto& interiors = impl->map.interiors;
    int count = 0, snow = 0, sand = 0, trees = 0;
    std::vector<int> water;
    auto lookup = [&](int word) -> const Binding*
    {
        const int id = mapPicture::decode(word);
        if (word < 0 || size_t(id) >= sprites.size()) return nullptr;
        return impl->kit.get(sprites[id].hd, mapKind);
    };
    for (int i = 0; i < scene::side; ++i)
        for (int j = 0; j < scene::side; ++j)
        {
            const int word = tiles[scene::Ground][i][j];
            // WMP has only the two terrain layers, no SMP elevation field.
            const bool raised = !battle && tiles[scene::Elevation][i][j];
            const Binding* b = lookup(word);
            impl->groundIds[scene::index(i, j)] = raised ? nullptr : b;
            auto& c = interiors.cells[scene::index(i, j)];
            c.naturalWater = !raised && b && b->hasWater && !b->pond;
            if (c.naturalWater) water.push_back(scene::index(i, j));
            c.floor = b ? b->finish : Finish::Plain;
            if (raised && caveFloor(c.floor)) c.floor = Finish::Plain;
            if (raised && c.floor == Finish::Hearth) c.floor = Finish::Carpet;
            if (!raised && word == 0 && b && b->kind == None) c.floor = Finish::Void;
            c.occupied = tiles[scene::Building][i][j] >= 2;
            c.scenery = c.occupied ? lookup(tiles[scene::Building][i][j]) : nullptr;
            const auto kind = c.scenery ? c.scenery->kind : None;
            c.blocked = c.occupied && (kind == Wall || kind == Cave || kind == None);
            if (c.floor != Finish::Void && (word > 0 || c.occupied))
            {
                ++count;
                snow += b && b->kind == Snow;
                sand += b && b->kind == Sand;
                trees += kind == Tree;
            }
        }
    // A full water tile doubles as the center of a garden pond or lake.
    // Flood from all natural banks together, leaving isolated ponds alone.
    for (size_t i = 0; i < water.size(); ++i)
    {
        scene::neighbors(water[i],
            [&](int adj)
            {
                const auto* b = impl->groundIds[adj];
                auto& c = interiors.cells[adj];
                if (!b || !b->hasWater || c.naturalWater) return;
                c.naturalWater = true;
                water.push_back(adj);
            });
    }
    interiors.connect(impl->kit.roomLighting);
    interiors.rockVoid = mode != GroundMode::Disabled && (interiors.cavern || mode != GroundMode::Open);
    impl->biome = classifyTerrain(count, snow, sand, trees);
    if (!battle && sceneId >= 0 && impl->visit.scene != sceneId)
    {
        const auto tick = impl->options.fixedTime.value_or(SDL_GetTicks());
        const auto outside = impl->options.fixedTime ? Weather::Auto : impl->outside;
        impl->visit
            = { sceneId, interiors.underground ? Weather::Clear : sceneSky(outside, impl->biome, sceneId, tick) };
    }
}

bool Environment::wallHanging(const HdRecord* support, const HdRecord* ornament) const
{
    if (!active()) return false;
    const auto* wall = impl->kit.get(support, MapKind::Scene);
    const auto* art = impl->kit.get(ornament, MapKind::Scene);
    return wall && wall->kind == Wall && art && art->surface.mount;
}

void Environment::beginScene(int width, int height, int originX, int originY)
{
    if (!active()) return;
    impl->terrainId = ++Impl::nextTerrainId;
    impl->mapView = impl->mapCanvas = { };
    impl->ready = false;
    impl->collecting = false;
    impl->backdrop.reset();
    impl->captured = false;
    impl->map.reset(width, height, originX, originY, false, impl->options);
}

bool Environment::hasScene() const
{ return active() && impl->ready && !impl->map.world && impl->map.bearing == shadowBearing(impl->options, false); }

void Environment::beginView(int x, int y)
{
    if (!active()) return;
    if (!impl->ready) impl->map.finish(impl->kit);
    impl->ready = true;
    impl->viewX = x * K;
    impl->viewY = y * K;
    impl->player.draw = { };
    clearFighters();
}

SDL_Rect Environment::sceneColorBounds(
    const CachedSprite& sprite, const HdSample& h, int x, int y, DrawLayer layer) const
{
    const SDL_Rect original{ x - h.x, y - h.y, h.source.w / h.scale, h.source.h / h.scale };
    if (layer != DrawLayer::Building) return original;
    const auto& kit = impl->kit;
    const auto* b = kit.get(sprite.hd, impl->mapKind());
    if (!b || !b->aquatic) return original;
    const SDL_Rect flowers{ x - kit.pivot[0], y - kit.pivot[1], atlas::lotusWidth / atlas::density,
        atlas::lotusHeight / atlas::density };
    SDL_Rect both;
    SDL_GetRectUnion(&original, &flowers, &both);
    return both;
}

HdSample Environment::place(const HdDraw& draw, int x, int y, DrawLayer layer, int order)
{
    if (!active() || !draw.sprite) return { };
    auto& region = impl->map;
    const int px = draw.x + (region.world ? impl->viewX / K : 0);
    const int py = draw.y + (region.world ? impl->viewY / K : 0);
    if (!draw.hd.image)
    {
        const auto* base = draw.sprite->surface.get();
        if (region.world && base && base->format == SDL_PIXELFORMAT_INDEX8 && (base->w > 1 || base->h > 1))
            impl->usesPalette = true;
        region.queue({ { }, px, py, None, 0, nullptr, draw.sprite }, impl->kit, order);
        return { };
    }
    const auto& kit = impl->kit;
    const Binding* b = kit.get(draw.sprite->hd, impl->mapKind());
    const Binding* earth = region.world ? nullptr : impl->cell(x, y);
    if (region.details && b && b->aquatic && earth && earth->pond && layer == DrawLayer::Building)
    {
        const SDL_Rect frame{ (x % atlas::lotusSide) * atlas::lotusWidth, (y % atlas::lotusSide) * atlas::lotusHeight,
            atlas::lotusWidth, atlas::lotusHeight };
        HdSample flowers{ kit.lotus, nullptr, frame, kit.pivot[0], kit.pivot[1], atlas::density };
        region.queue({ flowers, draw.x, draw.y, Lily }, kit, order);
        return flowers;
    }
    const int rim
        = region.details && b && b->pond && b == earth && layer == DrawLayer::Ground ? impl->rimSlot(x, y) : 0;
    Imprint item{ draw.hd, px, py, b ? b->kind : None, rim, b };
    if (b && !region.world)
    {
        const auto& layout = region.interiors;
        const bool scenery = layer == DrawLayer::Building || layer == DrawLayer::Upper || layer == DrawLayer::Mounted;
        if (layer == DrawLayer::Ground && b->pond)
        {
            // The renderer repeats edge tiles beyond the playable map.
            // Repeat their water classification across that apron too.
            const int i = std::clamp(x, 0, scene::last), j = std::clamp(y, 0, scene::last);
            item.naturalWater = layout.cells[scene::index(i, j)].naturalWater;
        }
        item.finish = b->finish;
        if (!scenery && b->kind == Floor && scene::valid(x, y))
        {
            const auto& cell = layout.cells[scene::index(x, y)];
            if (cell.floor == item.finish || (cloth(cell.floor) && cloth(item.finish))
                || (!region.details && cell.floor == Finish::HotRock && item.finish == Finish::Hearth))
                item.roomLight = cell.roomLight;
        }
        if ((layer == DrawLayer::Building || layer == DrawLayer::Upper) && b->kind == Object && scene::valid(x, y))
            item.roomLight = layout.cells[scene::index(x, y)].roomLight;
        if (layer == DrawLayer::Mounted && b->kind == Object)
        {
            item.mounted = true;
            item.kind = Wall;
        }
        if (item.kind == Wall && scenery && scene::valid(x, y))
        {
            // The grille, its sill and all hanging art share the same fill.
            // Corners can face either of the two rooms towards the camera.
            const auto* support = item.mounted ? layout.cells[scene::index(x, y)].scenery : b;
            if (support && support->slope >= 0 && scene::valid(x + 1, y))
                item.roomLight = layout.cells[scene::index(x + 1, y)].roomLight;
            if (support && support->slope <= 0 && scene::valid(x, y + 1))
                item.roomLight = std::max(item.roomLight, layout.cells[scene::index(x, y + 1)].roomLight);
        }
        if (pane(item.finish) && layer != DrawLayer::Ground) item.window = layout.window(x, y, b);
        if (caveFace(item.finish) && !layout.cavern) item.finish = Finish::Plain;
        if (layout.underground && !scenery && b->kind == Paving && !b->mask[2])
        {
            item.kind = Floor;
            item.finish = Finish::Stone;
        }
        if (region.details && layer == DrawLayer::Ground && b == earth && b->finish == Finish::Hearth
            && scene::valid(x, y) && layout.cells[scene::index(x, y)].floor == Finish::HotRock)
        {
            item.finish = Finish::HotRock;
            item.kind = Cave;
        }
    }
    region.queue(std::move(item), kit, order);
    return { };
}

void Environment::player(const SpriteDraw& draw)
{
    if (active() && impl->ready && !impl->map.world) impl->player.draw = draw;
}

// The pivot includes the painted flight height. A leap projects only
// the visible crop, keeping its clearance above the ground.
float Environment::BattleFighter::lift() const
{ return count ? 0.f : std::max(0.f, image.y - float(image.source.h) / image.scale); }

float Environment::BattleFighter::reach() const { return std::max(0.f, image.y + feet[0][1]); }

SDL_Rect Environment::BattleFighter::bounds(int bearing, bool reflective) const
{
    const auto& front = feet[0];
    const auto& back = feet[1];
    const float cast = bearing / 8.f * reach();
    const float margin = 2 + .064f * reach();    // widest penumbra and water wobble
    const float width = float(image.source.w) / image.scale;
    const int l = int(std::floor(std::min(std::min(front[0], back[0]) - 28, -image.x + std::min(0.f, cast) - margin)));
    const int r
        = int(std::ceil(std::max(std::max(front[0], back[0]) + 28, width - image.x + std::max(0.f, cast) + margin)));
    const int t = int(std::floor(back[1] - 20));
    const float down
        = reflective ? std::max(76.f, .375f * reach() + 1) : std::max(18.f, shadowRise(bearing) / 32.f * reach() + 4);
    const int b = int(std::ceil(front[1] + down));
    SDL_Rect result{ x + l, y + t, r - l, b - t };
    const auto shape = fighterShadow(bearing, *this);
    if (shape.oval)
    {
        const SDL_Rect oval{ x + int(std::floor(shape.cx - shape.halfWidth())),
            y + int(std::floor(shape.cy - shape.halfHeight())), int(std::ceil(2 * shape.halfWidth())) + 1,
            int(std::ceil(2 * shape.halfHeight())) + 1 };
        SDL_GetRectUnion(&result, &oval, &result);
    }
    return result;
}

Environment::ContactShadow::ContactShadow(int sun) :
    diffuse(1.f - sun / 255.f),
    bodyWidth(21.f + 6.f * diffuse),
    bodyRadius(7.f + 4.f * diffuse),
    soleWidth(7.f + 1.5f * diffuse),
    soleRadius(2.8f + 1.4f * diffuse)
{
}

void Environment::fighter(SpriteDraw& draw, std::span<const std::array<float, 2>> feet)
{
    if (!active() || !impl->ready || !impl->combat || impl->map.world || !draw.hd.image) return;
    if (feet.size() > 2
        || !std::ranges::all_of(feet,
            [](auto foot)
            {
                return std::abs(foot[0]) <= 64 && std::abs(foot[1]) <= 64;
            }))
        return;
    auto& actor = impl->fighters.emplace_back();
    actor.image = draw.hd;
    actor.x = draw.x;
    actor.y = draw.y;
    actor.count = int(feet.size());
    std::copy(feet.begin(), feet.end(), actor.feet.begin());
    if (actor.count == 1) actor.feet[1] = actor.feet[0];
    if (actor.feet[0][1] < actor.feet[1][1]) std::swap(actor.feet[0], actor.feet[1]);
    // Preserve the original hit flash and selection highlights.
    if (draw.mixAlpha) return;
    const auto weather = impl->climate();
    const Daylight light(impl->options, weather);
    const int night = light.night;
    const auto& map = impl->map;
    const auto center = actor.center();
    const int x = impl->viewX + actor.x * K + int(std::floor(center.x * K));
    const int y = impl->viewY + actor.y * K + int(std::floor(center.y * K));
    if (map.inside(x, y))
    {
        const auto& p = map.pixel(x, y);
        const int lamp = std::max(p.lamp, p.sconce);
        if (p.finish == Finish::HotRock || p.heat > 64)
        {
            draw.mixColor = 0xffff772b;
            draw.mixAlpha = p.finish == Finish::HotRock ? 32 : 8 + p.heat / 10;
        }
        else if (p.kind == Cave || map.interiors.underground)
        {
            const bool warm = p.finish == Finish::Ochre || p.finish == Finish::OchreFace;
            draw.mixColor = warm ? 0xff623923 : 0xff172946;
            draw.mixAlpha = 34 - std::max(p.skylight * (warm ? light.caveSun() : 182) >> 8, lamp) / 9;
        }
        else if (!night && p.shelter)
        {
            const int fill = std::max(lamp, p.beam * light.sun >> 8);
            draw.mixColor = fill > 96 ? 0xffffb460 : 0xff493129;
            draw.mixAlpha = fill > 96 ? 6 + fill / 24 : 22 - fill / 6;
        }
        if (draw.mixAlpha) return;
    }
    if (night)
    {
        draw.mixColor = 0xff122559;
        draw.mixAlpha = night * 23 / 256;
    }
    else
    {
        const int cool = 9 * weather.weight(Weather::Mist) + 6 * light.rain;
        const int gold = map.inside(x, y) ? (light.warm * 10 >> 8) * weather.weight(Weather::Clear) : 0;
        if (cool + gold)
        {
            draw.mixColor = blend(0xffffbb62, 0xffa8c5db, cool * 256 / (cool + gold));
            draw.mixAlpha = (cool + gold + 128) >> 8;
        }
    }
}

void Environment::battleEffect(int x, int y, const EffectAccent& a)
{
    if (!active() || !impl->ready || !impl->combat || a.strength <= 0) return;
    // Baked spark cores can be almost white. Expand channel differences
    // to retain their hue in reflected light.
    const int lo = std::min({ red(a.color), green(a.color), blue(a.color) });
    const int hi = std::max({ red(a.color), green(a.color), blue(a.color) });
    const int gain = std::clamp(144 / std::max(1, hi - lo), 1, 10);
    auto tint = [&](int c)
    {
        return hi - (hi - c) * gain;
    };
    impl->pools.push_back({ x + std::clamp(a.x, -16, 16), y, std::clamp(a.radius + 12, 24, 56), clamp8(a.strength),
        rgb(tint(red(a.color)), tint(green(a.color)), tint(blue(a.color))) });
}

bool Environment::hasFighters() const { return impl && (!impl->fighters.empty() || !impl->pools.empty()); }

void Environment::clearFighters()
{
    if (!impl) return;
    impl->fighters.clear();
    impl->pools.clear();
}

void Environment::BattleFighter::appendShadow(
    int bearing, std::vector<SDL_Vertex>& vertices, std::vector<int>& indices, bool oval) const
{
    const auto shape = fighterShadow(bearing, *this);
    if (oval)
    {
        if (!shape.oval) return;
        const int base = int(vertices.size());
        const auto corner = [&](float u, float v)
        {
            const float along = (2 * u - 1) * shape.length, across = (2 * v - 1) * shape.radius;
            vertices.push_back({ { x + shape.cx + along * shape.ax - across * shape.ay,
                                     y + shape.cy + along * shape.ay + across * shape.ax },
                { 0, 0, 0, shape.oval }, { u, v } });
        };
        corner(0, 0);
        corner(1, 0);
        corner(1, 1);
        corner(0, 1);
        indices.insert(indices.end(), { base, base + 1, base + 2, base, base + 2, base + 3 });
        return;
    }
    if (!shape.silhouette) return;
    const auto [depth, span, sign, shoe, knee] = Stance(feet);
    const auto& front = feet[0];
    const float bx = bearing / 8.f, by = shadowRise(bearing) / 32.f;
    const float left = -float(image.x), right = left + float(image.source.w) / image.scale;
    // Clip the UVs at the sole instead of stretching the transparent
    // bottom margin (or a low weapon) into the projected legs.
    const float tip = reach();
    const float bottom = std::max(lift(), tip - float(image.source.h) / image.scale);
    if (tip <= bottom) return;
    const auto vertex = [&](float u, float z, SDL_FPoint offset)
    {
        const float across = span ? std::clamp((sign * (u - front[0]) - shoe) / (span - 2 * shoe), 0.f, 1.f) : 0.f;
        const float back = across * std::clamp((knee - z) / (knee - depth), 0.f, 1.f);
        // Both lower corners collapse onto the rear sole. Give them the
        // same UV and opacity regardless of which triangle survives.
        const float sampleZ = std::clamp(back * depth, z, tip);
        const float ray = std::max(0.f, z - back * depth);
        // MAX keeps the opaque core and a softer rim where only an offset
        // projection reaches. Repeating a caster cannot strengthen either.
        const float weight = offset.x == 0 ? 1.f : .36f;
        const float alpha = weight * shape.silhouette * characterShadowOpacity((sampleZ - bottom) / (tip - bottom));
        vertices.push_back({ { x + u + (bx + offset.x) * ray, y + front[1] - back * depth + (by + offset.y) * ray },
            { 0, 0, 0, alpha },
            { (image.source.x + (u - left) * image.scale) / image.image->w,
                (image.source.y + (tip - sampleZ) * image.scale) / image.image->h } });
    };
    const auto strip = [&](float l, float r, float high, float low)
    {
        if (l >= r || high <= low) return;
        constexpr SDL_FPoint taps[]
            = { { 0, 0 }, { -.016f, -.006f }, { .006f, -.016f }, { .016f, .006f }, { -.006f, .016f } };
        for (auto tap : taps)
        {
            const int i = int(vertices.size());
            vertex(l, high, tap);
            vertex(r, high, tap);
            vertex(r, low, tap);
            vertex(l, low, tap);
            indices.insert(indices.end(), { i, i + 1, i + 2, i, i + 2, i + 3 });
        }
    };
    if (!depth || !span || bottom >= knee)
    {
        strip(left, right, tip, bottom);
        return;
    }
    strip(left, right, tip, knee);
    const float split = std::clamp(depth, bottom, tip);
    const float cuts[] = { left, std::clamp(std::min(front[0], feet[1][0]) + shoe, left, right),
        std::clamp(std::max(front[0], feet[1][0]) - shoe, left, right), right };
    for (int i = 0; i < 3; ++i)
    {
        strip(cuts[i], cuts[i + 1], std::min(tip, knee), split);
        strip(cuts[i], cuts[i + 1], split, bottom);
    }
}

Environment::GpuBattleContacts Environment::gpuBattleContacts(const EnvironmentOptions& settings) const
{
    GpuBattleContacts out;
    if (!active() || !impl->ready || !hasFighters()) return out;
    const auto weather = impl->climate();
    const Daylight light(settings, weather);
    out.terrainId = impl->terrainId;
    out.viewX = impl->viewX;
    out.viewY = impl->viewY;
    out.bearing = impl->map.bearing;
    out.sun = light.sun;
    out.castOpacity = uint8_t(std::lround(fighterShadowStrength * light.sun));
    out.rain = light.rain;
    out.haze = light.haze;
    out.reflections = settings.reflections;
    out.fighters = impl->fighters;
    out.pools = impl->pools;
    for (const auto& fighter : out.fighters)
    {
        const auto box = fighter.bounds(out.bearing, out.reflections);
        SDL_GetRectUnion(&out.fighterBounds, &box, &out.fighterBounds);
    }
    for (const auto& pool : out.pools)
    {
        const SDL_Rect box{ pool.x - pool.radius, pool.y - (pool.radius + 1) / 2, pool.radius * 2, pool.radius + 1 };
        SDL_GetRectUnion(&out.poolBounds, &box, &out.poolBounds);
    }
    return out;
}

void Environment::buildContactMask(ContactMask mask, SDL_Rect viewport, std::vector<uint32_t>& pixels, int rain) const
{
    pixels.clear();
    if (!active() || !impl->ready || viewport.w <= 0 || viewport.h <= 0) return;
    const auto& m = impl->map;
    // A sun mask subtracts the coverage already baked into the page. Outside
    // the receiving ground, suppress the entire cast.
    pixels.resize(size_t(viewport.w) * viewport.h, mask == ContactMask::Sun ? 0xff000000u : 0u);
    bool reflective = false;
    for (int y = 0; y < viewport.h; ++y)
    {
        const int iy = impl->viewY + (viewport.y + y) * K;
        if (unsigned(iy) >= unsigned(m.height)) continue;
        const auto* line = &m.pixel(0, iy);
        auto* row = pixels.data() + size_t(y) * viewport.w;
        for (int x = 0; x < viewport.w; ++x)
        {
            const int ix = impl->viewX + (viewport.x + x) * K;
            if (unsigned(ix) >= unsigned(m.width)) continue;
            const auto& p = line[ix];
            if (!ground(p.kind) && p.kind != Cave) continue;
            switch (mask)
            {
            case ContactMask::Ground:
                row[x] = ((p.kind == Water ? 107u : 255u) << 24) | (ContactShadow::color & 0x00ffffffu);
                break;
            case ContactMask::Sun:
                row[x] = uint32_t(clamp8(int(std::lround(coveredSun(p, m.shadowAt(ix, iy)) * 255)))) << 24;
                break;
            case ContactMask::Reflection:
                if (p.reflectsFighters(rain))
                {
                    const int power = p.fighterReflection(
                        p.kind == Water ? 100 : 49, rain, impl->kit.fields, ix + m.originX, iy + m.originY);
                    if (power > 0)
                    {
                        reflective = true;
                        row[x] = (uint32_t(clamp8(power)) << 24) | 0x00ffffffu;
                    }
                }
                break;
            }
        }
    }
    if (mask == ContactMask::Reflection && !reflective) pixels.clear();
}

void Environment::paintContacts(
    SDL_Surface* target, float sx, float sy, const EnvironmentOptions& settings, SDL_Rect clip, ContactPass pass)
{
    if (!active() || !impl->ready || !hasFighters() || !target || clip.w <= 0 || clip.h <= 0) return;
    impl->options = settings;
    const auto weather = impl->climate();
    const Daylight light(settings, weather);
    auto paint = [&](int first, int end)
    {
        const SDL_Rect band{ clip.x, clip.y + first, clip.w, end - first };
        if (pass != ContactPass::Lights) impl->contacts(target, sx, sy, light, band, pass == ContactPass::Shadows);
        if (pass != ContactPass::Shadows) impl->lightPools(target, sx, sy, light, band);
    };
    if (int64_t(clip.w) * clip.h < 256 * 256 || clip.h < 96)
        paint(0, clip.h);
    else
        rasterBands(clip.h, 48, paint);
}

namespace
{
uint32_t screenLight(uint32_t base, uint32_t tint, int power)
{
    auto channel = [&](int c, int light)
    {
        return c + (((255 - c) * light * power + 32768) >> 16);
    };
    return rgb(channel(red(base), red(tint)), channel(green(base), green(tint)), channel(blue(base), blue(tint)));
}

// Evaluate in local pixel space so a translated scratch rectangle samples
// exactly the same squared falloff as the corresponding part of the page.
template <class Paint>
void radial(SDL_Surface* target, SDL_Rect clip, float sx, float sy, float cx, float cy, float rx, float ry, Paint paint)
{
    cx *= sx;
    cy *= sy;
    rx *= sx;
    ry *= sy;
    const int l = std::max(clip.x, int(std::floor(cx - rx))), r = std::min(clip.x + clip.w, int(std::ceil(cx + rx)));
    const int t = std::max(clip.y, int(std::floor(cy - ry))), b = std::min(clip.y + clip.h, int(std::ceil(cy + ry)));
    if (l >= r || t >= b) return;
    const float ax = 1 / (rx * rx), ay = 1 / (ry * ry);
    for (int y = t; y < b; ++y)
    {
        auto* dst = argbRow(target, y);
        const float dy = y + .5f - cy, span = 1 - dy * dy * ay;
        for (int x = l; x < r; ++x)
        {
            const float dx = x + .5f - cx, f = span - dx * dx * ax;
            if (f > 0) paint(dst[x], x, y, f * f);
        }
    }
}
}

// The presenter has queued the actors but has not composited them yet.
// Project onto visible receiving materials only. No depth writes and no
// mutations of the cached terrain, even for an airborne or overlapping pose.
void Environment::Impl::contacts(
    SDL_Surface* target, float sx, float sy, const Daylight& light, const SDL_Rect& clip, bool transparent)
{
    const auto composite = [transparent](uint32_t below, uint32_t color, int alpha)
    {
        return transparent ? argbOver(color, below, alpha) : blend(below, color, alpha);
    };

    // Work on this band's occupied region only. Reflections land first, then
    // apply the strongest cast and the strongest contact once per pixel.
    struct Coverage
    {
        uint8_t cast{ }, contact{ };
    };

    SDL_Rect area{ };
    for (const auto& actor : fighters)
    {
        const auto box = actor.bounds(map.bearing, false);
        const int l = int(std::floor(box.x * sx)), t = int(std::floor(box.y * sy));
        const SDL_Rect scaled{ l, t, int(std::ceil((box.x + box.w) * sx)) - l,
            int(std::ceil((box.y + box.h) * sy)) - t };
        SDL_Rect visible;
        if (SDL_GetRectIntersection(&scaled, &clip, &visible)) SDL_GetRectUnion(&area, &visible, &area);
    }
    const ContactShadow footprint(light.sun);
    std::vector<Coverage> shadows(size_t(area.w) * area.h);
    for (const auto& actor : fighters)
    {
        const auto& im = actor.image;
        const auto sample = [&](float x, float y)
        {
            int u = int(std::floor((x + im.x) * im.scale)), v = int(std::floor((y + im.y) * im.scale));
            return unsigned(u) < unsigned(im.source.w) && unsigned(v) < unsigned(im.source.h) ?
                argbRow(im.image.get(), im.source.y + v)[im.source.x + u] :
                0u;
        };
        const float bx = map.bearing / 8.f, by = shadowRise(map.bearing) / 32.f;
        const auto box = actor.bounds(map.bearing, options.reflections);
        const int l = std::max(clip.x, int(std::floor(box.x * sx)));
        const int r = std::min(clip.x + clip.w, int(std::ceil((box.x + box.w) * sx)));
        const int t = std::max(clip.y, int(std::floor(box.y * sy)));
        const int b = std::min(clip.y + clip.h, int(std::ceil((box.y + box.h) * sy)));
        if (t >= b || l >= r) continue;
        const auto& a = actor.feet[0];
        const auto& z = actor.feet[1];
        const auto [depth, span, sign, shoe, knee] = Stance(actor.feet);
        const float lift = actor.lift(), tip = a[1] + by * actor.reach();
        const auto shape = fighterShadow(map.bearing, actor);
        const float inverseHeight = 1.f / std::max(1.f, actor.reach() - lift);
        const auto [centerX, centerY] = actor.center();
        const float slope = actor.count == 2 && std::abs(a[0] - z[0]) > 3 ?
            std::clamp((a[1] - z[1]) / (a[0] - z[0]), -.52f, .52f) :
            0.f;
        // The contact box includes the entire possible reflection. Avoid
        // evaluating every shadow tap and foot ellipse over that large area
        // while the battle menus are open. Allow for tilted and raised feet.
        constexpr float footSpan = 14.f;
        const float bodyShade = footprint.bodyShade(actor.count);
        constexpr int waterPower = 100;
        constexpr float waterFade = 1.5f;
        const float tilt = std::abs(slope) * footSpan;
        const float top = std::min(centerY - tilt - footprint.bodyRadius, std::min(a[1], z[1]) - footprint.soleRadius);
        const float bottom
            = std::max(centerY + tilt + footprint.bodyRadius, std::max(a[1], z[1]) + footprint.soleRadius);
        for (int y = t; y < b; ++y)
        {
            auto* dst = argbRow(target, y);
            const float ly = (y + .5f) / sy;
            const float dy = ly - actor.y;
            const bool sunRow = light.sun && shape.silhouette && dy >= z[1] + by * lift && dy < tip;
            const bool ovalRow = light.sun && shape.oval && std::abs(dy - shape.cy) < shape.halfHeight();
            // Round both limits outwards. Water has the longest reflection.
            const bool shadeRow = sunRow || ovalRow || (dy >= top - 1 && dy <= bottom + 1);
            const bool mirrorRow
                = options.reflections && dy >= centerY - tilt - 1 && dy <= centerY + tilt + waterPower / waterFade + 1;
            if (!shadeRow && !mirrorRow) continue;
            // Invert the two rigid shoe strips once per scanline. The back
            // shin runs from its own sole to the common, unwarped knee row.
            // Below the front sole the connecting strip ends on the ground.
            const float height = (dy - a[1]) / by;
            const bool split = sunRow && depth > 0 && height < knee;
            const float phase = split ? (dy - z[1]) / (depth + by * knee) : 0.f;
            const float backHeight = phase * knee;
            const float backV = z[1] - phase * (knee - depth);
            const float start = shoe + (height < 0 && split ? (span - 2 * shoe) * (a[1] - dy) / depth : 0.f);
            const float frontRay = std::max(0.f, height);
            const float left = start + sign * bx * frontRay, right = span - shoe + sign * bx * backHeight;
            const float inverse = right != left ? 1.f / (right - left) : 0.f;
            const int iy = viewY + int(ly * K);
            for (int x = l; x < r; ++x)
            {
                const float lx = (x + .5f) / sx;
                const int ix = viewX + int(lx * K);
                if (!map.inside(ix, iy)) continue;
                const auto& p = map.pixel(ix, iy);
                if (!ground(p.kind) && p.kind != Cave) continue;
                const bool wet = p.kind == Water;
                const bool reflects = mirrorRow && p.reflectsFighters(light.rain);
                if (!shadeRow && !reflects) continue;
                const float dx = lx - actor.x;
                const float foot = centerY + slope * std::clamp(dx - centerX, -footSpan, footSpan);
                const float drop = dy - foot;
                if (reflects && drop > 0)
                {
                    const int faded = std::max(0, (wet ? waterPower : 49) - int(drop * (wet ? waterFade : 2.f)));
                    if (int power
                        = p.fighterReflection(faded, light.rain, kit.fields, ix + map.originX, iy + map.originY))
                    {
                        const float wobble = wet ? 1.25f * std::sin(dy * .44f + float(light.tick % 8000) * .00236f) : 0;
                        const auto mirror = sample(dx + wobble, foot - drop);
                        dst[x] = composite(dst[x], mirror, (int(mirror >> 24) * power) >> 8);
                    }
                }
                if (!shadeRow || x < area.x || x >= area.x + area.w || y < area.y || y >= area.y + area.h) continue;
                // A diffuse patch under the body, with small, sharper occlusion
                // under each planted sole. In a leap only the diffuse part stays.
                float shade = bodyShade * ellipse((dx - centerX) / footprint.bodyWidth, drop / footprint.bodyRadius);
                for (int i = 0; i < actor.count; ++i)
                    shade = std::max(shade,
                        ContactShadow::soleShade
                            * ellipse((dx - actor.feet[i][0]) / footprint.soleWidth,
                                (dy - actor.feet[i][1]) / footprint.soleRadius));
                auto& out = shadows[(y - area.y) * area.w + x - area.x];
                const float surface = wet ? .42f : 1.f;
                out.contact = std::max(out.contact, uint8_t(shade * surface));
                const float covered = coveredSun(p, map.shadowAt(ix, iy));
                if (covered >= 1) continue;
                float cast = ovalRow ? shape.coverage(dx, dy) : 0;
                if (sunRow)
                {
                    const auto mask = [&](float ray, float v)
                    {
                        const float u = dx - bx * ray, blur = .65f + ray * (.028f + .035f * footprint.diffuse);
                        int alpha = 2 * int(sample(u, v) >> 24);
                        alpha += int(sample(u - blur, v) >> 24) + int(sample(u + blur, v) >> 24);
                        alpha += int(sample(u, v - blur) >> 24);
                        if (v + blur <= dy - by * ray) alpha += int(sample(u, v + blur) >> 24);
                        const float fraction = std::clamp((ray - lift) * inverseHeight, 0.f, 1.f);
                        return int(alpha * characterShadowOpacity(fraction));
                    };
                    int coverage = 0;
                    if (!split)
                        coverage = mask(height, a[1] - height);
                    else
                    {
                        const float across = sign * (dx - a[0]);
                        if (height >= 0 && across <= left) coverage = mask(height, a[1] - height);
                        if (across >= right) coverage = std::max(coverage, mask(backHeight, backV));
                        // A grazing ray can fold the bridge over a leg. Union
                        // coverage instead of darkening the overlap twice.
                        if (across > std::min(left, right) && across < std::max(left, right))
                        {
                            const float f = (across - left) * inverse;
                            const float frontV = std::min(dy, a[1]) - frontRay;
                            coverage = std::max(
                                coverage, mask(frontRay + f * (backHeight - frontRay), frontV + f * (backV - frontV)));
                        }
                    }
                    cast = std::max(cast, shape.silhouette * coverage / (6.f * 255.f));
                }
                const float extra = std::max(0.f, cast - covered);
                out.cast = std::max(out.cast, uint8_t(extra * light.sun * fighterShadowStrength * surface));
            }
        }
    }
    for (int v = 0; v < area.h; ++v)
    {
        auto* dst = argbRow(target, area.y + v) + area.x;
        for (int u = 0; u < area.w; ++u)
        {
            const auto [cast, contact] = shadows[v * area.w + u];
            const int alpha = cast + contact - ((cast * contact) >> 8);
            if (alpha) dst[u] = composite(dst[u], ContactShadow::color, alpha);
        }
    }
}

void Environment::Impl::lightPools(SDL_Surface* target, float sx, float sy, const Daylight& light, const SDL_Rect& clip)
{
    for (const auto& pool : pools)
    {
        const int strength = pool.energy(light.sun, light.haze) >> 8;
        radial(target, clip, sx, sy, float(pool.x), float(pool.y), float(pool.radius), pool.radius * .5f,
            [&](uint32_t& out, int x, int y, float f)
            {
                const int ix = viewX + int((x + .5f) * K / sx), iy = viewY + int((y + .5f) * K / sy);
                if (!map.inside(ix, iy)) return;
                const auto& p = map.pixel(ix, iy);
                if (ground(p.kind) || p.kind == Cave)
                    out = screenLight(out, pool.color, int(f * (p.kind == Cave ? pool.power * 3 / 4 : strength)));
            });
    }
}

void Environment::paint(SDL_Surface* target, float sx, float sy)
{
    if (!active() || !impl->ready || !target || target->format != SDL_PIXELFORMAT_ARGB8888) return;
    // The world has no terrain cache of its own. Save its unlit pixels at
    // output resolution after the original sort, before this pass and the UI.
    if (impl->map.world && !worldBackdrop(target->w, target->h))
    {
        SDL_Rect clip;
        SDL_GetSurfaceClipRect(target, &clip);
        auto& image = impl->backdrop;
        if (clip.w == target->w && clip.h == target->h)
        {
            if (!image || image->w != target->w || image->h != target->h)
                image.reset(SDL_CreateSurface(target->w, target->h, target->format), SDL_DestroySurface);
            if (image)
            {
                SDL_SetSurfaceBlendMode(image.get(), SDL_BLENDMODE_NONE);
                for (int y = 0; y < target->h; ++y) std::copy_n(argbRow(target, y), target->w, argbRow(image.get(), y));
                impl->captured = true;
            }
        }
    }
    // Resolve local weather from the same static terrain that capture
    // metadata reads, before an actor temporarily covers any tree samples.
    auto weather = impl->climate();
    if (impl->map.world && impl->options.weather == Weather::Auto && !impl->options.fixedTime)
    {
        weather = impl->directWeather.advance(weather, SDL_GetTicks());
        leaveScene(weather);
    }
    else
        impl->directWeather = { };
    impl->player.apply(impl->map, impl->kit);
    impl->render(target, sx, sy, weather);
    if (impl->map.cave)
    {
        const SDL_Rect view{ (impl->map.originX + impl->viewX) / K, (impl->map.originY + impl->viewY) / K,
            int(std::lround(target->w / sx)), int(std::lround(target->h / sy)) };
        const Daylight light(impl->options, weather);
        if (light.caveSun() || impl->map.cave->selfLit)
            CaveLayer{ impl->map.cave, this, view, light.tick, light.caveSun() }.paint(target);
    }
    // Match the resident page path. Shadows and reflections go over
    // the illuminated terrain, before the foreground fighter sprites.
    if (impl->combat && hasFighters())
    {
        SDL_Rect clip;
        SDL_GetSurfaceClipRect(target, &clip);
        paintContacts(target, sx, sy, impl->options, clip);
    }
    impl->player.restore(impl->map);
}

namespace
{
Forecast fadeWeather(Weather from, Weather to, uint64_t elapsed, uint64_t duration)
{
    if (from == to || elapsed >= duration) return to;
    const float s = float(elapsed) / float(duration);
    return { from, to, int(256 * s * s * (3 - 2 * s) + .5f) };
}
}

Forecast WorldWeather::advance(Forecast local, uint64_t tick)
{
    // Keep the calendar fade for stationary views and on first entry.
    // Walking across a region edge used to bypass that fade altogether.
    if (tick < last) *this = { };
    elapsed = std::min(duration, elapsed + (tick - last));
    if (to == Weather::Auto
        || (tick / forecastPeriod != last / forecastPeriod && elapsed == duration && local.previous == to))
    {
        from = local.previous;
        to = local.next;
        duration = forecastFade;
        elapsed = from == to ? duration : tick % forecastPeriod;
    }
    last = tick;
    if (candidate != local.next)
    {
        candidate = local.next;
        since = tick;
    }
    // Ignore short excursions through a grove or across a snow line.
    // Reversing an active fade preserves the exact strength of both skies.
    if (candidate != to && tick - since >= 1500)
    {
        if (elapsed == duration)
        {
            from = to;
            to = candidate;
            duration = 6000;
            elapsed = 0;
        }
        else if (candidate == from)
        {
            std::swap(from, to);
            elapsed = duration - elapsed;
        }
    }
    return fadeWeather(from, to, elapsed, duration);
}

Forecast Environment::Impl::climate() const
{
    if (options.pageForecast) return *options.pageForecast;
    if (options.weather != Weather::Auto) return options.weather;
    if (!ready || (!map.world && map.interiors.underground)) return Weather::Clear;
    auto region = biome;
    if (!map.world)
    {
        if (visit.sky != Weather::Auto) return visit.sky;
        if (combat && outside != Weather::Auto) return outside;
    }
    else
    {
        // Only world travel crosses climate boundaries within one map.
        const int cx = mapView.w ? (mapView.x + mapView.w / 2) * K - map.originX : viewX + 400 * K;
        const int cy = mapView.h ? (mapView.y + mapView.h / 2) * K - map.originY : viewY + 225 * K;
        int count = 0, snow = 0, sand = 0, trees = 0;
        for (int y = cy - 96 * K; y <= cy + 96 * K; y += 8 * K)
            for (int x = cx - 200 * K; x <= cx + 200 * K; x += 8 * K)
            {
                if (!map.inside(x, y)) continue;
                const auto& p = map.pixel(x, y);
                snow += p.substrate == Snow;
                sand += p.substrate == Sand;
                trees += p.kind == Tree;
                ++count;
            }
        region = classifyTerrain(count, snow, sand, trees);
    }
    const auto tick = options.fixedTime.value_or(SDL_GetTicks());
    const auto window = uint32_t(tick / forecastPeriod);
    const Weather next = forecastAt(region, window, map.world);
    const auto offset = tick % forecastPeriod;
    if (!window || offset >= forecastFade) return next;
    return fadeWeather(forecastAt(region, window - 1, map.world), next, offset, forecastFade);
}

void Environment::resolveForecast(EnvironmentOptions& settings, SDL_Rect viewport, WorldWeather* travel)
{
    impl->mapView = viewport;
    impl->options = settings;
    settings.pageForecast = impl->climate();
    if (travel && impl->map.world && settings.weather == Weather::Auto)
        settings.pageForecast = travel->advance(*settings.pageForecast, settings.fixedTime.value_or(SDL_GetTicks()));
    settings.weather = settings.pageForecast->next;
}

Weather Environment::weather() const
{
    if (!active()) return Weather::Clear;
    if (impl->map.world && impl->options.weather == Weather::Auto && !impl->options.fixedTime
        && impl->directWeather.to != Weather::Auto)
        return impl->directWeather.to;
    return impl->climate().next;
}

static SDL_Color horizonColor(const EnvironmentOptions& settings, Forecast weather)
{
    auto color = [&](Weather w) -> SDL_Color
    {
        if (w == Weather::Storm) return { 68, 82, 124, 38 };
        const Daylight light(settings, w);
        const bool mist = w == Weather::Mist, dust = w == Weather::Dust;
        const int veil = mist ? 26 : dust ? 23 : (light.night * 22 + light.warm * 18) >> 8;
        const auto sky = mist ? blend(0xffd9e7ec, 0xff7682b0, light.night) :
            dust              ? 0xffeac58b :
                                blend(0xffffd79b, 0xff6575b0, light.night);
        return { Uint8(red(sky)), Uint8(green(sky)), Uint8(blue(sky)), Uint8(veil) };
    };
    const auto b = color(weather.next);
    if (weather.mix == 256) return b;
    const auto a = color(weather.previous);
    auto channel = [&](int x, int y)
    {
        return Uint8(lerp8(x, y, weather.mix));
    };
    return { channel(a.r, b.r), channel(a.g, b.g), channel(a.b, b.b), channel(a.a, b.a) };
}

SDL_Color Environment::horizon(const EnvironmentOptions& settings)
{ return horizonColor(settings, settings.pageForecast.value_or(settings.weather)); }

void Environment::paintHorizon(SDL_Surface* target, SDL_Color sky)
{
    if (!sky.a) return;
    SDL_Rect clip;
    SDL_GetSurfaceClipRect(target, &clip);
    const int bottom = std::min(clip.y + clip.h, int(target->h * .31f));
    if (bottom <= clip.y) return;
    const uint32_t tint = rgb(sky.r, sky.g, sky.b);
    rasterBands(bottom - clip.y, 32,
        [&](int first, int last)
        {
            for (int y = clip.y + first; y < clip.y + last; ++y)
            {
                const float d = 1 - (y + .5f) / (.31f * target->h);
                const unsigned a = unsigned(sky.a * d * d * (3 - 2 * d) + .5f);
                if (!a) break;
                // Interpolate red and blue together. Only the destination is
                // touched, with no material, noise or source texture samples.
                constexpr unsigned rb = 0xff00ff, g = 0xff00;
                const unsigned rba = (tint & rb) * a, ga = (tint & g) * a;
                auto* dst = argbRow(target, y);
                for (int x = clip.x; x < clip.x + clip.w; ++x)
                {
                    const unsigned c = dst[x];
                    dst[x] = 0xff000000 | ((((c & rb) * (256 - a) + rba) >> 8) & rb)
                        | ((((c & g) * (256 - a) + ga) >> 8) & g);
                }
            }
        });
}

namespace
{
uint8_t rainExposure(const Receiver& p) { return p.shelter || p.kind == None ? 0 : p.kind == Person ? 85 : 255; }

constexpr int weatherMarginX = 6 * iso::stepX, weatherMarginY = 6 * iso::stepY;

// Keep the period stable across zoom and predictive page padding. For a
// direct draw the target itself supplies the field, including its origin.
SDL_Rect particleField(SDL_Rect canvas, SDL_Rect view, bool world, SDL_Rect target)
{
    if (canvas.w)
    {
        const int px = std::clamp((canvas.w - view.w) / 2 - weatherMarginX, 0, iso::stepX);
        const int py = std::clamp((canvas.h - view.h) / 2 - weatherMarginY, 0, iso::stepY);
        target = { canvas.x + px, canvas.y + py, canvas.w - 2 * px, canvas.h - 2 * py };
    }
    if (world)
    {
        target.w += std::max(0, 800 - view.w);
        target.h += std::max(0, 450 - view.h);
    }
    return target;
}

constexpr int rainCount(bool storm) { return storm ? 2420 : 1890; }

// Evaluate the same trajectories for a full map, a crop or the live overlay.
// A streak covers about 50 ms of travel.
template <class Draw>
void forRain(
    SDL_Rect clip, float sx, float sy, SDL_Point origin, SDL_Rect field, Forecast weather, uint64_t tick, Draw draw)
{
    const double t = double(tick % 86400000) * .001;
    const auto wrap = [](double n, int span, int start)
    {
        return n - std::floor((n - start + 24) / span) * span;
    };
    const int spanX = field.w + 48, spanY = field.h + 48;
    for (bool storm : { false, true })
    {
        const int weight = weather.weight(storm ? Weather::Storm : Weather::Rain);
        if (!weight) continue;
        const int count = rainCount(storm);
        for (int i = 0; i < count; ++i)
        {
            const auto seed = visualHash(i + 1);
            const auto variation = visualHash(seed);
            const double depth = .37 + (variation & 65535) * (.63 / 65536.);
            // Fine drops follow the crosswind a little more closely.
            const double size = ((variation >> 16) & 255) / 255.;
            const double slope = (storm ? .37 : .28) + (.5 - size) * .045;
            const double speed = depth * (storm ? 332 : 260);
            const double length = speed * (.043 + .013 * size);
            const double y = wrap((seed >> 16) * spanY / 65536. + t * speed, spanY, field.y) - origin.y;
            const int first = std::max(clip.y, int(std::ceil(y * sy - .5)));
            const int last = std::min(clip.y + clip.h, int(std::ceil((y + length) * sy - .5)));
            if (first >= last) continue;
            const double x = wrap((seed & 65535) * spanX / 65536. - t * speed * slope, spanX, field.x) - origin.x;
            if ((x + 1) * sx < clip.x || (x - length * slope - 1) * sx >= clip.x + clip.w) continue;
            // Stagger the onset so light drizzle has a few visible drops
            // instead of making the whole field almost transparent.
            const int onset = int(variation >> 24);
            const int strength = std::clamp(4 * weight - 3 * onset, 0, 256);
            if (!strength) continue;
            const float headWidth = sx * float(.34 + .21 * depth + .18 * size);
            const float peak = float(depth * strength * (storm ? .48 : .44));
            draw(x, y, slope, length, headWidth, peak, first, last);
        }
    }
}

float streakOpacity(float age)
{
    const float fade = std::min(age * 1.24f, (1 - age) * 5.f);
    return fade * fade * (3 - 2 * fade);
}

template <class Exposure>
void rainStreaks(SDL_Surface* target, float sx, float sy, SDL_Point origin, SDL_Rect field, Forecast weather,
    uint64_t tick, Exposure exposure)
{
    SDL_Rect clip;
    SDL_GetSurfaceClipRect(target, &clip);
    forRain(clip, sx, sy, origin, field, weather, tick,
        [&](double x, double y, double slope, double length, float headWidth, float peak, int first, int last)
        {
            for (int v = first; v < last; ++v)
            {
                const double dy = (v + .5) / sy - y;
                const float age = float(dy / length);
                const float radius = headWidth * (.67f + .42f * age);
                const float width = std::max(1.f, radius);
                const float alpha = peak * streakOpacity(age) * radius / width;
                const double center = (x - dy * slope) * sx - .5;
                const int left = std::max(clip.x, int(std::ceil(center - width)));
                const int right = std::min(clip.x + clip.w, int(std::ceil(center + width)));
                auto* dst = argbRow(target, v);
                for (int u = left; u < right; ++u)
                {
                    const float coverage = 1 - float(std::abs(u - center)) / width;
                    const int a = int(alpha * coverage * exposure(u, v) / 255.f);
                    if (a > 0) dst[u] = blend(dst[u], 0xffbadcf0, a);
                }
            }
        });
}
}

void NightLights::paint(SDL_Surface* target, SDL_Rect view) const
{
    const float sx = float(target->w) / view.w, sy = float(target->h) / view.h;
    SDL_Rect clip;
    SDL_GetSurfaceClipRect(target, &clip);
    for (const auto& s : strips)
    {
        const auto& a = s.rect;
        const int x = int(std::lround((a.x - view.x) * sx)), y = int(std::lround((a.y - view.y) * sy));
        const SDL_Rect area{ x, y, int(std::lround((a.x + a.w - view.x) * sx)) - x,
            int(std::lround((a.y + a.h - view.y) * sy)) - y };
        SDL_Rect visible;
        if (!SDL_GetRectIntersection(&clip, &area, &visible)) continue;
        radial(target, visible, sx, sy, s.x - view.x, s.y - view.y, s.radius, s.radius,
            [&](uint32_t& c, int, int, float f)
            {
                c = screenLight(c, 0xffffa448, int(f * f * s.power));
            });
    }
}

void NightLights::geometry(
    SDL_Rect view, int width, int height, int light, std::vector<SDL_Vertex>& vertices, std::vector<int>& indices) const
{
    vertices.clear();
    indices.clear();
    const float sx = float(width) / view.w, sy = float(height) / view.h;
    for (const auto& s : strips)
    {
        const auto& a = s.rect;
        if (a.x >= view.x + view.w || a.x + a.w <= view.x || a.y >= view.y + view.h || a.y + a.h <= view.y) continue;
        const float intensity = s.power * light / 65536.f;
        const SDL_FColor tint{ intensity, intensity * 164 / 255, intensity * 72 / 255, 1 };
        const int i = int(vertices.size());
        for (float y : { a.y, a.y + a.h })
            for (float x : { a.x, a.x + a.w })
                vertices.push_back({ { (x - view.x) * sx, (y - view.y) * sy }, tint,
                    { .5f + (x - s.x) / (2 * s.radius), .5f + (y - s.y) / (2 * s.radius) } });
        indices.insert(indices.end(), { i, i + 1, i + 2, i + 2, i + 1, i + 3 });
    }
}

uint8_t RainLayer::exposure(int x, int y) const
{
    const SDL_Point p{ view.x + x, view.y + y };
    const auto& mask = actor && SDL_PointInRect(&p, &actor->bounds) ? *actor : *terrain;
    return mask.exposure[(p.y - mask.bounds.y) * mask.bounds.w + p.x - mask.bounds.x];
}

void RainLayer::paint(SDL_Surface* target) const
{
    const float sx = float(target->w) / view.w, sy = float(target->h) / view.h;
    const auto field = particleField(terrain->bounds, view, world, view);
    rainStreaks(target, sx, sy, { view.x, view.y }, field, weather, tick,
        [&](int u, int v)
        {
            return exposure(int((u + .5f) / sx), int((v + .5f) / sy));
        });
}

SDL_Texture* RainLayer::createTexture(SDL_Renderer* renderer)
{
    // One reusable alpha profile for the whole batch, including partial
    // streaks at roof edges. Leave a transparent border for linear sampling.
    constexpr int w = 17, h = 65;
    uint32_t pixels[h][w];
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const float a = streakOpacity(y / 64.f) * (1 - std::abs(x - 8) / 8.f);
            pixels[y][x] = 0x00badcf0u | (uint32_t(255 * a + .5f) << 24);
        }
    auto* tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, w, h);
    if (!tex) return nullptr;
    if (!SDL_UpdateTexture(tex, nullptr, pixels, sizeof(pixels[0]))
        || !SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND) || !SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_LINEAR))
    {
        SDL_DestroyTexture(tex);
        return nullptr;
    }
    return tex;
}

void RainLayer::geometry(
    int width, int height, int light, std::vector<SDL_Vertex>& vertices, std::vector<int>& indices) const
{
    vertices.clear();
    indices.clear();
    const float sx = float(width) / view.w, sy = float(height) / view.h, tint = light / 255.f;
    const auto field = particleField(terrain->bounds, view, world, view);
    forRain({ 0, 0, view.w, view.h }, 1, 1, { view.x, view.y }, field, weather, tick,
        [&](double x, double y, double slope, double length, float headWidth, float peak, int first, int last)
        {
            // Split only when shelter changes. Normally a whole drop needs
            // just four vertices, even on a 4x display.
            auto sample = [&](int v)
            {
                const double center = x - (v + .5 - y) * slope;
                const int u = int(std::floor(center));
                if (unsigned(u) >= unsigned(view.w)) return 0;
                const int value = exposure(u, v);
                if (!value) return 0;
                // Include both sloping corners, even when SDL rounds the left
                // vertex down to the preceding pixel in its software renderer.
                const double extent = std::max(1. / sx, headWidth * 1.09) + slope * .5;
                const int left = std::max(0, int(std::floor(center - extent)));
                const int right = std::min(view.w - 1, int(std::floor(center + extent)));
                return std::min({ value, int(exposure(left, v)), int(exposure(right, v)) });
            };
            int start = first, level = sample(first);
            for (int v = first + 1; v <= last; ++v)
            {
                const int next = v == last ? 0 : sample(v);
                if (next == level) continue;
                if (level)
                {
                    const int base = int(vertices.size());
                    for (int end : { start, v })
                    {
                        const double dy = std::clamp(end - y, 0., length);
                        const float age = float(dy / length);
                        const float cx = float((x - dy * slope) * sx), cy = float((y + dy) * sy);
                        const float radius = headWidth * sx * (.67f + .42f * age), r = std::max(1.f, radius);
                        const SDL_FColor color{ tint, tint, tint, peak * level / (255 * 255) * radius / r };
                        vertices.push_back({ { cx - r, cy }, color, { 0, age } });
                        vertices.push_back({ { cx + r, cy }, color, { 1, age } });
                    }
                    indices.insert(indices.end(), { base, base + 1, base + 2, base + 2, base + 1, base + 3 });
                }
                level = next;
                start = v;
            }
        });
}

CaveLayer Environment::caveLayer(
    const EnvironmentOptions& settings, SDL_Rect view, uint64_t tick, const Environment* actor) const
{
    if (!active() || !impl->map.cave) return { };
    const Daylight light(settings, settings.pageForecast.value_or(Weather::Clear));
    if (!light.caveSun() && !impl->map.cave->selfLit) return { };
    return { impl->map.cave, actor, view, tick, light.caveSun() };
}

template <class Draw> void CaveLayer::quads(Draw draw) const
{
    // Evaluate the slow cloud cover, drifting bands, ripples and flame
    // flicker once per phase rather than once per visible terrain pixel.
    if (!field || view.w <= 0 || view.h <= 0) return;
    const float t = float(tick % 86400000) * .001f;
    const float sky = daylight / 256.f;
    const float cover = .34f + .13f * std::sin(.43f * t) + .10f * std::sin(.73f * t + 1.65f);
    float power[4][256];
    for (int i = 0; i < 256; ++i)
    {
        const float a = i * .024543693f;
        power[CaveField::Sky][i]
            = sky * cover * (.83f + .29f * std::sin(3 * a + .85f * t) + .23f * std::sin(7 * a - .56f * t));
        const float ring = std::max(0.f, std::cos(.22f * i - 2.8f * t));
        power[CaveField::Spring][i] = .14f + .07f * std::sin(a * 4 + .8f * t) + .14f * ring * ring * ring;
        power[CaveField::Flame][i] = .12f + .045f * std::sin(a + 7 * t) + .035f * std::sin(2 * a - 13 * t);
        power[CaveField::Lava][i] = .13f + .06f * std::sin(a + 2.7f * t) + .025f * std::sin(3 * a - 4 * t);
    }
    constexpr SDL_FColor colors[]
        = { { 1, .77f, .45f, 1 }, { .21f, .95f, 1, 1 }, { 1, .48f, .12f, 1 }, { 1, .28f, .035f, 1 } };
    const auto* patch = actor && actor->impl ? &actor->impl->map : nullptr;
    constexpr int step = CaveField::step;
    for (const auto& cell : field->cells)
    {
        const int x = cell.x - view.x, y = cell.y - view.y;
        if (x >= view.w || y >= view.h || x + step <= 0 || y + step <= 0) continue;
        std::array<SDL_FColor, 4> corners;
        bool obscured = false;
        for (int i = 0; i < 4; ++i)
        {
            const auto s = cell.corners[i];
            float v = power[s.source][s.phase] * s.power / 255.f;
            if (patch)
            {
                const int u = (cell.x + step * (i & 1)) * K - patch->originX;
                const int w = (cell.y + step * (i >> 1)) * K - patch->originY;
                if (patch->inside(u, w))
                {
                    const auto& p = patch->pixel(u, w);
                    if (p.kind == Person)
                    {
                        v = 0;
                        obscured = true;
                    }
                    // The baked field already includes stationary shadows.
                    else if (p.shadow > s.shadow && (s.source == CaveField::Sky || s.source == CaveField::Spring))
                        v *= (256.f - p.shadow) / (256.f - s.shadow);
                }
            }
            const auto color = colors[s.source];
            corners[i] = { color.r * v, color.g * v, color.b * v, 1 };
        }
        draw(float(x), float(y), float(step), corners);
        const auto& s = cell.corners[0];
        if (!field->details || obscured || s.power < 42 || s.source == CaveField::Flame) continue;
        const auto seed = visualHash(uint32_t(cell.x) * 92837111u + uint32_t(cell.y));
        if (seed % 37) continue;
        // Keep each mote inside its lit cell. Fade through zero as it
        // drifts upward, so no particle can jump across a cutout.
        const float phase = (seed >> 16) * .000095874f;
        const float a = phase + t * (.68f + (seed & 31) * .025f);
        const float intensity = (.5f + .5f * std::cos(a)) * s.power / 255.f * (s.source == CaveField::Sky ? sky : .65f);
        const auto color = colors[s.source];
        const SDL_FColor center{ color.r * intensity, color.g * intensity, color.b * intensity, 1 };
        const float cx = x + 2.f + 1.2f * std::sin(.71f * t + phase), cy = y + 2.f - 1.2f * std::sin(a);
        constexpr float radius = .72f;
        for (int i = 0; i < 4; ++i)
        {
            std::array<SDL_FColor, 4> glow{ };
            glow[3 - i] = center;
            draw(cx - radius * (1 - (i & 1)), cy - radius * (1 - (i >> 1)), radius, glow);
        }
    }
}

void CaveLayer::geometry(
    int width, int height, int light, std::vector<SDL_Vertex>& vertices, std::vector<int>& indices) const
{
    vertices.clear();
    indices.clear();
    const float sx = float(width) / view.w, sy = float(height) / view.h;
    quads(
        [&](float x, float y, float size, const auto& corners)
        {
            const int base = int(vertices.size());
            for (int i = 0; i < 4; ++i)
            {
                auto c = corners[i];
                c.a = light / 255.f;
                vertices.push_back({ { (x + (i & 1) * size) * sx, (y + (i >> 1) * size) * sy }, c, { } });
            }
            indices.insert(indices.end(), { base, base + 1, base + 2, base + 2, base + 1, base + 3 });
        });
}

void CaveLayer::paint(SDL_Surface* target) const
{
    const float sx = float(target->w) / view.w, sy = float(target->h) / view.h;
    SDL_Rect clip;
    SDL_GetSurfaceClipRect(target, &clip);
    quads(
        [&](float x, float y, float size, const auto& c)
        {
            const int l = std::max(clip.x, int(std::ceil(x * sx - .5f)));
            const int r = std::min(clip.x + clip.w, int(std::ceil((x + size) * sx - .5f)));
            const int top = std::max(clip.y, int(std::ceil(y * sy - .5f)));
            const int end = std::min(clip.y + clip.h, int(std::ceil((y + size) * sy - .5f)));
            for (int j = top; j < end; ++j)
            {
                const float v = ((j + .5f) / sy - y) / size;
                auto* dst = argbRow(target, j);
                for (int i = l; i < r; ++i)
                {
                    const float u = ((i + .5f) / sx - x) / size;
                    // Match the diagonal shared by the two SDL triangles.
                    const auto add = [&](float SDL_FColor::* channel)
                    {
                        const float f = u + v;
                        return int(255
                                * (f <= 1 ? (1 - f) * (c[0].*channel) + u * (c[1].*channel) + v * (c[2].*channel) :
                                            (f - 1) * (c[3].*channel) + (1 - v) * (c[1].*channel)
                                            + (1 - u) * (c[2].*channel))
                            + .5f);
                    };
                    const auto pixel = dst[i];
                    dst[i] = rgb(red(pixel) + add(&SDL_FColor::r), green(pixel) + add(&SDL_FColor::g),
                        blue(pixel) + add(&SDL_FColor::b));
                }
            }
        });
}

void Environment::Impl::render(SDL_Surface* target, float sx, float sy, Forecast weather, SDL_Surface* source,
    const SDL_Rect* strip, LightningPath* lightning, RainMask* mask, NightLights* lights, bool coveredByPage)
{
    const Daylight light(options, weather);
    const auto& f = kit.fields;
    const int sun = light.sun, warm = light.warm, night = light.night;
    const int time = int(light.tick), breeze = time / 87, drift = time / 131, wave = time / 56;
    const int flicker = int(9 * std::sin(time * .010) + 6 * std::sin(time * .021));
    const int rain = light.rain, storm = light.storm, snow = weather.weight(Weather::Snow);
    const int dustWeight = weather.weight(Weather::Dust), calmWeight = 256 - rain - dustWeight;
    const bool raining = rain != 0, dust = dustWeight != 0;
    const int shallows = lerp8(map.world ? 58 : 48, 22, snow);
    const int wetR = 256 - ((44 * rain + 54 * storm) >> 8), wetG = 256 - ((14 * rain + 53 * storm) >> 8);
    const int wetB = 256 - (31 * storm >> 8), blueLift = 6 * rain >> 8;
    const bool reflect = options.reflections;
    const int daylight = (256 - night) * (256 - (144 * rain >> 8)) >> 8;
    SDL_Rect clip;
    SDL_GetSurfaceClipRect(target, &clip);
    // A sliced pass may cover just the camera corridor. Deposit weather
    // once over that surface clip when its last row has been shaded.
    const SDL_Rect surfaceClip = clip;
    if (strip && !SDL_GetRectIntersection(strip, &clip, &clip)) return;
    const int left = std::max(0, clip.x), right = std::min(target->w, clip.x + clip.w);
    const int top = std::max(0, clip.y), bottom = std::min(target->h, clip.y + clip.h);
    if (left >= right || top >= bottom || sx <= 0 || sy <= 0) return;
    const bool grouped = sx == 2 * K && sy == 2 * K && ((left | right | top | bottom) & 1) == 0 && viewX + left / 2 >= 0
        && viewX + right / 2 <= map.width;
    auto& xx = columns;
    if (!grouped)
    {
        xx.resize(right);
        for (int x = left; x < right; ++x) xx[x] = std::clamp(viewX + int((x + .5f) * K / sx), 0, map.width - 1);
    }

    const bool rockVoid = !map.world && map.interiors.rockVoid && !f.crag.empty();
    // At 4x, one material sample covers exactly four distinct art pixels.
    // Share the table lookups, visibility, waves and lighting coefficients
    // while applying the same integer color math to each original texel.
    // Fractional scales and unaligned clips use the same loop one at a time.
    if (!source) source = target;
    const auto& feet = map.traveller;
    // Stay inside the existing actor spans (four logical pixels below the
    // cutout). No extra terrain pass or per-pixel work outside the footprint.
    const int rx = night && feet.h > 0 ? std::min(feet.w / 2, 11 * K) : 0;
    const int ry = std::min(rx / 2, 4 * K);
    const int cx = feet.x + feet.w / 2, cy = feet.y + feet.h - ry / 3;
    auto scan = [&]<int side, bool world>(int y)
    {
        const int iy = std::clamp(viewY + int((y + .5f) * K / sy), 0, map.height - 1);
        const int v = iy + map.originY;
        const Receiver* material = &map.pixel(0, iy);
        const auto* filter = map.filtered.empty() ? nullptr : map.filtered.data() + iy * map.width;
        const auto* clearance = filter && map.filters.rooms ? map.clearance.data() + iy * map.width : nullptr;
        const int inStride = source->pitch / 4, outStride = target->pitch / 4;
        const auto* src = argbRow(source, y);
        auto* dst = argbRow(target, y);
        const int wobble = int(std::round(2 * std::sin(v * .39 + time * .003) + 1.5 * std::sin(v * .83 - time * .005)));
        const int sway = int(std::sin(v * .018 + time * .0015) * 3);
        int begin = left, end = right;
        if (player.litPage)
        {
            const auto [l, r] = player.spans[iy - viewY];
            begin = std::max(left, l * int(sx) / K);
            end = std::min(right, r * int(sx) / K);
        }
        for (int x = begin; x < end; x += side)
        {
            const int ix = side == 2 ? viewX + x / 2 : xx[x], u = ix + map.originX;
            const auto& p = material[ix];
            const int k = p.kind;
            const int shadeLevel = filter ? filter[ix].shadow : p.shadow;
            if (k == None)
            {
                if (rockVoid)
                {
                    // None also owns unregistered sprites. Test each unlit
                    // texel independently, even in a shared 4x material block.
                    uint32_t rock = 0;
                    for (int i = 0; i < side * side; ++i)
                    {
                        auto color = src[(i / side) * inStride + x + i % side];
                        if (std::max({ red(color), green(color), blue(color) }) <= 4)
                        {
                            if (!rock)
                            {
                                const int grain = f.cloud[Fields::at(u / 3, v / 3)];
                                const int relief = green(f.crag[Fields::at(u + v / 7, v + grain / 24)]);
                                const int value = 16 + relief / 20 + grain / 32;
                                rock = rgb(value - 2, value, value + 3);
                            }
                            color = rock;
                        }
                        dst[(i / side) * outStride + x + i % side] = color;
                    }
                }
                else if (target != source)
                    for (int j = 0; j < side; ++j) std::copy_n(src + j * inStride + x, side, dst + j * outStride + x);
                continue;
            }
            // A landmark can include an opaque grass/snow/sand skirt.
            // Restore the actual registered ground color under that skirt.
            // This changes only shading. The original draw order still owns
            // character occlusion, including at the soft painted perimeter.
            const int apron = p.apron;
            struct Sample
            {
                int r, g, b;
                uint32_t base;
            };
            Sample samples[side * side];
            for (int i = 0; i < side * side; ++i)
            {
                auto base = src[(i / side) * inStride + x + i % side];
                if (p.dune && (p.substrate == Grass || p.substrate == Snow))
                {
                    // This low ridge also occurs on a meadow. Carry the actual
                    // ground color up both slopes while keeping its painted light.
                    const auto soil = map.terrain[iy * map.width + ix];
                    const int value = std::clamp(256 + (green(base) - 156) * 2, 128, 396);
                    base = rgb(red(soil) * value >> 8, green(soil) * value >> 8, blue(soil) * value >> 8);
                }
                if (apron) base = blend(base, map.terrain[iy * map.width + ix], apron);
                samples[i] = { red(base), green(base), blue(base), base };
            }
            const int surface = apron ? int(p.substrate) : k;
            const bool meadow = surface == Grass;
            const int cloud = f.cloud[Fields::at((u + drift) >> 1, v + drift / 7)];
            // On open grass keep the pools of sunlight round. The diagonal
            // projection used for roofs and trees reads as long ridges here.
            // At night only water, polished floors and lamp pools need the
            // canopy field. Dry land has no direct sun or moving leaf shade.
            int leaf = 0;
            if (sun || k == Water || k == Floor || p.pool)
                leaf = meadow ? f.canopy[Fields::at(u + sway, v + breeze / 6)] :
                                f.canopy[Fields::at(u + v / 3 + sway, 2 * v + (u >> 1) + breeze / 6)];
            int lampReflection = 0, moonGlint = 0;
            const bool cavern = k == Cave && p.finish != Finish::Plain;
            if (cavern)
            {
                for (auto& [r, g, b, base] : samples)
                    cavernColor(p, f, light, u, v, cloud, shadeLevel, clearance ? clearance[ix] : p.clearance,
                        options.details, reflect, r, g, b);
            }
            else if (k == Water)
            {
                const bool pool = p.pond && !world;
                const int distance = filter ? filter[ix].distance : p.distance;
                const int patch = f.cloud[Fields::at((u >> 1) + v, v * 2 + wave / 6)];
                // Bend the wash and shallows together. Masonry rims stay fixed.
                const int reach = pool ?
                    distance :
                    std::max(0, distance + (world ? (cloud - patch) * 3 >> 5 : (cloud - patch) >> 3));
                const int shore = std::max(0, 238 - reach * (pool ? 5 : 2));
                const int ripple = f.glints[Fields::at(u + wave + wobble, v * 2 + wave / 2)];
                const int ripple2 = f.glints[Fields::at((u >> 1) - wave / 2, v + wave / 4)];
                const int shift = wobble + (ripple >> 5) - (ripple2 >> 6);
                const auto sea = f.waves[Fields::at(u + shift + wave / 4, v * 2 + wave / 3)];
                const auto sea2 = f.waves[Fields::at((u >> 1) - wave / 4, v - wave / 5)];
                const int surface = ((green(sea) + green(sea2) - 230) * (pool ? 75 : 154)) >> 8;
                const int shallow = shore * (pool ? 22 : shallows) >> 8;
                const int sky = (patch * 3 + cloud) >> 2;
                if (pool)
                {
                    for (auto& [r, g, b, base] : samples)
                    {
                        r = 7 + daylight / 22 + surface / 3 + sky / 15 + shallow / 5;
                        g = 60 + daylight / 4 + surface / 2 + sky / 7 + shallow / 2;
                        b = 64 + daylight / 3 + surface / 2 + sky / 6 + shallow / 2;
                    }
                }
                else
                {
                    // Use one continuous depth ramp across bank masks and
                    // open lake tiles, regardless of their painted colors.
                    const int lakeDepth = 30 - std::min(30, reach / 3);
                    const int skyFill = world ? 0 : daylight * (76 + sky / 4) >> 9;
                    for (auto& [r, g, b, base] : samples)
                    {
                        r = 5 + skyFill / 4 + surface / 2 + sky / 19 + shallow / 7;
                        const int openSea = world ? 13 : 0;
                        const int depth = world ? std::clamp(g - 58, -30, 34) : lakeDepth;
                        const int wash = surface + sky / 6 - openSea;
                        g = 68 + skyFill + wash + (snow ? lerp8(depth, -8, snow) : depth) + shallow * 4 / 5;
                        b = 92 + skyFill * 5 / 4 + wash + (snow ? lerp8(depth, 2, snow) : depth) + shallow / 2;
                    }
                }
                if (reflect)
                {
                    const int mx = std::clamp(ix + shift, 0, map.width - 1);
                    const auto& ref = material[mx];
                    const auto color = ref.stone ? 0u : ref.mirror;
                    if (color >> 24)
                    {
                        // The avatar stays legible in the pond. Distant walls
                        // break into shorter, less saturated strokes.
                        const int strength = ref.mirrorActor ? 229 :
                            ref.mirrorWall                   ? 76 + (ripple >> 2) :
                            pool                             ? 141 + (ripple >> 2) :
                                                               114;
                        const int amount = int(color >> 24) * strength >> 8;
                        for (auto& [r, g, b, base] : samples)
                        {
                            r = lerp8(r, red(color) + ripple / 4, amount);
                            g = lerp8(g, green(color) + ripple / 7, amount);
                            b = lerp8(b, blue(color) + 9, amount);
                        }
                        if (ref.mirrorWall)
                        {
                            int lightBand = f.cloud[Fields::at(u * 3 + sway, v / 4)];
                            int transmission = ref.mirrorLight;
                            if (mx > 0 && mx + 1 < map.width)
                                transmission
                                    = (transmission * 2 + material[mx - 1].mirrorLight + material[mx + 1].mirrorLight)
                                    >> 2;
                            lampReflection = transmission * (ripple + ripple2 / 2 + 16) * (lightBand + 16) >> 15;
                        }
                    }
                }
                const int deck = p.deckShade;
                const int shadow = (shadeLevel * (sun + 90) >> 10) + deck * (sun + 128) / 10;
                const int gloss = (ripple + ripple2) * std::max(20, sky + leaf / 3 - 58) * (sun + 80) >> 17;
                int foam = 0;
                if (!pool && reach < (world ? 47 : 72))
                {
                    // Depth limits the wash to the water side. Two moving
                    // fields tear up the wave front along the actual coast.
                    const int lace = f.foam[Fields::at(u * 2 + wave / 2 + shift, v * 3 - wave)];
                    const int width = (world ? 13 : 23) + ((patch + green(sea) + ripple) >> 4);
                    const int edge = std::max(0, width - reach);
                    const int wash = world ? edge : (edge * (12 + edge) >> 6);
                    foam = wash * (lace + 14 + ripple / 3) >> 5;
                    if (snow) foam = lerp8(foam, foam / 2, snow);
                }
                const int sparkle
                    = (pool || !world) ? 0 : std::max(0, ripple + ripple2 - 85) * sun * (cloud + 30) >> 16;
                const int flare = world && reflect ?
                    std::max(0, ripple * 2 + ripple2 - 104) * warm * std::max(0, cloud - 65) * (4 - deck) >> 18 :
                    0;
                const int specular = (gloss + foam + sparkle) * (4 - deck) >> 2;
                moonGlint = std::max(0, ripple + ripple2 / 2 - 38) * (sky + 78) * night * (4 - deck) >> 19;
                const int skyLight = 244 + (sky >> 3) - shadow;
                for (auto& [r, g, b, base] : samples)
                {
                    r = (r * skyLight >> 8) + specular + ((warm * (gloss + sparkle)) >> 9) + flare;
                    g = (g * skyLight >> 8) + specular + flare / 2;
                    b = (b * skyLight >> 8) + specular - ((warm * (gloss + sparkle * 2)) >> 10);
                    // Roll off bright inland crests so foam and effect lights
                    // still have headroom in the blue and green channels.
                    if (!world)
                    {
                        g -= std::max(0, g - 204) * 3 / 4;
                        b -= std::max(0, b - 204) * 3 / 4;
                    }
                }
            }
            else
            {
                int exposure = 0;
                if (sun)
                {
                    const int band = meadow ? f.cloud[Fields::at(v + drift / 5, 117 - ((3 * u + drift) >> 2))] :
                                              f.cloud[Fields::at(u / 3 + v, 2 * v - (u >> 1) + sway)];
                    exposure = meadow ? 9 + ((cloud + band + leaf) * 5 >> 4) :
                        world         ? (cloud + band + leaf + 80) >> 2 :
                                        (112 * leaf + 144 * band) >> 8;
                }
                const int coverage = apron ? apron : 256;
                if (meadow)
                {
                    // Cross two scales of upright tufts in map space. Only
                    // the light moves, including on grass inside landmarks.
                    const int patch = f.cloud[Fields::at((u * 3) >> 2, (v * 5) >> 2)];
                    const auto m = f.meadow[Fields::at(u, v)];
                    const auto other = f.meadow[Fields::at(157 - ((u * 5) >> 2), v + v / 2)];
                    const auto grass = blend(m, other, patch);
                    const int texture = green(grass) - 151;
                    const int amount = coverage * 115 >> 8;
                    for (auto& [r, g, b, base] : samples)
                    {
                        if (p.finish == Finish::Marsh)
                        {
                            // Match the open meadow beyond the cut bank.
                            r = 82;
                            g = 104;
                            b = 60;
                        }
                        r = lerp8(r, red(grass) - 12, amount) + (texture * coverage >> 9);
                        g = lerp8(g, green(grass) - 5, amount) + (texture * coverage >> 9);
                        b = lerp8(b, blue(grass) - 14, amount) + (texture * coverage >> 10);
                    }
                }
                else if (p.finish == Finish::Marsh && k == Soil)
                {
                    const auto mud = marshColor(f, u, v, wave, reflect, options.details);
                    for (auto& [r, g, b, base] : samples)
                    {
                        r = red(mud);
                        g = green(mud);
                        b = blue(mud);
                    }
                }
                else if (surface == Sand)
                {
                    const int warp = f.cloud[Fields::at(u >> 1, v)];
                    const auto m = f.dunes[Fields::at(u + warp / 5, v * 2 + warp / 6)];
                    const auto ridges = f.ridges[Fields::at(u * 2 - v / 3 + warp / 6, 3 * v + warp / 4)];
                    const int ridge = green(ridges) - 126;
                    const int grain = world ? ridge / 3 : ridge / 12;
                    for (auto& [r, g, b, base] : samples)
                    {
                        r = lerp8(r, lerp8(r, red(m), 96) + grain - 6, coverage);
                        g = lerp8(g, lerp8(g, green(m), 96) + grain - 10, coverage);
                        b = lerp8(b, lerp8(b, blue(m), 96) + grain - 5, coverage);
                    }
                }
                else if (surface == Snow)
                {
                    const auto m = f.powder[Fields::at(u, v)];
                    const auto frost = f.frost[Fields::at(u * 2 + v / 3, v * 3)];
                    const int grain = (green(frost) - 208) / 3;
                    for (auto& [r, g, b, base] : samples)
                    {
                        r = lerp8(r, lerp8(r, red(m), 98) + grain, coverage);
                        g = lerp8(g, lerp8(g, green(m), 98) + grain, coverage);
                        b = lerp8(b, lerp8(b, blue(m), 98) + grain + 6, coverage);
                    }
                }
                else if (p.iceBank)
                {
                    // Cool vertical exposed rock between snowcap and water.
                    const int grain = (green(f.frost[Fields::at(u * 4 + v / 3, v)]) - 186) / 5;
                    for (auto& [r, g, b, base] : samples)
                    {
                        const int face = (r + 2 * g + b) / 5 + grain;
                        r = face + 17;
                        g = face + 29;
                        b = face + 53;
                    }
                }
                else if (p.stone)
                {
                    for (auto& [r, g, b, base] : samples)
                    {
                        r = lerp8(r, red(p.mirror), p.stone);
                        g = lerp8(g, green(p.mirror), p.stone);
                        b = lerp8(b, blue(p.mirror), p.stone);
                    }
                }
                else if (p.dune)
                {
                    const int grain = (green(f.ridges[Fields::at(u * 2 - v / 3, v * 3)]) - 126) / 4;
                    for (auto& [r, g, b, base] : samples)
                    {
                        r += grain;
                        g += grain;
                        b += grain;
                    }
                }
                if (p.detail && !p.fixture)
                {
                    const int alpha = int(p.detail >> 24) * 3 / 4;
                    for (auto& [r, g, b, base] : samples)
                    {
                        r = lerp8(r, red(p.detail), alpha);
                        g = lerp8(g, green(p.detail), alpha);
                        b = lerp8(b, blue(p.detail), alpha);
                    }
                }
                // Static map-space noise keeps the joint fixed as light moves.
                // Work on each art texel before lighting, including grouped 4x.
                const int joint = filter ? filter[ix].distance : p.distance;
                if (!world && joint && !p.stone && (meadow || k == Paving || k == Floor || k == Sand || k == Soil))
                {
                    const int neighbor = joint & 15, d = joint >> 4;
                    const int noise = f.canopy[Fields::at(u, v)] + f.cloud[Fields::at(u >> 1, v)] - 256;
                    int contact = 0, amount = 0;
                    uint32_t tint = 0;
                    if (p.finish == Finish::Marsh && (neighbor == Grass || neighbor == Soil))
                    {
                        // A ragged wet lip straddles the actual grass/mud
                        // contour, including the narrow fingers of the bank.
                        tint = blend(0xff392915, 0xff797633, f.foam[Fields::at(u, v * 2)]);
                        amount = std::clamp(250 - 40 * d + noise / 3, 0, 230);
                        contact = std::max(0, 60 - 12 * d);
                    }
                    else if (neighbor == Water)
                    {
                        tint = 0xff144a60;
                        amount = 18 * (2 * K + 1 - d);
                    }
                    else if (k == Paving)
                    {
                        tint = f.meadow[Fields::at(u, v)];
                        amount = std::clamp(157 - 31 * d + noise / 3, 0, 168);
                        contact = std::max(0, 40 - 13 * d);
                    }
                    else if (neighbor == Floor || neighbor == Wall)
                        contact = std::max(0, 46 - 11 * d + noise / 24);
                    else if (neighbor == Sand || neighbor == Soil || k == Sand || k == Soil)
                    {
                        const auto sand = f.dunes[Fields::at(u, v * 2)];
                        tint = !meadow ? f.meadow[Fields::at(u, v)] :
                                         blend(sand, 0xff805639, neighbor == Sand ? 88 : 175);
                        amount = std::clamp(114 - 22 * d + (meadow ? noise : -noise) / 6, 0, 117);
                    }
                    const int lightness = 256 - (contact * (256 - shadeLevel) >> 8);
                    for (auto& [r, g, b, base] : samples)
                    {
                        r = lerp8(r, red(tint), amount) * lightness >> 8;
                        g = lerp8(g, green(tint), amount) * lightness >> 8;
                        b = lerp8(b, blue(tint), amount) * lightness >> 8;
                    }
                }
                int ambient = 205, highlight = 0;
                if (k == Floor)
                {
                    if (reflect && p.mirror && p.polished())
                    {
                        const uint32_t color = p.mirror;
                        const int opacity = ((color >> 24) * (cloud + 96) * p.gloss) >> 19;
                        for (auto& [r, g, b, base] : samples)
                        {
                            r = lerp8(r, red(color), opacity);
                            g = lerp8(g, green(color), opacity);
                            b = lerp8(b, blue(color), opacity);
                        }
                    }
                    const int shade = p.finish == Finish::Plain ?
                        8 :
                        std::max(0, 58 - int(clearance ? clearance[ix] : p.clearance));
                    ambient = 149 + (cloud >> 2) - shade;
                    highlight = (exposure * sun) >> 11;
                    if (p.finish == Finish::Wood)
                        for (auto& sample : samples) sample.r += 5;
                    for (auto& sample : samples) sample.b += std::max(0, cloud - 120) / 5;
                }
                else if (k == Cave)
                    ambient = 224 + (cloud >> 3);
                else if (!world && map.interiors.underground && (k == Wall || k == Object || k == Tree))
                {
                    ambient = (k == Wall ? 113 : 157) + (cloud >> 4);
                    highlight = 0;
                }
                else if (!world && (k == Wall || (k == Object && p.shelter)))
                {
                    // Broad skylight indoors. Canopy flecks belong outdoors.
                    ambient = 182 + (cloud >> 4);
                    highlight = ((36 + (cloud >> 3)) * sun) >> 8;
                }
                else if (k == Wall)
                {
                    ambient = 142 + (cloud >> 4);
                    highlight = ((exposure * 2 / 3 + 12) * sun) >> 8;
                }
                else if (k == Person)
                {
                    if (p.shelter || (!world && map.interiors.underground))
                    {
                        const int fire = std::max(p.lamp, p.sconce);
                        ambient = (map.interiors.cavern ? 181 : 213) + fire / 16;
                        const bool spring = p.finish == Finish::Slate;
                        const int key = p.skylight * (spring ? 182 : light.caveSun()) >> 8;
                        const int rim = key * p.rimLight >> 8;
                        highlight = (sun * (12 + p.beam / 16) >> 8) + (spring ? 0 : key / 4);
                        for (auto& sample : samples)
                        {
                            sample.r += p.heat / 6 + fire / 24 + (spring ? 0 : rim / 3);
                            sample.g += p.heat / 16 + rim / 5 + (spring ? key / 9 : 0);
                            sample.b += spring ? key / 6 + rim / 4 : rim / 12;
                        }
                    }
                    else
                    {
                        ambient = 232;
                        highlight = (sun * (30 + (cloud >> 3))) >> 8;
                    }
                }
                else if (k == Tree || k == Object || k == Lily)
                {
                    ambient = p.shelter ? 185 : 202;
                    highlight = ((exposure / 2 + 8) * sun) >> 8;
                }
                else if (k == Grass)
                {
                    ambient = 154;
                    highlight = (exposure * sun) >> 8;
                }
                else
                {
                    ambient = k == Snow ? 213 : 196;
                    highlight = ((exposure / (k == Snow ? 4 : 2) + 10) * sun) >> 8;
                }
                if (apron)
                {
                    const int floor = meadow ? 154 : surface == Snow ? 213 : 196;
                    const int direct = meadow ? exposure : exposure / (surface == Snow ? 4 : 2) + 10;
                    ambient = lerp8(ambient, floor, apron);
                    highlight = lerp8(highlight, direct * sun >> 8, apron);
                }
                if (ground(k) || k == Rock || apron)
                {
                    const int shade = (shadeLevel * (sun + 54) >> 8) * coverage >> 8;
                    ambient -= shade * (world && (surface == Sand || surface == Snow) ? 85 : 45) >> 8;
                    highlight = highlight * (256 - std::min(255, shade)) >> 8;
                }
                const int value = ambient + highlight;
                int gold = (warm * highlight) >> (world ? 9 : 8);
                if (meadow && !world) gold = lerp8(gold, gold / 2, coverage);
                const int cool = std::max(0, 238 - value);
                for (auto& [r, g, b, base] : samples)
                {
                    r = (r * (value + gold / 2) >> 8) + gold / 8;
                    g = (g * (value + gold / 8) >> 8) + gold / 12;
                    b = (b * (value - gold / 4 + cool / 4) >> 8) + cool / 12;
                }
                if (surface == Sand && shadeLevel)
                {
                    const int contact = shadeLevel * sun * coverage >> 16;
                    for (auto& [r, g, b, base] : samples)
                    {
                        g -= contact / 11;
                        b -= contact / 7;
                    }
                }
                if (p.lake)
                {
                    // Water within a multi-tile landmark already contains
                    // its shoreline and reflected artwork. Animate the sheen
                    // over the painting without disturbing those edges.
                    const int ripple = f.glints[Fields::at(u + wave + wobble, v * 2 + wave / 2)];
                    const int gleam = p.lake * ripple * (cloud + 25) >> 17;
                    for (auto& [r, g, b, base] : samples)
                    {
                        r += gleam;
                        g += gleam;
                        b += gleam;
                    }
                    moonGlint = gleam * night >> 8;
                }
            }
            if (raining)
            {
                if (!p.shelter)
                {
                    for (auto& [r, g, b, base] : samples)
                    {
                        r = r * wetR >> 8;
                        g = g * wetG >> 8;
                        b = (b * wetB >> 8) + blueLift;
                    }
                    if (k == Paving || k == Road || k == Soil || k == Grass || apron)
                    {
                        const int wet = f.wetness(u, v);
                        const int sheen = (wet * (94 + cloud) * (apron ? apron : 256) >> (world ? 16 : 17)) * rain >> 8;
                        for (auto& [r, g, b, base] : samples)
                        {
                            r += sheen / 2;
                            g += sheen * 3 / 4;
                            b += sheen;
                        }
                    }
                }
            }
            if (light.haze && !p.shelter)
            {
                const int fog = f.mist[Fields::at(u + (dust ? time / 7 : drift), v + u / 4 + drift / 5 + cloud / 7)];
                int amount = (light.haze * (fog + cloud / 4 + 31)) >> 8;
                if (k == Person || k == Water || k == Lily || p.stone) amount /= 4;
                for (auto& [r, g, b, base] : samples)
                {
                    r = lerp8(r, dust ? 250 : 168, amount);
                    g = lerp8(g, dust ? 206 : 197, amount);
                    b = lerp8(b, dust ? 134 : 219, amount);
                }
            }
            if (night && world && k != Person)
            {
                for (auto& [r, g, b, base] : samples)
                {
                    const int level = (r + g * 2 + b) >> 2;
                    const int rim = p.rimLight * (cloud + 169) >> 8;
                    int nr = (r * 34 + level * 13) / 256 + 1 + rim * 2 / 5;
                    int ng = (g * 102 + level * 12) / 256 + 3 + rim * 4 / 5;
                    int nb = (b * 90 + level * 57) / 256 + 15 + rim;
                    if (k == Water)
                    {
                        // Specular glints cluster along the line of sight to the
                        // moon. Texture phase remains anchored to the moving water.
                        const int axis = (mapView.w ? mapView.x * K - map.originX + mapView.w * K / 5 : map.width / 5)
                            + sway * 9 + wobble * 3;
                        const int beam = reflect ? std::max(0, 255 - std::abs(ix - axis) * 3 / 2) : 0;
                        const int flashes = f.glints[Fields::at(u * 2 - wave / 2 + wobble, v + wave / 3)];
                        const int crest = std::max(0, flashes + 2 * moonGlint - 47);
                        const int spec = (moonGlint * 74 + (crest * beam * beam >> 7)) >> 8;
                        const int white = std::max(0, g - 132);
                        const int path = beam * beam * (cloud + 44) >> 19;
                        nr = (r >> 2) + spec * 3 / 4 + white / 3 + path / 3;
                        ng = (g * 83 >> 8) + spec + white / 3 + path;
                        nb = (b * 126 >> 8) + spec * 6 / 5 + white / 2 + 8 + path * 2;
                    }
                    else if (p.lake)
                    {
                        nr += moonGlint / 2;
                        ng += moonGlint;
                        nb += moonGlint;
                    }
                    else if ((k == Grass || k == Tree || apron) && calmWeight)
                    {
                        const int mist = f.mist[Fields::at(u + drift * 3, v + u / 3 + cloud / 6 + drift / 3)];
                        const int wisp = std::max(0, mist + cloud / 4 - 108) * (k == Tree ? 29 : 56) * calmWeight >> 16;
                        const int shadow = shadeLevel * calmWeight >> 13;
                        nr += wisp / 2 - shadow / 2;
                        ng += wisp - shadow;
                        nb += wisp * 3 / 2 - shadow;
                    }
                    if (k == Road)
                    {
                        nr += 9;
                        ng += 4;
                        nb += 4;
                    }
                    r = lerp8(r, nr, night);
                    g = lerp8(g, ng, night);
                    b = lerp8(b, nb, night);
                }
            }
            else if (night && !cavern)
            {
                const bool stone = p.stone || (k == Rock && p.finish == Finish::Marsh);
                const int keep = k == Person ? (world ? 116 : 161) :
                    k == Lily                ? 190 :
                    k == Object              ? 117 :
                    k == Wall                ? 76 :
                                               0;
                for (auto& [r, g, b, base] : samples)
                {
                    r = lerp8(r, (r * (104 + keep) >> 8) + 3, night);
                    g = lerp8(g, (g * (164 + keep / 2) >> 8) + 10, night);
                    b = lerp8(b, (b * 185 >> 8) + (k == Water ? 12 : 22), night);
                    if (k == Water)
                    {
                        r += moonGlint / 2;
                        g += moonGlint;
                        b += moonGlint + moonGlint / 3;
                    }
                    else if (k == Lily || k == Object || k == Person || stone)
                    {
                        const int moon = (night * (k == Lily ? 110 : k == Object ? 53 : stone ? 88 : 25)) >> 8;
                        r += red(base) * moon >> 8;
                        g += green(base) * moon >> 8;
                        b += blue(base) * moon >> 8;
                    }
                }
            }
            if (p.beam && (k == Floor || (k == Object && p.shelter)))
            {
                // Keep joints dark and let a small amount of warm bounce
                // reach the furniture, without stencilling light on actors.
                for (auto& [r, g, b, base] : samples)
                {
                    const int value = k == Floor ? std::clamp(3 * green(base) - 36, 42, 230) : 61;
                    const int lightLevel = p.beam * value * (305 - shadeLevel / 2) >> 16;
                    const int gold = lightLevel * (sun + warm / 4) >> 8;
                    const int moon = lightLevel * night >> 10;
                    r += gold + moon / 2;
                    g += gold * 3 / 4 + moon;
                    b += gold * 2 / 5 + moon * 3 / 2;
                }
            }
            if (p.lamp || p.sconce || p.glow || p.lit)
            {
                const int glowLevel = world ? night * (114 + flicker / 2) / 256 : 8 + night / 3 + (rain >> 4);
                const int fire = std::max(p.lamp, p.sconce) * (62 + night / 2 + flicker);
                const int lamp = ((k == Person ? fire / 4 : fire) + p.glow * glowLevel) >> 8;
                const int emission = p.lit * (world ? night * 5 / 4 : warm / 6 + night * 3 / 4) >> 8;
                for (auto& [r, g, b, base] : samples)
                {
                    r += (lamp * (r + 177) >> 8) + emission;
                    g += (lamp * (g + 190) >> 9) + emission * 5 / 9;
                    b += lamp / 12 + emission / 13;
                }
            }
            if (reflect && (k == Water || k == Floor || k == Paving) && !p.stone && !cloth(p.finish))
            {
                const int broken
                    = k == Water ? f.glints[Fields::at(u + wave + wobble, v * 2 + wave / 2)] : (cloud >> 1);
                for (auto& [r, g, b, base] : samples)
                {
                    int glow = p.glimmer * (42 + night + warm / 2) * (broken + 36) >> (k == Water ? 14 : 16);
                    if (k != Water)
                    {
                        // Diffuse window reflections follow the real mullions.
                        // Rain increases sheen only on outdoor paving.
                        const int paper = p.mirrorLight * night * (broken + 68) >> 17;
                        glow = ((glow + paper) * p.reflectance(rain)) >> 8;
                    }
                    if (k == Floor)
                    {
                        const int seam = clamp8((green(base) - 35) * 5);
                        glow = glow * (seam + 40) >> 8;
                    }
                    glow += lampReflection * (night + warm / 2) >> 8;
                    r += glow;
                    g += glow * 9 / 16;
                    b += glow / 6;
                    if (k == Floor)
                    {
                        const int cool = std::max(0, cloud + leaf - 288) * (night + 96) * p.gloss >> 19;
                        g += cool / 2;
                        b += cool;
                    }
                }
            }
            if (p.pool && ((ground(k) && k != Water) || (k == Cave && caveFloor(p.finish)) || (world && k == Object)))
            {
                for (auto& [r, g, b, base] : samples)
                {
                    const int speckle = (cloud + leaf + green(base)) / 3;
                    int n = p.pool * (world ? night / 2 : night + warm / 8 + (rain * 20 >> 8)) * (speckle + 85) >> 16;
                    if (caveFloor(p.finish)) n = p.pool * (140 + flicker) * (speckle + 85) >> 16;
                    // Leave the texture joints dark under the highlight.
                    if (k == Floor || k == Paving) n = n * (clamp8((green(base) - 32) * 5) + 21) >> 8;
                    if (k == Grass) n = n * (green(base) + 114) >> 8;
                    r += n;
                    g += n * 3 / 5;
                    b += n / 8;
                }
            }
            if (p.fixture)
            {
                const int a = int(p.detail >> 24);
                for (auto& [r, g, b, base] : samples)
                {
                    r = lerp8(r, red(p.detail) + (night * green(p.detail) >> 10), a);
                    g = lerp8(g, green(p.detail) + (night * green(p.detail) >> 10), a);
                    b = lerp8(b, blue(p.detail), a);
                }
            }
            for (int i = 0; i < side * side; ++i)
            {
                const auto& c = samples[i];
                dst[(i / side) * outStride + x + i % side] = rgb(c.r, c.g, c.b);
            }
        }
        if (!ry || begin >= end || iy < cy - ry || iy >= cy + ry) return;
        const float dy = (iy + .5f - cy) / ry;
        const int start = side == 2 ? std::max(begin, (cx - rx - viewX) * 2) :
                                     int(std::lower_bound(xx.begin() + begin, xx.begin() + end, cx - rx) - xx.begin());
        for (int x = start; x < end; x += side)
        {
            const int ix = side == 2 ? viewX + x / 2 : xx[x];
            if (ix >= cx + rx) break;
            const int k = material[ix].kind;
            if (k == Water || (!ground(k) && k != Rock)) continue;
            const int shade = int(.5f * night * ellipse((ix + .5f - cx) / rx, dy));
            for (int i = 0; i < side * side; ++i)
            {
                auto& color = dst[(i / side) * outStride + x + i % side];
                color = blend(color, 0, shade);
            }
        }
    };
    // Specialize the world and inland palettes once per band. In particular,
    // ocean pixels never evaluate pond, lake or interior lighting rules.
    auto run = [&]<int side>(int first, int last)
    {
        if (map.world)
            for (int i = first; i < last; ++i) scan.template operator()<side, true>(top + side * i);
        else
            for (int i = first; i < last; ++i) scan.template operator()<side, false>(top + side * i);
    };
    auto bands = [&](int first, int last)
    {
        if (grouped)
            run.template operator()<2>(first, last);
        else
            run.template operator()<1>(first, last);
    };
    const int rows = (bottom - top) / (grouped ? 2 : 1);
    if (player.litPage)
        bands(0, rows);
    else
        rasterBands(rows, grouped ? 4 : 8, bands);
    if (raining && mask)
    {
        // Save exposure in the same slices as lighting. Terrain can grow
        // by strips, whereas the moving actor only overrides its active clip.
        const int scale = int(sx);
        const int x0 = mask->bounds.x - (map.originX + viewX) / K;
        const int y0 = mask->bounds.y - (map.originY + viewY) / K;
        const int w = mask->bounds.w;
        mask->exposure.resize(size_t(w) * mask->bounds.h);
        for (int y = top / scale; y < bottom / scale; ++y)
            for (int x = left / scale; x < right / scale; ++x)
                mask->exposure[(y - y0) * w + x - x0] = rainExposure(map.pixel(viewX + x * K + 1, viewY + y * K + 1));
    }
    if (strip && bottom != surfaceClip.y + surfaceClip.h) return;
    // Ambient motes and lamps belong to the frame, precipitation to each layer.
    if (weather.mix < 256)
        particles(target, sx, sy, weather.previous, light, 256 - weather.mix, true, lights, coveredByPage);
    if (weather.mix)
        particles(target, sx, sy, weather.next, light, weather.mix, weather.mix == 256, lights, coveredByPage);
    if (raining && !mask)
    {
        const SDL_Point origin{ (map.originX + viewX) / K, (map.originY + viewY) / K };
        const auto field = particleField(mapCanvas, mapView, map.world,
            { origin.x, origin.y, int(std::lround(target->w / sx)), int(std::lround(target->h / sy)) });
        rainStreaks(target, sx, sy, origin, field, weather, light.tick,
            [&](int u, int v)
            {
                const int a = viewX + int((u + .5f) / sx) * K + 1, b = viewY + int((v + .5f) / sy) * K + 1;
                return map.inside(a, b) ? rainExposure(map.pixel(a, b)) : 0;
            });
    }
    // Illuminate the completed clip once, including rain. The unlit page,
    // its receivers and the cached shadow layout remain untouched.
    if (light.flash && (map.world || (!map.interiors.underground && !map.interiors.cavern)))
    {
        LightningPath local;
        strike(target, sx, sy, surfaceClip, light, lightning ? *lightning : local);
    }
    if (map.world && !mapCanvas.w) Environment::paintHorizon(target, horizonColor(options, weather));
}

void Environment::Impl::strike(
    SDL_Surface* target, float sx, float sy, SDL_Rect clip, const Daylight& light, LightningPath& path)
{
    // Use the original page's coordinates even for a tiny traveller crop.
    // Battle references include the full padded canvas in both renderers.
    auto frame = mapView;
    if (combat && mapCanvas.w)
    {
        // Match the original six-stride battle margins, excluding the
        // scroll renderer's extra predictive padding just as for rain.
        frame = { mapView.x - weatherMarginX, mapView.y - weatherMarginY, mapView.w + 2 * weatherMarginX,
            mapView.h + 2 * weatherMarginY };
    }
    const int ox = frame.w ? int(std::lround((frame.x - (map.originX + viewX) / K) * sx)) : 0;
    const int oy = frame.h ? int(std::lround((frame.y - (map.originY + viewY) / K) * sy)) : 0;
    const int width = frame.w ? int(std::lround(frame.w * sx)) : target->w;
    const int height = frame.h ? int(std::lround(frame.h * sy)) : target->h;
    const auto seed = light.strikeSeed;
    const bool replay = path.start != 0;
    const float reach = height * (.62f + (seed >> 16) % 15 * .01f);
    const int direction = (seed & 1) ? -1 : 1;
    auto exposed = [&](int x, int y) -> const Receiver*
    {
        const int ix = std::clamp(viewX + int((x + .5f) * K / sx), 0, map.width - 1);
        const int iy = std::clamp(viewY + int((y + .5f) * K / sy), 0, map.height - 1);
        const auto& p = map.pixel(ix, iy);
        return p.shelter || p.kind == None || p.kind == Cave ? nullptr : &p;
    };
    if (!replay)
    {
        // Probe the whole skyline, independent of the destination clip.
        // Keep the first candidate on ties so open vistas retain their bolt.
        int best = 0;
        path.start = -1;
        for (int i = 0; i < 7 && best < height; ++i)
        {
            const float x = width
                * (i ? .08f + (i - 1) * .16f + (visualHash(seed + i) % 60) * .001f : .29f + (seed % 440) * .001f);
            int y = 0;
            while (y < height && exposed(ox + int(x), oy + y)) ++y;
            if (y > best)
            {
                best = y;
                path.start = x;
            }
        }
        path.stop[0] = height;
    }
    const float start = path.start;
    const int flash = light.flash;
    rasterBands(clip.h, 32,
        [&](int first, int last)
        {
            for (int y = clip.y + first; y < clip.y + last; ++y)
            {
                auto* dst = argbRow(target, y);
                for (int x = clip.x; x < clip.x + clip.w; ++x)
                {
                    if (exposed(x, y)) dst[x] = screenLight(dst[x], 0xffadcfff, flash / 3);
                }
            }
        });

    if (start < 0) return;

    // Draw in frame-local coordinates so floating-point rounding of thin
    // edges is independent of clip position. Each fork shares a trunk node.
    auto stroke = [&](int branch, float ax, float ay, float bx, float by, float radius, int intensity)
    {
        const int begin = int(std::ceil(ay)), end = int(std::ceil(by));
        const float slope = (bx - ax) / (by - ay);
        auto& stop = path.stop[branch];
        // Trace the centre line even above the clip. A roof terminates this
        // branch permanently, including on a later traveller patch.
        if (!replay)
            for (int y = begin; y < end; ++y)
                if (!exposed(ox + int(ax + slope * (y - ay)), oy + y))
                {
                    stop = y;
                    break;
                }
        const int first = std::max(clip.y - oy, begin);
        const int last = std::min({ clip.y + clip.h - oy, end, stop });
        const float scale = radius * sx * std::sqrt(1 + slope * slope);
        for (int y = first; y < last; ++y)
        {
            const float mid = ax + slope * (y - ay);
            const int left = std::max(clip.x - ox, int(mid - scale * 8));
            const int right = std::min(clip.x + clip.w - ox, int(mid + scale * 8) + 1);
            auto* dst = argbRow(target, y + oy);
            for (int x = left; x < right; ++x)
            {
                if (!exposed(x + ox, y + oy)) continue;
                const float d = std::abs(x - mid) / scale;
                const float halo = std::max(0.f, 1 - d / 8);
                auto& c = dst[x + ox];
                c = screenLight(c, 0xff499fff, int(halo * halo * intensity * .65f));
                c = blend(c, 0xffeffaff, int(std::clamp(1.45f - d, 0.f, 1.f) * intensity));
            }
        }
        return stop >= end;
    };
    const int forks = seed ? 1 + int(visualHash(seed + 11) % 4) : 3;
    auto attachment = [&](int n)
    {
        constexpr int opening[] = { 8, 19, 27 };
        // Give each branch its own interval so it cannot overlap another root.
        const int span = 29 / forks;
        return seed ? 4 + n * span + int(visualHash(seed + 31 + n) % span) : opening[n];
    };
    int branch = 0, nextFork = attachment(0);
    float x = start, y = 0;
    for (int i = 1; i <= 40; ++i)
    {
        const auto h = visualHash(seed + uint32_t(i));
        const float ny = reach * i / 40;
        const float nx = start + direction * ny * .12f + (int(h % 23) - 11) * reach / 310;
        if (!stroke(0, x, y, nx, ny, .73f, flash * 5 / 2)) break;
        if (i == nextFork)
        {
            ++branch;
            if (branch < forks) nextFork = attachment(branch);
            if (!replay) path.stop[branch] = height;
            float fx = nx, fy = ny;
            const float drift = ((h >> 8) & 1 ? 1.f : -1.f) * (.55f + (h % 7) * .09f);
            for (int j = 1; j <= 10; ++j)
            {
                const float ty = ny + j * reach / 46;
                const float tx = nx + (ty - ny) * drift + (int(visualHash(h + j) % 15) - 7) * reach / 300;
                if (!stroke(branch, fx, fy, tx, ty, .42f, flash * (12 - j) / 6)) break;
                fx = tx;
                fy = ty;
            }
        }
        x = nx;
        y = ny;
    }
    if (path.stop[0] < height) return;
    // Only a visible strike can leave a silver glint below its tip.
    for (int line = std::max(clip.y - oy, int(std::ceil(reach))); line < std::min(height, clip.y + clip.h - oy); ++line)
    {
        const auto shimmer = visualHash(seed + uint32_t(line / 2));
        const float glint = start + direction * reach * .12f + (int(shimmer % 17) - 8) * sx;
        auto* dst = argbRow(target, oy + line);
        const int left = std::max(clip.x - ox, int(glint - 22 * sx));
        const int right = std::min(clip.x + clip.w - ox, int(glint + 22 * sx) + 1);
        for (int col = left; col < right; ++col)
        {
            const auto* p = exposed(ox + col, oy + line);
            if (!p || p->kind != Water) continue;
            const float fade = std::max(0.f, 1 - std::abs(col - glint) / (22 * sx));
            auto& c = dst[ox + col];
            c = screenLight(c, 0xffadcfff, int(fade * flash * ((shimmer >> 8) & 63) / 96));
        }
    }
}

void Environment::Impl::particles(SDL_Surface* target, float sx, float sy, Weather weather, const Daylight& light,
    int weight, bool ambient, NightLights* lights, bool coveredByPage)
{
    const bool storm = weather == Weather::Storm;
    const bool rain = storm || weather == Weather::Rain, snow = weather == Weather::Snow,
               dust = weather == Weather::Dust;
    const bool calm = !rain && !snow && !dust;
    const int count = rain ? rainCount(storm) : snow ? 780 : dust ? 420 : 92;
    const int w = int(std::lround(target->w / sx)), h = int(std::lround(target->h / sy));
    if (w <= 0 || h <= 0) return;
    SDL_Rect clip;
    SDL_GetSurfaceClipRect(target, &clip);
    const int radiusX = std::max(1, int(std::lround(sx * .56f)));
    const int radiusY = std::max(1, int(std::lround(sy * .56f)));
    auto deposit = [&](float fx, float fy, int amount, uint32_t color)
    {
        // A sample just left of the viewport belongs to pixel -1. Rounding
        // toward zero would deposit an extra snowflake on the first column.
        const int x = int(std::floor(fx * sx)), y = int(std::floor(fy * sy));
        // A stroke may begin outside a cropped traveller pass and still
        // contribute to its first row or column. Clip the entire footprint.
        if (x + radiusX <= clip.x || y + radiusY <= clip.y || x >= clip.x + clip.w || y >= clip.y + clip.h) return;
        const int a = viewX + int(std::floor(fx * K)), b = viewY + int(std::floor(fy * K));
        if (!map.inside(a, b)) return;
        const auto& p = map.pixel(a, b);
        if (p.shelter || p.kind == None) return;
        if (p.kind == Person) amount /= 3;
        amount = amount * weight >> 8;
        for (int yy = std::max(y, clip.y); yy < std::min(clip.y + clip.h, y + radiusY); ++yy)
        {
            auto* line = argbRow(target, yy);
            for (int xx = std::max(x, clip.x); xx < std::min(clip.x + clip.w, x + radiusX); ++xx)
                line[xx] = blend(line[xx], color, clamp8(amount));
        }
    };
    const int originX = (map.originX + viewX) / K, originY = (map.originY + viewY) / K;
    const auto field = particleField(mapCanvas, mapView, map.world, { originX, originY, w, h });
    const int spanX = field.w + 48, spanY = field.h + 48;
    const double t = double(light.tick) * .001;
    const auto wrap = [](double n, int span, int shift = 0)
    {
        n += shift;
        return float(n - std::floor(n / span) * span) - 24.f - shift;
    };
    // A cropped actor pass uses exactly the same weather field as its page.
    const int dx = originX - field.x, dy = originY - field.y;
    const auto touches = [&](float x, float y, float dx, float dy)
    {
        return (x + dx) * sx + radiusX >= clip.x && (x - dx) * sx < clip.x + clip.w && (y + dy) * sy + radiusY >= clip.y
            && (y - dy) * sy < clip.y + clip.h;
    };
    const int haloLevel
        = std::max({ light.night, light.rain * 176 >> 8, !map.world && map.interiors.cavern ? 148 : 0 });
    if (ambient && !coveredByPage && options.details && haloLevel && !map.halos.empty())
        for (const auto& h : map.halos)
        {
            const float x = float(h.x - originX), y = float(h.y - originY), radius = float(h.radius);
            if (!touches(x, y, radius, radius)) continue;
            const int amount = h.power * haloLevel * (68 + (h.flame ? light.pulse / 3 : 0)) >> 16;
            if (lights)
            {
                if (!amount) continue;
                // Clip to the published strip in material space. This keeps
                // lights behind walls and avoids redrawing a pan extension.
                const int l = std::max(int((x - radius) * K), int(std::floor(clip.x * K / sx)));
                const int r = std::min(int((x + radius) * K), int(std::ceil((clip.x + clip.w) * K / sx)));
                const int t = std::max(int((y - radius) * K), int(std::floor(clip.y * K / sy)));
                const int b = std::min(int((y + radius) * K), int(std::ceil((clip.y + clip.h) * K / sy)));
                // Match radial's pixel-center sampling, including partial
                // cells at the clip edges. The batch outlives this clip.
                const auto edge = [](int sample, float scale, int lo, int hi)
                {
                    return std::clamp(int(std::ceil(sample * scale / K - .5f)), lo, hi) / scale;
                };
                const size_t first = lights->strips.size();
                for (int v = t; v < b; ++v)
                {
                    const float top = edge(v, sy, clip.y, clip.y + clip.h);
                    const float bottom = edge(v + 1, sy, clip.y, clip.y + clip.h);
                    if (bottom <= top) continue;
                    int start = l;
                    for (int u = l; u <= r; ++u)
                    {
                        if (u < r && map.inside(u + viewX, v + viewY))
                        {
                            const auto& p = map.pixel(u + viewX, v + viewY);
                            if (p.kind != None && (!h.flame || p.lamp || p.sconce)) continue;
                        }
                        if (start < u)
                        {
                            const float left = edge(start, sx, clip.x, clip.x + clip.w);
                            const float right = edge(u, sx, clip.x, clip.x + clip.w);
                            const SDL_FRect area{ originX + left, originY + top, right - left, bottom - top };
                            if (lights->strips.size() > first && lights->strips.back().rect.x == area.x
                                && lights->strips.back().rect.w == area.w
                                && lights->strips.back().rect.y + lights->strips.back().rect.h == area.y)
                                lights->strips.back().rect.h += area.h;
                            else if (area.w > 0)
                                lights->strips.push_back({ area, float(h.x), float(h.y), radius, float(amount) });
                        }
                        start = u + 1;
                    }
                }
                continue;
            }
            radial(target, clip, sx, sy, x, y, radius, radius,
                [&](uint32_t& out, int u, int v, float f)
                {
                    const int mx = viewX + int((u + .5f) * K / sx), my = viewY + int((v + .5f) * K / sy);
                    if (!map.inside(mx, my)) return;
                    const auto& p = map.pixel(mx, my);
                    if (p.kind == None || (h.flame && !p.lamp && !p.sconce)) return;
                    out = screenLight(out, 0xffffa448, int(f * f * amount));
                });
        }
    if (ambient && !map.world && options.details && !kit.fields.crag.empty())
    {
        // Sparse motes move independently of outdoor weather. Test every
        // sample against the surviving beam so no halo can enter a ceiling,
        // cross a partition or sparkle on the player.
        for (int i = 0; i < 1750; ++i)
        {
            const auto seed = visualHash(4001 + i);
            const double depth = .25 + (seed & 255) / 340.;
            const float x = wrap((seed & 65535) * spanX / 65536. - originX + t * depth * 3, spanX, dx);
            const float y = wrap((seed >> 16) * spanY / 65536. - originY - t * depth * 6, spanY, dy);
            if (!touches(x, y, 2, 2)) continue;
            const int mx = viewX + int(x * K), my = viewY + int(y * K);
            if (!map.inside(mx, my)) continue;
            const auto& p = map.pixel(mx, my);
            // Cave dust and embers travel with the live lighting layer.
            if (p.kind != Floor) continue;
            const int level = p.beam;
            if (level < 48) continue;
            const int intensity = int((level - 33) * depth * (1. + std::sin(t * 2 + double(seed % 113))));
            const int alpha = clamp8(intensity * (light.sun + 80) >> 8);
            if (alpha < 18) continue;
            for (int a = -1; a <= 1; ++a)
                for (int b = -1; b <= 1; ++b)
                {
                    const int u = int(x * sx) + a, v = int(y * sy) + b;
                    if (u < clip.x || v < clip.y || u >= clip.x + clip.w || v >= clip.y + clip.h) continue;
                    const int iX = viewX + int((u + .5f) * K / sx), iY = viewY + int((v + .5f) * K / sy);
                    if (!map.inside(iX, iY) || map.pixel(iX, iY).finish != p.finish) continue;
                    auto& out = argbRow(target, v)[u];
                    out = blend(out, 0xffffe4ac, alpha / (1 + 3 * (a * a + b * b)));
                }
        }
    }
    // A traveller crop contains very few complete strokes. Cull their
    // conservative extents before evaluating each individual drop or ring.
    for (int i = 0; i < count; i += rain ? 2 : 1)
    {
        const uint32_t seed = visualHash(uint32_t(i + 1));
        const double a = (seed & 65535) / 65536., b = (seed >> 16) / 65536.;
        const double e = (visualHash(seed) & 65535) / 65536.;
        const float depth = float(.37 + e * .63);
        const double px = a * spanX - originX, py = b * spanY - originY;
        if (rain)
        {
            const double phase = t * (storm ? 1.65 : 1.17) + e;
            const float age = float(phase - std::floor(phase));
            if (age > .68f) continue;
            // Pick a new impact only while the previous ring is invisible.
            // Sample the flattened wave once per pixel. A tiny ellipse drawn
            // as overlapping points otherwise flashes white on contact.
            const auto hit = visualHash(seed + uint32_t(phase));
            const float rx = wrap((hit & 65535) * spanX / 65536. - originX, spanX, dx);
            const float ry = wrap((hit >> 16) * spanY / 65536. - originY, spanY, dy);
            if (!touches(rx, ry, 7, 4)) continue;
            const float radius = .35f + age * (5 + 3 * depth);
            const float edge = radius + 1;
            const float intensity = (storm ? 88.f : 70.f) * depth * std::min(1.f, age * 15) * (1 - age / .68f);
            const int left = std::max(clip.x, int(std::floor((rx - edge) * sx)));
            const int right = std::min(clip.x + clip.w, int(std::ceil((rx + edge) * sx)));
            const int top = std::max(clip.y, int(std::floor((ry - edge * .5f) * sy)));
            const int bottom = std::min(clip.y + clip.h, int(std::ceil((ry + edge * .5f) * sy)));
            for (int v = top; v < bottom; ++v)
            {
                const float y = ((v + .5f) / sy - ry) * 2.35f;
                auto* line = argbRow(target, v);
                for (int u = left; u < right; ++u)
                {
                    const float x = (u + .5f) / sx - rx;
                    const float dist = std::sqrt(x * x + y * y);
                    const float coverage = 1 - std::abs(dist - radius);
                    if (coverage <= 0) continue;
                    const int mx = viewX + int((u + .5f) * K / sx), my = viewY + int((v + .5f) * K / sy);
                    if (!map.inside(mx, my)) continue;
                    const auto& p = map.pixel(mx, my);
                    if (p.shelter) continue;
                    // The near lip catches more sky than the receding arc.
                    int alpha = int(intensity * coverage * (.68f + .32f * y / (dist + .1f)));
                    if (p.kind != Water)
                    {
                        if (!storm || (p.kind != Paving && p.kind != Road && p.kind != Soil)
                            || kit.fields.wetness(mx + map.originX, my + map.originY) < 48)
                            continue;
                        alpha /= 2;
                    }
                    line[u] = blend(line[u], 0xffccedee, alpha * weight >> 8);
                }
            }
        }
        else if (snow)
        {
            const float x = wrap(px + 7 * std::sin(t * 1.45 + 22 * b) - t * depth * 15, spanX, dx);
            const float y = wrap(py + t * depth * 41 + 2 * std::cos(14 * a + t), spanY, dy);
            if (!touches(x, y, 1, 1)) continue;
            const int alpha = int(219 * depth);
            deposit(x - .5f, y, alpha / 3, 0xffe4f5ff);
            deposit(x, y - .5f, alpha / 3, 0xffe4f5ff);
            deposit(x, y, alpha, 0xfff9feff);
            if (depth > .71f)
            {
                deposit(x + .5f, y, alpha / 2, 0xfffcfeff);
                deposit(x, y + .5f, alpha / 2, 0xfff4faff);
            }
        }
        else if (dust)
        {
            const float x = wrap(px - t * depth * 163, spanX, dx);
            const float y = wrap(py + std::sin(t + e * 65) * 5 + t * 8, spanY, dy);
            if (touches(x, y, 4, 1))
                for (int j = 0; j < 9; ++j) deposit(x + j * .48f, y - .06f * j, int((48 - 5 * j) * depth), 0xffffd998);
        }
        else if (calm)
        {
            if (options.details && weather == Weather::Mist && i < 7)
            {
                const float x = wrap(px - t * depth * 9, spanX, dx),
                            y = wrap(py + 5 * std::sin(t * .4 + e * 37), spanY, dy);
                const float rx = 32 + depth * 24, ry = 8 + depth * 8;
                if (touches(x, y, rx, ry))
                {
                    const int power = (13 + int(5 * std::sin(t * .55 + e * 31))) * weight >> 8;
                    radial(target, clip, sx, sy, x, y, rx, ry,
                        [&](uint32_t& out, int u, int v, float f)
                        {
                            const int mx = viewX + int((u + .5f) * K / sx), my = viewY + int((v + .5f) * K / sy);
                            if (!map.inside(mx, my)) return;
                            const auto& p = map.pixel(mx, my);
                            if (!p.shelter && p.kind != None) out = blend(out, 0xffc9e2ea, int(f * power));
                        });
                }
            }
            if (options.details && (map.blossoms || map.autumn) && i % 3 == 0)
            {
                const float x = wrap(px - t * depth * 9 + 7 * std::sin(t * 1.3 + b * 19), spanX, dx);
                const float y = wrap(py + t * depth * 12 + 3 * std::cos(t + 8 * a), spanY, dy);
                if (!touches(x, y, 2, 2)) continue;
                const float tilt = float(std::sin(t * 2 + e * 42));
                const int alpha = int((186 + 54 * tilt) * depth);
                const bool leaf = map.autumn && (!map.blossoms || i % 2);
                deposit(x - .6f, y - .4f * tilt, alpha, leaf ? 0xff993318 : 0xffc73649);
                deposit(x + .6f, y + .4f * tilt, alpha, leaf ? 0xffdc6124 : 0xffff919c);
                deposit(x, y, alpha, leaf ? 0xfff3a13c : 0xffffbdbe);
                continue;
            }
            const float x = wrap(px + 8 * std::sin(t * .68 + 10 * b) - t * 6 * depth, spanX, dx);
            const float y = wrap(py - t * depth * 7 + 2 * std::cos(t + 8 * a), spanY, dy);
            if (!touches(x, y, 3, 3)) continue;
            const int mx = viewX + int(x * K), my = viewY + int(y * K);
            if (!map.inside(mx, my)) continue;
            const int k = map.pixel(mx, my).kind;
            if (k != Grass && k != Tree && k != Lily) continue;
            const int alpha = int(std::max(0., std::sin(t * 1.8 + e * 96)) * (182 + light.night) * depth);
            const int size = 2 + (light.night >> 6);
            for (int v = -size; v <= size; ++v)
                for (int u = -size; u <= size; ++u)
                {
                    const int d = u * u + v * v;
                    const int falloff = alpha / (1 + 3 * d) + (light.night * alpha >> 8) / (8 + d);
                    deposit(x + .48f * u, y + .48f * v, falloff, d <= 2 ? 0xffffe692 : 0xffffac37);
                }
        }
    }
}
}    // namespace kysppc
