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
};

// 細長指勁共用呈現規則，各自保留白金與青玉色素材。
inline constexpr bool usesSharedQiProjectile(int magicId)
{
    return magicId == 17 || magicId == 49;
}

inline constexpr bool usesModernBattleEffect(int magicId)
{
    return usesSharedQiProjectile(magicId) || magicId == 22;
}

inline constexpr bool isMeridianBattleEffect(int effectId)
{
    return effectId == EFT_MERIDIAN_PROJECTILE || effectId == EFT_MERIDIAN_IMPACT
        || effectId == EFT_MERIDIAN_CAST;
}

inline constexpr int battleProjectileEffectId(int magicId, int legacyEffectId)
{
    if (magicId == 17) return EFT_QI_PROJECTILE;
    if (magicId == 49) return EFT_MERIDIAN_PROJECTILE;
    return magicId == 22 ? EFT_PALM_PROJECTILE : legacyEffectId;
}

inline constexpr int battleCastEffectId(int magicId, int legacyEffectId)
{
    if (magicId == 17) return EFT_QI_CAST;
    if (magicId == 49) return EFT_MERIDIAN_CAST;
    return magicId == 22 ? EFT_PALM_CAST : legacyEffectId;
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
};

} // namespace KysChess
