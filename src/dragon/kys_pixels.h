#pragma once
#include <SDL3/SDL.h>
#include <cstdint>
#include <initializer_list>

namespace kysppc
{
// Surface pitch is in bytes, including any alignment at the end of the row.
inline uint32_t* argbRow(SDL_Surface* surface, int y)
{ return reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(surface->pixels) + size_t(y) * surface->pitch); }

// Both the presenter and the map cache use straight ARGB. The isolated battle
// building layer can itself be transparent, including soft shadows at its edge.
inline uint32_t argbOver(uint32_t color, uint32_t below, int opacity)
{
    if (opacity == 255) return color | 0xff000000u;
    if (!opacity) return below;
    const int behind = ((below >> 24) * (255 - opacity) + 127) / 255;
    const int a = opacity + behind;
    uint32_t result = uint32_t(a) << 24;
    for (int shift : { 0, 8, 16 })
        result |= ((((color >> shift) & 255) * opacity + ((below >> shift) & 255) * behind + a / 2) / a) << shift;
    return result;
}
}
