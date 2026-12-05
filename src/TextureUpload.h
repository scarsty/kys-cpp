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

// 純 CPU 解碼（執行緒安全，PNG/WebP 直接使用無全域狀態解碼器，其餘格式序列化退回 SDL_image）。
DecodedSpriteSurface decodeSpriteFromMemory(std::span<const char> bytes, bool trimTransparent,
    bool computeAlphaBounds, bool extractWhiteAlpha);
DecodedSpriteSurface decodeSpriteFromFile(const std::string& filename, bool trimTransparent,
    bool computeAlphaBounds, bool extractWhiteAlpha);

SDL_Palette* whiteAlphaPalette();
bool rendererSupportsNativeIndex8(SDL_Renderer* renderer);

// 借用表面，以統一格式上傳；保留原始上傳的色彩與混合語意。
SDL_Texture* createNormalizedTextureFromSurface(SDL_Renderer* renderer, SDL_Surface* surface,
    SDL_Rect* alphaBounds = nullptr);
// 以單通道白色調色盤建立光罩紋理（後端不原生支援 INDEX8 時退回 RGBA32），重用已擷取的 alpha 緩衝。
SDL_Texture* createWhiteMaskTextureFromAlpha(SDL_Renderer* renderer, int w, int h,
    const Uint8* alphaData, int alphaPitch);
SDL_Texture* createWhiteMaskTextureFromSurface(SDL_Renderer* renderer, SDL_Surface* surface);
void whitenTextureSurface(SDL_Surface* surface);
