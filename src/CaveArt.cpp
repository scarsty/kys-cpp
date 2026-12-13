#include "CaveArt.h"

#include <algorithm>
#include <cmath>

namespace KysChess::CaveArt
{
namespace
{
struct Pixel { float r, g, b, a; };

float saturate(float v) { return std::clamp(v, 0.f, 1.f); }

// Continuous noise at a few scales gives the waterline, mineral grain and veins
// the same irregularity every time the map is loaded.
float noise(float x, float y)
{
    const int i = int(std::floor(x)), j = int(std::floor(y));
    auto hash = [](int a, int b) {
        auto h = unsigned(a) * 0x9e3779b9u + unsigned(b) * 0x85ebca6bu;
        h = (h ^ (h >> 16)) * 0x7feb352du;
        return float((h ^ (h >> 15)) & 65535) / 32768.f - 1.f;
    };
    auto smooth = [](float t) { return t * t * (3 - 2 * t); };
    const float u = smooth(x - float(i)), v = smooth(y - float(j));
    return std::lerp(std::lerp(hash(i, j), hash(i + 1, j), u),
        std::lerp(hash(i, j + 1), hash(i + 1, j + 1), u), v);
}

// Coordinates in world pixels around the light, spanning three wall faces.
Pixel sconce(Tile tile, float x, float y, float grain)
{
    const float ax = std::abs(x);
    const float r2 = x*x + y*y;
    const float halo = (123 * std::exp(-r2 / 650) + 102 * std::exp(-r2 / 110))
        * (1 + grain * .24f) * saturate((y + 29) * .12f);
    const Pixel iron{43 + grain*15, 29 + grain*10, 24 + grain*9, 255};
    const Pixel brass{195 + grain*46, 112 + grain*35, 48 + grain*20, 255};
    if (tile == Crescent)
    {
        // A recessed bronze socket behind the observatory's crescent.
        const float d = std::sqrt(r2);
        if (d < 14) return {11, 32, 55, 255};
        if (d < 15.3f) return brass;
        if (d < 17) return iron;
        return {68, 193, 255, halo};
    }
    if (tile == Lantern)
    {
        // Wooden crossbar, iron caps and a short hanging loop.
        if (ax < 13 && y > -23 && y < -19)
        {
            if (ax > 10) return iron;
            if (y < -22) return brass;
            return {100 + grain*35, 55 + grain*32, 23, 255};
        }
        if ((ax < 1.2f && y > -20 && y < -10) || (ax < 3 && y > -25 && y < -19)) return iron;
        return {255, 152, 44, halo};
    }
    // Hammered bracket, wrapped handle and a copper fire cup.
    if (ax < 5 && y > 11 && y < 26)
    {
        if (y > 15 && y < 18) return brass;
        if (ax < 2.4f && y < 24) return {107 + grain*36, 60 + grain*25, 26, 255};
        return iron;
    }
    if (y > 6 && y <= 12 && ax < 8 - (y - 6) * .65f)
        return y < 7.5f || y > 11 ? brass : iron;
    if (y > -17 && y <= 6)
    {
        const float h = (6 - y) / 23;
        const float drift = h * (3 * std::sin(y * .42f) + 2 * grain);
        const float flame = 1 - std::abs(x - drift) / (6.4f * (1 - h) + .2f) - h * .28f + grain * .35f;
        if (flame > 0)
            return {255, 80 + 350 * flame, 11 + 292 * flame * flame, 255 * saturate(flame * 6)};
    }
    return {255, 112, 24, halo};
}
}

std::vector<std::uint8_t> generateAtlas()
{
    std::vector<std::uint8_t> pixels(width * height * 4);
    for (int j = 1; j < size - 1; ++j)
        for (int i = 1; i < size - 1; ++i)
        {
            auto paint = [&](Tile tile, Pixel p) {
                auto* dst = pixels.data() + 4 * ((top(tile) + j) * width + left(tile) + i);
                for (float c : {p.r, p.g, p.b, p.a}) *dst++ = static_cast<std::uint8_t>(std::clamp(c, 0.f, 255.f));
            };
            const float x = (i + .5f) * 2 / size - 1, y = (j + .5f) * 2 / size - 1;
            const float r = std::sqrt(x*x + y*y);
            const float cloud = noise(4*x, 4*y) * .6f + noise(8*x, 8*y) * .3f + noise(22*x, 22*y) * .1f;
            const float depth = .71f + cloud * .26f - r;
            const float rim = saturate(1 - std::abs(depth) * 34) * saturate(.58f + noise(12*x, 12*y));
            const float glint = 105 * rim + 107 * saturate(noise(6*x, 42*y) - .31f);
            paint(Water, {12 + glint, 81 + glint + 48 * depth, 111 + glint + 60 * depth,
                139 * saturate(depth * 8) + 130 * rim});
            const float ring = saturate(1 - 35 * std::abs(r - .88f)) + .48f * saturate(1 - 42 * std::abs(r - .69f));
            paint(Ripple, {166, 252, 255, 255 * ring * (.86f + .14f * cloud)});
            paint(Mist, {182, 236, 255, 255 * saturate(1 - r) * saturate(.63f + cloud)});
            const float wallX = x * 1.5f * 36 * std::sqrt(2.f);
            const float wallY = ((y + 1) * .5f - (1 - mountHeight)) * 84;
            const float grain = cloud + .45f * noise(x * 80, y * 65);
            for (auto tile : {Torch, Lantern, Crescent})
                paint(tile, sconce(tile, wallX, wallY, grain));
        }
    return pixels;
}
}
