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

Pixel fissure(float x, float y, float seed)
{
    // A broken seam with narrower offshoots and two falloff scales for the hot lip and reflected heat.
    const float spine = (.22f * noise(10 + seed, y * 4) + .08f * noise(12 + seed, y * 11) + .03f * noise(11 + seed, y * 37))
        * saturate(5 * (1 - std::abs(y)));
    float d = std::abs(x - spine);
    for (int i = 0; i < 5; ++i)
    {
        const float root = float(i - 2) * .31f;
        const float t = (y - root) * (i % 2 ? -2.7f : 2.7f);
        if (t < 0 || t >= 1) continue;
        const float branch = spine + t * ((i % 2 ? -.61f : .61f) + .12f * noise(float(i) + seed, y * 17));
        d = std::min(d, std::abs(x - branch) * (1.3f + 2.4f * t));
    }
    const float heat = saturate(1 - std::pow(std::abs(y), 13.f)) * (.85f + .15f * noise(20, y * 7));
    const float core = saturate(1 - d * 12 / std::max(.1f, heat));
    return {255, 42 + 205 * core, 6 + 95 * core * core,
        heat * (320 * core + 183 * std::exp(-15 * d) + 109 * std::exp(-5 * d))};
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
            paint(Fissure, fissure(x, y, 0));
            paint(Fork, fissure(-x, y, 7));
            paint(Vent, fissure(x, -y, 15));
        }
    return pixels;
}
}
