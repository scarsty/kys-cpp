#include "kys_world.h"
#include "kys_bands.h"
#include "kys_content.h"
#include "kys_hd_pack.h"
#include "kys_map_overlap.h"
#include "kys_presenter.h"
#include "kys_raster_job.h"
#include <algorithm>
#include <atomic>
#include <bit>
#include <cstring>
#include <limits>
#include <span>
#include <stdexcept>
#include <thread>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef NOGDI
#define NOGDI
#endif
#ifndef NOUSER
#define NOUSER
#endif
#include <windows.h>
#endif

namespace kysppc
{
int availableHardwareCores()
{
#ifdef _WIN32
    DWORD_PTR procMask = 0, sysMask = 0;
    if (GetProcessAffinityMask(GetCurrentProcess(), &procMask, &sysMask) && procMask)
        return std::max(1, int(std::popcount(static_cast<unsigned long long>(procMask))));
#endif
    const unsigned n = std::thread::hardware_concurrency();
    return n ? int(n) : 1;
}

namespace
{
constexpr int groundDepth = std::numeric_limits<int>::min();
constexpr int depthStride = 1024;    // One diagonal, including the off-map apron.

// Keep the original equal-depth swaps. They decide which overlapping
// building is visible and are not guaranteed by std::sort.
void sortBuildings(std::span<TBuildInfo> buildings)
{
    if (buildings.size() < 2) return;
    int left = 0, right = int(buildings.size()) - 1;
    const int pivot = buildings[right / 2].c;
    while (left <= right)
    {
        while (buildings[left].c < pivot) ++left;
        while (buildings[right].c > pivot) --right;
        if (left <= right) std::swap(buildings[left++], buildings[right--]);
    }
    if (right > 0) sortBuildings(buildings.first(right + 1));
    if (left < std::ssize(buildings) - 1) sortBuildings(buildings.subspan(left));
}

int actorDepth(int x, int y) { return (x + y) * depthStride + y; }

// MMAP's original sort key uses the one-based RLE anchor. A compact HD
// record retains the logical bounds but its pivot is zero-based.
std::optional<int> buildingDepth(const CachedSprite& sprite, int x, int y)
{
    int w, h, anchorY;
    if (sprite.surface)
    {
        w = sprite.surface->w;
        h = sprite.surface->h;
        anchorY = sprite.anchorY;
    }
    else if (const auto* hd = sprite.hd; hd && hd->scale > 0 && hd->width > 0 && hd->height > 0)
    {
        w = hd->width / hd->scale;
        h = hd->height / hd->scale;
        anchorY = hd->y + 1;
    }
    else
        return std::nullopt;
    return (x + y - (w + iso::tileWidth - 1) / iso::tileWidth - (anchorY - h + 1) / iso::stepY) * depthStride + y;
}
}

std::vector<TBuildInfo> worldPlacements(const GameContent& content, const SpriteGroup& sprites, int cx, int cy,
    int width, int height, int actor, bool ground, int marginX, int marginY, const Environment* biomes)
{
    std::vector<TBuildInfo> result, buildings;
    const int across = width / (2 * iso::tileWidth) + 3 + marginX, rows = height / (2 * iso::stepY) + 2 + marginY;
    // Equal depth keys swap in the original partition. A shorter input
    // can reverse two visible trees. Retain the wide camera's sort keys
    // but omit offscreen ground, decoding and draw calls at closer zooms.
    const int sortAcross = std::max(width, 800) / (2 * iso::tileWidth) + 3 + marginX;
    const int sortRows = std::max(height, 450) / (2 * iso::stepY) + 2 + marginY;
    result.reserve((2 * rows + 16) * (2 * across + 1));
    for (int sum = -sortRows; sum <= sortRows + 15; ++sum)
        for (int i = -sortAcross; i <= sortAcross; ++i)
        {
            const bool visible = sum >= -rows && sum <= rows + 15 && std::abs(i) <= across;
            const int x = cx + i + sum / 2, y = cy - i + (sum - sum / 2);
            if (!world::valid(x, y))
            {
                if (visible) result.push_back({ groundDepth, 0, x, y });
                continue;
            }
            if (visible && ground)
            {
                const int id
                    = biomes ? biomes->worldGround(content, sprites, x, y) : mapPicture::decode(content.earth[x][y]);
                result.push_back({ groundDepth, id, x, y });
                if (content.surface[x][y] > 0)
                    result.push_back({ groundDepth, mapPicture::decode(content.surface[x][y]), x, y });
            }
            if (actor >= 0 && x == cx && y == cy)
            {
                if (actor > 0 && size_t(actor) < sprites.size() && (sprites[actor].hd || sprites[actor].surface))
                    buildings.push_back({ actorDepth(x, y), actor, x, y });
                // Some landmarks have walkable anchors. Match the biome
                // page, where the actor never replaces a static landmark.
                if (!biomes) continue;
            }
            const int id = mapPicture::decode(content.building[x][y]);
            if (id <= 0 || size_t(id) >= sprites.size()) continue;
            if (const auto depth = buildingDepth(sprites[id], x, y))
                buildings.push_back({ *depth, visible ? id : 0, x, y });
        }
    sortBuildings(buildings);
    for (const auto& building : buildings)
        if (building.b) result.push_back(building);
    return result;
}

namespace
{
// A cooperative bake cannot finish in the frame a turn exhausts the
// margin. Leave it one more stride for the camera's interpolated step.
constexpr int pageSteps = RasterJob::threaded(true) ? 7 : 8;
constexpr int padX = pageSteps * iso::stepX, padY = pageSteps * iso::stepY;
constexpr int marginX = 3 + (pageSteps + 1) / 2, marginY = 3 + pageSteps;

struct Source
{
    HdPack& art;
    const SpriteGroup& sprites;
    const GameContent* world{ };
    TerrainCache* scene{ };
    TPosition origin{ };
    const DosPalette* palette{ };
    bool battle{ };
};

bool inside(SDL_Rect bounds, SDL_Rect r, int x, int y)
{
    return r.x >= bounds.x + x && r.y >= bounds.y + y && r.x + r.w <= bounds.x + bounds.w - x
        && r.y + r.h <= bounds.y + bounds.h - y;
}

struct Layout : MapPlan
{
    int x{ }, y{ };
    SDL_Rect bounds;

    bool contains(SDL_Rect r, int x = 0, int y = 0) const { return inside(bounds, r, x, y); }

    bool foreground(int depth, SDL_Rect area) const
    {
        // World draws end with the buildings in ascending depth order.
        for (auto it = draws.rbegin(); it != draws.rend() && it->depth > depth; ++it)
            if (it->touchesWorldPatch(area)) return true;
        return false;
    }
};

std::shared_ptr<const Layout> collect(
    const Source& source, int cx, int cy, int width, int height, const Environment& light)
{
    auto page = std::make_shared<Layout>();
    page->x = cx;
    page->y = cy;
    auto& b = page->bounds;
    b.w = width + padX * 2;
    b.h = height + padY * 2;
    b.x = iso::x(cx, cy) - b.w / 2;
    b.y = iso::y(cx, cy) - b.h / 2;
    auto& art = source.art;
    if (source.scene)
    {
        source.scene->resolve(*page, art, b, source.origin.x, source.origin.y, *source.palette, true);
        return page;
    }
    const auto& sprites = source.sprites;
    const auto list
        = worldPlacements(*source.world, sprites, cx, cy, width, height, -1, true, marginX, marginY, &light);
    art.prefetchWorld(sprites, list);
    page->draws.reserve(list.size());
    for (const auto& [depth, id, x, y] : list)
    {
        if (size_t(id) >= sprites.size()) continue;
        const auto& sprite = sprites[id];
        MapPlan::Tile d;
        d.sprite = &sprite;
        d.x = iso::x(x, y);
        d.y = iso::y(x, y);
        d.depth = depth;
        // Ground is traversed by diagonal, then by increasing x. Buildings
        // retain their legacy depth key (including ties).
        d.order = depth == groundDepth ? groundDepth + (x + y + depthStride) * depthStride + x : depth;
        const auto* rec = sprite.hd;
        if (rec && rec->width && rec->height && depth == groundDepth)
        {
            // Include mixed material banks, bridges and overhanging rocks.
            const int w = rec->width / rec->scale, h = rec->height / rec->scale;
            if (d.x - rec->x - h > b.x + b.w || d.x - rec->x + w + h < b.x || d.y - rec->y > b.y + b.h
                || d.y - rec->y + 3 * h < b.y)
                continue;
        }
        d.hd = art.sample(sprite, x, y, true);
        if (!d.hd.image)
        {
            if (!sprite.surface
                || (sprite.surface->format == SDL_PIXELFORMAT_INDEX8 && sprite.surface->w <= 1
                    && sprite.surface->h <= 1))
                continue;
            // A mod with palette-backed art needs the synchronous palette path.
            return { };
        }
        page->draws.push_back(std::move(d));
    }
    return page;
}

void allocate(SurfaceHandle& surface, int w, int h)
{
    if (surface && surface->w == w && surface->h == h) return;
    surface = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_ARGB8888);
    if (!surface) throw std::runtime_error(SDL_GetError());
    SDL_SetSurfaceBlendMode(surface, SDL_BLENDMODE_NONE);
}

bool sameTile(const MapPlan::Tile& a, const MapPlan::Tile& b)
{
    return a.sprite == b.sprite && a.x == b.x && a.y == b.y && a.depth == b.depth && a.blocks == b.blocks
        && a.layer == b.layer && a.shiftedCell == b.shiftedCell && a.hd.image == b.hd.image
        && a.hd.occlusion == b.hd.occlusion && a.hd.x == b.hd.x && a.hd.y == b.hd.y && a.hd.scale == b.hd.scale
        && SDL_RectsEqual(&a.hd.source, &b.hd.source);
}

// Slide the unlit page, copying in the direction that preserves unread
// rows for an in-place shift. Newly exposed strips never overlap.
MapDamage exposed(SDL_Surface* surface, int16_t* blocks, const Environment& light, const Layout* previous,
    const Layout& page, int scale, const MapDamage& pending, int painted)
{
    const auto& area = page.bounds;
    const MapDamage full({ 0, 0, surface->w, surface->h });
    MapDamage damage;
    SDL_Rect overlap;
    if (!previous || !SDL_GetRectIntersection(&area, &previous->bounds, &overlap)) return full;
    // Palette-backed draws are immediate and cannot be replayed into
    // individual strips by the HD tile batch.
    if (previous->usesLegacy || page.usesLegacy) return full;
    mapChanges(
        previous->draws, page.draws, overlap, sameTile,
        [&](const MapPlan::Tile& tile, bool, const MapPlan::Tile*)
        {
            const auto& h = tile.hd;
            if (blocks) return light.sceneColorBounds(*tile.sprite, h, tile.x, tile.y, tile.layer);
            return SDL_Rect{ tile.x - h.x, tile.y - h.y, h.source.w / h.scale, h.source.h / h.scale };
        },
        [&](SDL_Rect r)
        {
            damage.add({ (r.x - area.x) * scale, (r.y - area.y) * scale, r.w * scale, r.h * scale });
        });
    const auto& old = previous->bounds;
    const int x = (overlap.x - area.x) * scale, y = (overlap.y - area.y) * scale;
    const int w = overlap.w * scale, h = overlap.h * scale;
    const SDL_Rect kept{ x, y, w, h };
    const int dx = (area.x - old.x) * scale, dy = (area.y - old.y) * scale;
    if (painted < surface->h) damage.inherit(pending, painted, kept, dx, dy);
    if (damage.clips().size() == 1 && SDL_RectsEqual(&damage.clips()[0], &kept)) return full;
    auto* data = static_cast<uint8_t*>(surface->pixels);
    if (dx || dy)
        for (int i = 0; i < h; ++i)
        {
            const int row = y + (dy < 0 ? h - 1 - i : i);
            std::memmove(data + row * surface->pitch + x * 4, data + (row + dy) * surface->pitch + (x + dx) * 4, w * 4);
            if (blocks)
                std::memmove(
                    blocks + row * surface->w + x, blocks + (row + dy) * surface->w + x + dx, w * sizeof(*blocks));
        }
    damage.add({ 0, y ? 0 : h, surface->w, surface->h - h });
    damage.add({ x ? 0 : w, y, surface->w - w, h });
    return damage;
}

struct Raster
{
    Environment light;
    TileBatch batch;
    SurfaceHandle surface;
    std::vector<int16_t> blocks;
    std::shared_ptr<const Layout> prepared;
    MapDamage pending;
    int painted{ };

    void build(const Layout& page, SDL_Rect area, int scale, const EnvironmentOptions& settings, MapKind kind,
        const HdDraw* actor = nullptr, SDL_Rect patch = { })
    {
        allocate(surface, area.w * scale, area.h * scale);
        // Only the inner rectangle of a traveller pass needs color. On a
        // scrolling world page preserve a matching overlap. Scene depth is
        // generated from the same stamps as the ground, one row at a time.
        const bool hasBlocks = kind != MapKind::World;
        if (hasBlocks) blocks.resize(size_t(surface->w) * surface->h);
        auto* depth = hasBlocks ? blocks.data() : nullptr;
        pending
            = actor ? MapDamage(patch) : exposed(surface, depth, light, prepared.get(), page, scale, pending, painted);
        painted = 0;
        light.beginMapArea(area, settings, kind, !actor);
        batch.discard();
        prepared.reset();
        page.queue(batch,
            { surface, area, scale, pending.clips(), depth, nullptr,
                kind == MapKind::Battle ? int16_t(-1) : int16_t(0) },
            &light, actor);
    }
};

// The traveller always stays near the view centre. Preserve only the
// unlit samples, depth and shadow receivers reachable during a pan.
// The worker can then slide the full terrain in place on either map.
struct Underlay
{
    Environment light;
    SurfaceHandle surface;
    std::vector<int16_t> blocks;
    std::vector<int16_t> coarseBlocks;
    int coarseW{ }, coarseH{ };
    SDL_Rect bounds{ };

    void copy(const Raster& src, SDL_Rect page, int scale, MapKind kind)
    {
        if (kind == MapKind::Battle)
        {
            // Battles need the full page depth mask (fighters can stand anywhere
            // in the arena) and material grid for contacts, never the unlit RGB.
            bounds = page;
            surface.reset();
            blocks = src.blocks;
            const int bw = bounds.w * scale, bh = bounds.h * scale;
            constexpr int side = depthBlockSide;
            coarseW = (bw + side - 1) / side;
            coarseH = (bh + side - 1) / side;
            coarseBlocks.resize(size_t(coarseW) * coarseH);
            rasterBands(coarseH, 8,
                [&](int first, int last)
                {
                    for (int cy = first; cy < last; ++cy)
                    {
                        auto* coarse = coarseBlocks.data() + size_t(cy) * coarseW;
                        std::fill_n(coarse, coarseW, int16_t(-1));
                        for (int y = cy * side; y < std::min(bh, (cy + 1) * side); ++y)
                        {
                            const auto* row = blocks.data() + size_t(y) * bw;
                            for (int x = 0; x < bw; x += side)
                            {
                                const auto depth = *std::max_element(row + x, row + std::min(bw, x + side));
                                coarse[x / side] = std::max(coarse[x / side], depth);
                            }
                        }
                    }
                });
            light.copyMapArea(src.light, bounds);
            return;
        }
        coarseBlocks.clear();
        coarseW = coarseH = 0;
        const bool scene = kind == MapKind::Scene;
        const int w = padX + (scene ? 112 : 88), h = padY + (scene ? 144 : 88);
        bounds = { page.x + page.w / 2 - w, page.y + page.h / 2 - h, 2 * w, 2 * h };
        const SDL_Rect crop{ (bounds.x - page.x) * scale, (bounds.y - page.y) * scale, bounds.w * scale,
            bounds.h * scale };
        allocate(surface, crop.w, crop.h);
        if (!SDL_BlitSurface(src.surface, &crop, surface, nullptr)) throw std::runtime_error(SDL_GetError());
        if (scene)
        {
            blocks.resize(size_t(crop.w) * crop.h);
            for (int y = 0; y < crop.h; ++y)
                std::copy_n(
                    src.blocks.data() + (crop.y + y) * src.surface->w + crop.x, crop.w, blocks.data() + y * crop.w);
        }
        light.copyMapArea(src.light, bounds);
    }

    bool contains(const SDL_Rect& r, int margin = 0) const { return inside(bounds, r, margin, margin); }
};

struct Frame
{
    std::shared_ptr<const Layout> page;
    SDL_Rect view{ };
    EnvironmentOptions settings;
    std::optional<RainMask> rain;
    NightLights lights;
    bool deferredLights{ };
    LightningPath lightning;
    SurfaceHandle pixels;
    std::shared_ptr<const WorldCoast> coast;
    uint64_t revision{ }, sceneRevision{ };
    // The map and material grid always cover the complete page. Only
    // publish camera crops whose texels (including the filter border)
    // have been lit at this frame's sun, weather and particle phase.
    SDL_Rect lit{ };

    bool contains(SDL_Rect r) const { return page && inside(lit, r, 0, 0); }

    SDL_Rect pixelsFor(SDL_Rect r, int scale) const
    {
        const auto& b = page->bounds;
        // One logical pixel keeps the strip aligned to the 2x2 light grid
        // and includes the one texel sampled by the presenter's filter.
        const int x = std::max(b.x, r.x - 1), y = std::max(b.y, r.y - 1);
        const int right = std::min(b.x + b.w, r.x + r.w + 1), bottom = std::min(b.y + b.h, r.y + r.h + 1);
        return { (x - b.x) * scale, (y - b.y) * scale, (right - x) * scale, (bottom - y) * scale };
    }
};
}

struct MapScroll::Impl
{
    Raster background, patch;
    Underlay underlays[2];
    int back{ };
    bool relight{ }, publishedTerrain{ }, underlayReady{ }, nextBaked{ };
    Frame front, next;
    std::shared_ptr<const Layout> parkedWorld;
    uint64_t parkedMotion{ };
    WorldWeather worldWeather;
    std::optional<WorldWeather> nextWeather;
    MapKind kind{ };
    uint64_t layout{ };
    int scale{ }, parkedScale{ };
    uint64_t submitted{ }, lastDraw{ }, lastMove{ }, motion{ };
    SDL_Rect lastView{ }, battleView{ };
    RainMask actorRain;
    uint64_t layerTime{ };
    bool liveCave{ };
    enum class Stage
    {
        Queue,
        Color,
        Material,
        Filter,
        Light
    };
    Stage stage{ };
    int row{ }, stageWaits{ };
    std::atomic<bool> obsolete{ };
    int reserve = 4;
    static constexpr int stallLimit = 3;
    int stalledPages{ };
    PageTurns walk;
    uint64_t finished{ };
    uint64_t foreground = 4'000'000;
    bool overlayOpen{ };

    struct PatchCache
    {
        uint64_t pageRevision{ }, revision{ };
        SDL_Rect view{ }, active{ }, dst{ };
        SDL_Surface* actorImage{ };
        SDL_Rect actorSource{ };
        int actorX{ }, actorY{ }, actorAlpha{ }, actorDepth{ };
        bool valid{ };
    } patchCache;

    // Budget up to ten walking strides. Measure the completed
    // pass, excluding the time a finished prediction waits for the camera.
    void setReserve(bool fixed)
    {
        const auto ms = finished - submitted;
        // Count only page changes that actually blocked a walking frame.
        // A slow prediction that finished ahead of the camera costs no frame.
        if (!fixed && !overlayOpen && scale == 4 && front.page
            && !SDL_RectsEqual(&front.page->bounds, &next.page->bounds)
            && SDL_HasRectIntersection(&front.page->bounds, &next.page->bounds))
        {
            constexpr uint64_t frameBudgetMs = 16;
            stalledPages = finished > lastDraw + frameBudgetMs ? stalledPages + 1 : 0;
        }
        if (fixed)
            reserve = 4;
        else if (ms >= (reserve == 10 ? 170 : 200))
            reserve = 10;
        else if (ms >= (reserve >= 8 ? 100 : 120))
            reserve = 8;
        else
            reserve = ms >= (reserve >= 6 ? 45 : 65) ? 6 : 4;
    }

    HdPack::Lookahead lookahead;
    int plannedX = -1, plannedY = -1;
    // A worker reports its elapsed raster work at slice completion. It
    // never touches the presenter's current frame or its SDL resources.
    std::atomic<uint64_t> bakedNs{ };
    RasterJob pending;    // Join before destroying any buffers used by bake().

    void select(const Source& source, const Environment& kit, int density, SDL_Rect view)
    {
        const auto mode = source.battle ? MapKind::Battle : source.scene ? MapKind::Scene : MapKind::World;
        const auto revision = source.scene ? source.scene->layoutRevision() : 0;
        const auto fits = [&](const std::shared_ptr<const Layout>& page, int k)
        {
            return page && k == density && page->bounds.w == view.w + 2 * padX && page->bounds.h == view.h + 2 * padY;
        };
        if (mode == kind && layout == revision
            && (fits(front.page, scale)
                || (!front.page && fits(next.page, scale) && SDL_RectsEqual(&next.view, &view))))
            return;
        patchCache.valid = false;
        if (next.page)
        {
            obsolete.store(true, std::memory_order_relaxed);
            pending.advance(true, true,
                [](bool)
                {
                    return true;
                });
            next.page.reset();
            next.coast.reset();
            nextBaked = false;
            stageWaits = 0;
        }
        // The dissolve repeats the first frame back. Keep the layout and
        // particle clock, but never present weather baked before the visit.
        if (kind == MapKind::World && mode != MapKind::World)
        {
            parkedWorld = std::move(front.page);
            parkedMotion = front.rain ? layerTime : front.settings.motionTime.value_or(motion);
            parkedScale = scale;
        }
        if (mode == MapKind::World && (!fits(parkedWorld, parkedScale) || !parkedWorld->contains(view)))
            parkedWorld.reset();
        front = { };
        liveCave = false;
        kind = mode;
        layout = revision;
        scale = density;
        reserve = 4;
        walk = { };
        submitted = lastDraw = lastMove = 0;
        lastView = view;
        plannedX = plannedY = -1;
        back = 0;
        patch.light.shareKit(kit);
        publishedTerrain = false;
        background.prepared.reset();
        background.light.shareKit(kit, kind);
        if (kind == MapKind::World) std::vector<int16_t>{ }.swap(background.blocks);
        for (auto& underlay : underlays)
        {
            underlay.bounds = { };
            underlay.light.shareKit(kit);
            if (kind == MapKind::World) std::vector<int16_t>{ }.swap(underlay.blocks);
        }
    }

    void publish()
    {
        std::swap(front, next);
        if (kind == MapKind::World) worldWeather = nextWeather.value_or(WorldWeather{ });
        if (!relight) back = 1 - back;
        if (kind == MapKind::Battle) underlays[1 - back].light.setOptions(front.settings);
        publishedTerrain = true;
        next.page.reset();
        next.coast.reset();
        nextBaked = false;
        stageWaits = 0;
    }

    // Only the owner of the matching unlit raster can grow a frame.
    // Complete newly visible strips at the original clock, never mixing
    // pixels from another prediction, sun bearing or scene animation.
    void extend(SDL_Rect view)
    {
        if (!front.page || !publishedTerrain || front.contains(view) || !front.page->contains(view)) return;
        const auto start = SDL_GetTicksNS();
        SDL_Rect joined;
        SDL_GetRectUnion(&front.lit, &view, &joined);
        const auto a = front.pixelsFor(front.lit, scale), b = front.pixelsFor(joined, scale);
        const auto shade = [&](SDL_Rect clip)
        {
            if (!clip.w || !clip.h) return;
            SDL_SetSurfaceClipRect(front.pixels, &clip);
            background.light.shadeMap(front.pixels, scale, front.view, front.page->bounds, front.settings,
                background.surface, nullptr, nullptr, front.rain ? &*front.rain : nullptr,
                front.deferredLights ? &front.lights : nullptr);
        };
        shade({ b.x, b.y, b.w, a.y - b.y });
        shade({ b.x, a.y + a.h, b.w, b.y + b.h - a.y - a.h });
        shade({ b.x, a.y, a.x - b.x, a.h });
        shade({ a.x + a.w, a.y, b.x + b.w - a.x - a.w, a.h });
        SDL_SetSurfaceClipRect(front.pixels, nullptr);
        front.lit = joined;
        bakedNs.fetch_add(SDL_GetTicksNS() - start, std::memory_order_relaxed);
    }

    // The in-flight job can read the published terrain, never the game,
    // the SDL renderer/window or the HD file cache. Only it writes the back.
    bool bake(bool drain, uint64_t frameStart = 0)
    {
        const auto& page = *next.page;
        // Bound time on the calling thread. A worker drains the same stages
        // in one go. No partial grid or incomplete lighting is published.
        const auto elapsed = [&]
        {
            return SDL_GetTicksNS() - frameStart;
        };
        // On one thread leave time for the measured actor pass, SDL
        // upload and input. A worker never reads the foreground estimate.
        // Group enough rows to use four raster bands on the first world
        // page. Keep the shorter cancellation interval for predictions.
        const bool loading = !drain && !front.page;
        uint64_t budget = drain ? 0 : 10'000'000 - std::clamp<uint64_t>(foreground, 2'000'000, 7'000'000);
        // A cave's moving light already runs on the resident page. Spread
        // its background relight across short slices even during a walk.
        // Predictions for a different page still get the full budget.
        if (!drain && front.page && front.contains(next.view)
            && ((liveCave && front.page == next.page) || !lastMove || SDL_GetTicks() >= lastMove + 100))
            budget = std::min<uint64_t>(budget, 3'000'000);
        const auto yield = [&](uint64_t margin = 0)
        {
            return !drain && elapsed() + margin >= budget;
        };
        // A previous slice may have finished or new art may have been
        // decoded during this same frame. Share one budget across both.
        const bool isRelight = stage == Stage::Queue && publishedTerrain && background.prepared == next.page
            && background.light.reusableMap(next.settings);
        if (stage == Stage::Queue && yield(isRelight ? 1'500'000 : 2'500'000)) return false;
        if (obsolete.load(std::memory_order_relaxed)) return true;
        if (stage == Stage::Queue)
        {
            // A change of sun direction can rebuild the very same layout.
            // A cancelled rebuild may have finished filtering, but its new
            // shadow receivers do not belong to the published actor crop.
            relight = isRelight;
            if (!relight)
            {
                publishedTerrain = false;
                background.build(page, page.bounds, scale, next.settings, kind);
                // The overlap has already moved. A reversal during Color
                // must reuse its new origin and replay unfinished clips.
                background.prepared = next.page;
                stage = Stage::Color;
            }
            else
                stage = Stage::Light;
        }
        if (stage == Stage::Color)
        {
            const int height = background.surface->h;
            while (row < height)
            {
                if (obsolete.load(std::memory_order_relaxed)) return true;
                if (yield()) return false;
                const int end = drain ? height : std::min(row + (loading ? 96 : 32), height);
                background.batch.flushRows(float(scale), float(scale), row, end);
                row = end;
                background.painted = end;
            }
            row = 0;
            stage = Stage::Material;
            if (yield(500'000)) return false;
        }
        if (stage == Stage::Material)
        {
            // 320 logical rows supply sixteen 40-row material bands at 2x.
            // A cooperative pass still yields between much shorter strips.
            while (!background.light.rasterMapRows(drain ? 320 : 24))
            {
                if (obsolete.load(std::memory_order_relaxed)) return true;
                if (yield(500'000)) return false;
            }
            stage = Stage::Filter;
            if (yield(500'000)) return false;
        }
        if (stage == Stage::Filter)
        {
            if (obsolete.load(std::memory_order_relaxed)) return true;
            while (!background.light.finishMap(nullptr, drain ? 0 : 32))
            {
                if (obsolete.load(std::memory_order_relaxed)) return true;
                if (yield()) return false;
            }
            stage = Stage::Light;
            if (yield(500'000)) return false;
        }
        if (!underlayReady)
        {
            if (obsolete.load(std::memory_order_relaxed)) return true;
            background.light.beginView(0, 0);
            if (!relight) underlays[back].copy(background, page.bounds, scale, kind);
            if (kind == MapKind::World) next.coast = background.light.worldCoast();
            underlayReady = true;
            if (!relight && yield(500'000)) return false;
        }
        auto* src = background.surface.get();
        allocate(next.pixels, src->w, src->h);
        const SDL_Rect area = next.pixelsFor(next.lit, scale);
        if (!row)
        {
            SDL_SetSurfaceClipRect(next.pixels, &area);
            background.light.resolveForecast(next.settings, next.view, nextWeather ? &*nextWeather : nullptr);
            const auto& weather = *next.settings.pageForecast;
            if (!weather.weight(Weather::Rain) && !weather.weight(Weather::Storm)) next.rain.reset();
        }
        do
        {
            // Check between strips on every job. A reversal can invalidate
            // a terrain shift just as easily as an in-place relight.
            if (obsolete.load(std::memory_order_relaxed)) return true;
            const int rows = drain ? 256 : loading ? 32 : 16;
            const SDL_Rect clip{ area.x, area.y + row, area.w, std::min(rows, area.h - row) };
            background.light.shadeMap(next.pixels, scale, next.view, page.bounds, next.settings, src, &clip,
                &next.lightning, next.rain ? &*next.rain : nullptr, next.deferredLights ? &next.lights : nullptr);
            row += clip.h;
        } while (row < area.h && !yield(350'000));
        if (row < area.h) return false;
        SDL_SetSurfaceClipRect(next.pixels, nullptr);
        finished = SDL_GetTicks();
        return true;
    }

    bool prepare(const Source& source, const EnvironmentOptions& settings, const Presenter& presenter, SDL_Rect view,
        int cx, int cy, bool backgroundJobs, bool defer = false)
    {
        const auto frameStart = SDL_GetTicksNS(), now = frameStart / 1'000'000;
        const auto render = [this, frameStart](bool drain)
        {
            const auto start = SDL_GetTicksNS();
            const bool done = bake(drain, frameStart);
            bakedNs.fetch_add(SDL_GetTicksNS() - start, std::memory_order_relaxed);
            return done;
        };
        if (!front.page && next.page)
        {
            // The outgoing scene covers the first world bake. A modal or
            // cancelled dissolve can still demand the finished frame now.
            if (!pending.advance(!defer, false, render)) return true;
            setReserve(settings.fixedTime.has_value());
            publish();
            lastDraw = now;
            return true;
        }
        // A sliced bake spans several draw calls. Only a gap between actual
        // draws (such as a scene visit) should pause waves and particles.
        const auto elapsed = now - lastDraw;
        if (!front.page)
            motion = source.world && parkedWorld ? parkedMotion + 33 : now;
        else
            motion += elapsed >= 150 ? 33 : elapsed;
        lastDraw = now;
        const int vx = view.x - lastView.x, vy = view.y - lastView.y;
        lastView = view;
        if (vx || vy) lastMove = now;
        // Interpolation can land on the same integer pixel twice. Keep
        // the prediction across that gap, but release it on a real stop.
        const bool moving = now - lastMove < 100 && lastMove;
        const auto anchor = settings.fixedTime ? std::nullopt : walk.step(cx, cy, pageSteps);
        const auto centered = [&](const Layout& page)
        {
            return anchor && page.x == anchor->x && page.y == anchor->y;
        };
        const auto extended = (!settings.fixedTime && anchor && moving && front.page && centered(*front.page)) ?
            walk.extend(cx, cy, 2 * vy - vx, 2 * vy + vx, pageSteps) :
            std::nullopt;
        const auto isExtended = [&](const Layout& page)
        {
            return extended && page.x == extended->x && page.y == extended->y;
        };
        const auto leaving = [&]
        {
            if (!front.page) return true;
            if (anchor && !centered(*front.page)) return true;
            if (!anchor && reserve == 4) return !front.page->contains(view, padX * 2 / 3, padY * 2 / 3);
            const auto& b = front.page->bounds;
            const int dx = view.x - b.x - padX, dy = view.y - b.y - padY;
            // We can keep the same centre for a short walk. Once close
            // to either edge, be ready to walk beyond the previous turn.
            // Let in-place work finish first, or repeated turns on slow
            // machines can prevent every lighting update from completing.
            if (anchor && next.page && (centered(*next.page) || isExtended(*next.page)))
            {
                if (extended && !isExtended(*next.page))
                {
                    const int warn = std::min(pageSteps - 2, std::max(3, reserve / 2));
                    if ((vx && (vx > 0 ? dx : -dx) >= padX - iso::stepX * warn)
                        || (vy && (vy > 0 ? dy : -dy) >= padY - iso::stepY * warn))
                        return true;
                }
                return !front.page->contains(view);
            }
            const int steps = extended ? std::min(pageSteps - 1, std::max(3, reserve - 2)) : (anchor ? 3 : reserve);
            return !front.page->contains(view) || (vx && (vx > 0 ? dx : -dx) >= padX - iso::stepX * steps)
                || (vy && (vy > 0 ? dy : -dy) >= padY - iso::stepY * steps);
        };
        if (next.page)
        {
            const bool needed = !front.contains(view);
            // A direction reversal can put a predicted page behind us
            // while both pages still overlap. Keep the better margin.
            const auto& to = next.page->bounds;
            const auto& from = front.page->bounds;
            const bool reversed = (to.x - from.x) * vx + 4 * (to.y - from.y) * vy < 0;
            const bool covered = next.contains(view);
            // A prediction may begin up to two strides beyond the current
            // view. Never present it early or wait for it after a turn.
            const auto approaching = [&](int delta, int velocity, int margin)
            {
                return std::abs(delta) <= margin || delta * velocity < 0 || (moving && !velocity);
            };
            const bool ahead
                = !needed && approaching(view.x - to.x - padX, vx, padX) && approaching(view.y - to.y - padY, vy, padY);
            const auto offset = [&](SDL_Rect b)
            {
                return std::max(std::abs(view.x - b.x - padX), 2 * std::abs(view.y - b.y - padY));
            };
            // Publishing too soon leaves no room to turn back. If the
            // traveller stops on this side, relight the current page.
            // A long prediction only leaves two strides of overlap. Keep
            // the current page through the last covered position so an
            // immediate turn can still use it without a synchronous bake.
            const bool hold = reserve == 10 && !needed && moving && !SDL_RectsEqual(&to, &from);
            // Hold a speculative extension until we actually leave the
            // shared page. A small extension that still covers the opposite
            // turn publishes at the last covered step so both ends stay covered.
            const bool edgeReach
                = isExtended(*next.page) && moving && !front.page->contains(view, iso::stepX, iso::stepY);
            const bool extending = !needed && !edgeReach && centered(*front.page) && !centered(*next.page);
            const bool early
                = extending || (!needed && !anchor && (hold || offset(to) > offset(from)) && !settings.fixedTime);
            // Ambient scene animation can replace the layout object while
            // covering the same area. It still cannot extend a pan.
            if ((!covered && !ahead) || (SDL_RectsEqual(&to, &from) && leaving())
                || (!needed && (anchor && !extending && !isExtended(*next.page) ? !centered(*next.page) : reversed))
                || (early && !moving && now - submitted >= 150))
                obsolete.store(true, std::memory_order_relaxed);
            const bool discard = obsolete.load(std::memory_order_relaxed);
            if (!pending.advance(needed, discard, render)) return true;
            if (!discard) nextBaked = true;
            if (!discard && (!covered || early)) return true;
            // On a moved page, only hold back for incremental GPU staging while
            // the current page still has comfortable margin to avoid delaying
            // the next prediction on long walks. Bound the wait so a stalled or
            // failed staging upload can never prevent publication.
            const bool canHoldStage
                = SDL_RectsEqual(&to, &from) || front.page->contains(view, 3 * iso::stepX, 3 * iso::stepY);
            if (!discard && !needed && canHoldStage && !settings.fixedTime && stageWaits < 12
                && presenter.canStagePage(next.revision) && !presenter.pageStaged(next.revision))
            {
                ++stageWaits;
                return true;
            }
            if (!discard)
            {
                if (next.page != front.page) setReserve(settings.fixedTime.has_value());
                publish();
                if (!settings.fixedTime && front.contains(view)) return true;
            }
            else
            {
                next.page.reset();
                next.coast.reset();
                nextBaked = false;
                stageWaits = 0;
            }
        }
        extend(view);
        const bool visible = front.contains(view);
        const bool preload = !visible || leaving();
        const auto sceneRevision = source.scene ? source.scene->revision() : 0;
        const bool animated = source.scene && front.page && front.sceneRevision != sceneRevision;
        // A fixed capture can advance its clock without moving the camera.
        // Relight the resident terrain synchronously at the requested time.
        const bool seek = settings.fixedTime && settings.fixedTime != front.settings.fixedTime;
        const uint64_t relightCadence = (overlayOpen && !moving) ? (RasterJob::threaded(backgroundJobs) ? 100 : 250) :
            liveCave                                             ? 96 :
                                                                   32;
        const bool wait = !seek && (settings.fixedTime || now < submitted + relightCadence || now <= finished);
        if (!preload && !animated && wait) return true;
        bool shifted = false;
        if (anchor && preload && visible && !centered(*front.page))
        {
            cx = anchor->x;
            cy = anchor->y;
        }
        else if (visible && extended && (preload || animated || !wait))
        {
            const auto& b = front.page->bounds;
            const int dx = view.x - b.x - padX, dy = view.y - b.y - padY;
            const int steps = std::min(pageSteps - 1, std::max(3, reserve - 2));
            if (preload || (vx && (vx > 0 ? dx : -dx) >= padX - iso::stepX * steps)
                || (vy && (vy > 0 ? dy : -dy) >= padY - iso::stepY * steps))
            {
                cx = extended->x;
                cy = extended->y;
                shifted = true;
            }
            else if (animated && !preload)
            {
                cx = front.page->x;
                cy = front.page->y;
            }
        }
        else if (visible && preload)
        {
            const int dx = anchor || reserve > 4 ? 2 * vy - vx : cx - front.page->x;
            const int dy = anchor || reserve > 4 ? 2 * vy + vx : cy - front.page->y;
            const int lead = reserve == 10 ? 10 : reserve == 8 ? 7 : reserve == 6 ? 4 : 1;
            // On long, straight runs schedule from the page centre so
            // starting early does not also shorten every subsequent step.
            if (reserve == 10 && (cx == front.page->x || cy == front.page->y))
            {
                cx = front.page->x;
                cy = front.page->y;
            }
            const int last = source.scene ? scene::last : world::side - 1;
            if (std::abs(dx) > std::abs(dy))
                cx = std::clamp(cx + (dx < 0 ? -lead : lead), 0, last);
            else if (dy)
                cy = std::clamp(cy + (dy < 0 ? -lead : lead), 0, last);
        }
        else if (animated && !preload)
        {
            cx = front.page->x;
            cy = front.page->y;
        }
        if (source.world && parkedWorld)
            next.page = std::move(parkedWorld);
        else
            next.page = preload || animated || shifted ? collect(source, cx, cy, view.w, view.h, background.light) :
                                                         front.page;
        if (!next.page) return false;
        // Do not give the unlit raster to a prediction while the path to
        // it still has a hole. A long prediction starts ten steps ahead,
        // so its first valid crop can be beyond the initial two-step margin.
        if (visible && preload && !SDL_RectsEqual(&front.lit, &front.page->bounds))
        {
            const auto& from = front.page->bounds;
            const auto& to = next.page->bounds;
            extend({ std::clamp(to.x + padX, from.x, from.x + 2 * padX),
                std::clamp(to.y + padY, from.y, from.y + 2 * padY), view.w, view.h });
        }
        next.sceneRevision = sceneRevision;
        if (animated && !preload && !next.page->usesLegacy && !front.page->usesLegacy
            && std::ranges::equal(front.page->draws, next.page->draws, sameTile))
        {
            // Only an off-page event advanced. Keep the published color,
            // depth and material grid and follow the normal lighting clock.
            front.sceneRevision = sceneRevision;
            if (wait)
            {
                next.page.reset();
                return true;
            }
            next.page = front.page;
        }
        if (source.world && preload && !settings.fixedTime
            && (plannedX < 0 || std::abs(plannedX - cx) + std::abs(plannedY - cy) >= 6))
        {
            // An extra twelve strides gives file reads and image decoding
            // a head start. This list never participates in depth sorting
            // of the visible page or changes its set of draw commands.
            plannedX = cx;
            plannedY = cy;
            lookahead.plan(source.art, source.sprites,
                worldPlacements(
                    *source.world, source.sprites, cx, cy, view.w, view.h, -1, true, marginX + 6, marginY + 12));
        }
        // A surface address is not a cache key. Both back buffers and
        // entire MapScroll instances can be recycled between presents.
        static std::atomic<uint64_t> revision{ };
        next.revision = ++revision;
        next.view = view;
        next.lit = next.page->bounds;
        if (!settings.fixedTime && !moving && !visible)
        {
            // Show the initial crop promptly; subsequent stationary passes
            // light the full padded page asynchronously so departure never
            // stalls on a synchronous margin extension.
            constexpr int steps = 2;
            const int x = steps * iso::stepX, y = steps * iso::stepY;
            const SDL_Rect close{ view.x - x, view.y - y, view.w + 2 * x, view.h + 2 * y };
            SDL_GetRectIntersection(&next.page->bounds, &close, &next.lit);
        }
        next.settings = settings;
        next.lights.strips.clear();
        // The software reference composites rain before a lightning flash.
        // GPU captures retain the same overlay passes as live playback.
        const bool overlays = settings.gpuLayers || !settings.fixedTime;
        next.deferredLights = overlays && settings.details;
        if (!overlays)
            next.rain.reset();
        else if (!next.rain)
            next.rain.emplace();
        // A discarded prediction must never advance the visible forecast.
        // Fixed captures always resolve from terrain and clock alone.
        nextWeather.reset();
        if (source.world && !settings.fixedTime && settings.weather == Weather::Auto) nextWeather = worldWeather;
        next.settings.fixedTime = settings.fixedTime.value_or(now);
        if (!settings.fixedTime && !settings.motionTime) next.settings.motionTime = motion;
        submitted = now;
        stage = Stage::Queue;
        row = 0;
        stageWaits = 0;
        underlayReady = false;
        nextBaked = false;
        obsolete.store(false, std::memory_order_relaxed);
        if ((visible && !seek) || (!front.page && defer))
        {
            pending.start(backgroundJobs, render);
            return true;
        }
        render(true);
        setReserve(settings.fixedTime.has_value());
        publish();
        return true;
    }

    SDL_Surface* worldPatch(const HdDraw& actor, SDL_Rect visible, SDL_Rect& clip, const EnvironmentOptions& settings,
        SDL_Surface*& landscape)
    {
        const auto& terrain = underlays[1 - back];
        // Open water uses up to 119 material samples of shoreline distance
        // with a |dx| + 2|dy| metric at two samples per logical pixel.
        // People and boats leave the shoreline unchanged. Reuse its
        // distances and keep six pixels for shadows and refracted taps.
        // A mod using another material needs the full distance guard.
        const SDL_Rect small{ visible.x - 6, visible.y - 6, visible.w + 12, visible.h + 12 };
        const auto* coast = front.coast.get();
        if (coast && !patch.light.canReuseCoast(*coast, actor, small)) coast = nullptr;
        if (!coast) landscape = nullptr;
        const int guardX = coast ? 6 : 64, guardY = coast ? 6 : 32;
        const SDL_Rect area{ visible.x - guardX, visible.y - guardY, visible.w + 2 * guardX, visible.h + 2 * guardY };
        clip = { guardX * scale, guardY * scale, visible.w * scale, visible.h * scale };
        // If no foreground stamp can reach the actor, the published
        // raster is the exact underlay. Otherwise replay in original
        // depth order, including translucent trees and their reflections.
        const auto& page = *front.page;
        const bool over = coast && terrain.contains(area) && !page.foreground(actor.depth, area);
        if (over)
        {
            allocate(patch.surface, area.w * scale, area.h * scale);
            const SDL_Rect src{ (area.x - terrain.bounds.x) * scale, (area.y - terrain.bounds.y) * scale,
                patch.surface->w, patch.surface->h };
            if (!SDL_BlitSurface(terrain.surface, &src, patch.surface, nullptr)) return nullptr;
            SpriteDraw draw;
            static_cast<HdDraw&>(draw) = actor;
            draw.x -= area.x;
            draw.y -= area.y;
            draw.clip = { 0, 0, area.w, area.h };
            draw.terrain = true;
            executeSprite(draw, patch.surface, float(scale), float(scale));
            patch.light.beginWorldPatch(terrain.light, area, settings, draw);
        }
        else
        {
            patch.build(*front.page, area, scale, settings, kind, &actor, clip);
            patch.batch.flush(float(scale), float(scale));
        }
        patch.light.finishMap(coast);
        return patch.surface;
    }

    SDL_Surface* scenePatch(const HdDraw& actor, SDL_Rect visible, SDL_Rect& clip)
    {
        const auto& terrain = underlays[1 - back];
        if (!terrain.contains(visible, 8)) return nullptr;
        const auto& b = terrain.bounds;
        const int x = visible.x - b.x, y = visible.y - b.y;
        clip = { 0, 0, visible.w * scale, visible.h * scale };
        allocate(patch.surface, clip.w, clip.h);
        const SDL_Rect src{ x * scale, y * scale, clip.w, clip.h };
        if (!SDL_BlitSurface(terrain.surface, &src, patch.surface, nullptr)) return nullptr;
        SpriteDraw draw;
        static_cast<HdDraw&>(draw) = actor;
        draw.x -= visible.x;
        draw.y -= visible.y;
        draw.clip = { 0, 0, visible.w, visible.h };
        draw.blocks = terrain.blocks.data();
        draw.blockX = x;
        draw.blockY = y;
        draw.blockWidth = terrain.surface->w;
        draw.blockHeight = terrain.surface->h;
        draw.blockScale = scale;
        if (!draw.alpha)
            draw.alpha = sceneActorAlpha(
                draw.x + x, draw.y + y, draw.depth, draw.blocks, draw.blockWidth, draw.blockHeight, scale);
        executeSprite(draw, patch.surface, float(scale), float(scale));
        patch.light.beginScenePatch(terrain.light, { x, y, visible.w, visible.h }, draw);
        return patch.surface;
    }

    // Submit the same crop and staging request with or without a traveller.
    // During a script a scene event can replace the player, or a camera pan
    // can leave the actor (including its shadow) completely out of frame.
    void submit(Presenter& presenter, SDL_Rect view, SDL_Surface* pixels = nullptr, SDL_Rect active = { },
        SDL_Rect dst = { }, uint64_t patchRevision = 0)
    {
        const auto& b = front.page->bounds;
        const SDL_Rect src{ (view.x - b.x) * scale, (view.y - b.y) * scale, view.w * scale, view.h * scale };
        const auto sky = kind == MapKind::World ? Environment::horizon(front.settings) : SDL_Color{ };
        RainLayer rain;
        if (front.rain)
            rain = { &*front.rain, pixels && active.w && active.h ? &actorRain : nullptr, view, kind == MapKind::World,
                *front.settings.pageForecast, layerTime };
        const auto cave
            = underlays[1 - back].light.caveLayer(front.settings, view, layerTime, pixels ? &patch.light : nullptr);
        liveCave = bool(cave.field);
        presenter.mapPage(front.pixels, src, pixels, active, dst, front.revision, sky, patchRevision, &rain,
            front.lights.strips.empty() ? nullptr : &front.lights, view, &cave);
        if (next.page && nextBaked && next.pixels && next.contains(view) && presenter.canStagePage(next.revision))
        {
            const auto& nb = next.page->bounds;
            const SDL_Rect nextSrc{ (view.x - nb.x) * scale, (view.y - nb.y) * scale, view.w * scale, view.h * scale };
            presenter.stageMapPage(next.pixels, nextSrc, next.revision);
        }
    }

    bool draw(Presenter& presenter, SDL_Rect view, const HdDraw& actor)
    {
        if (!actor.hd.image)
        {
            patchCache.valid = false;
            submit(presenter, view);
            return true;
        }
        // front.settings (weather, lighting clock, lightning) is frozen for
        // front.revision. Reuse the shaded patch when stationary or between
        // camera steps so idle UI and high-refresh frames skip re-shading.
        if (front.revision != 0 && patchCache.valid && patch.surface && patchCache.pageRevision == front.revision
            && SDL_RectsEqual(&patchCache.view, &view) && patchCache.actorImage == actor.hd.image.get()
            && SDL_RectsEqual(&patchCache.actorSource, &actor.hd.source) && patchCache.actorX == actor.x
            && patchCache.actorY == actor.y && patchCache.actorAlpha == actor.alpha
            && patchCache.actorDepth == actor.depth)
        {
            submit(presenter, view, patch.surface, patchCache.active, patchCache.dst, patchCache.revision);
            return true;
        }
        // Use the page's exact weather, lighting clock and particle origin.
        // Include the shadow on the sun's far side, the mirror below the
        // feet, and a little space for the blur and refracted taps.
        const auto& h = actor.hd;
        const int w = h.source.w / h.scale, height = h.source.h / h.scale;
        const int shadow = Environment::shadowReach(front.settings, height, kind);
        const auto& terrain = underlays[1 - back];
        const SDL_Rect reflectArea{ actor.x - h.x - 8, actor.y - h.y + height / 2, w + 16, height + height / 2 + 8 };
        const bool reflect = front.settings.reflections
            && (!terrain.contains(reflectArea) || terrain.light.hasReflections(reflectArea));
        const int reachY = reflect ? 2 * height : height + (3 * height + 7) / 8;
        const SDL_Rect dirty{ actor.x - h.x + std::min(0, shadow) - 8, actor.y - h.y - 8, w + std::abs(shadow) + 16,
            reachY + 16 };
        SDL_Rect visible, clip;
        if (!SDL_GetRectIntersection(&dirty, &view, &visible))
        {
            patchCache.valid = false;
            submit(presenter, view);
            return true;
        }
        const auto& settings = front.settings;
        RasterTimer timer{ presenter.stats.rasterNs };
        auto* landscape = front.pixels.get();
        auto* pixels = kind == MapKind::World ? worldPatch(actor, visible, clip, settings, landscape) :
                                                scenePatch(actor, visible, clip);
        if (!pixels)
        {
            patchCache.valid = false;
            return false;
        }
        const auto& b = front.page->bounds;
        auto& light = patch.light;
        SDL_SetSurfaceClipRect(pixels, &clip);
        const SDL_Rect active = light.shadePatch(pixels, scale, front.view, b, settings, landscape, actor,
            front.lightning, front.rain ? &actorRain : nullptr, front.deferredLights);
        SDL_SetSurfaceClipRect(pixels, nullptr);
        const SDL_Rect dst{ (visible.x - view.x) * scale + (active.x - clip.x),
            (visible.y - view.y) * scale + (active.y - clip.y), active.w, active.h };
        static std::atomic<uint64_t> nextPatchRev{ 0 };
        patchCache.pageRevision = front.revision;
        patchCache.revision = ++nextPatchRev;
        patchCache.view = view;
        patchCache.active = active;
        patchCache.dst = dst;
        patchCache.actorImage = actor.hd.image.get();
        patchCache.actorSource = actor.hd.source;
        patchCache.actorX = actor.x;
        patchCache.actorY = actor.y;
        patchCache.actorAlpha = actor.alpha;
        patchCache.actorDepth = actor.depth;
        patchCache.valid = front.revision != 0;
        submit(presenter, view, pixels, active, dst, patchCache.revision);
        return true;
    }

    bool render(const Source& source, const Environment& environment, const EnvironmentOptions& settings,
        Presenter& presenter, int cx, int cy, int actor, int depth, int elevation, TPosition shift, int width,
        int height, int density, bool backgroundJobs, std::optional<TPosition> scriptedActor = { }, bool defer = false)
    {
        if (!environment.active() || width < 512 || height < 288) return false;
        HdDraw player;
        if (!(scriptedActor && actor == -1))
        {
            if (size_t(actor) >= source.sprites.size()) return false;
            player.sprite = &source.sprites[actor];
            player.hd = source.art.sample(*player.sprite, cx, cy, source.world != nullptr);
            if (!player.hd.image) return false;
        }
        if (source.world
            && (player.hd.source.w / player.hd.scale > 80 || player.hd.source.h / player.hd.scale > 60
                || player.hd.x < -16 || player.hd.x > 80 || player.hd.y < -16 || player.hd.y > 80))
            return false;
        player.x = iso::x(cx, cy) - shift.x;
        player.y = iso::y(cx, cy) - shift.y;
        player.depth = depth;
        const SDL_Rect view{ player.x - width / 2, player.y - height / 2, width, height };
        if (scriptedActor)
        {
            const int dx = scriptedActor->x - cx, dy = scriptedActor->y - cy;
            player.x += iso::x(dx, dy);
            player.y += iso::y(dx, dy);
            player.alpha = 100;    // Scripted actors stay behind occluding scenery.
        }
        player.y -= elevation;
        select(source, environment, density, view);
        const auto start = SDL_GetTicksNS();
        if (!prepare(source, settings, presenter, view, cx, cy, backgroundJobs, defer)) return false;
        presenter.stats.rasterNs += bakedNs.exchange(0, std::memory_order_relaxed);
        if (!front.page) return true;
        layerTime = settings.motionTime.value_or(settings.fixedTime.value_or(motion));
        const auto beforeActor = SDL_GetTicksNS();
        if (!draw(presenter, view, player)) return false;
        foreground = (foreground * 3 + std::min<uint64_t>(SDL_GetTicksNS() - beforeActor, 16'000'000)) / 4;
        if (source.world) lookahead.advance(source.art, backgroundJobs, SDL_GetTicksNS() - start < 4'000'000);
        return true;
    }

    bool renderBattle(const Source& source, const Environment& environment, const EnvironmentOptions& settings,
        Presenter& presenter, int cx, int cy, int width, int height, int density, bool backgroundJobs)
    {
        if (!environment.active() || width < 512 || height < 288) return false;
        const int px = iso::x(cx, cy), py = iso::y(cx, cy);
        const SDL_Rect view{ px - width / 2, py - height / 2, width, height };
        select(source, environment, density, view);
        if (!prepare(source, settings, presenter, view, cx, cy, backgroundJobs)) return false;
        presenter.stats.rasterNs += bakedNs.exchange(0, std::memory_order_relaxed);
        layerTime = settings.motionTime.value_or(settings.fixedTime.value_or(motion));
        auto& terrain = underlays[1 - back];
        terrain.light.beginView(view.x - terrain.bounds.x, view.y - terrain.bounds.y);
        battleView = view;
        submit(presenter, view);
        presenter.setBattleContacts(&terrain.light, front.settings);
        return true;
    }
};

MapScroll::MapScroll(bool backgroundJobs) : backgroundJobs(backgroundJobs) { }

MapScroll::~MapScroll() = default;

void MapScroll::reset() { impl.reset(); }

// Stay at the lower density until invalidation. Probing 4x every few frames
// would throw away the page cache and cause another visible stall.
bool MapScroll::reduceTerrainDensity() const { return impl && impl->stalledPages >= Impl::stallLimit; }

void MapScroll::setOverlayOpen(bool open)
{
    if (!impl) impl = std::make_unique<Impl>();
    impl->overlayOpen = open;
}

Forecast MapScroll::forecast() const
{
    if (impl && impl->front.page) return impl->front.settings.pageForecast.value_or(impl->front.settings.weather);
    return Weather::Auto;
}

bool MapScroll::active() const
{
    if (!impl || !impl->front.page) return false;
    if (impl->next.page) return true;
    if ((impl->front.rain || impl->liveCave) && !impl->overlayOpen) return true;
    const auto now = SDL_GetTicks();
    return impl->lastMove && now >= impl->lastMove && now - impl->lastMove < 100;
}

MapScroll::WorldDraw MapScroll::drawWorld(const GameContent& content, const SpriteGroup& sprites, HdPack& art,
    const Environment& environment, const EnvironmentOptions& settings, Presenter& presenter, int cx, int cy, int actor,
    TPosition shift, int width, int height, int scale, bool defer)
{
    if (!world::valid(cx, cy)) return WorldDraw::Fallback;
    if (!impl) impl = std::make_unique<Impl>();
    if (!impl->render({ art, sprites, &content }, environment, settings, presenter, cx, cy, actor, actorDepth(cx, cy),
            0, shift, width, height, scale, backgroundJobs, { }, defer))
        return WorldDraw::Fallback;
    return impl->front.page ? WorldDraw::Ready : WorldDraw::Pending;
}

bool MapScroll::drawScene(TerrainCache& terrain, const SpriteGroup& sprites, HdPack& art,
    const Environment& environment, const EnvironmentOptions& settings, Presenter& presenter, TPosition origin,
    const DosPalette& palette, int cx, int cy, int actor, int depth, int elevation, TPosition shift, int width,
    int height, int scale, std::optional<TPosition> scriptedActor)
{
    if (!scene::valid(cx, cy) || actor == scene::ceilingMarker) return false;
    if (!impl) impl = std::make_unique<Impl>();
    return impl->render({ art, sprites, nullptr, &terrain, origin, &palette }, environment, settings, presenter, cx, cy,
        actor, depth, elevation, shift, width, height, scale, backgroundJobs, scriptedActor);
}

bool MapScroll::drawBattle(TerrainCache& terrain, const SpriteGroup& sprites, HdPack& art,
    const Environment& environment, const EnvironmentOptions& settings, Presenter& presenter, TPosition origin,
    const DosPalette& palette, int cx, int cy, int width, int height, int scale)
{
    if (!scene::valid(cx, cy)) return false;
    if (!impl) impl = std::make_unique<Impl>();
    return impl->renderBattle({ art, sprites, nullptr, &terrain, origin, &palette, true }, environment, settings,
        presenter, cx, cy, width, height, scale, backgroundJobs);
}

MapScroll::BattleDepth MapScroll::battleDepth() const
{
    if (!impl || impl->kind != MapKind::Battle || !impl->front.page) return { };
    const auto& terrain = impl->underlays[1 - impl->back];
    if (terrain.blocks.empty()) return { };
    return { terrain.blocks.data(), terrain.coarseBlocks.empty() ? nullptr : terrain.coarseBlocks.data(),
        terrain.bounds.w * impl->scale, terrain.bounds.h * impl->scale, terrain.coarseW, terrain.coarseH, impl->scale,
        { impl->battleView.x - terrain.bounds.x, impl->battleView.y - terrain.bounds.y } };
}

std::pair<const int16_t*, int> MapScroll::previewDepth(int width, int height) const
{
    // Preview cameras finish synchronously. A moving page can have a
    // worker writing the next terrain into the same raster.
    if (!impl || !impl->front.page || impl->next.page || impl->background.prepared != impl->front.page)
        throw std::logic_error("Map preview depth unavailable");
    const auto& page = impl->background;
    const int stride = page.surface->w;
    if (page.blocks.empty() || width > stride || height > page.surface->h)
        throw std::logic_error("Invalid map preview depth size");
    const int x = (stride - width) / 2, y = (page.surface->h - height) / 2;
    return { page.blocks.data() + y * stride + x, stride };
}

void MapScroll::addBattleEffect(int x, int y, const EffectAccent& accent)
{
    if (!impl || impl->kind != MapKind::Battle || !impl->front.page) return;
    impl->underlays[1 - impl->back].light.battleEffect(x, y, accent);
}

void MapScroll::addBattleFighter(SpriteDraw& draw, std::span<const std::array<float, 2>> feet)
{
    if (!impl || impl->kind != MapKind::Battle || !impl->front.page) return;
    impl->underlays[1 - impl->back].light.fighter(draw, feet);
}

int sceneActorAlpha(int x, int foot, int depth, const int16_t* blocks, int w, int h, int scale)
{
    // A sill can cover the feet. Reveal just the obstructed pixels of
    // the traveller when the torso would also vanish behind a wall.
    const int px = x * scale, py = (foot - 27) * scale;
    return unsigned(px) < unsigned(w) && unsigned(py) < unsigned(h) && blocks[py * w + px] > depth ? 42 : 100;
}
}    // namespace kysppc
