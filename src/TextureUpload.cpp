#include "TextureUpload.h"

#include <SDL3_image/SDL_image.h>

#include <algorithm>
#include <array>
#include <memory>
#include <vector>

namespace
{
SDL_Rect textureAlphaBounds(const SDL_Surface& surface)
{
    if (SDL_MUSTLOCK(&surface))
        return {0, 0, surface.w, surface.h};

    int left = surface.w, right = 0, top = surface.h, bottom = 0;
    const auto* row = static_cast<const Uint8*>(surface.pixels);
    for (int y = 0; y < surface.h; ++y, row += surface.pitch)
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
    if (bottom == 0) return {};
    return {left, top, right - left, bottom - top};
}

// 圖示以可見內容決定尺寸；只在載入時掃描，不放大按鈕或改變命中範圍。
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

DecodedSpriteSurface finalizeDecodedSurface(SDL_Surface* raw, bool trimTransparent,
    bool computeAlphaBounds, bool extractWhiteAlpha)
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

    const auto& rgba = *result.rgba;
    if (computeAlphaBounds)
    {
        result.alphaBounds = hasColorKey ? SDL_Rect{0, 0, rgba.w, rgba.h} : textureAlphaBounds(rgba);
    }
    if (extractWhiteAlpha && !SDL_MUSTLOCK(&rgba))
    {
        result.whiteAlpha.resize(static_cast<std::size_t>(rgba.w) * rgba.h);
        const auto* row = static_cast<const Uint8*>(rgba.pixels);
        for (int y = 0; y < rgba.h; ++y, row += rgba.pitch)
        {
            auto* dst = result.whiteAlpha.data() + static_cast<std::size_t>(y) * rgba.w;
            for (int x = 0; x < rgba.w; ++x)
                dst[x] = row[x * 4 + 3];
        }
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

DecodedSpriteSurface decodeSpriteFromMemory(std::span<const char> bytes, bool trimTransparent,
    bool computeAlphaBounds, bool extractWhiteAlpha)
{
    if (bytes.empty()) return {};
    auto* rw = SDL_IOFromConstMem(bytes.data(), bytes.size());
    if (!rw) return {};
    return finalizeDecodedSurface(IMG_Load_IO(rw, true), trimTransparent, computeAlphaBounds, extractWhiteAlpha);
}

DecodedSpriteSurface decodeSpriteFromFile(const std::string& filename, bool trimTransparent,
    bool computeAlphaBounds, bool extractWhiteAlpha)
{
    if (filename.empty()) return {};
    return finalizeDecodedSurface(IMG_Load(filename.c_str()), trimTransparent, computeAlphaBounds, extractWhiteAlpha);
}

void whitenTextureSurface(SDL_Surface* surface)
{
    const bool rgbaBytes = surface->format == SDL_PIXELFORMAT_RGBA32 || surface->format == SDL_PIXELFORMAT_BGRA32;
    if (rgbaBytes && !SDL_SurfaceHasColorKey(surface) && !SDL_MUSTLOCK(surface))
    {
        // 常見戰鬥圖的 RGB 為前三個位元組，直接保留解碼後的 alpha 與行距。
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
    // 字型產生或解碼失敗時，沿用 SDL 的錯誤處理。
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

    // SDL 處理色鍵轉透明度及最終紋理色彩空間；轉換不將調色烘入像素。
    auto* upload = converted ? converted : surface;
    if (alphaBounds)
        *alphaBounds = hasColorKey ? SDL_Rect{0, 0, upload->w, upload->h} : textureAlphaBounds(*upload);
    auto* texture = SDL_CreateTextureFromSurface(renderer, upload);
    // 格式轉換會重設混合模式，必須恢復原始上傳的有效狀態。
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

    if (auto* palette = whiteAlphaPalette())
    {
        auto* indexed = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_INDEX8, SDL_TEXTUREACCESS_STATIC,
            source.w, source.h);
        if (indexed)
        {
            std::vector<Uint8> alpha(static_cast<std::size_t>(source.w) * source.h);
            const auto* row = static_cast<const Uint8*>(source.pixels);
            for (int y = 0; y < source.h; ++y, row += source.pitch)
            {
                auto* dst = alpha.data() + static_cast<std::size_t>(y) * source.w;
                for (int x = 0; x < source.w; ++x)
                    dst[x] = row[x * 4 + 3];
            }
            if (SDL_SetTexturePalette(indexed, palette)
                && SDL_SetTextureBlendMode(indexed, SDL_BLENDMODE_BLEND)
                && SDL_UpdateTexture(indexed, nullptr, alpha.data(), source.w))
            {
                return indexed;
            }
            SDL_DestroyTexture(indexed);
        }
    }

    // 調色盤紋理不支援時退回 RGBA32 白色光罩，保留原始表面不變。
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
