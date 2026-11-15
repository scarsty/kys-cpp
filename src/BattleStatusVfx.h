#pragma once

#include "BattleWugongVfx.h"
#include "ChessBattleEffectTypes.h"

#include <array>
#include <map>
#include <span>

namespace KysChess::Battle { struct BattleRuntimeUnitRecord; }

struct BattleStatusVfxUnit
{
    int unitId = -1;
    bool alive = true;
    std::array<int, static_cast<size_t>(KysChess::BattleStatusKind::Count)> marks{};
    int shield{};
    int statusShield{};
    int staggerShield{};
};

BattleStatusVfxUnit snapshotBattleStatusVfx(const KysChess::Battle::BattleRuntimeUnitRecord& record);

class BattleStatusVfx
{
public:
    void clear();
    void synchronize(int frame, std::span<const BattleStatusVfxUnit> units,
        std::span<const KysChess::Battle::BattleLogEvent> events);
    std::vector<BattleVfxSprite> sprites(int unitId) const;

private:
    enum class Cue { Applied, Tick, Removed, Guard, Break, Heal, Cleanse, Mana };
    struct Pulse
    {
        Cue cue{};
        KysChess::BattleStatusKind kind{};
        int start{};
    };
    struct Unit
    {
        BattleStatusVfxUnit current;
        std::vector<Pulse> pulses;
    };
    void pulse(Unit& unit, Cue cue, KysChess::BattleStatusKind kind = {});
    int frame_ = -1;
    std::map<int, Unit> units_;
};
