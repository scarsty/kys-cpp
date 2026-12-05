#pragma once

#include <array>

namespace KysChess
{
enum Id : int
{
    EFT_HEAL = 0,
    EFT_HIT_1 = 37,
    EFT_HIT_2 = 35,
    EFT_HIT_3 = 11,
    EFT_HIT_4 = 12,
    EFT_HIT_5 = 14,
    EFT_SHIELD_BLAST = 96,
    EFT_DEATH_BLAST = 54,
    EFT_BLOCK = 211,
    EFT_EVADE = 212,
    EFT_AREA_FIRE = 213,
    EFT_AREA_SAND = 214,
    EFT_AREA_WARD = 215,
    EFT_CUE_POSITIVE = 216,
    EFT_CUE_CLEANSE = 217,
    EFT_CUE_SWORD = 218,
    EFT_CUE_GUARDIAN = 219,
    EFT_CUE_FIRE = 220,
    EFT_QI_PROJECTILE = 221,
    EFT_QI_IMPACT = 222,
    EFT_QI_CAST = 223,
    EFT_PALM_PROJECTILE = 224,
    EFT_PALM_CAST = 225,
    EFT_MERIDIAN_PROJECTILE = 226,
    EFT_MERIDIAN_IMPACT = 227,
    EFT_MERIDIAN_CAST = 228,
    EFT_PALM_IMPACT = 229,
    EFT_BLADE_PROJECTILE = 253,
    EFT_MELEE_CONTACT = 329,
    EFT_GROUND_SLAM = 330,
    EFT_SWORD_ERUPTION = 332,
    EFT_TIGER_BLADE = 465,
};

inline constexpr bool isSignatureBattleEffect(int effectId)
{
    return effectId == EFT_QI_PROJECTILE || effectId == EFT_PALM_PROJECTILE
        || effectId == EFT_MERIDIAN_PROJECTILE;
}

inline constexpr bool isMeridianBattleEffect(int effectId)
{
    return effectId == EFT_MERIDIAN_PROJECTILE || effectId == EFT_MERIDIAN_IMPACT
        || effectId == EFT_MERIDIAN_CAST;
}

inline constexpr std::array EFT_HIT = {
    EFT_HIT_1,
    EFT_HIT_2,
    EFT_HIT_3,
    EFT_HIT_4,
    EFT_HIT_5,
};

inline constexpr std::array EFT_ALL = {
    EFT_HEAL,
    EFT_HIT_1,
    EFT_HIT_2,
    EFT_HIT_3,
    EFT_HIT_4,
    EFT_HIT_5,
    EFT_SHIELD_BLAST,
    EFT_DEATH_BLAST,
    EFT_BLOCK,
    EFT_EVADE,
    EFT_AREA_FIRE,
    EFT_AREA_SAND,
    EFT_AREA_WARD,
    EFT_CUE_POSITIVE,
    EFT_CUE_CLEANSE,
    EFT_CUE_SWORD,
    EFT_CUE_GUARDIAN,
    EFT_CUE_FIRE,
    EFT_QI_PROJECTILE,
    EFT_QI_IMPACT,
    EFT_QI_CAST,
    EFT_PALM_PROJECTILE,
    EFT_PALM_CAST,
    EFT_MERIDIAN_PROJECTILE,
    EFT_MERIDIAN_IMPACT,
    EFT_MERIDIAN_CAST,
    EFT_PALM_IMPACT,
    EFT_BLADE_PROJECTILE,
    EFT_MELEE_CONTACT,
    EFT_GROUND_SLAM,
    EFT_SWORD_ERUPTION,
    EFT_TIGER_BLADE,
};

} // namespace KysChess
