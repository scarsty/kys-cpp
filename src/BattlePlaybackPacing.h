#pragma once

#include <cassert>

enum class BattlePlaybackStep
{
    HitStop,
    SlowMotionWait,
    AdvanceCombat,
};

class BattlePlaybackPacing
{
public:
    void startHitStop(int freezeUpdates, int slowCombatFrames)
    {
        assert(freezeUpdates >= 0);
        assert(slowCombatFrames >= 0);
        freezeUpdatesRemaining_ = freezeUpdates;
        slowCombatFramesRemaining_ = slowCombatFrames;
        updatesUntilCombat_ = SlowMotionInterval;
    }

    BattlePlaybackStep advance()
    {
        if (freezeUpdatesRemaining_ > 0)
        {
            --freezeUpdatesRemaining_;
            return BattlePlaybackStep::HitStop;
        }
        if (slowCombatFramesRemaining_ > 0)
        {
            if (--updatesUntilCombat_ > 0)
            {
                return BattlePlaybackStep::SlowMotionWait;
            }
            --slowCombatFramesRemaining_;
            updatesUntilCombat_ = SlowMotionInterval;
        }
        return BattlePlaybackStep::AdvanceCombat;
    }

    bool active() const
    {
        return frozen() || slowMotionActive();
    }

    bool frozen() const { return freezeUpdatesRemaining_ > 0; }

    bool slowMotionActive() const { return slowCombatFramesRemaining_ > 0; }

private:
    // 停格結束後，每四次播放更新推進一個戰鬥幀；節奏從效果開始時計算。
    static constexpr int SlowMotionInterval = 4;
    int freezeUpdatesRemaining_{ };
    int slowCombatFramesRemaining_{ };
    int updatesUntilCombat_{ };
};
