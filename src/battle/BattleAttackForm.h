#pragma once

#include "BattleOperation.h"

#include <algorithm>
#include <compare>
#include <cstdint>
#include <limits>

namespace KysChess::Battle
{
// Values for Ranged, Chain, and Ring map to the chess delivery column; Fan is specified by cast effects.
enum class BattleAttackForm { Ranged = 0, Fan = 1, Chain = 2, Ring = 3, Melee = 4 };

inline constexpr BattleOperationType battleSkillOperation(int area, bool forceRanged = false)
{
    switch (area)
    {
    case 0: return forceRanged ? BattleOperationType::RangedProjectile : BattleOperationType::Melee;
    case 1:
    case 2: return BattleOperationType::RangedProjectile;
    case 3: return forceRanged ? BattleOperationType::RangedProjectile : BattleOperationType::HeavyCast;
    default: return BattleOperationType::None;
    }
}

inline constexpr BattleAttackForm resolveBattleAttackForm(BattleOperationType operation, BattleAttackForm rangedForm)
{
    if (operation == BattleOperationType::Melee || operation == BattleOperationType::Dash) return BattleAttackForm::Melee;
    assert(operation == BattleOperationType::HeavyCast || operation == BattleOperationType::RangedProjectile);
    return rangedForm;
}

struct BattleConductionConfig
{
    int bounceCount = 2;
    int bounceRange = 220;
    int damageReductionPerBouncePct = 25;

    auto operator<=>(const BattleConductionConfig&) const = default;
};

struct BattleAttackFollowUpConfig
{
    int count{};
    int strengthPct{};
};

struct BattleAttackTagConfig
{
    struct Melee
    {
        int travelDecayPct = 30;
        int strengthenedInterval = 3;
        int strengthenedStrengthPct = 200;
        int splashRadius = 200;
        int guardFrames = 45;
        int guardReductionPct = 20;

        constexpr bool guardEnabled() const { return guardFrames > 0 && guardReductionPct > 0; }
    } melee;

    struct Ranged
    {
        int travelDecayPct = 30;
        BattleAttackFollowUpConfig ultimateFollowUp{3, 35};
    } ranged;

    struct Fan
    {
        int travelDecayPct = 30;
        int normalTravelPct = 100;
        int ultimateTravelPct = 150;
        float slope = 0.36f;
    } fan;

    struct Ring
    {
        int travelDecayPct = 80;
        int travelPct = 100;
        int normalSpeedPct = 80;
        int ultimateBonusPct = 30;
        double extraReachTiles = 1.0;
    } ring;

    struct Chain
    {
        int travelDecayPct = 30;
        int bounceCountOffset = 0;
        int rangeMultiplierPct = 100;
        int falloffMultiplierPct = 100;
        int ultimateExtraBounces = 1;
        int ultimateFalloffMultiplierPct = 60;
        int ultimateOpeningStrengthPct = 130;
    } chain;

    BattleAttackFollowUpConfig areaFollowUp{2, 20};

    constexpr int travelDecayPct(BattleAttackForm form) const
    {
        switch (form)
        {
        case BattleAttackForm::Melee: return melee.travelDecayPct;
        case BattleAttackForm::Ranged: return ranged.travelDecayPct;
        case BattleAttackForm::Fan: return fan.travelDecayPct;
        case BattleAttackForm::Ring: return ring.travelDecayPct;
        case BattleAttackForm::Chain: return chain.travelDecayPct;
        }
        assert(false);
        return 0;
    }

    constexpr BattleAttackFollowUpConfig followUp(BattleAttackForm form, bool ultimate, bool hasAreaHits) const
    {
        if (form == BattleAttackForm::Melee) return {};
        if (form == BattleAttackForm::Ranged && ultimate) return ranged.ultimateFollowUp;
        return hasAreaHits ? areaFollowUp : BattleAttackFollowUpConfig{};
    }
};

inline constexpr bool isBattleWave(BattleAttackForm style)
{
    return style == BattleAttackForm::Fan || style == BattleAttackForm::Ring;
}

inline constexpr int battleAttackTravelPct(const BattleAttackTagConfig& tags, BattleAttackForm form, bool ultimate)
{
    if (form == BattleAttackForm::Fan) return ultimate ? tags.fan.ultimateTravelPct : tags.fan.normalTravelPct;
    if (form == BattleAttackForm::Ring) return tags.ring.travelPct;
    return 100;
}

inline constexpr double battleAttackTravelSpeed(const BattleAttackTagConfig& tags, BattleAttackForm form,
    bool ultimate, double projectileSpeed)
{
    return form == BattleAttackForm::Ring && !ultimate ? projectileSpeed * (tags.ring.normalSpeedPct / 100.0) : projectileSpeed;
}

inline constexpr std::int64_t battleTravelStrength(std::int64_t strength, int decayPct, int frame, int totalFrames)
{
    assert(totalFrames > 0 && frame >= 0 && decayPct >= 0 && decayPct <= 100);
    assert(totalFrames <= std::numeric_limits<int>::max() / 100);
    const int denominator = totalFrames * 100;
    const int numerator = denominator - std::min(frame, totalFrames) * decayPct;
    // Split into quotient and remainder first to avoid overflow when multiplying fixed-point damage by the full numerator.
    return (strength / denominator) * numerator + (strength % denominator) * numerator / denominator;
}

inline constexpr BattleConductionConfig battleChainDelivery(const BattleAttackTagConfig::Chain& tags,
    const BattleConductionConfig& skill, bool ultimate)
{
    const int ultimateFalloffPct = ultimate ? tags.ultimateFalloffMultiplierPct : 100;
    return {
        std::max(0, skill.bounceCount + tags.bounceCountOffset) + (ultimate ? tags.ultimateExtraBounces : 0),
        std::max(1, (skill.bounceRange * tags.rangeMultiplierPct + 50) / 100),
        std::min(100, (skill.damageReductionPerBouncePct * tags.falloffMultiplierPct * ultimateFalloffPct + 5000) / 10000),
    };
}
}
