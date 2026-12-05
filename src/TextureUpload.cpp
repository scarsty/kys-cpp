#include "TextureUpload.h"

#include <algorithm>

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

SDL_Texture* createNormalizedTextureFromSurface(SDL_Renderer* renderer, SDL_Surface* surface, SDL_Rect* alphaBounds)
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
    SDL_DestroySurface(converted);
    if (!texture)
    {
        return nullptr;
    }

    // 格式轉換會重設混合模式，必須恢復原始上傳的有效狀態。
    if (!SDL_SetTextureBlendMode(texture, hasColorKey ? SDL_BLENDMODE_BLEND : blendMode)
        || !SDL_SetTextureColorMod(texture, r, g, b)
        || !SDL_SetTextureAlphaMod(texture, a))
    {
        SDL_DestroyTexture(texture);
        return nullptr;
    }
    return texture;
}
