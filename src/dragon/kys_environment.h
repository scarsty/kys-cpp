#pragma once
#include "kys_artwork_options.h"
#include "kys_ground.h"
#include "kys_sprite.h"
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace kysppc
{
// Copy this with each predicted page. Only displayed pages should count
// towards a sustained change of region during automatic world travel.
struct WorldWeather
{
    Weather from = Weather::Auto, to = Weather::Auto, candidate = Weather::Auto;
    uint64_t last{ }, since{ }, elapsed{ }, duration{ };
    Forecast advance(Forecast local, uint64_t tick);
};

struct WorldCoast;
struct GameContent;
class Environment;
struct CaveField;

// Immutable, clipped light samples travel with the published terrain.
// Only the clock and the traveller cutout change between presentations.
struct CaveLayer
{
    std::shared_ptr<const CaveField> field;
    const Environment* actor{ };
    SDL_Rect view{ };
    uint64_t tick{ };
    int daylight{ };
    void paint(SDL_Surface* target) const;
    void geometry(int width, int height, int light, std::vector<SDL_Vertex>& vertices, std::vector<int>& indices) const;

private:
    template <class Draw> void quads(Draw draw) const;
};

// Frame-local bolt geometry shared with crops that cannot see the skyline.
struct LightningPath
{
    float start{ };
    int stop[5]{ };    // First hidden row of the trunk and up to four forks.
};

// Keep just the exposure of the published terrain while the worker reuses
// its material grid. The traveller has a separate, much smaller override.
struct RainMask
{
    SDL_Rect bounds{ };
    std::vector<uint8_t> exposure;
};

// A light can cross several pieces of architecture. Keep only the rectangles
// receiving it, in logical map coordinates, so a pan never moves the source.
struct NightLights
{
    struct Strip
    {
        SDL_FRect rect;
        float x, y, radius, power;
    };

    std::vector<Strip> strips;
    void paint(SDL_Surface* target, SDL_Rect view) const;
    void geometry(SDL_Rect view, int width, int height, int light, std::vector<SDL_Vertex>& vertices,
        std::vector<int>& indices) const;
};

struct RainLayer
{
    const RainMask* terrain{ };
    const RainMask* actor{ };
    SDL_Rect view{ };
    bool world{ };
    Forecast weather{ Weather::Clear };
    uint64_t tick{ };
    void paint(SDL_Surface* target) const;
    void geometry(int width, int height, int light, std::vector<SDL_Vertex>& vertices, std::vector<int>& indices) const;
    static SDL_Texture* createTexture(SDL_Renderer* renderer);

private:
    uint8_t exposure(int x, int y) const;
};

// Pure presentation state. Fields follow the original ordered placements in
// the padded scene cache or in the current world viewport. They never own
// gameplay collision, sprite order, or the campaign's random number generator.
class Environment
{
public:
    Environment();
    ~Environment();
    void open(const EnvironmentOptions& options);
    bool active() const;
    void invalidate();
    void setOptions(const EnvironmentOptions& options);
    void beginWorld(int width, int height, int cx, int cy, int actor, int shiftX = 0, int shiftY = 0);
    int worldGround(const GameContent& content, const SpriteGroup& sprites, int x, int y) const;
    // The scrolling renderer shares read-only art, with a separate material
    // grid and raster scratch space for the terrain and traveller passes.
    void shareKit(const Environment& source, MapKind kind = MapKind::World);
    void beginMapArea(SDL_Rect bounds, const EnvironmentOptions& settings, MapKind kind, bool scrolling = false);
    void copyMapArea(const Environment& landscape, SDL_Rect bounds);
    // Copy the material under a moving actor so a worker can read the
    // displayed landscape at the same time, including during a reversal.
    void beginScenePatch(const Environment& landscape, SDL_Rect area, SpriteDraw draw);
    void beginWorldPatch(
        const Environment& landscape, SDL_Rect area, const EnvironmentOptions& settings, const HdDraw& actor);
    // Advance the same material raster in logical row ranges when sharing
    // the frame budget. With no line limit finishMap drains all passes.
    bool rasterMapRows(int rows);
    bool reusableMap(const EnvironmentOptions& settings) const;
    std::shared_ptr<const WorldCoast> worldCoast() const;
    bool canReuseCoast(const WorldCoast& coast, const HdDraw& actor, SDL_Rect area) const;
    static int shadowReach(const EnvironmentOptions& settings, int height, MapKind kind);
    // Supply an unlit surface of the same size to shade into a back
    // buffer without first copying the whole map. Strips span the active
    // surface clip and deposit its particles once, after the last strip.
    void resolveForecast(EnvironmentOptions& settings, SDL_Rect viewport, WorldWeather* travel = nullptr);
    Weather shadeMap(SDL_Surface* target, int scale, SDL_Rect viewport, SDL_Rect canvas,
        const EnvironmentOptions& settings, SDL_Surface* source = nullptr, const SDL_Rect* strip = nullptr,
        LightningPath* lightning = nullptr, RainMask* rain = nullptr, NightLights* lights = nullptr);
    SDL_Rect shadePatch(SDL_Surface* target, int scale, SDL_Rect viewport, SDL_Rect canvas,
        const EnvironmentOptions& settings, SDL_Surface* litPage, const HdDraw& actor, LightningPath lightning = { },
        RainMask* rain = nullptr, bool deferredLights = false);
    bool hasReflections(SDL_Rect area) const;
    CaveLayer caveLayer(
        const EnvironmentOptions& settings, SDL_Rect view, uint64_t tick, const Environment* actor = nullptr) const;
    void paletteChanged();
    SDL_Surface* worldBackdrop(int width, int height) const;
    bool finishMap(const WorldCoast* coast = nullptr, int lines = 0);
    bool collectingWorld() const;
    // A visit survives terrain rebuilds and battles. Only a presented
    // world frame or a new session ends it, never a speculative page.
    void leaveScene(Forecast outside = Weather::Auto);
    void layout(const scene::Grid* tiles, const SpriteGroup& sprites, MapKind kind = MapKind::Scene,
        GroundMode mode = GroundMode::Open, int sceneId = -1);

    bool wallHanging(const HdRecord* support, const HdRecord* ornament) const;
    void beginScene(int width, int height, int originX, int originY);
    bool hasScene() const;
    void beginView(int x, int y);
    // A returned replacement affects color only. The original draw still owns depth.
    HdSample place(
        const HdDraw& draw, int tileX = -1, int tileY = -1, DrawLayer layer = DrawLayer::Unspecified, int order = -1);
    SDL_Rect sceneColorBounds(const CachedSprite& sprite, const HdSample& image, int x, int y, DrawLayer layer) const;
    void player(const SpriteDraw& draw);
    void fighter(SpriteDraw& draw, std::span<const std::array<float, 2>> feet);
    void battleEffect(int x, int y, const EffectAccent& accent);

    // Software and GPU passes use the same pose. Feet are ordered front
    // to back. One planted foot occupies both slots, an empty pose is airborne.
    struct BattleFighter
    {
        HdSample image;
        int x{ }, y{ }, count{ };
        std::array<std::array<float, 2>, 2> feet{ };

        SDL_FPoint center() const { return { (feet[0][0] + feet[1][0]) * .5f, (feet[0][1] + feet[1][1]) * .5f }; }

        float lift() const;
        float reach() const;
        SDL_Rect bounds(int bearing, bool reflective) const;
        void appendShadow(
            int bearing, std::vector<SDL_Vertex>& vertices, std::vector<int>& indices, bool oval = false) const;
    };

    struct ContactShadow
    {
        static constexpr float soleShade = 115.f;
        static constexpr uint32_t color = 0xff0f1520u;
        float diffuse, bodyWidth, bodyRadius, soleWidth, soleRadius;

        explicit ContactShadow(int sun);

        float bodyShade(int feet) const { return feet ? 55.f + 62.f * diffuse : 34.f; }
    };

    struct BattlePool
    {
        int x{ }, y{ }, radius{ }, power{ };
        uint32_t color{ };

        int energy(int sun, int haze) const { return power * (180 - sun / 3 + haze / 3); }
    };

    // Borrowed until the next change to the battle contact queue.
    struct GpuBattleContacts
    {
        uint64_t terrainId{ };
        int viewX{ }, viewY{ }, bearing{ };
        int sun{ }, rain{ }, haze{ };
        uint8_t castOpacity{ };
        bool reflections{ };
        std::span<const BattleFighter> fighters;
        std::span<const BattlePool> pools;
        SDL_Rect fighterBounds{ }, poolBounds{ };
    };

    bool hasFighters() const;
    void clearFighters();
    GpuBattleContacts gpuBattleContacts(const EnvironmentOptions& settings) const;
    enum class ContactMask
    {
        Ground,
        Sun,
        Reflection
    };

    // One scratch buffer serves all three uploads. A dry, matte view returns an empty reflection.
    void buildContactMask(ContactMask mask, SDL_Rect viewport, std::vector<uint32_t>& pixels, int rain = 0) const;
    // A driver without custom blend modes takes the same two passes as
    // separate transparent shadow/reflection and black light layers.
    enum class ContactPass
    {
        Combined,
        Shadows,
        Lights
    };
    void paintContacts(SDL_Surface* target, float sx, float sy, const EnvironmentOptions& settings, SDL_Rect clip,
        ContactPass pass = ContactPass::Combined);
    void paint(SDL_Surface* target, float sx, float sy);
    // A moving page has no fixed screen horizon. Apply it after cropping
    // and compositing the traveller, before any interface overlays.
    static SDL_Color horizon(const EnvironmentOptions& settings);
    static void paintHorizon(SDL_Surface* target, SDL_Color sky);
    Weather weather() const;

private:
    friend struct CaveLayer;
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}    // namespace kysppc
