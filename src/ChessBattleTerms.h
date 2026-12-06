#pragma once

#include <cstdint>
#include <cstdlib>
#include <format>
#include <string>

namespace KysChess::BattleTerms
{
inline constexpr char projectileCounter[] = "彈道回擊";
inline constexpr char projectileCounterChance[] = "彈道回擊機率";
inline constexpr char skillDamageReturn[] = "武功傷害返還";
inline constexpr char skillDamageReturnRatio[] = "武功傷害返還比例";
inline constexpr int battleTicksPerSecond = 60;

inline std::string formatBattleSecondsValue(int ticks)
{
    const bool negative = ticks < 0;
    const std::int64_t magnitude = std::abs(static_cast<std::int64_t>(ticks));
    const std::int64_t centiseconds = (magnitude * 100 + battleTicksPerSecond / 2) / battleTicksPerSecond;
    const std::int64_t whole = centiseconds / 100;
    const std::int64_t frac = centiseconds % 100;
    const char* sign = negative && centiseconds > 0 ? "-" : "";
    if (frac == 0)
    {
        return std::format("{}{}", sign, whole);
    }
    if (frac % 10 == 0)
    {
        return std::format("{}{}.{}", sign, whole, frac / 10);
    }
    return std::format("{}{}.{:02}", sign, whole, frac);
}

inline std::string formatBattleSeconds(int ticks)
{
    return formatBattleSecondsValue(ticks) + "秒";
}

inline std::string formatSignedBattleSeconds(int ticks)
{
    if (ticks > 0)
    {
        return "+" + formatBattleSeconds(ticks);
    }
    return formatBattleSeconds(ticks);
}

inline std::string formatBattleSecondsFixed2(int ticks)
{
    const bool negative = ticks < 0;
    const std::int64_t magnitude = std::abs(static_cast<std::int64_t>(ticks));
    const std::int64_t centiseconds = (magnitude * 100 + battleTicksPerSecond / 2) / battleTicksPerSecond;
    const std::int64_t whole = centiseconds / 100;
    const std::int64_t frac = centiseconds % 100;
    const char* sign = negative && centiseconds > 0 ? "-" : "";
    return std::format("{}{}.{:02}秒", sign, whole, frac);
}
}
