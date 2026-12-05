#include "TextureUpload.h"

#include <algorithm>
#include <cassert>
#include <memory>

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

bool writeTextureAlphaIndices(SDL_Surface& surface, SDL_Rect bounds, std::span<Uint8> page,
    int pitch, SDL_Rect frame, SDL_Point sourceOrigin)
{
    if (SDL_SurfaceHasColorKey(&surface) || SDL_MUSTLOCK(&surface)
        || SDL_GetSurfaceColorspace(&surface) != SDL_COLORSPACE_SRGB) return false;
    SDL_BlendMode blend{};
    Uint8 r{}, g{}, b{}, a{};
    SDL_GetSurfaceBlendMode(&surface, &blend);
    SDL_GetSurfaceColorMod(&surface, &r, &g, &b);
    SDL_GetSurfaceAlphaMod(&surface, &a);
    if (blend != SDL_BLENDMODE_BLEND || r != 255 || g != 255 || b != 255 || a != 255) return false;

    // 常見的解碼格式都將 alpha 放在每像素的第四個位元組。
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> converted{nullptr, SDL_DestroySurface};
    if (surface.format != SDL_PIXELFORMAT_RGBA32 && surface.format != SDL_PIXELFORMAT_BGRA32)
    {
        converted.reset(SDL_ConvertSurface(&surface, SDL_PIXELFORMAT_RGBA32));
        if (!converted) return false;
    }
    const auto& source = converted ? *converted : surface;
    const auto actualBounds = textureAlphaBounds(source);
    if (!SDL_RectsEqual(&actualBounds, &bounds)) return false;

    const int alphaX = bounds.x - sourceOrigin.x, alphaY = bounds.y - sourceOrigin.y;
    assert(bounds.w > 0 && bounds.h > 0 && alphaX >= 0 && alphaY >= 0);
    assert(alphaX + bounds.w <= frame.w && alphaY + bounds.h <= frame.h);
    assert(frame.x > 0 && frame.y > 0 && frame.x + frame.w < pitch);
    assert(std::size_t(frame.y + frame.h + 1) * pitch <= page.size());
    const auto row = [&](int y) { return page.data() + (frame.y + y) * pitch + frame.x; };
    for (int y = 0; y < bounds.h; ++y)
    {
        const auto* pixels = static_cast<const Uint8*>(source.pixels) + (bounds.y + y) * source.pitch + bounds.x * 4;
        auto* alpha = row(alphaY + y) + alphaX;
        for (int x = 0; x < bounds.w; ++x)
            alpha[x] = pixels[x * 4 + 3];
    }
    for (int y = 0; y < frame.h; ++y)
    {
        auto* pixels = row(y);
        pixels[-1] = pixels[0];
        pixels[frame.w] = pixels[frame.w - 1];
    }
    std::copy_n(row(0) - 1, frame.w + 2, row(-1) - 1);
    std::copy_n(row(frame.h - 1) - 1, frame.w + 2, row(frame.h) - 1);
    return true;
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
