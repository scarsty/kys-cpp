#pragma once

#include <SDL3/SDL.h>
#include <span>

// 將 alpha 寫入已清零的圖集，再複製外緣像素供線性濾波取樣。
bool writeTextureAlphaIndices(SDL_Surface& surface, SDL_Rect bounds, std::span<Uint8> page,
    int pitch, SDL_Rect frame, SDL_Point sourceOrigin);

// 借用表面，以統一格式上傳；保留原始上傳的色彩與混合語意。
SDL_Texture* createNormalizedTextureFromSurface(SDL_Renderer* renderer, SDL_Surface* surface,
    SDL_Rect* alphaBounds = nullptr);
void whitenTextureSurface(SDL_Surface* surface);
