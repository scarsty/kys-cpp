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
        slowMotionInterval_ = SlowMotionInterval;
        endingHoldUpdatesRemaining_ = {};
        ending_ = false;
    }

    void startBattleEnd()
    {
        // 最後接觸短停、完整受力收尾、最後定格；沿用死亡近拍及其開關。
        startHitStop(4, 24);
        slowMotionInterval_ = 2;
        updatesUntilCombat_ = slowMotionInterval_;
        endingHoldUpdatesRemaining_ = 12;
        ending_ = true;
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
            updatesUntilCombat_ = slowMotionInterval_;
            return BattlePlaybackStep::AdvanceCombat;
        }
        if (endingHoldUpdatesRemaining_ > 0)
        {
            --endingHoldUpdatesRemaining_;
            return BattlePlaybackStep::HitStop;
        }
        return BattlePlaybackStep::AdvanceCombat;
    }

    bool active() const
    {
        return frozen() || slowMotionActive() || endingHoldUpdatesRemaining_ > 0;
    }

    bool frozen() const { return freezeUpdatesRemaining_ > 0; }

    bool slowMotionActive() const { return slowCombatFramesRemaining_ > 0; }
    bool ending() const { return ending_; }

private:
    // 停格結束後，每四次播放更新推進一個戰鬥幀；節奏從效果開始時計算。
    static constexpr int SlowMotionInterval = 4;
    int freezeUpdatesRemaining_{ };
    int slowCombatFramesRemaining_{ };
    int updatesUntilCombat_{ };
    int slowMotionInterval_ = SlowMotionInterval;
    int endingHoldUpdatesRemaining_{};
    bool ending_{};
};
