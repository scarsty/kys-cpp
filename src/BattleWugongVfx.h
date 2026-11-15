#pragma once

#include "Point.h"
#include "battle/BattlePresentation.h"

#include <span>
#include <vector>

enum class BattleVfxFamily
{
    Palm, Finger, Sword, Blade, Staff, Whip, Claw, Sound, Fire, Frost, Poison, Taiji, Dragon, Healing, Protection
};

enum class BattleVfxPhase { Cast, Flight, Impact, Cancel };

struct BattleVfxProfile
{
    BattleVfxFamily family{};
    KysChess::Battle::BattlePresentationColor color;
    float size = 1.0f;
};

struct BattleVfxStroke
{
    Pointf from;
    Pointf to;
    KysChess::Battle::BattlePresentationColor color;
    float width = 1.0f;
};

using BattleVfxGeometry = std::vector<BattleVfxStroke>;

struct BattleVfxProjection
{
    Pointf anchor;
    float angle{};
    float scale = 1.0f;
};

BattleVfxProfile battleWugongVfxProfile(int skillId, int magicType);
BattleVfxGeometry battleWugongVfx(const BattleVfxProfile& profile, BattleVfxPhase phase,
    int frame, int duration, bool piercing = false);

namespace BattleVfxShapes
{
void line(BattleVfxGeometry& out, Pointf from, Pointf to,
    KysChess::Battle::BattlePresentationColor color, float width = 1.0f, float alpha = 1.0f);
void arc(BattleVfxGeometry& out, Pointf center, float radiusX, float radiusY,
    float start, float sweep, KysChess::Battle::BattlePresentationColor color,
    float width = 1.0f, float alpha = 1.0f);
void spark(BattleVfxGeometry& out, Pointf center, float radius,
    KysChess::Battle::BattlePresentationColor color, float alpha = 1.0f);
}
