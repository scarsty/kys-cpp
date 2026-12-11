#ifndef KYS_SRC_BATTLE_STATUS_VFX_H
#define KYS_SRC_BATTLE_STATUS_VFX_H

#include "BattleWugongVfx.h"
#include "ChessBattleEffectTypes.h"

#include <array>
#include <map>
#include <memory_resource>
#include <optional>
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
    void advanceTo(int frame);
    void synchronize(int frame, std::span<const BattleStatusVfxUnit> units,
        std::span<const KysChess::Battle::BattleLogEvent> events,
        std::span<const KysChess::Battle::BattleVisualEvent> visualEvents);
    std::pmr::vector<BattleVfxSprite> sprites(int unitId,
        std::pmr::memory_resource* memory = std::pmr::get_default_resource()) const;
    static bool handlesRoleEffect(const KysChess::Battle::BattleVisualEvent& event);

private:
    enum class Cue { Applied, Tick, Removed, Guard, Break, Heal, Cleanse, Mana, Positive, Sword, Guardian, Fire };
    struct Appearance
    {
        BattleCommonVfx clip{};
        Pointf offset;
        float scale{};
        size_t channel{};
        int priority{};
        int durationFrames{};
        int repeatDelayFrames{};
    };
    struct Pulse
    {
        Cue cue{};
        int start{};
    };
    struct Unit
    {
        BattleStatusVfxUnit current;
        // Retain all event categories, but render at most one primary cue plus an independent heal so four layers never stack over a unit.
        std::array<std::optional<Pulse>, 4> pulses;
        std::array<int, 12> nextAllowedFrames{};
    };
    static Appearance appearance(Cue cue);
    static std::optional<Cue> roleEffectCue(const KysChess::Battle::BattleVisualEvent& event);
    void pulse(Unit& unit, Cue cue);
    int frame_ = -1;
    std::map<int, Unit> units_;
};

#endif // KYS_SRC_BATTLE_STATUS_VFX_H
