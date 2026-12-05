#pragma once

#include "BattleWugongVfx.h"
#include "Engine.h"

#include <functional>

class BattleFogOfWar;
struct TextureWarpper;
struct BattleGroundSlamWave;
struct BattleAttackEffect;

void drawBattleWave(const BattleAttackEffect& effect,
    const std::function<std::optional<Pointf>(Pointf)>& project);

void drawBattleAttackEffect(const BattleAttackEffect& effect, Pointf position,
    const std::function<std::optional<BattleVfxProjection>(Pointf, Pointf)>& project,
    const std::function<std::optional<Pointf>(Pointf)>& projectPoint);

void drawBattleGroundSlam(const BattleGroundSlamWave& wave,
    const std::function<std::optional<Pointf>(Pointf)>& project);

void drawBattleSurfaceLight(Texture* texture, const BattleFogOfWar& lighting,
    std::span<const Pointf> world, const std::vector<FPoint>& destination,
    const std::vector<FPoint>& source, const std::vector<int>& indices,
    bool ground = false, std::uint8_t alpha = 255);

void drawBattleActorLight(TextureWarpper& texture, const BattleFogOfWar& lighting,
    Pointf anchor, Pointf right, const std::function<Pointf(Pointf)>& project, std::uint8_t alpha);

void drawBattleVfx(std::span<const BattleVfxStroke> geometry, Pointf anchor,
    float scale = 1.0f, float angle = 0.0f, float lengthScale = 1.0f, float alpha = 1.0f);
void drawBattleProjectedVfx(std::span<const BattleVfxStroke> geometry,
    const std::function<std::optional<Pointf>(Pointf)>& project);

void drawBattleVfxSprite(int eftId, int frame, Pointf anchor, float scale = 1.0f,
    float angle = 0.0f, float reveal = 1.0f, float alpha = 1.0f);
void drawBattleVfxSprites(std::span<const BattleVfxSprite> sprites, Pointf anchor, float scale = 1.0f);
void drawBattleWugongSprite(const BattleVfxProfile& profile, BattleVfxPhase phase,
    int frame, int duration, Pointf anchor, float scale = 1.0f, float angle = 0.0f,
    float reveal = 1.0f, float alpha = 1.0f, bool piercing = false);
