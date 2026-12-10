#ifndef KYS_SRC_BATTLE_PLAYBACK_PACING_H
#define KYS_SRC_BATTLE_PLAYBACK_PACING_H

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
        // Brief hitstop on the final impact, full knockback settle, then final freeze; reuses death zoom and its toggle.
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
    // After hitstop ends, advance one battle frame every four playback ticks; cadence starts when the effect begins.
    static constexpr int SlowMotionInterval = 4;
    int freezeUpdatesRemaining_{ };
    int slowCombatFramesRemaining_{ };
    int updatesUntilCombat_{ };
    int slowMotionInterval_ = SlowMotionInterval;
    int endingHoldUpdatesRemaining_{};
    bool ending_{};
};

#endif // KYS_SRC_BATTLE_PLAYBACK_PACING_H
