#pragma once
#include "kys_environment.h"
#include "kys_map_geometry.h"
#include "kys_palette.h"
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace kysppc
{
struct GameContent;
class HdPack;
class TerrainCache;
class Presenter;

// World ground is painted in traversal order, then buildings and traveller
// use the original depth partition. Optional padding is measured in cells.
std::vector<TBuildInfo> worldPlacements(const GameContent& content, const SpriteGroup& sprites, int cx, int cy,
    int width, int height, int actor, bool ground, int marginX = 0, int marginY = 0,
    const Environment* biomes = nullptr);

// A single page cache, lighting clock, worker and presenter for travelling
// through the world, scenes and battles. The sources differ only in placement and depth.
class MapScroll
{
public:
    struct BattleDepth
    {
        const int16_t* blocks{ };
        const int16_t* coarseBlocks{ };
        int width{ }, height{ }, coarseWidth{ }, coarseHeight{ }, scale{ };
        TPosition offset{ };
    };

    explicit MapScroll(bool backgroundJobs = true);
    ~MapScroll();
    void reset();
    void setOverlayOpen(bool open);
    bool reduceTerrainDensity() const;
    // Only a transition with a held outgoing frame may defer the first draw.
    // Pending queues nothing. Call again to advance the same terrain job.
    // As for a resident page, reset the cache when changing environment options.
    enum class WorldDraw
    {
        Fallback,
        Pending,
        Ready
    };
    WorldDraw drawWorld(const GameContent& content, const SpriteGroup& sprites, HdPack& art,
        const Environment& environment, const EnvironmentOptions& settings, Presenter& presenter, int cx, int cy,
        int actor, TPosition shift, int width, int height, int scale, bool defer = false);
    bool drawScene(TerrainCache& terrain, const SpriteGroup& sprites, HdPack& art, const Environment& environment,
        const EnvironmentOptions& settings, Presenter& presenter, TPosition origin, const DosPalette& palette, int cx,
        int cy, int actor, int depth, int elevation, TPosition shift, int width, int height, int scale,
        std::optional<TPosition> scriptedActor = { });
    bool drawBattle(TerrainCache& terrain, const SpriteGroup& sprites, HdPack& art, const Environment& environment,
        const EnvironmentOptions& settings, Presenter& presenter, TPosition origin, const DosPalette& palette, int cx,
        int cy, int width, int height, int scale);
    BattleDepth battleDepth() const;
    // Center crop and row stride of a completed, stationary map preview.
    std::pair<const int16_t*, int> previewDepth(int width, int height) const;
    void addBattleFighter(SpriteDraw& draw, std::span<const std::array<float, 2>> feet);
    void addBattleEffect(int x, int y, const EffectAccent& accent);
    Forecast forecast() const;

    Weather weather() const { return forecast().next; }

    bool active() const;

private:
    bool backgroundJobs;
    struct Impl;
    std::unique_ptr<Impl> impl;
};

int sceneActorAlpha(int x, int foot, int depth, const int16_t* blocks, int w, int h, int scale);
}
