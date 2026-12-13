#ifndef KYS_SRC_CAVE_ART_H
#define KYS_SRC_CAVE_ART_H

#include <cstdint>
#include <vector>

namespace KysChess::CaveArt
{
enum Tile { Water, Ripple, Mist, Torch, Lantern, Crescent };
constexpr float mountHeight = .64f;
constexpr int size = 192;
constexpr int width = size * 3;
constexpr int height = size * 2;
constexpr int left(Tile tile) { return tile % 3 * size; }
constexpr int top(Tile tile) { return tile / 3 * size; }
std::vector<std::uint8_t> generateAtlas();
}

#endif
