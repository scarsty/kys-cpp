#pragma once
#include "kys_palette.h"
#include "kys_resource_handle.h"
#include <array>
#include <span>
#include <vector>

namespace kysppc
{
struct HdRecord;

// Optional, per-picture presentation metadata. Positions are relative to
// the original cell anchor in logical pixels, time is the local clip frame.
struct EffectAccent
{
    int x{ }, y{ }, radius{ }, strength{ }, motes{ }, age{ }, duration{ };
    uint32_t color{ }, seed{ };
};

struct HdSample
{
    std::shared_ptr<SDL_Surface> image, occlusion;
    SDL_Rect source{ };
    int x = 0, y = 0, scale = 1;
};

// Coverage is separate from the index: every one of the 256 colors is usable.
struct CachedSprite
{
    SurfaceHandle surface;
    std::vector<uint8_t> coverage;
    int anchorX = 0, anchorY = 0;
    const HdRecord* hd = nullptr;
    uint64_t id = 0;
};

using SpriteGroup = std::vector<CachedSprite>;
// Keep the palette shared by decoded INDEX8 surfaces. Returns true on a color change.
bool updateSpritePalette(PaletteHandle& palette, const DosPalette& colors);
SpriteGroup decodeSprites(std::span<const int> offsets, std::span<const uint8_t> bytes, SDL_Palette* palette,
    SDL_Surface* (*loadRaster)(const char*, int) = nullptr);

// Maximum foreground depth in each square lets the compositor skip
// unobstructed blocks before testing the exact sprite silhouette.
inline constexpr int depthBlockSide = 16;

struct HdDraw
{
    const CachedSprite* sprite = nullptr;
    HdSample hd;
    SDL_Rect clip{ };
    int x = 0, y = 0, shadow = 0, alpha = 0, depth = 0, mixAlpha = 0, totalPixels = 0;
    uint32_t mixColor = 0;
    // Row-major renderer scratch, same scan direction as the color pass.
    // Original map records and the external capture CRC keep their layout.
    const int16_t* blocks = nullptr;
    const int16_t* coarseBlocks = nullptr;
    int blockX = 0, blockY = 0, blockWidth = 0, blockHeight = 0;
    int coarseWidth = 0, coarseHeight = 0;
    int blockScale = 1;
    bool terrain = false, depthOnly = false;

    // The original format packs an unobscured fade in the high byte.
    // Values >= 100 instead clip pixels strictly behind a foreground tile.
    int fade(bool covered) const { return covered ? (alpha < 100 ? alpha : 0) : ((alpha >> 8) & 255); }
};

struct SpriteDraw : HdDraw
{
    DosPalette palette{ };
    const EffectAccent* accent = nullptr;
};

// Rasterize consecutive HD draws in their original order. Independent bands
// write disjoint rows of both color and depth, without changing SDL clip state.
struct FilteredTile;

class TileBatch
{
public:
    TileBatch();
    ~TileBatch();
    void add(const HdDraw& draw, SDL_Surface* target, SDL_Rect clip, float sx, float sy);
    void flush(float sx, float sy);
    // Consecutive row ranges of one batch preserve the full draw order.
    // A cancelled map job can drop its remaining rows without painting.
    void flushRows(float sx, float sy, int first, int end);

    void discard() { tiles.clear(); }

private:
    struct Tile
    {
        HdDraw draw;
        SDL_Surface* target;
        SDL_Rect bounds;
        const FilteredTile* filtered = nullptr;
    };
    struct Cache;
    std::unique_ptr<Cache> cache;
    std::vector<Tile> tiles;
};

void paintAccent(const SpriteDraw& draw, SDL_Surface* target, SDL_Rect clip, float sx, float sy, bool sparks);
void accentGeometry(const SpriteDraw& draw, bool sparks, SDL_Rect frame, float sx, float sy,
    std::vector<SDL_Vertex>& vertices, std::vector<int>& indices);
void executeSprite(
    const SpriteDraw& draw, SDL_Surface* target, float scaleX = 1, float scaleY = 1, bool transparentTarget = false);
std::shared_ptr<SDL_Surface> halfSizeArgb(SDL_Surface* image);
}    //namespace kysppc
