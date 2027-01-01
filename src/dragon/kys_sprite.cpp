#include "kys_sprite.h"
#include "kys_pixels.h"
#include "kys_bands.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>
#include <tuple>

namespace kysppc
{
bool updateSpritePalette(PaletteHandle& palette, const DosPalette& colors)
{
    std::array<SDL_Color, paletteColorCount> rgba;
    std::ranges::transform(colors, rgba.begin(),
        [](DosColor color) -> SDL_Color
        {
            return { uint8_t(color.r * DosColor::scale), uint8_t(color.g * DosColor::scale),
                uint8_t(color.b * DosColor::scale), 255 };
        });
    if (!palette || palette->ncolors != paletteColorCount)
    {
        palette = SDL_CreatePalette(paletteColorCount);
        if (!palette) throw std::runtime_error(SDL_GetError());
    }
    else if (std::memcmp(rgba.data(), palette->colors, sizeof(rgba)) == 0)
        return false;
    if (!SDL_SetPaletteColors(palette, rgba.data(), 0, paletteColorCount)) throw std::runtime_error(SDL_GetError());
    return true;
}

SpriteGroup decodeSprites(std::span<const int> offsets, std::span<const uint8_t> bytes, SDL_Palette* palette,
    SDL_Surface* (*loadRaster)(const char*, int))
{
    static std::atomic<uint64_t> nextSpriteId{ 0 };
    SpriteGroup result(offsets.size());
    size_t begin = 0;
    for (size_t number = 0; number < offsets.size(); ++number)
    {
        const int endWord = offsets[number];
        if (endWord < 0 || static_cast<size_t>(endWord) < begin || static_cast<size_t>(endWord) > bytes.size())
        {
            throw std::runtime_error("Invalid sprite group offset");
        }
        const size_t end = endWord;
        auto& sprite = result[number];
        if (end == begin) { continue; }
        // PNG records stay PNG images. Only RLE records use the indexed palette.
        if (end - begin >= 8 && std::memcmp(bytes.data() + begin, "\x89PNG\r\n\x1a\n", 8) == 0)
        {
            if (!loadRaster) { throw std::runtime_error("PNG sprite needs an image decoder"); }
            SurfaceHandle source;
            source = loadRaster(reinterpret_cast<const char*>(bytes.data() + begin), int(end - begin));
            if (!source) { throw std::runtime_error(SDL_GetError()); }
            sprite.surface = SDL_ConvertSurface(source, SDL_PIXELFORMAT_ARGB8888);
            if (!sprite.surface) { throw std::runtime_error(SDL_GetError()); }
            sprite.id = ++nextSpriteId;
            sprite.coverage.resize(size_t(sprite.surface->w) * sprite.surface->h);
            for (int y = 0; y < sprite.surface->h; ++y)
            {
                const auto* row = argbRow(sprite.surface, y);
                for (int x = 0; x < sprite.surface->w; ++x)
                {
                    sprite.coverage[y * sprite.surface->w + x] = (row[x] >> 24) != 0;
                }
            }
            begin = end;
            continue;
        }
        if (end - begin < 8) { throw std::runtime_error("Truncated sprite header"); }
        int16_t header[4];
        std::memcpy(header, bytes.data() + begin, sizeof(header));
        const int width = header[0], height = header[1];
        sprite.anchorX = header[2];
        sprite.anchorY = header[3];
        size_t cursor = begin + 8;
        begin = end;
        if (width <= 0 || height <= 0) { continue; }
        sprite.surface = SDL_CreateSurface(width, height, SDL_PIXELFORMAT_INDEX8);
        if (!sprite.surface || !SDL_SetSurfacePalette(sprite.surface, palette))
        {
            throw std::runtime_error(SDL_GetError());
        }
        sprite.id = ++nextSpriteId;
        SDL_FillSurfaceRect(sprite.surface, nullptr, 0);
        sprite.coverage.resize(static_cast<size_t>(width) * height);
        for (int y = 0; y < height; ++y)
        {
            if (cursor >= end) { throw std::runtime_error("Truncated sprite row"); }
            const size_t next = cursor + 1 + bytes[cursor];
            ++cursor;
            if (next > end) { throw std::runtime_error("Truncated sprite runs"); }
            int x = 0;
            while (cursor < next)
            {
                x += bytes[cursor++];
                // Some RLE rows finish with a transparent skip.
                if (cursor == next) { break; }
                const int count = bytes[cursor++];
                if (cursor + count > next || x + count > width) { throw std::runtime_error("Invalid sprite run"); }
                if (count == 0)
                {
                    cursor = next;
                    break;
                }
                auto* row = static_cast<uint8_t*>(sprite.surface->pixels) + y * sprite.surface->pitch;
                std::memcpy(row + x, bytes.data() + cursor, count);
                std::fill_n(sprite.coverage.begin() + y * width + x, count, 1);
                cursor += count;
                x += count;
            }
        }
    }
    return result;
}

struct FilteredTile
{
    std::weak_ptr<SDL_Surface> source, mask;
    int width{ }, height{ };
    std::vector<uint32_t> pixels, coverage;
    uint64_t access{ };
};

namespace
{
// Interpolate premultiplied colors so the RGB values of transparent texels
// cannot draw dark outlines around a fighter. At 4x -> 2x the four taps
// are an exact area average. A 1:1 sample bypasses this function entirely.
uint32_t filtered(const uint32_t* a, const uint32_t* b, int x, int right, int fx, int fy)
{
    const uint32_t colors[] = { a[x], a[right], b[x], b[right] };
    if (!((colors[0] | colors[1] | colors[2] | colors[3]) >> 24)) return 0;
    const int weights[] = { (256 - fx) * (256 - fy), fx * (256 - fy), (256 - fx) * fy, fx * fy };
    if ((colors[0] & colors[1] & colors[2] & colors[3]) >= 0xff000000u)
    {
        // On an opaque footprint the alpha cancels out. Keep 32 bits per
        // lane so rounding and accumulation are exact even at weight 65536.
        uint64_t rb = 0x800000008000ull;
        unsigned green = 32768;
        for (int i = 0; i < 4; ++i)
        {
            const uint64_t pair = (uint64_t(colors[i] & 0xff0000u) << 16) | (colors[i] & 255);
            rb += pair * weights[i];
            green += (colors[i] >> 8 & 255) * weights[i];
        }
        return 0xff000000u | uint32_t(rb >> 32 & 0xff0000u) | (green >> 16) << 8 | uint32_t(rb >> 16 & 255);
    }
    unsigned alpha = 0, r = 0, g = 0, blue = 0;
    for (int i = 0; i < 4; ++i)
    {
        const unsigned weight = (colors[i] >> 24) * weights[i];
        alpha += weight;
        r += (colors[i] >> 16 & 255) * weight;
        g += (colors[i] >> 8 & 255) * weight;
        blue += (colors[i] & 255) * weight;
    }
    if (!alpha) return 0;
    return ((alpha + 32768) >> 16) << 24 | ((r + alpha / 2) / alpha) << 16 | ((g + alpha / 2) / alpha) << 8
        | ((blue + alpha / 2) / alpha);
}

SDL_Rect hdBounds(const HdDraw& d, SDL_Rect clip, float sx, float sy)
{
    const auto& h = d.hd;
    const int left = d.x - h.x, top = d.y - h.y;
    const int right = left + h.source.w / h.scale, bottom = top + h.source.h / h.scale;
    const int x0 = std::max(clip.x, int(std::round(std::max(d.clip.x, left) * sx)));
    const int x1 = std::min(clip.x + clip.w, int(std::round(std::min(d.clip.x + d.clip.w, right) * sx)));
    const int y0 = std::max(clip.y, int(std::round(std::max(d.clip.y, top) * sy)));
    const int y1 = std::min(clip.y + clip.h, int(std::round(std::min(d.clip.y + d.clip.h, bottom) * sy)));
    return { x0, y0, x1 - x0, y1 - y0 };
}

void executeHd(
    const HdDraw& d, SDL_Surface* target, float sx, float sy, SDL_Rect bounds, const FilteredTile* raster = nullptr)
{
    if (bounds.w <= 0 || bounds.h <= 0) return;
    const auto& h = d.hd;
    const int left = d.x - h.x, top = d.y - h.y;
    const int x0 = bounds.x, x1 = x0 + bounds.w, y0 = bounds.y, y1 = y0 + bounds.h;
    const float dx = h.scale / sx, dy = h.scale / sy;
    const float bx = d.blockScale / sx, by = d.blockScale / sy;
    const bool filter = dx != 1.f || dy != 1.f;
    // A camera move usually redraws thousands of aligned tiles. A source
    // texel is already one output pixel here, including on a 2x mip page.
    // Avoid the fractional sampling math without changing alpha or sorting.
    if (raster || (!filter && !d.totalPixels && (d.terrain || (!d.blocks && !d.alpha && !d.shadow && !d.mixAlpha))))
    {
        const int ox = raster ? int(std::round(left * sx)) : left * h.scale;
        const int oy = raster ? int(std::round(top * sy)) : top * h.scale;
        for (int y = y0; y < y1; ++y)
        {
            const int v = y - oy;
            const auto* src = raster ? raster->pixels.data() + v * raster->width :
                                       argbRow(h.image.get(), h.source.y + v) + h.source.x;
            const auto* mask = !h.occlusion ? nullptr :
                raster                      ? raster->coverage.data() + v * raster->width :
                                              argbRow(h.occlusion.get(), v);
            auto* dst = d.depthOnly ? nullptr : argbRow(target, y);
            for (int x = x0; x < x1; ++x)
            {
                const int u = x - ox;
                const uint32_t color = src[u];
                const int opacity = color >> 24;
                if (!opacity) continue;
                if (d.blocks && x < d.blockWidth && y < d.blockHeight && (mask ? int(mask[u] & 255) : opacity) >= 128)
                    const_cast<int16_t*>(d.blocks)[y * d.blockWidth + x] = int16_t(d.depth);
                if (!d.depthOnly) dst[x] = opacity == 255 ? color : argbOver(color, dst[x], opacity);
            }
        }
        return;
    }
    int total = 0;
    for (int y = y0; y < y1; ++y)
    {
        const float vExact = std::clamp((y + .5f) * dy - top * h.scale - .5f, 0.f, float(h.source.h - 1));
        const int v = int(vExact), fy = int((vExact - v) * 256 + .5f);
        const auto* src = argbRow(h.image.get(), h.source.y + v) + h.source.x;
        const auto* next = v + 1 < h.source.h ? argbRow(h.image.get(), h.source.y + v + 1) + h.source.x : src;
        const auto* mask
            = h.occlusion ? argbRow(h.occlusion.get(), std::min(v + int(fy >= 128), h.source.h - 1)) : nullptr;
        auto* dst = d.depthOnly ? nullptr : argbRow(target, y);
        const int blockY = d.terrain ? y : int((y + .5f) * by) + d.blockY * d.blockScale;
        for (int x = x0; x < x1; ++x)
        {
            const float uExact = std::clamp((x + .5f) * dx - left * h.scale - .5f, 0.f, float(h.source.w - 1));
            const int u = int(uExact);
            auto color = filter ?
                filtered(src, next, u, std::min(u + 1, h.source.w - 1), int((uExact - u) * 256 + .5f), fy) :
                src[u];
            int opacity = color >> 24;
            if (!opacity) continue;
            const int blockX = d.terrain ? x : int((x + .5f) * bx) + d.blockX * d.blockScale;
            const auto* block
                = d.blocks && blockX >= 0 && blockX < d.blockWidth && blockY >= 0 && blockY < d.blockHeight ?
                d.blocks + blockY * d.blockWidth + blockX :
                nullptr;
            if (d.terrain)
            {
                const int mu = std::min(int(uExact + .5f), h.source.w - 1);
                if (block && (mask ? int(mask[mu] & 255) : opacity) >= 128)
                    *const_cast<int16_t*>(block) = int16_t(d.depth);
                if (d.depthOnly) continue;
            }
            else
            {
                const int depth = block ? *block : 0;
                if (d.alpha >= 100 && depth > d.depth) continue;
                const int fade = d.fade(!d.blocks || depth >= d.depth);
                if (fade > 0 && fade <= 100) opacity = opacity * (100 - fade) / 100;
                if (d.shadow || d.mixAlpha)
                {
                    uint32_t tint = 0;
                    for (int shift : { 0, 8, 16 })
                    {
                        int channel = int(color >> shift & 255) * (4 + d.shadow) / 4;
                        channel = (d.mixAlpha * int(d.mixColor >> shift & 255) + (100 - d.mixAlpha) * channel) / 100;
                        tint |= uint32_t(std::clamp(channel, 0, 255)) << shift;
                    }
                    color = tint;
                }
            }
            dst[x] = argbOver(color, dst[x], opacity);
            if (d.totalPixels > 0 && ++total >= int(std::ceil(d.totalPixels * sx * sy))) return;
        }
    }
}
}

// At common output densities the four-tap footprint repeats after one or
// five logical pixels. Cache only those phases. Keep material sampling on the
// original pages, and sample the separate occlusion mask with nearest taps.
struct TileBatch::Cache
{
    using Key = std::tuple<SDL_Surface*, SDL_Surface*, int, int, int, int, int, int>;
    std::map<Key, FilteredTile> entries;

    struct Job
    {
        const HdDraw* draw;
        FilteredTile* tile;
    };

    std::vector<Job> misses;
    size_t resident{ };
    uint64_t frame{ };
    float density{ };
    static constexpr size_t budget = 32 * 1024 * 1024;

    static void sample(const HdDraw& d, FilteredTile& out, float scale)
    {
        const auto& h = d.hd;
        const float ratio = h.scale / scale;
        const int left = d.x - h.x, top = d.y - h.y;
        const int ox = int(std::round(left * scale)), oy = int(std::round(top * scale));
        for (int y = 0; y < out.height; ++y)
        {
            const float sy = std::clamp((oy + y + .5f) * ratio - top * h.scale - .5f, 0.f, float(h.source.h - 1));
            const int v = int(sy), fy = int((sy - v) * 256 + .5f);
            const auto* a = argbRow(h.image.get(), h.source.y + v) + h.source.x;
            const auto* b = v + 1 < h.source.h ? argbRow(h.image.get(), h.source.y + v + 1) + h.source.x : a;
            const auto* mask
                = h.occlusion ? argbRow(h.occlusion.get(), std::min(v + int(fy >= 128), h.source.h - 1)) : nullptr;
            for (int x = 0; x < out.width; ++x)
            {
                const float sx = std::clamp((ox + x + .5f) * ratio - left * h.scale - .5f, 0.f, float(h.source.w - 1));
                const int u = int(sx), i = y * out.width + x;
                out.pixels[i] = filtered(a, b, u, std::min(u + 1, h.source.w - 1), int((sx - u) * 256 + .5f), fy);
                if (mask) out.coverage[i] = mask[std::min(int(sx + .5f), h.source.w - 1)];
            }
        }
    }

    void prepare(std::vector<Tile>& tiles, float scale)
    {
        if (density != scale)
        {
            entries.clear();
            resident = 0;
            density = scale;
        }
        ++frame;
        if (resident > budget * 3 / 4)
            std::erase_if(entries,
                [&](const auto& entry)
                {
                    const auto& r = entry.second;
                    if (r.access + 1 >= frame && !r.source.expired()) return false;
                    resident -= 4 * (r.pixels.size() + r.coverage.size());
                    return true;
                });
        for (auto& t : tiles)
        {
            const auto& d = t.draw;
            const auto& h = d.hd;
            if (h.scale != (scale == 1.6f ? 2 : 4) || (!d.terrain && (d.blocks || d.alpha || d.shadow || d.mixAlpha)))
                continue;
            const int left = d.x - h.x, top = d.y - h.y, period = (scale == 3.f || scale == 6.f) ? 1 : 5;
            const auto& s = h.source;
            const int right = left + s.w / h.scale, bottom = top + s.h / h.scale;
            // Stay below the precision limit of the 8-bit tap weights.
            if (s.w > 1024 || s.h > 1024 || right * scale > 4096 || bottom * scale > 4096) continue;
            const Key key{ h.image.get(), h.occlusion.get(), s.x, s.y, s.w, s.h, (left % period + period) % period,
                (top % period + period) % period };
            auto it = entries.find(key);
            if (it != entries.end() && (it->second.source.expired() || (h.occlusion && it->second.mask.expired())))
            {
                resident -= 4 * (it->second.pixels.size() + it->second.coverage.size());
                entries.erase(it);
                it = entries.end();
            }
            if (it == entries.end())
            {
                const int w = int(std::round(right * scale)) - int(std::round(left * scale));
                const int hgt = int(std::round(bottom * scale)) - int(std::round(top * scale));
                const size_t bytes = size_t(w) * hgt * (h.occlusion ? 8 : 4);
                if (resident + bytes > budget) continue;
                it = entries.try_emplace(key).first;
                auto& r = it->second;
                r.source = h.image;
                r.mask = h.occlusion;
                r.width = w;
                r.height = hgt;
                r.pixels.resize(w * hgt);
                if (h.occlusion) r.coverage.resize(w * hgt);
                resident += bytes;
                misses.push_back({ &d, &r });
            }
            it->second.access = frame;
            t.filtered = &it->second;
        }
        rasterBands(int(misses.size()), 1,
            [&](int first, int end)
            {
                for (int i = first; i < end; ++i) sample(*misses[i].draw, *misses[i].tile, scale);
            });
        misses.clear();
    }
};

TileBatch::TileBatch() = default;
TileBatch::~TileBatch() = default;

void TileBatch::add(const HdDraw& d, SDL_Surface* target, SDL_Rect clip, float sx, float sy)
{
    const auto bounds = hdBounds(d, clip, sx, sy);
    if (bounds.w > 0 && bounds.h > 0) tiles.push_back({ d, target, bounds });
}

void TileBatch::flush(float sx, float sy)
{
    if (tiles.empty()) return;
    // Small runs (actors, UI) stay serial. Never split a pixel-count reveal.
    if (tiles.size() < 24)
    {
        for (const auto& t : tiles) executeHd(t.draw, t.target, sx, sy, t.bounds);
        tiles.clear();
        return;
    }
    flushRows(sx, sy, 0, tiles.front().target->h);
}

void TileBatch::flushRows(float sx, float sy, int first, int end)
{
    if (tiles.empty()) return;
    // UHD uses 24/5 for Wide and an integer 6 for Standard.
    if (!first && sx == sy && (sx == 3.f || sx == 6.f || sx == 2.4f || sx == 3.2f || sx == 1.6f || sx == 4.8f))
    {
        if (!cache) cache = std::make_unique<Cache>();
        cache->prepare(tiles, sx);
    }
    rasterBands(end - first, 24,
        [&](int top, int bottom)
        {
            top += first;
            bottom += first;
            for (const auto& t : tiles)
            {
                auto r = t.bounds;
                if (r.y >= bottom || r.y + r.h <= top) continue;
                const int limit = std::min(bottom, r.y + r.h);
                r.y = std::max(top, r.y);
                r.h = limit - r.y;
                executeHd(t.draw, t.target, sx, sy, r, t.filtered);
            }
        });
    if (end >= tiles.front().target->h) tiles.clear();
}

std::shared_ptr<SDL_Surface> halfSizeArgb(SDL_Surface* image)
{
    if (!image || image->w % 2 || image->h % 2 || image->format != SDL_PIXELFORMAT_ARGB8888) return { };
    std::shared_ptr<SDL_Surface> out(
        SDL_CreateSurface(image->w / 2, image->h / 2, SDL_PIXELFORMAT_ARGB8888), SDL_DestroySurface);
    if (!out) return { };
    for (int y = 0; y < out->h; ++y)
    {
        const auto* a = argbRow(image, 2 * y);
        const auto* b = argbRow(image, 2 * y + 1);
        auto* dst = argbRow(out.get(), y);
        for (int x = 0; x < out->w; ++x) dst[x] = filtered(a, b, x * 2, x * 2 + 1, 128, 128);
    }
    return out;
}

// Optional light and ballistic sparks. Evaluate the requested frame directly
// so a single-frame capture and a continuous replay give the same pixels.
template <class Spot> static void effectSpots(const SpriteDraw& d, bool sparks, Spot spot)
{
    const auto& a = *d.accent;
    if (a.radius < 1 || a.radius > 96 || a.strength < 1 || a.strength > 255 || a.motes < 0 || a.motes > 32 || a.age < 0
        || a.age >= a.duration || a.duration > 512 || a.x < -512 || a.x > 512 || a.y < -512 || a.y > 512
        || a.color > 0xffffffu || !d.blocks)
        return;
    const float cx = float(d.x + a.x), cy = float(d.y + a.y);
    if (!sparks)
    {
        spot(cx, cy, float(a.radius), float(a.strength), a.color);
        return;
    }
    const float life = (a.age + .5f) / a.duration;
    const auto pale = 0x7f7f7fu + ((a.color & 0xfefefeu) >> 1);
    // Phyllotactic spacing gives reproducible spread without RNG state.
    for (int i = 0; i < a.motes; ++i)
    {
        const float phase = (a.seed % 251) * .613f + i * 2.39996f;
        const float velocity = (.58f + .17f * (i % 5)) * a.radius;
        const float dx = std::cos(phase) * velocity, dy = (std::sin(phase) * .74f - .43f) * velocity;
        const float x = cx + dx * life, y = cy + dy * life + life * life * velocity * .51f;
        const float brightness = std::min(242.f, a.strength * 3.f) * (1 - life * life);
        const float size = .85f + .24f * (i % 4);
        spot(x, y, size * 2.85f, brightness * .31f, a.color);
        spot(x - dx * .042f, y - dy * .042f, size, brightness * .64f, a.color);
        spot(x, y, size, brightness, pale);
    }
}

void paintAccent(const SpriteDraw& d, SDL_Surface* target, SDL_Rect clip, float sx, float sy, bool sparks)
{
    const int x0 = std::max(clip.x, int(std::round(d.clip.x * sx)));
    const int y0 = std::max(clip.y, int(std::round(d.clip.y * sy)));
    const int x1 = std::min(clip.x + clip.w, int(std::round((d.clip.x + d.clip.w) * sx)));
    const int y1 = std::min(clip.y + clip.h, int(std::round((d.clip.y + d.clip.h) * sy)));
    const float bx = d.blockScale / sx, by = d.blockScale / sy;
    effectSpots(d, sparks,
        [&](float cx, float cy, float radius, float power, uint32_t color)
        {
            const int l = std::max(x0, int(std::floor((cx - radius) * sx)));
            const int r = std::min(x1, int(std::ceil((cx + radius) * sx)));
            const int t = std::max(y0, int(std::floor((cy - radius) * sy)));
            const int b = std::min(y1, int(std::ceil((cy + radius) * sy)));
            const float inv = 1.f / (radius * radius);
            for (int y = t; y < b; ++y)
            {
                int v = int((y + .5f) * by) + d.blockY * d.blockScale;
                if (unsigned(v) >= unsigned(d.blockHeight)) continue;
                auto* row = argbRow(target, y);
                float dv = (y + .5f) / sy - cy;
                for (int x = l; x < r; ++x)
                {
                    const float du = (x + .5f) / sx - cx;
                    const float falloff = 1.f - (du * du + dv * dv) * inv;
                    if (falloff <= 0) continue;
                    int u = int((x + .5f) * bx) + d.blockX * d.blockScale;
                    if (unsigned(u) >= unsigned(d.blockWidth) || d.blocks[v * d.blockWidth + u] > d.depth) continue;
                    const int strength = int(power * falloff * falloff * falloff);
                    auto pixel = row[x];
                    for (int shift : { 0, 8, 16 })
                    {
                        const int base = (pixel >> shift) & 255;
                        const int tint = (color >> shift) & 255;
                        pixel += uint32_t((255 - base) * tint * strength >> 16) << shift;
                    }
                    row[x] = pixel;
                }
            }
        });
}

void accentGeometry(const SpriteDraw& d, bool sparks, SDL_Rect frame, float sx, float sy,
    std::vector<SDL_Vertex>& vertices, std::vector<int>& indices)
{
    vertices.clear();
    indices.clear();
    SDL_Rect clip;
    if (!d.accent || !d.blocks || d.blockScale <= 0 || !SDL_GetRectIntersection(&frame, &d.clip, &clip)) return;
    const float k = float(d.blockScale);
    effectSpots(d, sparks,
        [&](float cx, float cy, float radius, float power, uint32_t tint)
        {
            const float x0 = cx - radius, y0 = cy - radius, diameter = radius * 2;
            const int left = std::max(0, (d.blockX + std::max(clip.x, int(std::floor(x0)))) * d.blockScale);
            const int top = std::max(0, (d.blockY + std::max(clip.y, int(std::floor(y0)))) * d.blockScale);
            const int right = std::min(
                d.blockWidth, (d.blockX + std::min(clip.x + clip.w, int(std::ceil(cx + radius)))) * d.blockScale);
            const int bottom = std::min(
                d.blockHeight, (d.blockY + std::min(clip.y + clip.h, int(std::ceil(cy + radius)))) * d.blockScale);
            if (left >= right || top >= bottom) return;
            const float amount = power / 65536.f;
            const SDL_FColor color{ ((tint >> 16) & 255) * amount, ((tint >> 8) & 255) * amount, (tint & 255) * amount,
                1.f };
            auto quad = [&](int x, int y, int endX, int endY)
            {
                const float l = std::max(x / k - d.blockX, x0), t = std::max(y / k - d.blockY, y0);
                const float r = std::min(endX / k - d.blockX, cx + radius),
                            b = std::min(endY / k - d.blockY, cy + radius);
                if (l >= r || t >= b) return;
                const int base = int(vertices.size());
                auto vertex = [&](float u, float v)
                {
                    vertices.push_back({ { u * sx, v * sy }, color,
                        { std::clamp((u - x0) / diameter, 0.f, 1.f), std::clamp((v - y0) / diameter, 0.f, 1.f) } });
                };
                vertex(l, t);
                vertex(r, t);
                vertex(l, b);
                vertex(r, b);
                indices.insert(indices.end(), { base, base + 1, base + 2, base + 2, base + 1, base + 3 });
            };
            // Most lights need a single quad. Split only at foreground silhouettes,
            // sampling the same depth grid as the software compositor.
            int open = top;
            for (int y = top; y < bottom; ++y)
            {
                const auto* row = d.blocks + size_t(y) * d.blockWidth;
                int x = left;
                while (x < right && row[x] <= d.depth) ++x;
                if (x == right) continue;
                if (open < y) quad(left, open, right, y);
                if (x > left) quad(left, y, x, y + 1);
                while (x < right)
                {
                    while (x < right && row[x] > d.depth) ++x;
                    const int begin = x;
                    while (x < right && row[x] <= d.depth) ++x;
                    if (begin < x) quad(begin, y, x, y + 1);
                }
                open = y + 1;
            }
            if (open < bottom) quad(left, open, right, bottom);
        });
}

void executeSprite(const SpriteDraw& draw, SDL_Surface* target, float sx, float sy, bool transparentTarget)
{
    if (target && draw.hd.image)
    {
        SDL_Rect clip;
        SDL_GetSurfaceClipRect(target, &clip);
        if (draw.accent) paintAccent(draw, target, clip, sx, sy, false);
        executeHd(draw, target, sx, sy, hdBounds(draw, clip, sx, sy));
        if (draw.accent) paintAccent(draw, target, clip, sx, sy, true);
        return;
    }
    if (!draw.sprite || !draw.sprite->surface || !target) { return; }
    const auto& sprite = *draw.sprite;
    const int width = sprite.surface->w, height = sprite.surface->h;
    const bool indexed = sprite.surface->format == SDL_PIXELFORMAT_INDEX8;
    if (indexed && width <= 1 && height <= 1) { return; }
    const int left = draw.x - sprite.anchorX + (indexed ? 1 : 0), top = draw.y - sprite.anchorY + (indexed ? 1 : 0);
    SDL_Rect clip;
    SDL_GetSurfaceClipRect(target, &clip);
    SDL_Rect requested{ int(std::round(draw.clip.x * sx)), int(std::round(draw.clip.y * sy)),
        int(std::round((draw.clip.x + draw.clip.w) * sx)) - int(std::round(draw.clip.x * sx)),
        int(std::round((draw.clip.y + draw.clip.h) * sy)) - int(std::round(draw.clip.y * sy)) };
    if (!SDL_GetRectIntersection(&clip, &requested, &clip)) { return; }
    const int x0 = std::max(0, int(std::floor(clip.x / sx)) - left);
    const int y0 = std::max(0, int(std::floor(clip.y / sy)) - top);
    const int x1 = std::min(width, int(std::ceil((clip.x + clip.w) / sx)) - left);
    const int y1 = std::min(height, int(std::ceil((clip.y + clip.h) / sy)) - top);
    int total = 0;
    for (int iy = y0; iy < y1; ++iy)
    {
        const auto* indices = static_cast<const uint8_t*>(sprite.surface->pixels) + iy * sprite.surface->pitch;
        for (int ix = x0; ix < x1; ++ix)
        {
            if (!sprite.coverage[iy * width + ix]) { continue; }
            const int x = left + ix, y = top + iy;
            if (draw.terrain && draw.blocks && x >= 0 && y >= 0)
            {
                for (int dy = 0; dy < draw.blockScale && y * draw.blockScale + dy < draw.blockHeight; ++dy)
                    for (int dx = 0; dx < draw.blockScale && x * draw.blockScale + dx < draw.blockWidth; ++dx)
                        const_cast<int16_t*>(
                            draw.blocks)[(y * draw.blockScale + dy) * draw.blockWidth + x * draw.blockScale + dx]
                            = draw.depth;
                if (draw.depthOnly) continue;
            }
            int depth = 0;
            if (draw.blocks && !draw.terrain)
            {
                const int bx = (x + draw.blockX) * draw.blockScale + draw.blockScale / 2;
                const int by = (y + draw.blockY) * draw.blockScale + draw.blockScale / 2;
                if (bx >= 0 && bx < draw.blockWidth && by >= 0 && by < draw.blockHeight)
                {
                    depth = draw.blocks[by * draw.blockWidth + bx];
                }
            }
            if (!draw.terrain && draw.alpha >= 100 && depth > draw.depth) { continue; }
            const int brightness = DosColor::scale + draw.shadow;
            uint8_t r, g, b;
            int opacity = 255;
            if (indexed)
            {
                const auto color = draw.palette[indices[ix]];
                r = uint8_t(color.r * brightness);
                g = uint8_t(color.g * brightness);
                b = uint8_t(color.b * brightness);
            }
            else
            {
                const uint32_t raster = reinterpret_cast<const uint32_t*>(indices)[ix];
                opacity = raster >> 24;
                r = uint8_t((raster >> 16 & 255) * brightness / DosColor::scale);
                g = uint8_t((raster >> 8 & 255) * brightness / DosColor::scale);
                b = uint8_t((raster & 255) * brightness / DosColor::scale);
            }
            if (!draw.terrain && draw.mixAlpha)
            {
                r = (draw.mixAlpha * ((draw.mixColor >> 16) & 255) + (100 - draw.mixAlpha) * r) / 100;
                g = (draw.mixAlpha * ((draw.mixColor >> 8) & 255) + (100 - draw.mixAlpha) * g) / 100;
                b = (draw.mixAlpha * (draw.mixColor & 255) + (100 - draw.mixAlpha) * b) / 100;
            }
            const int alpha = draw.terrain ? 0 : draw.fade(!draw.blocks || depth >= draw.depth);
            for (int yy = std::max(clip.y, int(std::round(y * sy)));
                yy < std::min(clip.y + clip.h, int(std::round((y + 1) * sy))); ++yy)
            {
                auto* row = argbRow(target, yy);
                for (int xx = std::max(clip.x, int(std::round(x * sx)));
                    xx < std::min(clip.x + clip.w, int(std::round((x + 1) * sx))); ++xx)
                {
                    if (transparentTarget)
                    {
                        const int finalAlpha = (alpha > 0 && alpha <= 100) ? opacity * (100 - alpha) / 100 : opacity;
                        const uint32_t color = (uint32_t(finalAlpha) << 24) | (r << 16) | (g << 8) | b;
                        row[xx] = argbOver(color, row[xx], finalAlpha);
                        continue;
                    }
                    uint32_t color = 0xff000000u | (r << 16) | (g << 8) | b;
                    if (alpha > 0 && alpha <= 100)
                    {
                        const uint32_t old = row[xx];
                        color = 0xff000000u | (((alpha * ((old >> 16) & 255) + (100 - alpha) * r) / 100) << 16)
                            | (((alpha * ((old >> 8) & 255) + (100 - alpha) * g) / 100) << 8)
                            | ((alpha * (old & 255) + (100 - alpha) * b) / 100);
                    }
                    if (opacity < 255)
                    {
                        uint32_t blended = 0xff000000u;
                        for (int shift : { 0, 8, 16 })
                        {
                            blended |= (((color >> shift & 255) * opacity + (row[xx] >> shift & 255) * (255 - opacity))
                                           / 255)
                                << shift;
                        }
                        color = blended;
                    }
                    row[xx] = color;
                }
            }
            if (draw.totalPixels > 0 && ++total >= draw.totalPixels) { return; }
        }
    }
}
}    //namespace kysppc
