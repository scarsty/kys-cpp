#pragma once

#include "TextureManager.h"
#include <array>
#include <optional>
#include <string>
#include <vector>

namespace kys::map_effects { struct HdSample; }

namespace SpriteMetadata
{
bool enabled();
TextureWarpper* portrait(int role, int head);

using FootContacts = std::vector<std::array<float, 2>>;
using FightFrames = std::array<int16_t, 5>;
std::optional<FightFrames> fighterFrames(int head, TextureGroup& group);
const FootContacts* fighterFeet(const TextureWarpper& texture, const kys::map_effects::HdSample& sample);
void effect(TextureWarpper* texture, int x, int y, int alpha);
}
