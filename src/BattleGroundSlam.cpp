#include "BattleGroundSlam.h"
#include "ChessEftIds.h"

#include <algorithm>
#include <cmath>

void BattleGroundSlam::clear()
{
    waves_.clear();
}

void BattleGroundSlam::advance()
{
    for (auto& wave : waves_) ++wave.ageFrames;
    std::erase_if(waves_, [](const auto& wave) { return wave.ageFrames >= wave.durationFrames; });
}

void BattleGroundSlam::addImpact(const KysChess::Battle::BattleVisualEvent& event, Pointf position)
{
    using KysChess::Battle::BattleVisualEventType;
    if (event.type != BattleVisualEventType::ProjectileHit || !event.meleeContact
        || event.visualEffectId < 0) return;
    // 範圍命中共用一組落點動畫，避免每名受擊者各疊一個大光圈。
    for (const auto& wave : waves_)
        if (wave.attackId == event.effectId
            || (wave.sourceUnitId == event.sourceUnitId && wave.ageFrames <= 2
                && std::hypot(wave.position.x - position.x, wave.position.y - position.y) <= 48.0f)) return;

    BattleGroundSlamWave wave;
    wave.position = {position.x, position.y, 2};
    wave.attackId = event.effectId;
    wave.sourceUnitId = event.sourceUnitId;
    wave.targetUnitId = event.targetUnitId;
    wave.ultimate = event.ultimateCast;
    // 傷害半徑不等於裝飾大小；普通濺射不再撐開整張大砸地。
    wave.radius = event.ultimateCast ? 118.0f : 64.0f;
    const auto profile = battleWugongVfxProfile(event.visualEffectId);
    wave.color = profile ? profile->color : KysChess::Battle::BattlePresentationColor{200, 215, 225, 255};
    wave.eftId = event.ultimateCast ? KysChess::EFT_GROUND_SLAM
        : profile && (battleWugongUsesSlash(profile->family) || profile->family == BattleVfxFamily::Sword)
            ? KysChess::EFT_SWORD_ERUPTION : KysChess::EFT_MELEE_CONTACT;
    wave.durationFrames = event.ultimateCast ? BattleGroundSlamDurationFrames : 12;
    constexpr size_t MaxWaves = 8;
    if (waves_.size() == MaxWaves) waves_.erase(waves_.begin());
    waves_.push_back(wave);
}

BattleVfxSprite BattleGroundSlam::sprite(const BattleGroundSlamWave& wave)
{
    return {wave.eftId, wave.ageFrames, {}, wave.radius / 96.0f, 1, wave.durationFrames};
}
