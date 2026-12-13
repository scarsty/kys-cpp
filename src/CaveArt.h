#ifndef KYS_SRC_CAVE_ART_H
#define KYS_SRC_CAVE_ART_H

#include <cstdint>
#include <vector>

namespace KysChess::CaveArt
{
enum Tile { Water, Ripple, Mist, Fissure, Fork, Vent };
constexpr int size = 192;
constexpr int width = size * 3;
constexpr int height = size * 2;
constexpr int left(Tile tile) { return tile % 3 * size; }
constexpr int top(Tile tile) { return tile / 3 * size; }
constexpr Tile seam(int x, int y) { return static_cast<Tile>(Fissure + (x + y * 2) % 3); }
std::vector<std::uint8_t> generateAtlas();
}

#endif
