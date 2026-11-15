#pragma once

#include "BattleWugongVfx.h"

void drawBattleVfx(std::span<const BattleVfxStroke> geometry, Pointf anchor,
    float scale = 1.0f, float angle = 0.0f, float lengthScale = 1.0f, float alpha = 1.0f);
