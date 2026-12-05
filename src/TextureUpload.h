#pragma once

#include <SDL3/SDL.h>

#include <cstddef>
#include <memory>
#include <span>
#include <string>
#include <vector>

struct DecodedSpriteSurface
{
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> rgba{nullptr, SDL_DestroySurface};
    SDL_Rect alphaBounds{};
    std::vector<Uint8> whiteAlpha;
};

// 純 CPU 解碼（執行緒安全，不觸碰 SDL_Renderer），供主執行緒或背景預載解碼使用。
DecodedSpriteSurface decodeSpriteFromMemory(std::span<const char> bytes, bool trimTransparent,
    bool computeAlphaBounds, bool extractWhiteAlpha);
DecodedSpriteSurface decodeSpriteFromFile(const std::string& filename, bool trimTransparent,
    bool computeAlphaBounds, bool extractWhiteAlpha);

SDL_Palette* whiteAlphaPalette();

// 借用表面，以統一格式上傳；保留原始上傳的色彩與混合語意。
SDL_Texture* createNormalizedTextureFromSurface(SDL_Renderer* renderer, SDL_Surface* surface,
    SDL_Rect* alphaBounds = nullptr);
// 以單通道白色調色盤建立光罩紋理（失敗時退回 RGBA32），避免重讀與重複解碼。
SDL_Texture* createWhiteMaskTextureFromSurface(SDL_Renderer* renderer, SDL_Surface* surface);
void whitenTextureSurface(SDL_Surface* surface);
