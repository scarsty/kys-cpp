#ifndef KYS_SRC_BATTLE_BATTLE_CAST_LIFECYCLE_H
#define KYS_SRC_BATTLE_BATTLE_CAST_LIFECYCLE_H

#include "../ChessBattleEffectTypes.h"

#include <compare>
#include <cstdint>
#include <map>
#include <memory_resource>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace KysChess::Battle
{

using ::KysChess::CastPropagationPolicy;

template <typename Tag>
class StrongId
{
public:
    constexpr StrongId() = default;

    constexpr explicit StrongId(std::uint64_t value) : value_(value)
    {
    }

    constexpr bool valid() const { return value_ != 0; }

    constexpr explicit operator bool() const { return valid(); }

    constexpr std::uint64_t value() const { return value_; }

    auto operator<=>(const StrongId&) const = default;

private:
    std::uint64_t value_{ };
};

using BattleCastId = StrongId<struct BattleCastIdTag>;
using BattleAttackId = StrongId<struct BattleAttackIdTag>;
using BattleCastWorkId = StrongId<struct BattleCastWorkIdTag>;

using SharedHitGroupId = int;

enum class CastOriginKind
{
    Normal,
    Ultimate,
    FreeRepeat,
    CopiedAttack,
    BorrowedEffect,
    Echo,
    RescueCounter,
    Reflection,
    AssistedAttack,
};

enum class BattleAttackOriginKind
{
    Initial,
    CastDerived,
    Bounce,
    FollowUp,
    Echo,
    Scripted,
    Reflection,
};

struct BattleCastProvenance
{
    BattleCastId rootCastId;
    BattleCastId castId;
    std::optional<BattleCastId> parentCastId;
    int sourceUnitId = -1;
    int magicId = -1;
    bool ultimate = false;
    CastOriginKind origin = CastOriginKind::Normal;
    // Cast-level default policy; individual attacks may override this in their provenance below.
    CastPropagationPolicy propagation = CastPropagationPolicy::SourceRules;

    bool valid() const { return rootCastId.valid() && castId.valid(); }
};

struct BattlePendingAttackProvenance
{
    BattleCastProvenance cast;
    // Effective policy for this attack; need not match the cast's default policy.
    CastPropagationPolicy propagation = CastPropagationPolicy::SourceRules;
    BattleAttackOriginKind origin = BattleAttackOriginKind::CastDerived;
    std::optional<BattleAttackId> parentAttackId;
    int attackOrdinal{ };
    bool rootAttack = false;
    bool mainProjectile = true;
    SharedHitGroupId sharedHitGroupId{ };

    bool valid() const { return cast.valid(); }
};

struct BattleAttackProvenance
{
    BattleCastProvenance cast;
    // Effective policy for this attack; need not match the cast's default policy.
    CastPropagationPolicy propagation = CastPropagationPolicy::SourceRules;
    BattleAttackOriginKind origin = BattleAttackOriginKind::CastDerived;
    BattleAttackId attackId;
    std::optional<BattleAttackId> parentAttackId;
    int attackOrdinal{ };
    bool rootAttack = false;
    bool mainProjectile = true;
    SharedHitGroupId sharedHitGroupId{ };
    // Resolved on hit; melee splash splits potency first, then caps the proc multiplier at 1x.
    std::int64_t hitPotencyBasisPoints = 10'000;

    double hitProcChancePct(std::optional<int> baseChancePct) const;

    bool valid() const { return cast.valid() && attackId.valid(); }
};

BattleAttackProvenance completeAttackProvenance(
    const BattlePendingAttackProvenance& pending,
    BattleAttackId attackId);
BattleAttackId battleAttackIdFromRuntimeId(int runtimeAttackId);

enum class CastWorkKind
{
    CommitBarrier,
    QueuedAttack,
    LiveAttack,
    ChildCast,
    DelayedEffectCommand,
};

enum class AttackFinishReason
{
    SpentOnHit,
    Expired,
    TargetLost,
    ProjectileCleared,
    ChainEnded,
    NoBounceTarget,
    ExplicitlyCancelled,
    BattleEnded,
    ReflectedAtHit,
};

struct CastWorkToken
{
    BattleCastWorkId id;
    BattleCastId castId;

    bool valid() const { return id.valid() && castId.valid(); }
};

struct CastWorkResult
{
    std::optional<AttackFinishReason> attackFinishReason;

    static CastWorkResult attackFinished(AttackFinishReason reason)
    {
        return { reason };
    }
};

struct CastAttackAggregate
{
    BattleAttackId attackId;
    int attackOrdinal{ };
    std::set<int> hitUnitIds;
    int highestActualHpDamage{ };
    std::int64_t totalActualHpDamage{ };
    std::optional<AttackFinishReason> finishReason;
};

struct CastAggregate
{
    std::set<int> distinctHitUnitIds;
    int highestActualHpDamage{ };
    std::int64_t totalActualHpDamage{ };
    std::map<int, CastAttackAggregate> attacksByOrdinal;
};

enum class BattleCastTerminalReason
{
    Settled,
    PlannedCastCancelled,
    BattleEnded,
};

struct BattleCastRuntime
{
    BattleCastProvenance provenance;
    int outstandingWork{ };
    CastAggregate aggregate;
    bool cancelledBeforeCommit = false;
    bool grantedMeleeGuard{};
    bool continuationDispatched = false;
    bool settlementQueued = false;
    bool settledDispatched = false;
    std::optional<int> continuationFrame;
    std::optional<int> settledFrame;
    std::optional<int> cancelledFrame;
    std::optional<BattleCastTerminalReason> terminalReason;
};

struct BattleRootCastRequest
{
    int sourceUnitId = -1;
    int magicId = -1;
    bool ultimate = false;
    CastOriginKind origin = CastOriginKind::Normal;
    CastPropagationPolicy propagation = CastPropagationPolicy::SourceRules;
};

struct BattleChildCastRequest
{
    int sourceUnitId = -1;
    int magicId = -1;
    bool ultimate = false;
    CastOriginKind origin = CastOriginKind::FreeRepeat;
    CastPropagationPolicy propagation = CastPropagationPolicy::SuppressUltimateRules;
};

struct BattleCastStart
{
    BattleCastProvenance provenance;
    CastWorkToken commitBarrier;
};

struct BattleAttackReservationRequest
{
    std::optional<BattleAttackId> parentAttackId;
    std::optional<BattleAttackOriginKind> origin;
    bool rootAttack = false;
    bool mainProjectile = true;
    SharedHitGroupId sharedHitGroupId{ };
    std::optional<CastPropagationPolicy> propagation;
};

struct BattleAttackReservation
{
    BattlePendingAttackProvenance provenance;
    CastWorkToken work;
};

enum class BattleCastLifecycleEventType
{
    CastContinuation,
    CastSettled,
};

struct BattleCastLifecycleEvent
{
    BattleCastLifecycleEventType type = BattleCastLifecycleEventType::CastContinuation;
    BattleCastProvenance provenance;
    CastAggregate aggregate;
    int dispatchFrame{ };
};

struct BattleCastWorkSnapshot
{
    CastWorkToken token;
    CastWorkKind kind = CastWorkKind::CommitBarrier;
    std::optional<BattleAttackId> attackId;
    std::optional<int> attackOrdinal;
};

struct BattleCastSnapshot
{
    BattleCastRuntime runtime;
    int nextAttackOrdinal{ };
    bool rootAttackReserved = false;
    std::optional<CastWorkToken> parentChildWork;
    bool continuationWindowOpen = false;
};

enum class BattleCastLifecycleTerminalState
{
    Running,
    BattleEnded,
};

struct BattleCastLifecycleSnapshot
{
    BattleCastLifecycleTerminalState terminalState = BattleCastLifecycleTerminalState::Running;
    std::optional<int> battleEndedFrame;
    std::uint64_t nextCastId = 1;
    std::uint64_t nextWorkId = 1;
    std::vector<BattleCastSnapshot> activeCasts;
    std::vector<BattleCastRuntime> retiredCasts;
    std::vector<BattleCastWorkSnapshot> work;
};

// Value boundary for prediction covering all executable state; report history is held separately by lifecycle.
class BattleCastExecutionState
{
public:
    BattleCastExecutionState() = default;

    BattleCastExecutionState(
        const BattleCastExecutionState& source,
        std::pmr::memory_resource* memoryResource) : nextCastId_(source.nextCastId_),
                                                     nextWorkId_(source.nextWorkId_),
                                                     casts_(source.casts_, memoryResource),
                                                     work_(source.work_, memoryResource),
                                                     liveAttackWork_(source.liveAttackWork_, memoryResource),
                                                     battleEndedFrame_(source.battleEndedFrame_)
    {
    }

private:
    friend class BattleCastLifecycle;

    struct WorkRecord
    {
        CastWorkToken token;
        CastWorkKind kind = CastWorkKind::CommitBarrier;
        std::optional<BattleAttackId> attackId;
        std::optional<int> attackOrdinal;
    };

    struct RuntimeRecord
    {
        BattleCastRuntime runtime;
        int nextAttackOrdinal{ };
        bool rootAttackReserved = false;
        std::optional<CastWorkToken> parentChildWork;
        bool continuationWindowOpen = false;
    };

    std::uint64_t nextCastId_ = 1;
    std::uint64_t nextWorkId_ = 1;
    std::pmr::map<BattleCastId, RuntimeRecord> casts_;
    std::pmr::map<BattleCastWorkId, WorkRecord> work_;
    std::pmr::map<BattleAttackId, BattleCastWorkId> liveAttackWork_;
    std::optional<int> battleEndedFrame_;
};

class BattleCastLifecycle
{
public:
    BattleCastLifecycle() = default;

    explicit BattleCastLifecycle(BattleCastExecutionState execution) : execution_(std::move(execution))
    {
    }

    const BattleCastExecutionState& executionState() const { return execution_; }

    BattleCastStart beginRootCast(const BattleRootCastRequest& request);
    BattleCastStart beginChildCast(
        BattleCastId parentCastId,
        const BattleChildCastRequest& request);
    void cancelPlannedCast(const BattleCastStart& start, int frame);
    // Attacks and cross-frame queues should complete their tokens first; this cancels remaining work and permanently discards events.
    void cancelOutstandingForBattleEnd(int frame);

    BattleAttackReservation reserveAttack(
        BattleCastId castId,
        const BattleAttackReservationRequest& request = { });
    CastWorkToken reserveDelayedEffectCommand(BattleCastId castId);
    void transferToLiveAttack(CastWorkToken token, BattleAttackId attackId);
    void completeWork(CastWorkToken token, CastWorkResult result = { });

    void recordHit(const BattleAttackProvenance& provenance, int targetUnitId);
    bool tryGrantMeleeGuard(BattleCastId castId);
    void recordActualHpDamage(
        const BattleAttackProvenance& provenance,
        int targetUnitId,
        int actualHpDamage);

    std::vector<BattleCastLifecycleEvent> drainReadyEvents(int dispatchFrame);

    const BattleCastRuntime& runtime(BattleCastId castId) const;
    int outstandingWork(BattleCastId castId) const;
    CastWorkKind workKind(CastWorkToken token) const;
    bool containsCast(BattleCastId castId) const;
    std::size_t activeCastCount() const;
    std::size_t trackedWorkCount() const;
    BattleCastLifecycleSnapshot snapshot() const;

private:
    using WorkRecord = BattleCastExecutionState::WorkRecord;
    using RuntimeRecord = BattleCastExecutionState::RuntimeRecord;

    BattleCastId allocateCastId();
    CastWorkToken reserveWork(BattleCastId castId, CastWorkKind kind);
    RuntimeRecord& requireRuntime(BattleCastId castId);
    const RuntimeRecord& requireRuntime(BattleCastId castId) const;
    WorkRecord& requireWork(CastWorkToken token);
    const WorkRecord& requireWork(CastWorkToken token) const;
    void assertMayCreateTrackedWork(const RuntimeRecord& record) const;
    void completeParentChildWork(RuntimeRecord& child);
    void recordAttackWorkFinished(
        RuntimeRecord& cast,
        const WorkRecord& work,
        AttackFinishReason reason);
    void retireCast(BattleCastId castId);

    BattleCastExecutionState execution_;
    std::vector<BattleCastRuntime> retiredCasts_;
};

}    // namespace KysChess::Battle

#endif // KYS_SRC_BATTLE_BATTLE_CAST_LIFECYCLE_H
