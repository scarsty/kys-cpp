#include "TextureUpload.h"

#include <SDL3_image/SDL_image.h>
#include <png.h>
#include <webp/decode.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <memory>
#include <mutex>
#include <vector>

namespace
{
// Legacy plates are either single opaque dots or resampled, translucent dark bands.
// Discover repeated alpha peaks before clearing anything, so a boot edge cannot
// progressively become an isolated dot as its neighbours disappear.
void removeFightFootHatch(SDL_Surface& surface)
{
    const int w = surface.w, h = surface.h;
    const int firstRow = h / 2;
    const auto pixel = [&](int x, int y) {
        return static_cast<Uint8*>(surface.pixels) + y * surface.pitch + x * 4;
    };
    const auto alpha = [&](int x, int y) {
        return x < 0 || x >= w || y < 0 || y >= h ? 0 : int(pixel(x, y)[3]);
    };
    const auto dark = [&](int x, int y) {
        const auto* p = pixel(x, y);
        const auto [low, high] = std::minmax({p[0], p[1], p[2]});
        return high <= 12 && high - low <= 6;
    };
    std::vector<Uint8> candidates(w * (h - firstRow));
    const auto index = [&](int x, int y) { return (y - firstRow) * w + x; };
    // Solid paint has color or a filled 2x2 core. Protect its antialiased border
    // without mistaking a pair of strong samples along a rescaled hatch for a boot.
    std::vector<Uint8> protectedPaint(candidates.size());
    for (int y = std::max(0, firstRow - 2); y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            if (alpha(x, y) < 190) continue;
            constexpr int solid = 230;
            const bool solidBlock = alpha(x, y) >= solid && alpha(x + 1, y) >= solid
                && alpha(x, y + 1) >= solid && alpha(x + 1, y + 1) >= solid;
            if (!solidBlock && dark(x, y)) continue;
            const int reach = solidBlock ? 2 : 1;
            for (int ny = std::max(firstRow, y - 1); ny <= std::min(h - 1, y + reach); ++ny)
                for (int nx = std::max(0, x - 1); nx <= std::min(w - 1, x + reach); ++nx)
                    protectedPaint[index(nx, ny)] = 1;
        }
    for (int y = firstRow; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const int a = alpha(x, y);
            if (protectedPaint[index(x, y)] || !dark(x, y)) continue;
            const std::array neighbours{alpha(x - 1, y), alpha(x + 1, y), alpha(x, y - 1), alpha(x, y + 1)};
            const int adjacent = *std::max_element(neighbours.begin(), neighbours.end());
            if ((a || (adjacent > 0 && adjacent < 32)) && adjacent < 250)
                candidates[index(x, y)] = 1;
        }

    std::vector<SDL_Point> region;
    for (int y = firstRow; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            if (candidates[index(x, y)] != 1) continue;
            region.clear();
            region.push_back({x, y});
            candidates[index(x, y)] = 2;
            int firstX = w, lastX = -1, firstY = h, lastY = -1;
            for (size_t i = 0; i < region.size(); ++i)
            {
                const auto [cx, cy] = region[i];
                // Two dark peaks separated by a transparent trough at the
                // original or resampled spacing. Require evidence on two rows.
                const int peak = alpha(cx, cy);
                if (peak >= 150)
                    for (int step = 1; step <= 3 && cx + 2 * step < w; ++step)
                    {
                        const int other = cx + 2 * step;
                        if (candidates[index(other, cy)] && alpha(other, cy) >= 150
                            && alpha(cx + step, cy) + 90 <= std::min(peak, alpha(other, cy)))
                        {
                            firstX = std::min(firstX, cx);
                            lastX = std::max(lastX, other);
                            firstY = std::min(firstY, cy);
                            lastY = std::max(lastY, cy);
                            break;
                        }
                    }
                for (int ny = std::max(firstRow, cy - 1); ny <= std::min(h - 1, cy + 1); ++ny)
                    for (int nx = std::max(0, cx - 1); nx <= std::min(w - 1, cx + 1); ++nx)
                        if (candidates[index(nx, ny)] == 1)
                        {
                            candidates[index(nx, ny)] = 2;
                            region.push_back({nx, ny});
                        }
            }
            // A tiny patch of alternating alpha inside a boot is not a plate, while narrow foot plates span ~4-5 px.
            constexpr int minimumPatternSpan = 4;
            if (firstY >= lastY || lastX - firstX < minimumPatternSpan) continue;
            // Keep attached outlines beyond the resampling fringe of the plate.
            constexpr int fringe = 5;
            for (const auto [cx, cy] : region)
                if (cx >= firstX - fringe && cx <= lastX + fringe && cy >= firstY - fringe && cy <= lastY + fringe)
                    pixel(cx, cy)[3] = 0;
        }
}

// Compute opaque alpha bounds and extract the white-mask alpha plane in a single pass.
void analyzeRgbaAlpha(const SDL_Surface& surface, SDL_Rect* outBounds, std::vector<Uint8>* outAlpha)
{
    if (SDL_MUSTLOCK(&surface))
    {
        if (outBounds) *outBounds = {0, 0, surface.w, surface.h};
        if (outAlpha) outAlpha->clear();
        return;
    }

    if (outAlpha) outAlpha->resize(static_cast<std::size_t>(surface.w) * surface.h);
    int left = surface.w, right = 0, top = surface.h, bottom = 0;
    const auto* row = static_cast<const Uint8*>(surface.pixels);
    for (int y = 0; y < surface.h; ++y, row += surface.pitch)
    {
        if (outAlpha)
        {
            auto* dst = outAlpha->data() + static_cast<std::size_t>(y) * surface.w;
            for (int x = 0; x < surface.w; ++x)
            {
                const Uint8 a = row[x * 4 + 3];
                dst[x] = a;
                if (outBounds && a != 0)
                {
                    left = std::min(left, x);
                    right = std::max(right, x + 1);
                    top = std::min(top, y);
                    bottom = y + 1;
                }
            }
        }
        else if (outBounds)
        {
            int x = 0;
            while (x < surface.w && row[x * 4 + 3] == 0) ++x;
            if (x == surface.w) continue;
            left = std::min(left, x);
            top = std::min(top, y);
            bottom = y + 1;
            int end = surface.w;
            while (end > right && row[(end - 1) * 4 + 3] == 0) --end;
            right = std::max(right, end);
        }
    }
    if (outBounds)
    {
        *outBounds = bottom == 0 ? SDL_Rect{} : SDL_Rect{left, top, right - left, bottom - top};
    }
}

// Size icons from visible pixels on load only, without enlarging buttons or altering hit boxes.
SDL_Surface* trimIconSurface(SDL_Surface* surface)
{
    int left = surface->w, top = surface->h, right = -1, bottom = -1;
    for (int y = 0; y < surface->h; ++y)
        for (int x = 0; x < surface->w; ++x)
        {
            Uint8 r{}, g{}, b{}, a{};
            if (SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a) && a >= 16)
            {
                left = std::min(left, x);
                top = std::min(top, y);
                right = std::max(right, x);
                bottom = std::max(bottom, y);
            }
        }
    if (right < left || (left == 0 && top == 0 && right == surface->w - 1 && bottom == surface->h - 1))
        return surface;
    SDL_Rect bounds{left, top, right - left + 1, bottom - top + 1};
    auto* trimmed = SDL_CreateSurface(bounds.w, bounds.h, SDL_PIXELFORMAT_RGBA32);
    if (!trimmed) return surface;
    SDL_SetSurfaceBlendMode(surface, SDL_BLENDMODE_NONE);
    if (!SDL_BlitSurface(surface, &bounds, trimmed, nullptr))
    {
        SDL_DestroySurface(trimmed);
        return surface;
    }
    SDL_DestroySurface(surface);
    return trimmed;
}

SDL_Surface* tryDecodePngDirect(std::span<const char> bytes)
{
    if (bytes.size() < 8
        || png_sig_cmp(reinterpret_cast<png_const_bytep>(bytes.data()), 0, 8) != 0)
    {
        return nullptr;
    }
    png_image image{};
    image.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&image, bytes.data(), bytes.size()))
    {
        png_image_free(&image);
        return nullptr;
    }
    image.format = PNG_FORMAT_RGBA;
    auto* surface = SDL_CreateSurface(static_cast<int>(image.width), static_cast<int>(image.height),
        SDL_PIXELFORMAT_RGBA32);
    if (!surface)
    {
        png_image_free(&image);
        return nullptr;
    }
    if (!png_image_finish_read(&image, nullptr, surface->pixels, surface->pitch, nullptr))
    {
        SDL_DestroySurface(surface);
        png_image_free(&image);
        return nullptr;
    }
    png_image_free(&image);
    return surface;
}

SDL_Surface* tryDecodeWebpDirect(std::span<const char> bytes)
{
    if (bytes.size() < 12
        || std::memcmp(bytes.data(), "RIFF", 4) != 0
        || std::memcmp(bytes.data() + 8, "WEBP", 4) != 0)
    {
        return nullptr;
    }
    const auto* raw = reinterpret_cast<const uint8_t*>(bytes.data());
    int width{}, height{};
    if (!WebPGetInfo(raw, bytes.size(), &width, &height) || width <= 0 || height <= 0)
    {
        return nullptr;
    }
    auto* surface = SDL_CreateSurface(width, height, SDL_PIXELFORMAT_RGBA32);
    if (!surface) return nullptr;
    if (!WebPDecodeRGBAInto(raw, bytes.size(), static_cast<uint8_t*>(surface->pixels),
            static_cast<std::size_t>(surface->pitch) * height, surface->pitch))
    {
        SDL_DestroySurface(surface);
        return nullptr;
    }
    return surface;
}

SDL_Surface* decodeWithSdlImageLocked(std::span<const char> bytes)
{
    // SDL_image's internal codec init counter is non-atomic; serialize the fallback path across threads.
    static std::mutex sdlImageMutex;
    std::lock_guard lock(sdlImageMutex);
    auto* rw = SDL_IOFromConstMem(bytes.data(), bytes.size());
    if (!rw) return nullptr;
    return IMG_Load_IO(rw, true);
}

DecodedSpriteSurface finalizeDecodedSurface(SDL_Surface* raw, bool trimTransparent,
    bool computeAlphaBounds, bool extractWhiteAlpha, bool fightSprite)
{
    DecodedSpriteSurface result;
    if (!raw) return result;
    if (trimTransparent) raw = trimIconSurface(raw);

    const bool hasColorKey = SDL_SurfaceHasColorKey(raw);
    if (raw->format != SDL_PIXELFORMAT_RGBA32 || hasColorKey)
    {
        auto* converted = SDL_ConvertSurfaceAndColorspace(raw, SDL_PIXELFORMAT_RGBA32, nullptr,
            SDL_GetSurfaceColorspace(raw), SDL_GetSurfaceProperties(raw));
        SDL_DestroySurface(raw);
        if (!converted) return result;
        result.rgba.reset(converted);
    }
    else
    {
        result.rgba.reset(raw);
    }

    auto& rgba = *result.rgba;
    if (fightSprite) removeFightFootHatch(rgba);
    if (hasColorKey && !fightSprite)
    {
        if (computeAlphaBounds) result.alphaBounds = {0, 0, rgba.w, rgba.h};
        if (extractWhiteAlpha) analyzeRgbaAlpha(rgba, nullptr, &result.whiteAlpha);
    }
    else if (computeAlphaBounds || extractWhiteAlpha)
    {
        analyzeRgbaAlpha(rgba,
            computeAlphaBounds ? &result.alphaBounds : nullptr,
            extractWhiteAlpha ? &result.whiteAlpha : nullptr);
    }
    return result;
}
}

SDL_Palette* whiteAlphaPalette()
{
    static std::unique_ptr<SDL_Palette, decltype(&SDL_DestroyPalette)> palette{[] {
        auto* p = SDL_CreatePalette(256);
        if (!p) return p;
        std::array<SDL_Color, 256> colors;
        for (std::size_t i = 0; i < colors.size(); ++i)
            colors[i] = {255, 255, 255, static_cast<Uint8>(i)};
        if (!SDL_SetPaletteColors(p, colors.data(), 0, static_cast<int>(colors.size())))
        {
            SDL_DestroyPalette(p);
            return static_cast<SDL_Palette*>(nullptr);
        }
        return p;
    }(), SDL_DestroyPalette};
    return palette.get();
}

bool rendererSupportsNativeIndex8(SDL_Renderer* renderer)
{
    if (!renderer) return false;
    const auto props = SDL_GetRendererProperties(renderer);
    if (!props) return false;
    const auto* formats = static_cast<const SDL_PixelFormat*>(
        SDL_GetPointerProperty(props, SDL_PROP_RENDERER_TEXTURE_FORMATS_POINTER, nullptr));
    if (!formats) return false;
    for (int i = 0; formats[i] != SDL_PIXELFORMAT_UNKNOWN; ++i)
    {
        if (formats[i] == SDL_PIXELFORMAT_INDEX8) return true;
    }
    return false;
}

DecodedSpriteSurface decodeSpriteFromMemory(std::span<const char> bytes, bool trimTransparent,
    bool computeAlphaBounds, bool extractWhiteAlpha, bool fightSprite)
{
    if (bytes.empty()) return {};
    SDL_Surface* raw = tryDecodePngDirect(bytes);
    if (!raw) raw = tryDecodeWebpDirect(bytes);
    if (!raw) raw = decodeWithSdlImageLocked(bytes);
    return finalizeDecodedSurface(raw, trimTransparent, computeAlphaBounds, extractWhiteAlpha, fightSprite);
}

DecodedSpriteSurface decodeSpriteFromFile(const std::string& filename, bool trimTransparent,
    bool computeAlphaBounds, bool extractWhiteAlpha, bool fightSprite)
{
    if (filename.empty()) return {};
    std::ifstream input(filename, std::ios::binary | std::ios::ate);
    if (!input) return {};
    const auto size = input.tellg();
    if (size <= 0) return {};
    std::vector<char> bytes(static_cast<std::size_t>(size));
    input.seekg(0);
    if (!input.read(bytes.data(), size)) return {};
    return decodeSpriteFromMemory(bytes, trimTransparent, computeAlphaBounds, extractWhiteAlpha, fightSprite);
}

DecodedSpriteSurface decodeSpriteCandidates(const SpriteRawSource& source)
{
    const bool white = source.fightSprite || source.extractWhiteAlpha;
    for (const auto& candidate : source.candidates)
    {
        DecodedSpriteSurface decoded = !candidate.bytes.empty()
            ? decodeSpriteFromMemory(candidate.bytes, source.trimTransparent, source.fightSprite, white, source.fightSprite)
            : decodeSpriteFromFile(candidate.filename, source.trimTransparent, source.fightSprite, white, source.fightSprite);
        if (decoded.rgba) return decoded;
    }
    return {};
}

void whitenTextureSurface(SDL_Surface* surface)
{
    const bool rgbaBytes = surface->format == SDL_PIXELFORMAT_RGBA32 || surface->format == SDL_PIXELFORMAT_BGRA32;
    if (rgbaBytes && !SDL_SurfaceHasColorKey(surface) && !SDL_MUSTLOCK(surface))
    {
        // Common battle sprites store RGB in the first three bytes; preserve decoded alpha and row pitch directly.
        auto* row = static_cast<Uint8*>(surface->pixels);
        for (int y = 0; y < surface->h; ++y, row += surface->pitch)
            for (int x = 0; x < surface->w; ++x)
            {
                auto* pixel = row + x * 4;
                pixel[0] = pixel[1] = pixel[2] = 255;
            }
        return;
    }
    for (int y = 0; y < surface->h; ++y)
        for (int x = 0; x < surface->w; ++x)
        {
            Uint8 r, g, b, a;
            if (SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a))
                SDL_WriteSurfacePixel(surface, x, y, 255, 255, 255, a);
        }
}

SDL_Texture* createNormalizedTextureFromSurface(SDL_Renderer* renderer, SDL_Surface* surface,
    SDL_Rect* alphaBounds)
{
    // Fall back to SDL's error handling when font rendering or decoding fails.
    if (!surface)
    {
        return SDL_CreateTextureFromSurface(renderer, surface);
    }

    const bool hasColorKey = SDL_SurfaceHasColorKey(surface);
    SDL_BlendMode blendMode{};
    Uint8 r{}, g{}, b{}, a{};
    SDL_GetSurfaceBlendMode(surface, &blendMode);
    SDL_GetSurfaceColorMod(surface, &r, &g, &b);
    SDL_GetSurfaceAlphaMod(surface, &a);

    SDL_Surface* converted{};
    if (surface->format != SDL_PIXELFORMAT_RGBA32)
    {
        converted = SDL_ConvertSurfaceAndColorspace(surface, SDL_PIXELFORMAT_RGBA32, nullptr,
            SDL_GetSurfaceColorspace(surface), SDL_GetSurfaceProperties(surface));
        if (!converted)
        {
            return nullptr;
        }
    }

    // Let SDL handle color-key transparency and final texture colorspace without baking modulation into pixels.
    auto* upload = converted ? converted : surface;
    if (alphaBounds)
    {
        if (hasColorKey)
            *alphaBounds = {0, 0, upload->w, upload->h};
        else
            analyzeRgbaAlpha(*upload, alphaBounds, nullptr);
    }
    auto* texture = SDL_CreateTextureFromSurface(renderer, upload);
    // Format conversion resets the blend mode; restore the effective state from the original upload.
    if (texture && (!SDL_SetTextureBlendMode(texture, hasColorKey ? SDL_BLENDMODE_BLEND : blendMode)
        || !SDL_SetTextureColorMod(texture, r, g, b)
        || !SDL_SetTextureAlphaMod(texture, a)))
    {
        SDL_DestroyTexture(texture);
        texture = nullptr;
    }
    SDL_DestroySurface(converted);
    return texture;
}

SDL_Texture* createWhiteMaskTextureFromAlpha(SDL_Renderer* renderer, int w, int h,
    const Uint8* alphaData, int alphaPitch)
{
    if (!renderer || !alphaData || w <= 0 || h <= 0) return nullptr;

    if (rendererSupportsNativeIndex8(renderer))
    {
        if (auto* palette = whiteAlphaPalette())
        {
            auto* indexed = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_INDEX8, SDL_TEXTUREACCESS_STATIC, w, h);
            if (indexed)
            {
                if (SDL_SetTexturePalette(indexed, palette)
                    && SDL_SetTextureBlendMode(indexed, SDL_BLENDMODE_BLEND)
                    && SDL_UpdateTexture(indexed, nullptr, alphaData, alphaPitch))
                {
                    return indexed;
                }
                SDL_DestroyTexture(indexed);
            }
        }
    }

    auto* texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, w, h);
    if (!texture) return nullptr;
    std::vector<Uint8> rgba(static_cast<std::size_t>(w) * h * 4);
    for (int y = 0; y < h; ++y)
    {
        const auto* src = alphaData + static_cast<std::size_t>(y) * alphaPitch;
        auto* dst = rgba.data() + static_cast<std::size_t>(y) * w * 4;
        for (int x = 0; x < w; ++x)
        {
            dst[x * 4 + 0] = 255;
            dst[x * 4 + 1] = 255;
            dst[x * 4 + 2] = 255;
            dst[x * 4 + 3] = src[x];
        }
    }
    if (!SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND)
        || !SDL_UpdateTexture(texture, nullptr, rgba.data(), w * 4))
    {
        SDL_DestroyTexture(texture);
        return nullptr;
    }
    return texture;
}

SDL_Texture* createWhiteMaskTextureFromSurface(SDL_Renderer* renderer, SDL_Surface* surface)
{
    if (!surface) return nullptr;

    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> converted{nullptr, SDL_DestroySurface};
    const bool directRgba = (surface->format == SDL_PIXELFORMAT_RGBA32 || surface->format == SDL_PIXELFORMAT_BGRA32)
        && !SDL_SurfaceHasColorKey(surface) && !SDL_MUSTLOCK(surface);
    if (!directRgba)
    {
        converted.reset(SDL_ConvertSurface(surface, SDL_PIXELFORMAT_RGBA32));
        if (!converted) return nullptr;
    }
    const auto& source = converted ? *converted : *surface;
    std::vector<Uint8> alpha;
    analyzeRgbaAlpha(source, nullptr, &alpha);
    if (!alpha.empty())
    {
        return createWhiteMaskTextureFromAlpha(renderer, source.w, source.h, alpha.data(), source.w);
    }

    if (!converted)
    {
        converted.reset(SDL_ConvertSurface(surface, SDL_PIXELFORMAT_RGBA32));
        if (!converted) return nullptr;
    }
    whitenTextureSurface(converted.get());
    auto* fallback = createNormalizedTextureFromSurface(renderer, converted.get());
    if (fallback) SDL_SetTextureBlendMode(fallback, SDL_BLENDMODE_BLEND);
    return fallback;
}
