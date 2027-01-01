#pragma once

#include "TextureManager.h"
#include <array>
#include <optional>
#include <string>
#include <vector>

namespace SpriteMetadata
{
bool enabled();
TextureWarpper* portrait(int role, int head);

struct FighterAnchor
{
    int id = -1, width = 0, height = 0, scale = 0;
    std::optional<std::vector<std::array<float, 2>>> feet;
    std::string file;
};

void loadFighterAnchors(const std::string& path);
const FighterAnchor* fighterAnchor(const TextureWarpper* texture);
void effect(TextureWarpper* texture, int x, int y, int alpha);
}
