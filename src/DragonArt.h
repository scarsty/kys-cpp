#pragma once

#include "TextureManager.h"
#include <vector>

namespace DragonArt
{
bool enabled();
TextureWarpper* portrait(int role, int head);
TextureWarpper* fighter(TextureWarpper* numbered, int role, int head);
void effect(TextureWarpper* texture, int x, int y, int alpha);

bool hasPose(TextureWarpper* texture);
bool drawFighter(TextureWarpper* texture, int x, int y, const TextureRenderInfo& info);
}
