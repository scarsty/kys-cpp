#ifndef KYS_SRC_BATTLE_BATTLE_OUTCOME_H
#define KYS_SRC_BATTLE_BATTLE_OUTCOME_H

#include <cstdint>

namespace KysChess::Battle
{

enum class BattleOutcome : std::uint8_t
{
    InProgress,
    PlayerVictory,
    PlayerDefeat,
    Timeout,
};

inline constexpr bool hasDefeatProgressionSemantics(BattleOutcome outcome)
{
    return outcome == BattleOutcome::PlayerDefeat || outcome == BattleOutcome::Timeout;
}

}

#endif // KYS_SRC_BATTLE_BATTLE_OUTCOME_H
