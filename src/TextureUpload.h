#pragma once

#include <SDL3/SDL.h>

// 借用表面，以統一格式上傳；保留原始上傳的色彩與混合語意。
SDL_Texture* createNormalizedTextureFromSurface(SDL_Renderer* renderer, SDL_Surface* surface,
    SDL_Rect* alphaBounds = nullptr);
// 以單通道白色調色盤建立光罩紋理（失敗時退回 RGBA32），避免重讀與重複解碼。
SDL_Texture* createWhiteMaskTextureFromSurface(SDL_Renderer* renderer, SDL_Surface* surface);
void whitenTextureSurface(SDL_Surface* surface);
