#ifndef KYS_SRC_BATTLE_LOG_VIEW_MODEL_H
#define KYS_SRC_BATTLE_LOG_VIEW_MODEL_H

#include "battle/BattlePresentation.h"

#include <cstdint>
#include <string>
#include <vector>

enum class BattleLogEntryTone
{
    Neutral,
    Ally,
    Enemy,
    System
};

enum class BattleLogEntryCategory
{
    Any,
    Damage,
    Heal,
    Status,
    Cast,
    Lifecycle,
    BattleEnd
};

struct BattleLogEntryView
{
    std::uint64_t sequence{ };
    BattleLogEntryTone tone = BattleLogEntryTone::Neutral;
    BattleLogEntryCategory category = BattleLogEntryCategory::Status;
    int sourceId = -1;
    int targetId = -1;
    int sourceTeam = -1;
    int targetTeam = -1;
    std::vector<KysChess::Battle::BattleLogTextSegment> segments;

    std::string plainText() const
    {
        std::string text;
        for (const auto& segment : segments)
        {
            text += segment.text;
        }
        return text;
    }
};

struct BattleLogRoleFilterRow
{
    int id = -1;
    std::string name;
    int team{};
    int damageDealt = 0;
    int damageTaken = 0;
    int kills = 0;
    int hpRemaining{};
    int maxHp{};
    bool dead{};
};

struct BattleLogViewModel
{
    bool live{};
    bool paused{};
    bool finished{};
    std::string title;
    std::string resultText;
    int totalFrames{};
    int omittedEntries = 0;
    std::vector<BattleLogRoleFilterRow> allies;
    std::vector<BattleLogRoleFilterRow> enemies;
    std::vector<BattleLogEntryView> entries;
};

struct BattleLogFilter
{
    int allyUnitId = -1;
    int enemyUnitId = -1;
    BattleLogEntryCategory category = BattleLogEntryCategory::Any;
};

#endif // KYS_SRC_BATTLE_LOG_VIEW_MODEL_H
