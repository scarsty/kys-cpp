#pragma once

#include "TextureManager.h"
#include <vector>

namespace SpriteMetadata
{
bool enabled();
TextureWarpper* portrait(int role, int head);
TextureWarpper* fighter(TextureWarpper* numbered, int role, int head);
void effect(TextureWarpper* texture, int x, int y, int alpha);

bool hasContactShadow(TextureWarpper* texture);
bool drawFighter(TextureWarpper* texture, int x, int y, const TextureRenderInfo& info);
}
