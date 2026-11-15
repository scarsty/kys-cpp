#pragma once

#include "BattleWugongVfx.h"

#include <functional>

void drawBattleVfx(std::span<const BattleVfxStroke> geometry, Pointf anchor,
    float scale = 1.0f, float angle = 0.0f, float lengthScale = 1.0f, float alpha = 1.0f);
void drawBattleProjectedVfx(std::span<const BattleVfxStroke> geometry,
    const std::function<std::optional<Pointf>(Pointf)>& project);

void drawBattleVfxSprite(int eftId, int frame, Pointf anchor, float scale = 1.0f,
    float angle = 0.0f, float reveal = 1.0f, float alpha = 1.0f);
void drawBattleVfxSprites(std::span<const BattleVfxSprite> sprites, Pointf anchor, float scale = 1.0f);
void drawBattleVfxLight(Pointf anchor, KysChess::Battle::BattlePresentationColor color,
    float radius, float strength);
void drawBattleWugongSprite(const BattleVfxProfile& profile, BattleVfxPhase phase,
    int frame, int duration, Pointf anchor, float scale = 1.0f, float angle = 0.0f,
    float reveal = 1.0f, float alpha = 1.0f, bool piercing = false);
