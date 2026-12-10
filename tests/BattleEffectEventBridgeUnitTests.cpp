#include "EffectCommandTestHelpers.h"
#include "battle/BattleEffectEventBridge.h"
#include "battle/BattleEffectCommandSystem.h"
#include "battle/BattleDamageSystem.h"
#include "battle/BattleRuntimeUnits.h"
#include "BattleCoreTestHelpers.h"
#include "ChessGameplayEffect.h"

#include <yaml-cpp/yaml.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <memory_resource>
#include <ranges>
#include <set>
#include <utility>
#include <variant>
#include <vector>

using namespace KysChess;
using namespace KysChess::Battle;

namespace
{

BattleRuntimeUnitRecord runtimeUnit(
    int id,
    int team,
    int hp,
    int maxHp,
    int mp = 100,
    int maxMp = 100)
{
    BattleRuntimeUnitRecord record;
    record.core.id = id;
    record.core.team = team;
    record.core.alive = hp > 0;
    record.core.vitals = { hp, maxHp, mp, maxMp };
    record.core.stats = { 120 + id, 40 + id, 30 + id };
    record.core.motion.position = Pointf{ static_cast<float>(id * 10), 0.0f };
    record.core.star = id;
    return record;
}

BattleRuntimeState runtimeWithTwoUnits()
{
    BattleRuntimeState runtime;
    runtime.gridTransform.tileWidth = 32.0;
    // Runtime snapshots must not inherit append order as selector order.
    runtime.units.append(runtimeUnit(2, 1, 90, 100));
    runtime.units.append(runtimeUnit(1, 0, 100, 100));
    return runtime;
}

EffectSourceBinding binding(EffectSourceKind kind, int sourceId, int ownerUnitId, int sourceTeam)
{
    return {
        .kind = kind,
        .sourceId = sourceId,
        .ownerUnitId = ownerUnitId,
        .sourceTeam = sourceTeam,
    };
}

template<class Action>
EffectAction action(Action value)
{
    return { EffectActionValue{ std::move(value) } };
}

EffectRule resourceRule(
    std::uint64_t id,
    EffectEvent event,
    int amount,
    EffectNumberBase base = EffectNumberBase::Constant)
{
    ChangeResourceAction resource;
    resource.resource = BattleResource::Shield;
    resource.kind = ResourceChangeKind::Grant;
    resource.amount.base = base;
    resource.amount.flat = amount;
    if (base != EffectNumberBase::Constant)
    {
        resource.amount.percent = 100;
    }

    EffectRule rule;
    rule.id = EffectRuleId{ id };
    rule.event = event;
    rule.selector.kind = event == EffectEvent::DamageResolved
        ? EffectSelectorKind::TransactionTarget
        : EffectSelectorKind::Self;
    rule.actions.push_back(action(std::move(resource)));
    return rule;
}

BattleAttackProvenance attackProvenance(const BattleCastProvenance& cast)
{
    return {
        .cast = cast,
        .propagation = cast.propagation,
        .origin = BattleAttackOriginKind::Initial,
        .attackId = BattleAttackId(91),
        .attackOrdinal = 0,
        .rootAttack = true,
        .mainProjectile = true,
    };
}

BattleCastProvenance ultimateCast(std::uint64_t id, int magicId = 43)
{
    return {
        .rootCastId = BattleCastId(id),
        .castId = BattleCastId(id),
        .sourceUnitId = 1,
        .magicId = magicId,
        .ultimate = true,
        .origin = CastOriginKind::Ultimate,
        .propagation = CastPropagationPolicy::SourceRules,
    };
}

EffectRule borrowRule(std::uint64_t id = 1)
{
    BorrowEffectRulesAction borrow;
    borrow.sourceUnits.kind = EffectSelectorKind::Enemies;
    borrow.sourceUnits.tieBreak = EffectTieBreak::BattleRandom;
    borrow.sourceCount.base = EffectNumberBase::SourceStar;
    borrow.sourceCount.percent = 50;
    borrow.sourceCount.rounding = EffectRounding::Ceil;
    borrow.sourceCount.minimum = 1;
    borrow.sourceCount.maximum = 2;
    borrow.filter.allowedActionCategories = {
        BorrowedRuleActionCategory::ResourceChange,
    };
    borrow.propagation = CastPropagationPolicy::BorrowedUltimateRules;

    EffectRule rule;
    rule.id = EffectRuleId{ id };
    rule.event = EffectEvent::CastPlanned;
    rule.selector.kind = EffectSelectorKind::Self;
    rule.actions.push_back(action(StateMachineAction{ std::move(borrow) }));
    return rule;
}

std::shared_ptr<const StatusBehaviorDefinition> trueQiBehavior(EffectNumber amount)
{
    DealDamageAction damage;
    damage.amount = std::move(amount);
    damage.kind = BattleDamageKind::Pure;
    EffectRule rule;
    rule.id = EffectRuleId{ 1 };
    rule.event = EffectEvent::HitBeforeDamage;
    rule.observation = EffectObservationScope::StatusHolderEventSource;
    rule.selector.kind = EffectSelectorKind::HitTarget;
    rule.actions.push_back(action(damage));
    auto behavior = std::make_shared<StatusBehaviorDefinition>();
    behavior->rules.push_back(std::move(rule));
    return behavior;
}

std::shared_ptr<const StatusBehaviorDefinition> trueQiBehavior(int damagePerLayer)
{
    EffectNumber amount;
    amount.flat = damagePerLayer;
    amount.statusScale = StatusNumberScale::PerContributionLayer;
    return trueQiBehavior(std::move(amount));
}

EffectRule trueQiApplicationRule(std::uint64_t id, int layers, int limit)
{
    ApplyStatusAction status;
    status.status = BattleStatusKind::TrueQi;
    status.quantity = AddStatusLayers{ layers, limit };
    status.behavior = trueQiBehavior(9);
    EffectRule rule;
    rule.id = EffectRuleId{ id };
    rule.event = EffectEvent::HitBeforeDamage;
    rule.selector.kind = EffectSelectorKind::HitTarget;
    rule.actions.push_back(action(std::move(status)));
    return rule;
}

std::vector<int> resourceAmounts(const BattleEffectDispatchResult& result)
{
    std::vector<int> amounts;
    for (const auto& command : result.commands)
    {
        if (const auto* resource = std::get_if<ChangeResourceEffectCommand>(&command.value))
        {
            amounts.push_back(resource->resolvedAmount());
        }
    }
    std::ranges::sort(amounts);
    return amounts;
}

EffectRule afflictedShieldRule()
{
    std::vector<GameplayEffect> effects;
    std::vector<EffectRule> rules;
    std::uint64_t nextRuleId{};
    REQUIRE(parseGameplayEffects(YAML::Load(
        "[{類型: 命中負面敵人護盾, 生命百分比: 5, 護盾上限百分比: 20}]"),
        effects, rules, nextRuleId, "負面護盾測試"));
    REQUIRE(rules.size() == 1);
    return rules.front();
}

}  // namespace

TEST_CASE("Afflicted hit shields accept harmful statuses applied by other allies",
          "[battle][effect][bridge][afflicted-shield]")
{
    const auto status = GENERATE(BattleStatusKind::Poison, BattleStatusKind::Bleed,
        BattleStatusKind::Stun, BattleStatusKind::MpBlocked, BattleStatusKind::ColdPoison,
        BattleStatusKind::WitheredBone);
    auto runtime = runtimeWithTwoUnits();
    runtime.units.requireCore(1).vitals = {1000, 1000, 100, 100};
    runtime.effectRules.append(binding(EffectSourceKind::Combo, 7, 1, 0), afflictedShieldRule());
    const auto owner = makeEffectUnitSnapshot(runtime, runtime.units.require(1));
    auto enemy = makeEffectUnitSnapshot(runtime, runtime.units.require(2));
    enemy.statusDetails.push_back({.state = status, .sourceUnitId = 9});
    auto deadEnemy = enemy;
    deadEnemy.alive = false;
    deadEnemy.hp = 0;
    const auto result = BattleEffectEventBridge{}.dispatch(runtime,
        {.frame = 1, .eventOrdinal = 1, .ownerUnitId = 1}, EffectEvent::DamageResolved,
        DamageResultEventData{
            .origin = EffectAttackDamageOrigin{attackProvenance(ultimateCast(1))},
            .attackerBefore = owner,
            .defenderBefore = enemy,
            .defenderAfter = deadEnemy,
            .finalHpDamage = enemy.hp,
            .damageKind = BattleDamageKind::Skill,
            .killed = true});
    REQUIRE(result.commands.size() == 1);
    CHECK(result.commands.front().metadata.targetUnitId == 1);
    BattleEffectCommandSystem{}.reduce(runtime, result.commands);
    CHECK(runtime.units.requireCore(1).shield == 50);
    CHECK(runtime.units.requireCore(1).vitals.hp == 1000);
    CHECK(runtime.units.requireCore(2).shield == 0);
}

TEST_CASE("Afflicted hit shields trigger once per cast and replenish their own capped pool",
          "[battle][effect][bridge][afflicted-shield]")
{
    auto runtime = runtimeWithTwoUnits();
    runtime.units.requireCore(1).vitals = {1000, 1000, 100, 100};
    runtime.units.requireCore(1).shield = 300;
    runtime.units.append(runtimeUnit(3, 1, 100, 100));
    runtime.units.append(runtimeUnit(4, 0, 1000, 1000));
    runtime.units.require(2).status.effects.setFrames(BattleStatusKind::MpBlocked, 60);
    runtime.units.require(3).status.effects.setFrames(BattleStatusKind::Stun, 60);
    const auto rule = afflictedShieldRule();
    for (const int id : {1, 4})
        runtime.effectRules.append(binding(EffectSourceKind::Combo, 7, id, 0), rule);
    BattleEffectEventBridge bridge;
    const auto hit = [&](std::uint64_t castId, int targetId = 2, int attackerId = 1)
    {
        auto cast = ultimateCast(castId);
        cast.sourceUnitId = attackerId;
        const auto enemy = makeEffectUnitSnapshot(runtime, runtime.units.require(targetId));
        const auto result = bridge.dispatch(runtime,
            {.frame = 1, .eventOrdinal = castId, .ownerUnitId = attackerId}, EffectEvent::DamageResolved,
            DamageResultEventData{
                .origin = EffectAttackDamageOrigin{attackProvenance(cast)},
                .attackerBefore = makeEffectUnitSnapshot(runtime, runtime.units.require(attackerId)),
                .defenderBefore = enemy,
                .defenderAfter = enemy,
                .resolvedDamage = 20,
                .shieldAbsorbed = 20,
                .damageKind = BattleDamageKind::Physical});
        BattleEffectCommandSystem{}.reduce(runtime, result.commands);
        return result;
    };
    CHECK(hit(1).commands.size() == 1);
    CHECK(runtime.units.requireCore(1).shield == 350);
    CHECK(hit(1).commands.empty());
    CHECK(hit(1, 3).commands.empty());
    CHECK(runtime.units.requireCore(1).shield == 350);
    CHECK(hit(2, 2, 4).commands.size() == 1);
    CHECK(runtime.units.requireCore(4).shield == 50);
    for (const auto castId : {3, 4, 5, 6}) hit(castId);
    CHECK(runtime.units.requireCore(1).shield == 500);

    auto defenderDamage = runtime.units.require(1).damageState(0);
    const auto defense = BattleDamageSystem{}.resolveDefense(defenderDamage, { .damage = 70 });
    CHECK(defense.shieldAbsorbed == 70);
    runtime.units.writeDamageUnit(defenderDamage);
    CHECK(runtime.units.requireCore(1).shield == 430);
    hit(7);
    CHECK(runtime.units.requireCore(1).shield == 480);
    hit(8);
    CHECK(runtime.units.requireCore(1).shield == 500);

    auto removal = hit(9).commands;
    REQUIRE(removal.size() == 1);
    auto& remove = std::get<ChangeResourceEffectCommand>(removal.front().value);
    remove.kind = ResourceChangeKind::Remove;
    remove.amount = 1000;
    remove.sourceShieldMaxHpPct.reset();
    BattleEffectCommandSystem{}.reduce(runtime, removal);
    CHECK(runtime.units.requireCore(1).shield == 0);
    hit(10);
    CHECK(runtime.units.requireCore(1).shield == 50);
    CHECK(runtime.units.requireCore(4).shield == 50);
    bridge.dispatch(runtime, {.frame = 2, .eventOrdinal = 11, .ownerUnitId = 1},
        EffectEvent::CastSettled, CastAggregateEventData{.provenance = ultimateCast(10)});
    CHECK(runtime.effectRules.activationEvaluationCount(
        binding(EffectSourceKind::Combo, 7, 1, 0), rule.id, BattleCastId{10}, 1) == 0);
}

TEST_CASE("Afflicted hit shields ignore clean targets, friendly hits, blocked hits and periodic damage",
          "[battle][effect][bridge][afflicted-shield]")
{
    auto runtime = runtimeWithTwoUnits();
    runtime.units.requireCore(1).vitals = {1000, 1000, 100, 100};
    runtime.units.require(2).status.effects.setFrames(BattleStatusKind::MpBlocked, 60);
    runtime.effectRules.append(binding(EffectSourceKind::Combo, 7, 1, 0), afflictedShieldRule());
    const auto owner = makeEffectUnitSnapshot(runtime, runtime.units.require(1));
    const auto enemy = makeEffectUnitSnapshot(runtime, runtime.units.require(2));
    DamageResultEventData damage{
        .origin = EffectAttackDamageOrigin{attackProvenance(ultimateCast(1))},
        .attackerBefore = owner,
        .defenderBefore = enemy,
        .defenderAfter = enemy,
        .finalHpDamage = 10,
        .damageKind = BattleDamageKind::Skill};
    BattleEffectEventBridge bridge;
    const auto dispatch = [&](const auto& payload)
    {
        return bridge.dispatch(runtime, {.frame = 1, .eventOrdinal = 1, .ownerUnitId = 1},
            EffectEvent::DamageResolved, payload);
    };
    auto clean = damage;
    clean.defenderBefore.statusDetails.clear();
    CHECK(dispatch(clean).commands.empty());
    clean.defenderBefore.statusDetails.push_back({.state = BattleStatusKind::TrueQi});
    CHECK(dispatch(clean).commands.empty());
    auto blocked = damage;
    blocked.blocked = true;
    CHECK(dispatch(blocked).commands.empty());
    auto friendly = damage;
    friendly.defenderBefore.team = 0;
    CHECK(dispatch(friendly).commands.empty());
    auto received = damage;
    received.attackerBefore = enemy;
    received.defenderBefore = owner;
    CHECK(dispatch(received).commands.empty());
    for (const auto kind : {BattleDamageKind::Poison, BattleDamageKind::Bleed, BattleDamageKind::Effect})
    {
        auto periodic = damage;
        periodic.origin = EffectEnvironmentDamageOrigin{};
        periodic.damageKind = kind;
        CHECK(dispatch(periodic).commands.empty());
    }
    // 同次出招先碰到不合資格的目標，不會消耗稍後有效命中的觸發。
    const auto qualifying = dispatch(damage);
    REQUIRE(qualifying.commands.size() == 1);
    BattleEffectCommandSystem{}.reduce(runtime, qualifying.commands);
    CHECK(runtime.units.requireCore(1).shield == 50);
}

TEST_CASE("Dispatch prediction copies the complete execution state without retired report history",
          "[battle][effect][bridge][prediction]")
{
    auto runtime = runtimeWithTwoUnits();
    auto& lifecycle = runtime.castLifecycle;
    const auto retired = lifecycle.beginRootCast({ .sourceUnitId = 1, .magicId = 43 });
    lifecycle.completeWork(retired.commitBarrier);
    REQUIRE(lifecycle.drainReadyEvents(1).size() == 1);
    REQUIRE(lifecycle.drainReadyEvents(2).size() == 1);

    const auto root = lifecycle.beginRootCast({ .sourceUnitId = 1, .magicId = 43 });
    const auto attack = lifecycle.reserveAttack(root.provenance.castId);
    const auto attackId = BattleAttackId{ 91 };
    lifecycle.transferToLiveAttack(attack.work, attackId);
    const auto provenance = completeAttackProvenance(attack.provenance, attackId);
    lifecycle.recordHit(provenance, 2);
    lifecycle.recordActualHpDamage(provenance, 2, 17);
    const auto child = lifecycle.beginChildCast(
        root.provenance.castId, { .sourceUnitId = 1, .magicId = 43 });
    lifecycle.completeWork(root.commitBarrier);

    std::array<std::byte, 16 * 1024> buffer;
    std::pmr::monotonic_buffer_resource memory(
        buffer.data(), buffer.size(), std::pmr::null_memory_resource());
    auto prediction = BattleEffectCommandSystem::copyDispatchState(runtime, &memory);
    auto& predicted = prediction.castLifecycle;
    const auto copied = predicted.snapshot();
    CHECK(copied.retiredCasts.empty());
    CHECK(lifecycle.snapshot().retiredCasts.size() == 1);
    REQUIRE(copied.activeCasts.size() == 2);
    CHECK(predicted.outstandingWork(root.provenance.castId) == 2);
    CHECK(predicted.outstandingWork(child.provenance.castId) == 1);
    CHECK(predicted.workKind(attack.work) == CastWorkKind::LiveAttack);
    CHECK(predicted.runtime(root.provenance.castId).aggregate.totalActualHpDamage == 17);
    CHECK(copied.nextCastId == lifecycle.snapshot().nextCastId);
    CHECK(copied.nextWorkId == lifecycle.snapshot().nextWorkId);

    predicted.completeWork(attack.work, CastWorkResult::attackFinished(AttackFinishReason::SpentOnHit));
    predicted.completeWork(child.commitBarrier);
    for (int frame = 3; frame <= 6; ++frame)
    {
        REQUIRE(predicted.drainReadyEvents(frame).size() == 1);
    }
    CHECK(predicted.activeCastCount() == 0);
    CHECK(predicted.trackedWorkCount() == 0);
    CHECK(predicted.snapshot().retiredCasts.size() == 2);
    CHECK(lifecycle.snapshot().retiredCasts.size() == 1);
    CHECK(lifecycle.activeCastCount() == 2);
    CHECK(lifecycle.trackedWorkCount() == 3);

    lifecycle.cancelOutstandingForBattleEnd(10);
    const auto ended = BattleEffectCommandSystem::copyDispatchState(runtime).castLifecycle.snapshot();
    CHECK(ended.terminalState == BattleCastLifecycleTerminalState::BattleEnded);
    CHECK(ended.battleEndedFrame == 10);
    CHECK(ended.activeCasts.empty());
    CHECK(ended.work.empty());
    CHECK(ended.retiredCasts.empty());
}

TEST_CASE("BattleRuntimeEffects snapshots include active typed core attributes",
          "[battle][effect][snapshot]")
{
    auto runtime = runtimeWithTwoUnits();
    ModifyAttributeAction buff;
    buff.attribute = BattleAttribute::Attack;
    buff.operation = AttributeOperation::FlatAdd;
    buff.amount.flat = 30;
    buff.durationFrames = 20;
    buff.stack = EffectStackPolicy::Refresh;

    EffectCommand command;
    command.metadata.binding = binding(EffectSourceKind::Magic, 16, 1, 0);
    command.metadata.ruleId = EffectRuleId{ 1 };
    command.metadata.event = EffectEvent::UltimateCommitted;
    command.metadata.targetUnitId = 1;
    command.value = prepareModifyAttribute(buff, 30);
    BattleEffectCommandSystem().reduce(runtime, KysChess::Battle::Test::commandFixture(command, { .frame = 5 }));

    runtime.movement.frame = 6;
    const auto snapshot = makeEffectUnitSnapshot(runtime, runtime.units.require(1));
    CHECK(snapshot.attack == runtime.units.requireCore(1).stats.attack + 30);
    const auto snapshots = makeEffectUnitSnapshots(runtime);
    for (const auto& batched : snapshots)
    {
        const auto single = makeEffectUnitSnapshot(runtime, runtime.units.require(batched.id));
        CHECK(batched.attack == single.attack);
        CHECK(batched.maxHp == single.maxHp);
    }
}

TEST_CASE("Full effect snapshots route persistent magic IDs to their owners and exclude borrowed aliases",
          "[battle][effect][snapshot][magic]")
{
    auto runtime = runtimeWithTwoUnits();
    BattleActionPlanSeed plan;
    plan.normalSkill.id = 6;
    plan.ultimateSkill.id = 5;
    runtime.units.require(1).setActionPlan(std::move(plan));
    const auto rule = resourceRule(1, EffectEvent::UltimateCommitted, 10);
    const auto ownMagic = binding(EffectSourceKind::Magic, 43, 1, 0);
    runtime.effectRules.append(ownMagic, rule);
    runtime.effectRules.append(ownMagic, resourceRule(2, EffectEvent::UltimateCommitted, 20));
    runtime.effectRules.append(binding(EffectSourceKind::Magic, 16, 2, 1), rule);
    runtime.effectRules.append(binding(EffectSourceKind::Equipment, 91, 1, 0), rule);
    runtime.effectRules.append(binding(EffectSourceKind::Magic, 99, -1, 0), rule);
    const std::array sourceIds{ 2 };
    BorrowedRuleFilter filter;
    filter.allowedActionCategories = { BorrowedRuleActionCategory::ResourceChange };
    const auto aliases = runtime.effectRules.bindBorrowedUltimateRules(
        BattleCastId(1), 1, 0, sourceIds, filter,
        CastPropagationPolicy::BorrowedUltimateRules);
    REQUIRE(aliases.size() == 1);

    const auto snapshots = makeEffectUnitSnapshots(runtime);
    REQUIRE(snapshots.size() == 2);
    CHECK(snapshots[0].id == 1);
    CHECK(snapshots[0].magicIds == std::pmr::vector<int>{ 5, 6, 43 });
    CHECK(snapshots[1].id == 2);
    CHECK(snapshots[1].magicIds == std::pmr::vector<int>{ 16 });
    for (const auto& snapshot : snapshots)
    {
        CHECK(snapshot.magicIds == makeEffectUnitSnapshot(
            runtime, runtime.units.require(snapshot.id)).magicIds);
    }
}

TEST_CASE("Effect snapshot collections use the supplied resource and value copies outlive it",
          "[battle][effect][snapshot][allocator]")
{
    auto runtime = runtimeWithTwoUnits();
    BattleActionPlanSeed plan;
    plan.normalSkill.id = 6;
    plan.ultimateSkill.id = 5;
    auto& record = runtime.units.require(1);
    record.setActionPlan(std::move(plan));
    record.comboFacts.addMember(13);
    record.comboFacts.addMember(12);
    record.comboFacts.addMember(12);
    record.comboFacts.addApplied(12);
    record.status.effects.statuses.push_back({
        .kind = BattleStatusKind::SevenStarMark,
        .sourceUnitId = 2,
        .remainingFrames = 30,
        .stacks = 3,
    });

    EffectUnitSnapshot saved;
    {
        std::array<std::byte, 4096> buffer{};
        std::pmr::monotonic_buffer_resource memory(
            buffer.data(), buffer.size(), std::pmr::null_memory_resource());
        auto snapshots = makeEffectUnitSnapshots(runtime, &memory);
        CHECK(snapshots.get_allocator().resource() == &memory);
        const auto& snapshot = snapshots.front();
        CHECK(snapshot.magicIds.get_allocator().resource() == &memory);
        CHECK(snapshot.comboIds.get_allocator().resource() == &memory);
        CHECK(snapshot.statusDetails.get_allocator().resource() == &memory);
        saved = snapshot;
        auto copied = snapshot;
        CHECK(copied.magicIds.get_allocator().resource() == std::pmr::get_default_resource());
        CHECK(copied.comboIds.get_allocator().resource() == std::pmr::get_default_resource());
        CHECK(copied.statusDetails.get_allocator().resource() == std::pmr::get_default_resource());
    }
    CHECK(saved.magicIds == std::pmr::vector<int>{ 5, 6 });
    CHECK(saved.comboIds == std::pmr::vector<int>{ 12, 13 });
    CHECK(saved.stackCount(BattleStatusKind::SevenStarMark) == 3);

    const auto owned = BattleEffectEventBridge().makeEvent(
        runtime, { .frame = 1, .eventOrdinal = 1, .ownerUnitId = 1 },
        EffectEvent::FrameAdvanced, FrameTickEventData{ .deltaFrames = 1 });
    static_assert(!std::is_move_constructible_v<BattleEffectOwnedEvent>);
    const auto* owner = owned.context().scope.owner;
    record.core.vitals.hp = 23;
    record.comboFacts.addApplied(99);
    {
        const auto nested = BattleEffectEventBridge().makeEvent(
            runtime, { .frame = 1, .eventOrdinal = 2, .ownerUnitId = 1 },
            EffectEvent::FrameAdvanced, FrameTickEventData{ .deltaFrames = 1 });
        CHECK(nested.context().scope.owner->hp == 23);
        CHECK(nested.context().scope.owner->comboIds == std::pmr::vector<int>{ 12, 13, 99 });
        CHECK(owned.context().scope.owner == owner);
        CHECK(owner->hp == 100);
        CHECK(owner->comboIds == std::pmr::vector<int>{ 12, 13 });
    }
    CHECK(owned.context().scope.owner == owner);
    CHECK(owner->usesMagic(6));
}

TEST_CASE("Owned events preserve snapshots when the stack arena overflows",
          "[battle][effect][snapshot][allocator]")
{
    BattleRuntimeState runtime;
    runtime.gridTransform.tileWidth = 32.0;
    for (int id = 256; id > 0; --id)
    {
        auto record = runtimeUnit(id, id % 2, 90, 100);
        record.comboFacts.addMember(id);
        runtime.units.append(std::move(record));
    }
    EffectUnitSnapshot saved;
    {
        const auto event = BattleEffectEventBridge().makeEvent(
            runtime, { .frame = 1, .eventOrdinal = 1, .ownerUnitId = 256 },
            EffectEvent::FrameAdvanced, FrameTickEventData{ .deltaFrames = 1 });
        const auto view = event.context().header.battle;
        REQUIRE(view.units().size() == 256);
        CHECK(view.units().front().id == 1);
        CHECK(view.units().back().id == 256);
        runtime.units.requireCore(256).vitals.hp = 1;
        saved = *view.findUnit(256);
    }
    CHECK(saved.hp == 90);
    CHECK(saved.comboIds == std::pmr::vector<int>{ 256 });
}

TEST_CASE("BattleEffectEventBridge orders a status behavior between its producer and the next rule",
          "[battle][effect][bridge][status][ordering]")
{
    auto runtime = runtimeWithTwoUnits();
    const auto source = binding(EffectSourceKind::Magic, 43, 1, 0);
    runtime.effectRules.append(source, resourceRule(10, EffectEvent::HitBeforeDamage, 11));
    runtime.effectRules.append(source, resourceRule(20, EffectEvent::HitBeforeDamage, 33));
    REQUIRE(runtime.effectRules.rules().size() == 2);

    auto behavior = trueQiBehavior(22);

    auto& effects = runtime.units.require(1).status.effects;
    effects.statuses.push_back({
        .kind = BattleStatusKind::TrueQi,
        .producer = StatusProducerKey{ source, EffectRuleId{ 10 }, 0 },
        .producerFamily = StatusProducerFamilyKey{
            source.kind,
            source.sourceId,
            source.ownerUnitId,
            EffectRuleId{ 10 },
            0,
        },
        .behavior = behavior,
        .behaviorRuntime = { EffectRuleRuntimeState{} },
        .sourceUnitId = 1,
        .stacks = 1,
        .origin = BattleStatusEffectOrigin{
            source,
            EffectRuleId{ 10 },
            runtime.effectRules.rules()[0].order,
        },
        .appliedSequence = effects.nextStatusSequence++,
    });

    const auto provenance = attackProvenance(ultimateCast(1, 43));
    const auto result = BattleEffectEventBridge().dispatch(
        runtime,
        { .frame = 1, .eventOrdinal = 1, .ownerUnitId = 1 },
        EffectEvent::HitBeforeDamage,
        HitEventData{
            .provenance = provenance,
            .targetUnitId = 2,
            .originalTargetUnitId = 2,
            .damageKind = BattleDamageKind::Skill,
        });

    REQUIRE(result.commands.size() == 3);
    CHECK(std::get<ChangeResourceEffectCommand>(result.commands[0].value).resolvedAmount() == 11);
    CHECK(result.commands[0].metadata.executionLane == EffectExecutionLane::Configured);
    CHECK(result.commands[0].metadata.ruleOrder == runtime.effectRules.rules()[0].order);

    CHECK(std::get<DealDamageEffectCommand>(result.commands[1].value).amount == 22);
    CHECK(result.commands[1].metadata.executionLane == EffectExecutionLane::StatusBehavior);
    CHECK(result.commands[1].metadata.ruleOrder == runtime.effectRules.rules()[0].order);
    CHECK(result.commands[1].metadata.producerActionOrder == 0);
    CHECK(result.commands[1].metadata.behaviorRuleOrder == 0);
    REQUIRE(result.commands[1].metadata.statusContribution);
    CHECK(result.commands[1].metadata.statusContribution->appliedSequence
        == effects.statuses.front().appliedSequence);

    CHECK(std::get<ChangeResourceEffectCommand>(result.commands[2].value).resolvedAmount() == 33);
    CHECK(result.commands[2].metadata.executionLane == EffectExecutionLane::Configured);
    CHECK(result.commands[2].metadata.ruleOrder == runtime.effectRules.rules()[1].order);
    CHECK(result.commands[0].metadata.commandOrdinal == 0);
    CHECK(result.commands[1].metadata.commandOrdinal == 1);
    CHECK(result.commands[2].metadata.commandOrdinal == 2);
}

TEST_CASE("BattleEffectEventBridge preserves hit positions during status liveness reduction",
          "[battle][effect][bridge][status][liveness][area]")
{
    auto runtime = runtimeWithTwoUnits();
    const auto source = binding(EffectSourceKind::Magic, 43, 1, 0);
    const auto application = trueQiApplicationRule(10, 1, 1);
    EffectCommand status;
    status.metadata.binding = source;
    status.metadata.ruleId = application.id;
    status.metadata.targetUnitId = 1;
    status.value = KysChess::Battle::Test::statusApplication(
        std::get<ApplyStatusAction>(application.actions.front().value));
    BattleEffectCommandSystem().reduce(runtime, KysChess::Battle::Test::commandFixture(status, { .frame = 0 }));

    CreateAreaAction area;
    area.shape = AreaShape::Circle;
    runtime.units.requireCore(1).star = 3;
    area.radiusTiles = {.base = EffectNumberBase::SourceStar, .flat = 2, .percent = 300};
    area.anchor = AreaAnchor::HitPosition;
    area.durationFrames = {.base = EffectNumberBase::SourceStar, .flat = 40, .percent = 2000};
    area.sourceDeath = AreaSourceDeathPolicy::PersistUntilExpiry;
    area.merge = AreaMergePolicy::RefreshSameSource;
    AreaModifier modifier;
    modifier.kind = AreaModifierKind::Attribute;
    modifier.relation = EffectTeamFilter::Enemy;
    modifier.attribute = BattleAttribute::Speed;
    modifier.amount.flat = -25;
    modifier.overlap = AreaOverlapPolicy::KeepStrongest;
    area.modifiers.push_back(modifier);
    EffectRule rule;
    rule.id = EffectRuleId{ 20 };
    rule.event = EffectEvent::HitBeforeDamage;
    rule.selector.kind = EffectSelectorKind::HitTarget;
    rule.actions.push_back(action(area));
    runtime.effectRules.append(source, rule);

    const Pointf contactPosition{ 120.0f, 240.0f };
    const auto provenance = attackProvenance(ultimateCast(1, 43));
    const auto result = BattleEffectEventBridge().dispatch(
        runtime,
        { .frame = 7, .eventOrdinal = 1, .ownerUnitId = 1 },
        EffectEvent::HitBeforeDamage,
        HitEventData{
            .provenance = provenance,
            .targetUnitId = 2,
            .originalTargetUnitId = 2,
            .contactPosition = contactPosition,
            .damageKind = BattleDamageKind::Skill,
        });

    REQUIRE(result.commands.size() == 2);
    CHECK(runtime.areas.areas.empty());
    CHECK(runtime.units.require(1).status.effects.statuses.front().stacks == 1);
    const auto found = std::ranges::find_if(result.commands, [](const auto& command)
    {
        return std::holds_alternative<CreateAreaEffectCommand>(command.value);
    });
    REQUIRE(found != result.commands.end());
    CHECK(found->execution.frame == 7);
    REQUIRE(found->execution.attack);
    CHECK(found->execution.attack->attackId == provenance.attackId);
    CHECK(found->execution.attack->cast.castId == provenance.cast.castId);
    CHECK(found->execution.attack->propagation == provenance.propagation);
    runtime.units.requireCore(2).motion.position = { 800.0f, 900.0f };
    runtime.movement.frame = 50;
    BattleEffectCommandSystem().reduce(runtime, *found);
    REQUIRE(runtime.areas.areas.size() == 1);
    CHECK(runtime.areas.areas.front().anchor.fixedPosition.x == contactPosition.x);
    CHECK(runtime.areas.areas.front().anchor.fixedPosition.y == contactPosition.y);
    CHECK(runtime.areas.areas.front().expiresFrameExclusive == 107);
    CHECK(runtime.areas.areas.front().geometry.radiusTiles == 11);
}

TEST_CASE("BattleEffectEventBridge uses reducer-equivalent protection state for status liveness",
          "[battle][effect][bridge][status][liveness][protection]")
{
    auto runtime = runtimeWithTwoUnits();
    const auto configured = binding(EffectSourceKind::Combo, 1, 1, 0);

    ChangeResourceAction grantStatusShield;
    grantStatusShield.resource = BattleResource::StatusShield;
    grantStatusShield.kind = ResourceChangeKind::Grant;
    grantStatusShield.amount.flat = 60;
    EffectRule protectionRule;
    protectionRule.id = EffectRuleId{ 1 };
    protectionRule.event = EffectEvent::HitBeforeDamage;
    protectionRule.selector.kind = EffectSelectorKind::HitTarget;
    protectionRule.actions.push_back(action(grantStatusShield));
    runtime.effectRules.append(configured, protectionRule);

    ChangeResourceAction oldBehaviorShield;
    oldBehaviorShield.resource = BattleResource::Shield;
    oldBehaviorShield.kind = ResourceChangeKind::Grant;
    oldBehaviorShield.amount.flat = 99;
    EffectRule oldBehaviorRule;
    oldBehaviorRule.id = EffectRuleId{ 2 };
    oldBehaviorRule.event = EffectEvent::HitBeforeDamage;
    oldBehaviorRule.observation = EffectObservationScope::StatusHolderEventTarget;
    oldBehaviorRule.selector.kind = EffectSelectorKind::StatusHolder;
    oldBehaviorRule.actions.push_back(action(oldBehaviorShield));
    auto oldBehavior = std::make_shared<StatusBehaviorDefinition>();
    oldBehavior->rules.push_back(oldBehaviorRule);

    ApplyStatusAction replacement;
    replacement.status = BattleStatusKind::SevenStarMark;
    replacement.quantity = SetStatusMarks{ 1 };
    replacement.durationFrames = 30;
    replacement.reapplication = StatusReapplicationPolicy::Implicit;
    replacement.behavior = Test::sevenStarStatusBehavior();
    EffectRule replacementRule;
    replacementRule.id = EffectRuleId{ 2 };
    replacementRule.event = EffectEvent::HitBeforeDamage;
    replacementRule.selector.kind = EffectSelectorKind::HitTarget;
    replacementRule.actions.push_back(action(replacement));
    runtime.effectRules.append(configured, replacementRule);

    auto& effects = runtime.units.require(2).status.effects;
    effects.statuses.push_back({
        .kind = BattleStatusKind::SevenStarMark,
        .producer = StatusProducerKey{ configured, EffectRuleId{ 2 }, 0 },
        .producerFamily = StatusProducerFamilyKey{
            configured.kind,
            configured.sourceId,
            configured.ownerUnitId,
            EffectRuleId{ 2 },
            0,
        },
        .familyLocalLimit = 1,
        .behavior = oldBehavior,
        .behaviorRuntime = { EffectRuleRuntimeState{} },
        .sourceUnitId = 1,
        .remainingFrames = 150,
        .maximumFrames = 150,
        .stacks = 1,
        .origin = BattleStatusEffectOrigin{
            configured,
            EffectRuleId{ 2 },
            runtime.effectRules.rules().back().order,
        },
        .appliedSequence = effects.nextStatusSequence++,
    });

    const auto cast = ultimateCast(1, 39);
    auto dispatched = BattleEffectEventBridge().dispatch(
        runtime,
        { .frame = 1, .eventOrdinal = 1, .ownerUnitId = 1 },
        EffectEvent::HitBeforeDamage,
        HitEventData{
            .provenance = attackProvenance(cast),
            .targetUnitId = 2,
            .originalTargetUnitId = 2,
            .damageKind = BattleDamageKind::Skill,
        });

    REQUIRE(dispatched.commands.size() == 3);
    CHECK(std::get<ChangeResourceEffectCommand>(
        dispatched.commands.front().value).resource
        == BattleResource::StatusShield);
    CHECK(std::holds_alternative<ApplyStatusEffectCommand>(
        dispatched.commands[1].value));
    CHECK(std::get<ChangeResourceEffectCommand>(
        dispatched.commands.back().value).resolvedAmount() == 99);

    const auto reduced = BattleEffectCommandSystem().reduce(runtime, dispatched.commands);
    REQUIRE(reduced.entries.size() == 3);
    const auto& blocked = std::get<BattleStatusApplyEffectResult>(
        reduced.entries[1].value);
    CHECK(blocked.status.outcome == BattleStatusApplyOutcome::BlockedByStatusShield);
    REQUIRE(effects.statuses.size() == 1);
    CHECK(effects.statuses.front().appliedSequence == 1);
    CHECK(runtime.units.requireCore(2).shield == 99);
}

TEST_CASE("BattleEffectEventBridge aggregates poison before reducer-backed status liveness",
          "[battle][effect][bridge][status][poison][aggregation][liveness]")
{
    auto runtime = runtimeWithTwoUnits();
    const auto combo = binding(EffectSourceKind::Combo, 1, 1, 0);
    const auto equipment = binding(EffectSourceKind::Equipment, 2, 1, 0);
    const auto poisonRule = [](std::uint64_t id)
    {
        ApplyStatusAction poison;
        poison.status = BattleStatusKind::Poison;
        poison.durationFrames = 40;
        poison.quantity = SetStatusTriggerCharges{ 1 };
        poison.reapplication = StatusReapplicationPolicy::KeepHigherDamage;
        poison.poisonSameEventMerge = PoisonSameEventMerge::SumDamagePercent;
        poison.behavior = Test::poisonStatusBehavior(10);

        EffectRule rule;
        rule.id = EffectRuleId{ id };
        rule.event = EffectEvent::HitBeforeDamage;
        rule.selector.kind = EffectSelectorKind::HitTarget;
        rule.actions.push_back(action(std::move(poison)));
        return rule;
    };
    runtime.effectRules.append(combo, poisonRule(1));
    runtime.effectRules.append(equipment, poisonRule(2));

    ChangeResourceAction oldBehaviorShield;
    oldBehaviorShield.resource = BattleResource::Shield;
    oldBehaviorShield.kind = ResourceChangeKind::Grant;
    oldBehaviorShield.amount.flat = 99;
    EffectRule oldBehaviorRule;
    oldBehaviorRule.id = EffectRuleId{ 91 };
    oldBehaviorRule.event = EffectEvent::HitBeforeDamage;
    oldBehaviorRule.observation = EffectObservationScope::StatusHolderEventTarget;
    oldBehaviorRule.selector.kind = EffectSelectorKind::StatusHolder;
    oldBehaviorRule.actions.push_back(action(oldBehaviorShield));
    auto oldBehavior = std::make_shared<StatusBehaviorDefinition>(
        *Test::poisonStatusBehavior(5));
    oldBehavior->rules.push_back(std::move(oldBehaviorRule));

    const auto oldBinding = binding(EffectSourceKind::Magic, 90, 1, 0);
    auto& effects = runtime.units.require(2).status.effects;
    effects.statusShield = 50;
    effects.statuses.push_back({
        .kind = BattleStatusKind::Poison,
        .producer = StatusProducerKey{ oldBinding, EffectRuleId{ 90 }, 0 },
        .producerFamily = StatusProducerFamilyKey{
            oldBinding.kind,
            oldBinding.sourceId,
            oldBinding.ownerUnitId,
            EffectRuleId{ 90 },
            0,
        },
        .familyLocalLimit = 1,
        .behavior = oldBehavior,
        .behaviorRuntime = std::vector(
            oldBehavior->rules.size(), EffectRuleRuntimeState{}),
        .sourceUnitId = 1,
        .remainingFrames = 90,
        .maximumFrames = 90,
        .stacks = 1,
        .origin = BattleStatusEffectOrigin{
            oldBinding,
            EffectRuleId{ 90 },
            100,
        },
        .appliedSequence = effects.nextStatusSequence++,
    });

    const auto cast = ultimateCast(1, 39);
    const auto dispatched = BattleEffectEventBridge().dispatch(
        runtime,
        { .frame = 1, .eventOrdinal = 1, .ownerUnitId = 1 },
        EffectEvent::HitBeforeDamage,
        HitEventData{
            .provenance = attackProvenance(cast),
            .targetUnitId = 2,
            .originalTargetUnitId = 2,
            .damageKind = BattleDamageKind::Skill,
        });

    REQUIRE(dispatched.commands.size() == 2);
    const auto& aggregated = std::get<ApplyStatusEffectCommand>(
        dispatched.commands.front().value);
    REQUIRE(aggregated.behavior);
    const auto& periodicDamage = std::get<DealDamageAction>(
        aggregated.behavior->rules.front().actions.front().value);
    CHECK(periodicDamage.amount.percent == 20);
    CHECK(std::get<ChangeResourceEffectCommand>(
        dispatched.commands.back().value).resolvedAmount() == 99);

    const auto reduced = BattleEffectCommandSystem().reduce(runtime, dispatched.commands);
    REQUIRE(reduced.entries.size() == 2);
    const auto& blocked = std::get<BattleStatusApplyEffectResult>(
        reduced.entries.front().value);
    CHECK(blocked.status.outcome == BattleStatusApplyOutcome::BlockedByStatusShield);
    CHECK(effects.statusShield == 10);
    REQUIRE(effects.statuses.size() == 1);
    CHECK(effects.statuses.front().appliedSequence == 1);
    CHECK(runtime.units.requireCore(2).shield == 99);
}

TEST_CASE("A status created during dispatch becomes active on the next matching event",
          "[battle][effect][bridge][status][snapshot][liveness]")
{
    auto runtime = runtimeWithTwoUnits();
    const auto source = binding(EffectSourceKind::Magic, 43, 1, 0);
    auto applicationRule = trueQiApplicationRule(10, 1, 10);
    applicationRule.selector.kind = EffectSelectorKind::Self;
    runtime.effectRules.append(source, applicationRule);

    const auto provenance = attackProvenance(ultimateCast(1, 43));
    const auto dispatchHit = [&](std::uint64_t eventOrdinal)
    {
        return BattleEffectEventBridge().dispatch(
            runtime,
            { .frame = 1, .eventOrdinal = eventOrdinal, .ownerUnitId = 1 },
            EffectEvent::HitBeforeDamage,
            HitEventData{
                .provenance = provenance,
                .targetUnitId = 2,
                .originalTargetUnitId = 2,
                .damageKind = BattleDamageKind::Skill,
            });
    };

    const auto first = dispatchHit(1);
    REQUIRE(first.commands.size() == 1);
    REQUIRE(std::holds_alternative<ApplyStatusEffectCommand>(first.commands.front().value));
    CHECK(std::ranges::none_of(first.commands, [](const auto& command)
    {
        return std::holds_alternative<DealDamageEffectCommand>(command.value);
    }));
    BattleEffectCommandSystem().reduce(runtime, first.commands);
    REQUIRE(runtime.units.require(1).status.effects.has(BattleStatusKind::TrueQi));

    const auto second = dispatchHit(2);
    CHECK(std::ranges::count_if(second.commands, [](const auto& command)
    {
        return std::holds_alternative<ApplyStatusEffectCommand>(command.value);
    }) == 1);
    CHECK(std::ranges::count_if(second.commands, [](const auto& command)
    {
        return std::holds_alternative<DealDamageEffectCommand>(command.value);
    }) == 1);
}

TEST_CASE("Status numbers bind application inputs but keep event inputs live until one final rounding",
          "[battle][effect][bridge][status][number][binding][rounding]")
{
    auto runtime = runtimeWithTwoUnits();
    runtime.units.requireCore(1).vitals = { 51, 51, 100, 100 };
    runtime.units.requireCore(2).vitals = { 3, 100, 100, 100 };
    const auto source = binding(EffectSourceKind::Magic, 43, 1, 0);

    EffectNumber mixed;
    mixed.base = EffectNumberBase::ApplicationTargetMaxHp;
    mixed.multiplierBase = EffectNumberBase::TargetCurrentHp;
    mixed.percent = 1;
    mixed.minimum = 1;
    mixed.statusScale = StatusNumberScale::PerContributionLayer;
    auto applicationRule = trueQiApplicationRule(10, 2, 10);
    applicationRule.selector.kind = EffectSelectorKind::Self;
    std::get<ApplyStatusAction>(applicationRule.actions.front().value).behavior
        = trueQiBehavior(mixed);
    runtime.effectRules.append(source, applicationRule);

    const auto provenance = attackProvenance(ultimateCast(1, 43));
    const auto dispatchHit = [&](std::uint64_t eventOrdinal)
    {
        return BattleEffectEventBridge().dispatch(
            runtime,
            { .frame = 1, .eventOrdinal = eventOrdinal, .ownerUnitId = 1 },
            EffectEvent::HitBeforeDamage,
            HitEventData{
                .provenance = provenance,
                .targetUnitId = 2,
                .originalTargetUnitId = 2,
                .damageKind = BattleDamageKind::Skill,
            });
    };

    const auto first = dispatchHit(1);
    REQUIRE(first.commands.size() == 1);
    BattleEffectCommandSystem().reduce(runtime, first.commands);
    const auto& stored = runtime.units.require(1).status.effects.statuses;
    REQUIRE(stored.size() == 1);
    REQUIRE(stored.front().behavior);
    const auto& boundNumber = std::get<DealDamageAction>(
        stored.front().behavior->rules.front().actions.front().value).amount;
    CHECK(boundNumber.base == EffectNumberBase::BoundRatio);
    CHECK(boundNumber.boundNumerator == 51);
    CHECK(boundNumber.boundDenominator == 1);
    REQUIRE(boundNumber.multiplierBase);
    CHECK(*boundNumber.multiplierBase == EffectNumberBase::TargetCurrentHp);

    // The stored application maximum remains 51, while current target HP is
    // read from the later event: floor(51 * 5 * 1% * 2 layers) == 5.
    runtime.units.requireCore(1).vitals.maxHp = 99;
    runtime.units.requireCore(2).vitals.hp = 5;
    const auto second = dispatchHit(2);
    const auto damage = std::ranges::find_if(second.commands, [](const auto& command)
    {
        return std::holds_alternative<DealDamageEffectCommand>(command.value);
    });
    REQUIRE(damage != second.commands.end());
    CHECK(std::get<DealDamageEffectCommand>(damage->value).amount == 5);
}

TEST_CASE("BattleEffectEventBridge preserves continuation and settlement payloads",
          "[battle][effect][bridge][lifecycle]")
{
    auto runtime = runtimeWithTwoUnits();
    const auto magic = binding(EffectSourceKind::Magic, 71, 1, 0);
    runtime.effectRules.append(magic, resourceRule(1, EffectEvent::CastContinuation, 11));
    runtime.effectRules.append(magic, resourceRule(2, EffectEvent::CastSettled, 22));

    const auto cast = runtime.castLifecycle.beginRootCast({
        .sourceUnitId = 1,
        .magicId = 71,
        .ultimate = true,
        .origin = CastOriginKind::Ultimate,
    });
    const auto reservation = runtime.castLifecycle.reserveAttack(
        cast.provenance.castId,
        { .rootAttack = true });
    runtime.castLifecycle.completeWork(cast.commitBarrier);
    runtime.castLifecycle.transferToLiveAttack(reservation.work, BattleAttackId(91));
    const auto provenance = attackProvenance(cast.provenance);
    runtime.castLifecycle.recordHit(provenance, 2);
    runtime.castLifecycle.recordActualHpDamage(provenance, 2, 37);
    runtime.castLifecycle.completeWork(
        reservation.work,
        CastWorkResult::attackFinished(AttackFinishReason::SpentOnHit));

    BattleEffectEventBridge bridge;
    const auto continuationEvents = runtime.castLifecycle.drainReadyEvents(runtime.movement.frame);
    REQUIRE(continuationEvents.size() == 1);
    const auto continuation = bridge.makeCastLifecycleEvent(
        runtime,
        { .frame = 12, .eventOrdinal = 1001, .ownerUnitId = 1 },
        continuationEvents.front(),
        {
            .originalTargetUnitId = 2,
            .resourcesBeforeCast = { { 1, 100, 100 }, { 2, 60, 100 } },
        });
    runtime.units.requireCore(1).vitals.hp = 44;
    const auto continuationContext = continuation.context();
    CHECK(continuation.event() == EffectEvent::CastContinuation);
    CHECK(continuationContext.header.eventOrdinal == 1001);
    CHECK(continuationContext.header.owner->id == 1);
    CHECK(continuationContext.header.owner->hp == 100);
    CHECK(continuationContext.header.battle.findUnit(1)->hp == 100);
    CHECK(continuationContext.header.battle.units()[0].id == 1);
    CHECK(continuationContext.header.battle.units()[1].id == 2);
    const auto& continuationPayload =
        std::get<CastAggregateEventData>(continuationContext.payload);
    CHECK(continuationPayload.originalTargetUnitId == 2);
    CHECK(continuationPayload.resourcesBeforeCast.size() == 2);
    CHECK(continuationPayload.aggregate.distinctHitUnitIds == std::set<int>{ 2 });
    CHECK(continuationPayload.aggregate.highestActualHpDamage == 37);
    CHECK(continuationPayload.aggregate.totalActualHpDamage == 37);

    const auto continuationDispatch = bridge.dispatch(runtime, continuation);
    REQUIRE(continuationDispatch.commands.size() == 1);
    CHECK(std::get<ChangeResourceEffectCommand>(
        continuationDispatch.commands.front().value).resolvedAmount() == 11);

    const auto settledEvents = runtime.castLifecycle.drainReadyEvents(runtime.movement.frame);
    REQUIRE(settledEvents.size() == 1);
    const auto settled = bridge.makeCastLifecycleEvent(
        runtime,
        { .frame = 12, .eventOrdinal = 1002, .ownerUnitId = 1 },
        settledEvents.front(),
        {
            .originalTargetUnitId = 2,
            .resourcesBeforeCast = { { 1, 100, 100 }, { 2, 60, 100 } },
        });
    const auto settledContext = settled.context();
    CHECK(settled.event() == EffectEvent::CastSettled);
    CHECK(settledContext.header.eventOrdinal == 1002);
    const auto& settledPayload = std::get<CastAggregateEventData>(settledContext.payload);
    CHECK(settledPayload.provenance.castId == cast.provenance.castId);
    CHECK(settledPayload.aggregate.totalActualHpDamage == 37);

    const auto settledDispatch = bridge.dispatch(runtime, settled);
    REQUIRE(settledDispatch.commands.size() == 1);
    CHECK(std::get<ChangeResourceEffectCommand>(
        settledDispatch.commands.front().value).resolvedAmount() == 22);
}

TEST_CASE("BattleEffectEventBridge converts completed attack damage without guessing pre-state",
          "[battle][effect][bridge][damage]")
{
    auto runtime = runtimeWithTwoUnits();
    runtime.units.requireCore(2).shield = 20;
    const auto attackerBefore = makeEffectUnitSnapshot(runtime, runtime.units.require(1));
    const auto defenderBefore = makeEffectUnitSnapshot(runtime, runtime.units.require(2));

    BattleDamageTransactionInput damage;
    damage.request.attackerUnitId = 1;
    damage.request.defenderUnitId = 2;
    damage.request.baseDamage = 75;
    damage.request.acceptedHit = true;
    damage.request.preResolvedDamage = true;
    damage.request.damageKind = BattleDamageKind::Skill;
    damage.attacker = runtime.units.require(1).damageState(0);
    damage.defender = runtime.units.require(2).damageState(0);
    damage.attackerStatus = runtime.units.require(1).statusDamageState();
    damage.defenderStatus = runtime.units.require(2).statusDamageState();
    const auto transaction = BattleDamageSystem{}.resolveTransaction(damage);
    REQUIRE(transaction.shieldAbsorbed == 20);
    REQUIRE(transaction.finalHpDamage == 55);

    runtime.units.writeDamageUnit(transaction.attacker);
    runtime.units.writeDamageUnit(transaction.defender);
    runtime.units.require(2).writeStatusDamageResult(transaction.defenderStatus);

    const auto matchingMagic = binding(EffectSourceKind::Magic, 79, 1, 0);
    const auto otherMagic = binding(EffectSourceKind::Magic, 80, 1, 0);
    runtime.effectRules.append(
        matchingMagic,
        resourceRule(10, EffectEvent::DamageResolved, 0, EffectNumberBase::FinalHpDamage));
    runtime.effectRules.append(otherMagic, resourceRule(11, EffectEvent::DamageResolved, 999));

    const BattleCastProvenance cast{
        .rootCastId = BattleCastId(7),
        .castId = BattleCastId(7),
        .sourceUnitId = 1,
        .magicId = 79,
        .ultimate = true,
        .origin = CastOriginKind::Ultimate,
    };
    const auto provenance = attackProvenance(cast);
    BattleEffectEventBridge bridge;
    const auto event = bridge.makeDamageResolvedEvent(
        runtime,
        {
            .frame = 21,
            .eventOrdinal = 2001,
            .ownerUnitId = 1,
        },
        transaction,
        EffectAttackDamageOrigin{ provenance },
        {
            .transactionId = 501,
            .attackerBefore = attackerBefore,
            .defenderBefore = defenderBefore,
            .rawDamage = 75,
            .resolvedDamage = 75,
        });

    const auto context = event.context();
    CHECK(context.header.eventOrdinal == 2001);
    const auto& payload = std::get<DamageResultEventData>(context.payload);
    CHECK(payload.transactionId == 501);
    CHECK(payload.attackerBefore->hp == 100);
    CHECK(payload.defenderBefore.hp == 90);
    CHECK(payload.defenderBefore.shield == 20);
    CHECK(payload.defenderAfter.hp == 35);
    CHECK(payload.defenderAfter.shield == 0);
    CHECK(payload.rawDamage == 75);
    CHECK(payload.resolvedDamage == 75);
    CHECK(payload.shieldAbsorbed == 20);
    CHECK(payload.finalHpDamage == 55);
    CHECK_FALSE(payload.blocked);

    const auto dispatched = bridge.dispatch(runtime, event);
    REQUIRE(dispatched.activations.size() == 1);
    CHECK(dispatched.activations.front().binding.sourceId == 79);
    REQUIRE(dispatched.commands.size() == 1);
    const auto& command =
        std::get<ChangeResourceEffectCommand>(dispatched.commands.front().value);
    CHECK(command.resolvedAmount() == 55);
    CHECK(dispatched.commands.front().metadata.targetUnitId == 2);
}

TEST_CASE("BattleEffectEventBridge preserves explicit attackerless damage origins",
          "[battle][effect][bridge][damage]")
{
    auto runtime = runtimeWithTwoUnits();
    const auto defenderBefore = makeEffectUnitSnapshot(runtime, runtime.units.require(2));

    BattleDamageTransactionInput damage;
    damage.request.attackerUnitId = OptionalDamageAttackerUnitId;
    damage.request.defenderUnitId = 2;
    damage.request.baseDamage = 13;
    damage.request.acceptedHit = true;
    damage.request.preResolvedDamage = true;
    damage.attacker.id = OptionalDamageAttackerUnitId;
    damage.defender = runtime.units.require(2).damageState(0);
    damage.defenderStatus = runtime.units.require(2).statusDamageState();
    const auto transaction = BattleDamageSystem{}.resolveTransaction(damage);
    REQUIRE(transaction.finalHpDamage == 13);

    runtime.units.writeDamageUnit(transaction.defender);
    runtime.units.require(2).writeStatusDamageResult(transaction.defenderStatus);
    runtime.effectRules.append(
        binding(EffectSourceKind::Equipment, 81, 2, 1),
        resourceRule(12, EffectEvent::DamageResolved, 0, EffectNumberBase::FinalHpDamage));

    BattleEffectEventBridge bridge;
    const auto event = bridge.makeDamageResolvedEvent(
        runtime,
        { .frame = 22, .eventOrdinal = 2002, .ownerUnitId = 2 },
        transaction,
        EffectEnvironmentDamageOrigin{},
        {
            .transactionId = 502,
            .defenderBefore = defenderBefore,
            .rawDamage = 13,
            .resolvedDamage = 13,
        });

    const auto& payload = std::get<DamageResultEventData>(event.payload());
    CHECK(std::holds_alternative<EffectEnvironmentDamageOrigin>(payload.origin));
    CHECK_FALSE(payload.attackerBefore);
    CHECK(payload.defenderBefore.hp == 90);
    CHECK(payload.defenderAfter.hp == 77);

    const auto dispatched = bridge.dispatch(runtime, event);
    REQUIRE(dispatched.commands.size() == 1);
    CHECK(std::get<ChangeResourceEffectCommand>(
        dispatched.commands.front().value).resolvedAmount() == 13);
    CHECK(dispatched.commands.front().metadata.targetUnitId == 2);
}

TEST_CASE("BattleEffectEventBridge dispatch is deterministically scoped to the specified owner",
          "[battle][effect][bridge][owner]")
{
    auto runtime = runtimeWithTwoUnits();
    const auto ownerOne = binding(EffectSourceKind::Equipment, 301, 1, 0);
    const auto ownerTwo = binding(EffectSourceKind::Equipment, 302, 2, 1);
    runtime.effectRules.append(ownerTwo, resourceRule(20, EffectEvent::FrameAdvanced, 202));
    runtime.effectRules.append(ownerOne, resourceRule(21, EffectEvent::FrameAdvanced, 101));

    BattleEffectEventBridge bridge;
    const auto ownerTwoResult = bridge.dispatch(
        runtime,
        { .frame = 8, .eventOrdinal = 3001, .ownerUnitId = 2 },
        EffectEvent::FrameAdvanced,
        FrameTickEventData{ .deltaFrames = 1, .periodOrdinal = 8 });
    REQUIRE(ownerTwoResult.commands.size() == 1);
    CHECK(ownerTwoResult.commands.front().metadata.binding.ownerUnitId == 2);
    CHECK(ownerTwoResult.commands.front().metadata.binding.sourceId == 302);
    CHECK(ownerTwoResult.commands.front().metadata.targetUnitId == 2);
    CHECK(std::get<ChangeResourceEffectCommand>(
        ownerTwoResult.commands.front().value).resolvedAmount() == 202);

    const auto ownerOneResult = bridge.dispatch(
        runtime,
        { .frame = 8, .eventOrdinal = 3002, .ownerUnitId = 1 },
        EffectEvent::FrameAdvanced,
        FrameTickEventData{ .deltaFrames = 1, .periodOrdinal = 8 });
    REQUIRE(ownerOneResult.commands.size() == 1);
    CHECK(ownerOneResult.commands.front().metadata.binding.ownerUnitId == 1);
    CHECK(ownerOneResult.commands.front().metadata.binding.sourceId == 301);
    CHECK(ownerOneResult.commands.front().metadata.targetUnitId == 1);
    CHECK(std::get<ChangeResourceEffectCommand>(
        ownerOneResult.commands.front().value).resolvedAmount() == 101);
}

TEST_CASE("BattleEffectEventBridge dispatches production bleed behavior on the merged frame path",
          "[battle][effect][bridge][status][bleed][frame]")
{
    auto runtime = runtimeWithTwoUnits();
    auto bleedTarget = runtime.units.require(2).statusDamageState();
    auto applied = BattleDamageSystem{}.applyBleed(
        bleedTarget,
        makeBattleStatusProducerProvenance(
            {
                .kind = EffectSourceKind::Combo,
                .sourceId = 301,
                .ownerUnitId = 1,
            },
            EffectRuleId{ 301 },
            2),
        2,
        3);
    REQUIRE(applied.applied);
    runtime.units.require(2).writeStatusDamageResult(bleedTarget);

    BattleEffectEventBridge bridge;
    const auto event = bridge.makeEvent(
        runtime,
        { .frame = 10, .eventOrdinal = 1, .ownerUnitId = 1 },
        EffectEvent::FrameAdvanced,
        FrameTickEventData{ .deltaFrames = 10, .periodOrdinal = 1 });
    const auto dispatched = bridge.dispatchFrameAdvanced(runtime, event);

    REQUIRE(dispatched.commands.size() == 1);
    const auto& damage = std::get<DealDamageEffectCommand>(
        dispatched.commands.front().value);
    CHECK(damage.amount == 2);
    CHECK(damage.kind == BattleDamageKind::Bleed);
    REQUIRE(dispatched.commands.front().metadata.statusContribution);
    CHECK(dispatched.commands.front().metadata.statusContribution->holderUnitId == 2);
    CHECK(dispatched.commands.front().metadata.statusContribution->quantity == 2);
}

TEST_CASE("Bleed reapplication before a due frame tick preserves the clock and uses the dispatch snapshot",
          "[battle][effect][bridge][status][bleed][frame][reapply][snapshot]")
{
    auto runtime = runtimeWithTwoUnits();
    // Use a lower-precedence incoming source so the application command is
    // ordered before the existing higher-precedence status tick.
    const auto originalSource = binding(EffectSourceKind::Equipment, 301, 1, 0);
    auto bleedTarget = runtime.units.require(2).statusDamageState();
    auto applied = BattleDamageSystem{}.applyBleed(
        bleedTarget,
        makeBattleStatusProducerProvenance(
            originalSource,
            EffectRuleId{ 301 },
            2),
        2,
        3);
    REQUIRE(applied.applied);
    runtime.units.require(2).writeStatusDamageResult(bleedTarget);
    auto* bleed = runtime.units.require(2).status.effects.find(BattleStatusKind::Bleed);
    REQUIRE(bleed);
    REQUIRE(bleed->behaviorRuntime.size() == 1);
    bleed->behaviorRuntime.front().intervalFramesRemaining = 1;
    const auto groupSequence = bleed->appliedSequence;

    ApplyStatusAction addLayer;
    addLayer.status = BattleStatusKind::Bleed;
    addLayer.quantity = AddSharedStatusLayers{ 1, 3 };
    addLayer.behavior = makeCatalogOwnedStatusBehavior(addLayer);
    EffectRule applyRule;
    applyRule.id = EffectRuleId{ 302 };
    applyRule.event = EffectEvent::FrameAdvanced;
    applyRule.selector.kind = EffectSelectorKind::Enemies;
    applyRule.selector.count = 1;
    applyRule.actions.push_back(action(addLayer));
    const auto incomingSource = binding(EffectSourceKind::Combo, 302, 1, 0);
    runtime.effectRules.append(incomingSource, applyRule);

    BattleEffectEventBridge bridge;
    const auto event = bridge.makeEvent(
        runtime,
        { .frame = 10, .eventOrdinal = 1, .ownerUnitId = 1 },
        EffectEvent::FrameAdvanced,
        FrameTickEventData{ .deltaFrames = 1, .periodOrdinal = 1 });
    const auto dispatched = bridge.dispatchFrameAdvanced(runtime, event);

    REQUIRE(dispatched.commands.size() == 2);
    CHECK(std::holds_alternative<ApplyStatusEffectCommand>(
        dispatched.commands.front().value));
    const auto& damage = std::get<DealDamageEffectCommand>(
        dispatched.commands.back().value);
    CHECK(damage.amount == 2);
    CHECK(damage.kind == BattleDamageKind::Bleed);
    CHECK(dispatched.commands.back().metadata.binding == originalSource);
    REQUIRE(dispatched.commands.back().metadata.statusContribution);
    CHECK(dispatched.commands.back().metadata.statusContribution->quantity == 2);
    CHECK(dispatched.commands.back().metadata.statusContribution->appliedSequence
        == groupSequence);

    bleed = runtime.units.require(2).status.effects.find(BattleStatusKind::Bleed);
    REQUIRE(bleed);
    CHECK(bleed->behaviorRuntime.front().intervalFramesRemaining == 10);

    BattleEffectCommandSystem().reduce(runtime, dispatched.commands);
    bleed = runtime.units.require(2).status.effects.find(BattleStatusKind::Bleed);
    REQUIRE(bleed);
    CHECK(bleed->stacks == 3);
    CHECK(bleed->appliedSequence == groupSequence);
    REQUIRE(bleed->origin);
    CHECK(bleed->origin->binding == incomingSource);
    CHECK(bleed->behaviorRuntime.front().intervalFramesRemaining == 10);
}

TEST_CASE("Last combo member gains a single timed berserk window with attack lifesteal",
          "[battle][effect][bridge][berserk]")
{
    std::vector<GameplayEffect> effects;
    std::vector<EffectRule> rules;
    std::uint64_t nextRuleId{};
    REQUIRE(parseGameplayEffects(YAML::Load(R"(
- 類型: 最後羈絆成員狂暴
  暴擊百分比: 100
  攻速加成百分比: 30
  吸血百分比: 50
  持續幀數: 90
)"), effects, rules, nextRuleId, "狂暴測試"));
    REQUIRE(rules.size() == 1);

    auto runtime = runtimeWithTwoUnits();
    runtime.units.append(runtimeUnit(3, 0, 100, 100));
    runtime.units.append(runtimeUnit(4, 0, 100, 100));
    runtime.units.append(runtimeUnit(5, 0, 100, 100));
    runtime.units.append(runtimeUnit(6, 0, 100, 100));
    runtime.units.require(1).core.vitals = {100, 1000, 100, 100};
    for (const auto id : {1, 2, 3, 5}) runtime.units.require(id).comboFacts.addMember(7);
    runtime.units.require(4).comboFacts.addMember(8);
    for (const auto id : {1, 3})
        runtime.effectRules.append(binding(EffectSourceKind::Combo, 7, id, 0), rules.front());

    BattleEffectEventBridge bridge;
    const auto kill = [&](int id)
    {
        const auto before = makeEffectUnitSnapshot(runtime, runtime.units.require(id));
        auto& dead = runtime.units.requireCore(id);
        dead.alive = false;
        dead.vitals.hp = 0;
        return DeathEventData{
            .deadBefore = before,
            .deadAfter = makeEffectUnitSnapshot(runtime, runtime.units.require(id)),
            .cause = EffectEnvironmentDamageOrigin{},
            .allyOfOwner = true,
        };
    };
    const auto dispatchDeath = [&](const DeathEventData& death, int frame)
    {
        return bridge.dispatch(runtime,
            {.frame = frame, .eventOrdinal = static_cast<std::uint64_t>(frame), .ownerUnitId = 1},
            EffectEvent::AllyDied, death);
    };
    const auto dispatchFrame = [&](int frame)
    {
        const auto event = bridge.makeEvent(
            runtime, {.frame = frame, .eventOrdinal = static_cast<std::uint64_t>(frame), .ownerUnitId = 1},
            EffectEvent::FrameAdvanced, FrameTickEventData{.deltaFrames = 1});
        return bridge.dispatchFrameAdvanced(runtime, event);
    };
    CHECK(dispatchDeath(kill(5), 1).commands.empty());
    const auto lastMemberDeath = kill(3);
    CHECK(dispatchDeath(kill(6), 2).commands.empty());
    auto& survivor = runtime.units.require(1);
    survivor.core.animation.cooldown = 77;
    auto survivorStatus = survivor.statusDamageState();
    BattleStatusSystem(runtime.status.config).apply(
        survivorStatus, {.kind = BattleStatusKind::Stun, .durationFrames = 45});
    survivor.writeStatusDamageResult(survivorStatus);
    REQUIRE(survivor.status.effects.has(BattleStatusKind::Stun));
    const auto activated = dispatchDeath(lastMemberDeath, 2);
    REQUIRE(activated.commands.size() == 5);
    for (const auto& command : activated.commands) CHECK(command.metadata.targetUnitId == 1);
    BattleEffectCommandSystem().reduce(runtime, activated.commands);
    CHECK(survivor.core.animation.cooldown == 0);
    CHECK_FALSE(survivor.status.effects.has(BattleStatusKind::Stun));
    CHECK(runtime.units.require(1).status.effects.remainingFrames(BattleStatusKind::Berserk) == 90);
    CHECK(battleStatusLabel(BattleStatusKind::Berserk) == "狂暴");
    CHECK_FALSE(runtime.units.require(2).status.effects.has(BattleStatusKind::Berserk));
    CHECK_FALSE(runtime.units.require(4).status.effects.has(BattleStatusKind::Berserk));

    const auto attribute = [&](BattleAttribute kind, int baseValue, int frame)
    {
        return BattleEffectCommandSystem::queryAttribute(runtime,
            {.unitId = 1, .attribute = kind, .baseValue = baseValue, .frame = frame});
    };
    CHECK(attribute(BattleAttribute::CriticalChance, 11, 2) == 111);
    CHECK(attribute(BattleAttribute::AttackSpeed, 7, 2) == 37);

    const auto owner = makeEffectUnitSnapshot(runtime, runtime.units.require(1));
    const auto enemy = makeEffectUnitSnapshot(runtime, runtime.units.require(2));
    DamageResultEventData damage{
        .origin = EffectAttackDamageOrigin{attackProvenance(ultimateCast(1))},
        .attackerBefore = owner,
        .defenderBefore = enemy,
        .defenderAfter = enemy,
        .resolvedDamage = 140,
        .shieldAbsorbed = 40,
        .finalHpDamage = 100,
        .damageKind = BattleDamageKind::Skill,
    };
    const auto dispatchDamage = [&](const DamageResultEventData& payload, int frame = 2)
    {
        return bridge.dispatch(runtime,
            {.frame = frame, .eventOrdinal = 100, .ownerUnitId = 1},
            EffectEvent::DamageResolved, payload);
    };
    const auto healed = dispatchDamage(damage);
    REQUIRE(healed.commands.size() == 1);
    CHECK(std::get<ChangeResourceEffectCommand>(healed.commands.front().value).resolvedAmount() == 50);
    CHECK(std::get<ChangeResourceEffectCommand>(healed.commands.front().value).healKind == EffectHealKind::Lifesteal);
    BattleEffectCommandSystem().reduce(runtime, healed.commands);
    CHECK(runtime.units.requireCore(1).vitals.hp == 150);

    auto received = damage;
    received.attackerBefore = enemy;
    received.defenderBefore = owner;
    received.defenderAfter = owner;
    CHECK(dispatchDamage(received).commands.empty());
    auto otherAlly = damage;
    otherAlly.attackerBefore = makeEffectUnitSnapshot(runtime, runtime.units.require(4));
    CHECK(dispatchDamage(otherAlly).commands.empty());
    auto nonAttack = damage;
    nonAttack.origin = EffectEnvironmentDamageOrigin{};
    CHECK(dispatchDamage(nonAttack).commands.empty());

    for (int elapsed = 1; elapsed < 90; ++elapsed)
    {
        BattleStatusSystem(runtime.status.config).tick(runtime.units);
        CHECK(dispatchFrame(2 + elapsed).commands.empty());
    }
    CHECK(runtime.units.require(1).status.effects.remainingFrames(BattleStatusKind::Berserk) == 1);
    CHECK(attribute(BattleAttribute::CriticalChance, 11, 91) == 111);
    CHECK(attribute(BattleAttribute::AttackSpeed, 7, 91) == 37);
    CHECK(dispatchDamage(damage, 91).commands.size() == 1);
    BattleStatusSystem(runtime.status.config).tick(runtime.units);
    CHECK_FALSE(runtime.units.require(1).status.effects.has(BattleStatusKind::Berserk));
    CHECK(attribute(BattleAttribute::CriticalChance, 11, 92) == 11);
    CHECK(attribute(BattleAttribute::AttackSpeed, 7, 92) == 7);
    CHECK(dispatchDamage(damage, 92).commands.empty());
    CHECK(dispatchFrame(92).commands.empty());
    CHECK(dispatchDeath(lastMemberDeath, 92).commands.empty());
    CHECK(runtime.effectRules.activationCount(
        binding(EffectSourceKind::Combo, 7, 1, 0), rules.front().id) == 1);
}

TEST_CASE("Idle merged frame dispatch advances configured and status clocks before their due frames",
          "[battle][effect][bridge][status][frame][prediction]")
{
    auto runtime = runtimeWithTwoUnits();
    const auto producer = binding(EffectSourceKind::Combo, 301, 1, 0);
    auto bleedTarget = runtime.units.require(2).statusDamageState();
    const auto applied = BattleDamageSystem{}.applyBleed(
        bleedTarget,
        makeBattleStatusProducerProvenance(producer, EffectRuleId{ 301 }), 2, 3);
    REQUIRE(applied.applied);
    runtime.units.require(2).writeStatusDamageResult(bleedTarget);
    auto* bleed = runtime.units.require(2).status.effects.find(BattleStatusKind::Bleed);
    REQUIRE(bleed);
    bleed->behaviorRuntime.front().intervalFramesRemaining = 3;
    auto configured = resourceRule(302, EffectEvent::FrameAdvanced, 11);
    configured.intervalFrames = 2;
    runtime.effectRules.append(producer, configured);
    const auto dispatch = [&](int frame)
    {
        const auto event = BattleEffectEventBridge().makeEvent(
            runtime, { .frame = frame, .eventOrdinal = static_cast<std::uint64_t>(frame), .ownerUnitId = 1 },
            EffectEvent::FrameAdvanced, FrameTickEventData{ .deltaFrames = 1 });
        return BattleEffectEventBridge().dispatchFrameAdvanced(runtime, event);
    };
    CHECK(dispatch(1).commands.empty());
    CHECK(runtime.effectRules.runtime(producer, EffectRuleId{ 302 }).intervalFramesRemaining == 1);
    CHECK(bleed->behaviorRuntime.front().intervalFramesRemaining == 2);
    const auto second = dispatch(2);
    REQUIRE(second.commands.size() == 1);
    CHECK(std::holds_alternative<ChangeResourceEffectCommand>(second.commands.front().value));
    CHECK(bleed->behaviorRuntime.front().intervalFramesRemaining == 1);
    const auto third = dispatch(3);
    REQUIRE(third.commands.size() == 1);
    CHECK(std::get<DealDamageEffectCommand>(third.commands.front().value).kind == BattleDamageKind::Bleed);
    CHECK(bleed->behaviorRuntime.front().intervalFramesRemaining == 10);
    CHECK(bleed->stacks == 2);
}

TEST_CASE("Cloned status rules retain source definition identity and use the clone as logical owner",
          "[battle][effect][bridge][clone][status][provenance]")
{
    BattleRuntimeState runtime;
    runtime.gridTransform.tileWidth = 32.0;
    runtime.units.append(runtimeUnit(1, 0, 100, 100));
    runtime.units.append(runtimeUnit(2, 1, 100, 100));
    runtime.units.append(runtimeUnit(4, 0, 100, 100));

    const auto source = binding(EffectSourceKind::Magic, 106, 1, 0);
    runtime.effectRules.append(source, trueQiApplicationRule(10, 1, 10));
    runtime.effectRules.appendClonedOwnerRules(1, 4, 0);
    REQUIRE(runtime.effectRules.rules().size() == 2);
    const auto& cloned = runtime.effectRules.rules()[1];
    CHECK(cloned.binding.kind == EffectSourceKind::Magic);
    CHECK(cloned.binding.sourceId == 106);
    CHECK(cloned.binding.ownerUnitId == 4);
    CHECK(cloned.binding.runtimeInstanceId == 0);
    CHECK(cloned.rule().id == EffectRuleId{ 10 });

    auto cast = ultimateCast(20, 106);
    cast.sourceUnitId = 4;
    const auto provenance = attackProvenance(cast);
    const auto dispatched = BattleEffectEventBridge().dispatch(
        runtime,
        { .frame = 1, .eventOrdinal = 1, .ownerUnitId = 4 },
        EffectEvent::HitBeforeDamage,
        HitEventData{
            .provenance = provenance,
            .targetUnitId = 2,
            .originalTargetUnitId = 2,
            .damageKind = BattleDamageKind::Skill,
        });
    REQUIRE(dispatched.commands.size() == 1);
    const auto& command = dispatched.commands.front();
    REQUIRE(std::holds_alternative<ApplyStatusEffectCommand>(command.value));
    CHECK(command.metadata.binding == cloned.binding);
    CHECK(command.metadata.ruleId == EffectRuleId{ 10 });

    BattleEffectCommandSystem().reduce(runtime, command);
    const auto& statuses = runtime.units.require(2).status.effects.statuses;
    REQUIRE(statuses.size() == 1);
    REQUIRE(statuses.front().producer);
    REQUIRE(statuses.front().producerFamily);
    CHECK(statuses.front().producer->binding == cloned.binding);
    CHECK(statuses.front().producer->ruleId == EffectRuleId{ 10 });
    CHECK(statuses.front().producerFamily->sourceKind == EffectSourceKind::Magic);
    CHECK(statuses.front().producerFamily->sourceId == 106);
    CHECK(statuses.front().producerFamily->logicalOwnerUnitId == 4);
    CHECK(statuses.front().producerFamily->ruleId == EffectRuleId{ 10 });
}

TEST_CASE("Repeated borrowed status bindings share one family cap per holder without losing provenance",
          "[battle][effect][bridge][borrow][status][capacity][provenance]")
{
    BattleRuntimeState runtime;
    runtime.gridTransform.tileWidth = 32.0;
    runtime.units.append(runtimeUnit(1, 0, 100, 100));
    runtime.units.append(runtimeUnit(2, 1, 100, 100));
    runtime.units.append(runtimeUnit(3, 1, 100, 100));
    runtime.units.append(runtimeUnit(4, 1, 100, 100));

    const auto source = binding(EffectSourceKind::Magic, 71, 2, 1);
    runtime.effectRules.append(source, trueQiApplicationRule(10, 6, 10));
    BorrowedRuleFilter filter;
    filter.allowedActionCategories = { BorrowedRuleActionCategory::Status };
    BattleEffectEventBridge bridge;
    BattleEffectCommandSystem commands;

    const auto bindAndApply = [&](BattleCastId castId, int holderUnitId)
    {
        const std::array sourceUnitIds{ 2 };
        const auto added = runtime.effectRules.bindBorrowedUltimateRules(
            castId,
            1,
            0,
            sourceUnitIds,
            filter,
            CastPropagationPolicy::BorrowedUltimateRules);
        REQUIRE(added.size() == 1);
        const auto borrowedBinding = runtime.effectRules.rules()[added.front()].binding;
        REQUIRE(borrowedBinding.runtimeInstanceId != 0);

        auto cast = ultimateCast(castId.value(), 43);
        const auto provenance = attackProvenance(cast);
        const auto dispatched = bridge.dispatch(
            runtime,
            {
                .frame = static_cast<int>(castId.value()),
                .eventOrdinal = castId.value(),
                .ownerUnitId = 1,
            },
            EffectEvent::HitBeforeDamage,
            HitEventData{
                .provenance = provenance,
                .targetUnitId = holderUnitId,
                .originalTargetUnitId = holderUnitId,
                .damageKind = BattleDamageKind::Skill,
            });
        const auto application = std::ranges::find_if(
            dispatched.commands,
            [](const auto& command)
            {
                return std::holds_alternative<ApplyStatusEffectCommand>(command.value);
            });
        REQUIRE(application != dispatched.commands.end());
        CHECK(application->metadata.binding == borrowedBinding);
        commands.reduce(runtime, *application);
        return borrowedBinding;
    };

    const BattleCastId firstCast{ 100 };
    const auto firstBinding = bindAndApply(firstCast, 3);
    runtime.effectRules.removeCastScopedRules(firstCast);
    const BattleCastId secondCast{ 101 };
    const auto secondBinding = bindAndApply(secondCast, 3);
    runtime.effectRules.removeCastScopedRules(secondCast);

    REQUIRE(firstBinding.runtimeInstanceId != secondBinding.runtimeInstanceId);
    const auto& firstHolder = runtime.units.require(3).status.effects.statuses;
    REQUIRE(firstHolder.size() == 2);
    CHECK(firstHolder[0].stacks == 6);
    CHECK(firstHolder[1].stacks == 4);
    REQUIRE(firstHolder[0].producer);
    REQUIRE(firstHolder[1].producer);
    REQUIRE(firstHolder[0].producerFamily);
    REQUIRE(firstHolder[1].producerFamily);
    CHECK(firstHolder[0].producer->binding.runtimeInstanceId
        == firstBinding.runtimeInstanceId);
    CHECK(firstHolder[1].producer->binding.runtimeInstanceId
        == secondBinding.runtimeInstanceId);
    CHECK(firstHolder[0].producerFamily == firstHolder[1].producerFamily);
    CHECK(firstHolder[0].producerFamily->sourceKind == EffectSourceKind::Magic);
    CHECK(firstHolder[0].producerFamily->sourceId == 71);
    CHECK(firstHolder[0].producerFamily->logicalOwnerUnitId == 1);
    CHECK(firstHolder[0].producerFamily->ruleId == EffectRuleId{ 10 });

    const BattleCastId thirdCast{ 102 };
    const auto thirdBinding = bindAndApply(thirdCast, 3);
    CHECK(thirdBinding.runtimeInstanceId != secondBinding.runtimeInstanceId);
    const auto& capped = runtime.units.require(3).status.effects.statuses;
    REQUIRE(capped.size() == 2);
    CHECK(capped[0].stacks + capped[1].stacks == 10);

    runtime.effectRules.removeCastScopedRules(thirdCast);
    const auto fourthBinding = bindAndApply(BattleCastId{ 103 }, 4);
    CHECK(fourthBinding.runtimeInstanceId != thirdBinding.runtimeInstanceId);
    const auto& secondHolder = runtime.units.require(4).status.effects.statuses;
    REQUIRE(secondHolder.size() == 1);
    CHECK(secondHolder.front().stacks == 6);
    REQUIRE(secondHolder.front().producerFamily);
    CHECK(secondHolder.front().producerFamily == firstHolder.front().producerFamily);
}

TEST_CASE("BattleEffectEventBridge rebinds borrowed ultimate rules for one cast without recursive copies",
          "[battle][effect][bridge][borrow]")
{
    BattleRuntimeState runtime;
    runtime.gridTransform.tileWidth = 32.0;
    auto caster = runtimeUnit(1, 0, 100, 100);
    caster.core.star = 3;
    runtime.units.append(std::move(caster));
    runtime.units.append(runtimeUnit(2, 1, 100, 100));
    runtime.units.append(runtimeUnit(3, 1, 100, 100));

    const auto casterMagic = binding(EffectSourceKind::Magic, 43, 1, 0);
    const auto enemyTwoMagic = binding(EffectSourceKind::Magic, 71, 2, 1);
    const auto enemyThreeMagic = binding(EffectSourceKind::Magic, 72, 3, 1);
    runtime.effectRules.append(casterMagic, borrowRule());

    const auto appendBorrowableRules = [&](EffectSourceBinding source,
                                           int commitAmount,
                                           int hitAmount,
                                           int continuationAmount,
                                           int settledAmount,
                                           int receivedDamageAmount)
    {
        auto committed = resourceRule(10, EffectEvent::AttackCommitted, commitAmount);

        CopyAttackDefinitionAction copy;
        copy.sourceUnits.kind = EffectSelectorKind::AllLivingUnits;
        copy.sourceUnits.excludeOwner = true;
        copy.copyCount = 1;
        copy.filter.conditions = {
            CopiedMagicCondition::HasUltimateAttackDefinition,
            CopiedMagicCondition::ExcludesRecursiveEffects,
        };
        copy.propagation = CastPropagationPolicy::SuppressUltimateRules;
        EffectRule recursiveCopy;
        recursiveCopy.id = EffectRuleId{ 15 };
        recursiveCopy.event = EffectEvent::UltimateCommitted;
        recursiveCopy.selector.kind = EffectSelectorKind::Self;
        recursiveCopy.actions.push_back(action(StateMachineAction{ copy }));
        runtime.effectRules.append(source, recursiveCopy);

        BorrowEffectRulesAction nestedBorrow;
        nestedBorrow.sourceUnits.kind = EffectSelectorKind::Enemies;
        nestedBorrow.sourceCount.flat = 1;
        nestedBorrow.filter.allowedActionCategories = {
            BorrowedRuleActionCategory::ResourceChange,
        };
        nestedBorrow.propagation = CastPropagationPolicy::BorrowedUltimateRules;
        EffectRule recursiveBorrow;
        recursiveBorrow.id = EffectRuleId{ 16 };
        recursiveBorrow.event = EffectEvent::CastPlanned;
        recursiveBorrow.selector.kind = EffectSelectorKind::Self;
        recursiveBorrow.actions.push_back(action(StateMachineAction{ nestedBorrow }));
        runtime.effectRules.append(source, recursiveBorrow);
        runtime.effectRules.append(source, committed);

        ModifyAttributeAction disallowedAttribute;
        disallowedAttribute.attribute = BattleAttribute::Attack;
        disallowedAttribute.operation = AttributeOperation::FlatAdd;
        disallowedAttribute.amount.flat = 99;
        EffectRule disallowedRule;
        disallowedRule.id = EffectRuleId{ 17 };
        disallowedRule.event = EffectEvent::UltimateCommitted;
        disallowedRule.selector.kind = EffectSelectorKind::Self;
        disallowedRule.actions.push_back(action(std::move(disallowedAttribute)));
        runtime.effectRules.append(source, disallowedRule);

        auto hit = resourceRule(11, EffectEvent::HitBeforeDamage, hitAmount);
        hit.conditions = {
            IsUltimateCondition{},
            CastUsesEffectSourceMagicCondition{},
        };
        runtime.effectRules.append(source, hit);
        runtime.effectRules.append(
            source,
            resourceRule(12, EffectEvent::CastContinuation, continuationAmount));
        runtime.effectRules.append(
            source,
            resourceRule(13, EffectEvent::CastSettled, settledAmount));
        auto received = resourceRule(
            14,
            EffectEvent::DamageResolved,
            receivedDamageAmount);
        received.conditions = {
            DamagePerspectiveCondition{ DamagePerspective::Received },
        };
        runtime.effectRules.append(source, received);
    };
    appendBorrowableRules(enemyTwoMagic, 12, 21, 31, 41, 51);
    appendBorrowableRules(enemyThreeMagic, 13, 22, 32, 42, 52);

    const auto cast = ultimateCast(700);
    BattleEffectEventBridge bridge;
    const auto planned = bridge.dispatch(
        runtime,
        { .frame = 5, .eventOrdinal = 100, .ownerUnitId = 1 },
        EffectEvent::CastPlanned,
        CastPlanEventData{ .provenance = cast, .preferredTargetUnitId = 2 });

    REQUIRE(runtime.effectRules.castScopedRuleCount(cast.castId) == 10);
    REQUIRE(planned.commands.size() == 1);
    const auto borrowedCommand = std::ranges::find_if(planned.commands, [](const auto& command)
    {
        const auto* stateMachine = std::get_if<StateMachineEffectCommand>(&command.value);
        return stateMachine
            && std::holds_alternative<BorrowEffectRulesCommand>(stateMachine->value);
    });
    REQUIRE(borrowedCommand != planned.commands.end());
    const auto& borrowed = std::get<StateMachineEffectCommand>(borrowedCommand->value);
    CHECK(std::get<BorrowEffectRulesCommand>(borrowed.value).sourceUnitIds.size() == 2);

    const auto committed = bridge.dispatch(
        runtime,
        { .frame = 5, .eventOrdinal = 101, .ownerUnitId = 1 },
        EffectEvent::AttackCommitted,
        CastCommitEventData{ .provenance = cast, .targetUnitId = 2 });
    CHECK(resourceAmounts(committed) == std::vector{ 12, 13 });
    REQUIRE(committed.commands.size() == 2);
    CHECK(std::ranges::none_of(planned.commands, [](const auto& command)
    {
        const auto* stateMachine = std::get_if<StateMachineEffectCommand>(&command.value);
        return stateMachine
            && std::holds_alternative<CopyAttackDefinitionCommand>(stateMachine->value);
    }));
    CHECK(std::ranges::none_of(committed.commands, [](const auto& command)
    {
        return std::holds_alternative<ModifyAttributeEffectCommand>(command.value);
    }));

    std::set<int> borrowedMagicIds;
    std::set<std::uint64_t> borrowedInstances;
    for (const auto& command : committed.commands)
    {
        if (!std::holds_alternative<ChangeResourceEffectCommand>(command.value))
        {
            continue;
        }
        CHECK(command.metadata.binding.ownerUnitId == 1);
        CHECK(command.metadata.binding.sourceTeam == 0);
        CHECK(command.metadata.binding.runtimeInstanceId != 0);
        borrowedMagicIds.insert(command.metadata.binding.sourceId);
        borrowedInstances.insert(command.metadata.binding.runtimeInstanceId);
    }
    CHECK(borrowedMagicIds == std::set<int>{ 71, 72 });
    CHECK(borrowedInstances.size() == 2);
    CHECK(runtime.effectRules.activationCount(enemyTwoMagic, EffectRuleId{ 10 }) == 0);
    CHECK(runtime.effectRules.activationCount(enemyThreeMagic, EffectRuleId{ 10 }) == 0);

    const auto owner = makeEffectUnitSnapshot(runtime, runtime.units.require(1));
    const auto defender = makeEffectUnitSnapshot(runtime, runtime.units.require(2));
    const auto hit = bridge.dispatch(
        runtime,
        { .frame = 6, .eventOrdinal = 102, .ownerUnitId = 1 },
        EffectEvent::HitBeforeDamage,
        HitEventData{
            .provenance = attackProvenance(cast),
            .targetUnitId = defender.id,
            .originalTargetUnitId = 2,
            .damageKind = BattleDamageKind::Skill,
        });
    CHECK(resourceAmounts(hit) == std::vector{ 21, 22 });

    auto unrelatedCast = cast;
    unrelatedCast.rootCastId = BattleCastId(701);
    unrelatedCast.castId = BattleCastId(701);
    const auto unrelatedHit = bridge.dispatch(
        runtime,
        { .frame = 6, .eventOrdinal = 103, .ownerUnitId = 1 },
        EffectEvent::HitBeforeDamage,
        HitEventData{
            .provenance = attackProvenance(unrelatedCast),
            .targetUnitId = defender.id,
            .originalTargetUnitId = 2,
            .damageKind = BattleDamageKind::Skill,
        });
    CHECK(unrelatedHit.commands.empty());

    const auto receivedDamage = bridge.dispatch(
        runtime,
        { .frame = 6, .eventOrdinal = 104, .ownerUnitId = 1 },
        EffectEvent::DamageResolved,
        DamageResultEventData{
            .origin = EffectAttackDamageOrigin{ attackProvenance(unrelatedCast) },
            .attackerBefore = defender,
            .defenderBefore = owner,
            .defenderAfter = owner,
            .finalHpDamage = 10,
            .damageKind = BattleDamageKind::Skill,
        });
    CHECK(resourceAmounts(receivedDamage) == std::vector{ 51, 52 });

    const auto continuation = bridge.dispatch(
        runtime,
        { .frame = 7, .eventOrdinal = 105, .ownerUnitId = 1 },
        EffectEvent::CastContinuation,
        CastAggregateEventData{ .provenance = cast, .originalTargetUnitId = 2 });
    CHECK(resourceAmounts(continuation) == std::vector{ 31, 32 });

    const auto settled = bridge.dispatch(
        runtime,
        { .frame = 7, .eventOrdinal = 106, .ownerUnitId = 1 },
        EffectEvent::CastSettled,
        CastAggregateEventData{ .provenance = cast, .originalTargetUnitId = 2 });
    CHECK(resourceAmounts(settled) == std::vector{ 41, 42 });
    CHECK(runtime.effectRules.castScopedRuleCount(cast.castId) == 0);

    const auto afterSettlement = bridge.dispatch(
        runtime,
        { .frame = 8, .eventOrdinal = 107, .ownerUnitId = 1 },
        EffectEvent::HitBeforeDamage,
        HitEventData{
            .provenance = attackProvenance(cast),
            .targetUnitId = defender.id,
            .originalTargetUnitId = 2,
            .damageKind = BattleDamageKind::Skill,
        });
    CHECK(afterSettlement.commands.empty());
}

TEST_CASE("BattleEffectEventBridge exposes borrowed planning and exact cast rules in the bound cast",
          "[battle][effect][bridge][borrow][exact_runtime]")
{
    BattleRuntimeState runtime;
    runtime.gridTransform.tileWidth = 32.0;
    auto caster = runtimeUnit(1, 0, 100, 100);
    caster.core.star = 1;
    runtime.units.append(std::move(caster));
    runtime.units.append(runtimeUnit(2, 1, 100, 100));

    const auto casterMagic = binding(EffectSourceKind::Magic, 43, 1, 0);
    const auto sourceMagic = binding(EffectSourceKind::Magic, 18, 2, 1);
    auto borrow = borrowRule();
    auto& borrowMachine = std::get<StateMachineAction>(borrow.actions.front().value);
    std::get<BorrowEffectRulesAction>(borrowMachine)
        .filter.allowedActionCategories = {
            BorrowedRuleActionCategory::ResourceChange,
            BorrowedRuleActionCategory::Cast,
        };
    runtime.effectRules.append(casterMagic, borrow);

    ModifyCastAction cost;
    cost.mpCost = EffectNumber{ .flat = 37 };
    EffectRule planningCost;
    planningCost.id = EffectRuleId{ 10 };
    planningCost.event = EffectEvent::CastPlanned;
    planningCost.selector.kind = EffectSelectorKind::Self;
    planningCost.actions.push_back(action(std::move(cost)));
    runtime.effectRules.append(sourceMagic, planningCost);

    ModifyCastAction ranged;
    ranged.rangeMode = CastRangeMode::Ranged;
    EffectRule exactRange;
    exactRange.id = EffectRuleId{ 11 };
    exactRange.event = EffectEvent::CastPlanned;
    exactRange.selector.kind = EffectSelectorKind::Self;
    exactRange.actions.push_back(action(std::move(ranged)));
    runtime.effectRules.append(sourceMagic, exactRange);
    runtime.effectRules.append(
        sourceMagic,
        resourceRule(12, EffectEvent::UltimateCommitted, 49));

    const auto cast = ultimateCast(750);
    BattleEffectEventBridge bridge;
    const auto plannedEvent = bridge.makeEvent(
        runtime,
        { .frame = 5, .eventOrdinal = 150, .ownerUnitId = 1 },
        EffectEvent::CastPlanned,
        CastPlanEventData{ .provenance = cast, .preferredTargetUnitId = 2 });
    const auto planned = bridge.dispatch(runtime, plannedEvent);

    REQUIRE(runtime.effectRules.castScopedRuleCount(cast.castId) == 3);
    REQUIRE(planned.commands.size() == 2);
    const auto borrowCommand = std::ranges::find_if(planned.commands, [](const auto& command)
    {
        return std::holds_alternative<StateMachineEffectCommand>(command.value);
    });
    REQUIRE(borrowCommand != planned.commands.end());
    CHECK(std::get<BorrowEffectRulesCommand>(
        std::get<StateMachineEffectCommand>(borrowCommand->value).value).sourceUnitIds == std::vector{ 2 });

    const auto planningCommand = std::ranges::find_if(planned.commands, [](const auto& command)
    {
        return std::holds_alternative<ModifyCastEffectCommand>(command.value);
    });
    REQUIRE(planningCommand != planned.commands.end());
    const auto& resolvedCost = std::get<ModifyCastEffectCommand>(planningCommand->value);
    REQUIRE(resolvedCost.mpCost);
    CHECK(*resolvedCost.mpCost == 37);
    CHECK(planningCommand->metadata.binding.sourceId == sourceMagic.sourceId);
    CHECK(planningCommand->metadata.binding.ownerUnitId == 1);
    REQUIRE(planningCommand->metadata.binding.runtimeInstanceId != 0);
    const auto borrowedInstanceId = planningCommand->metadata.binding.runtimeInstanceId;

    const auto exactMatches = BattleEffectSystem().queryExactRuntimeRules(
        runtime.effectRules,
        plannedEvent.context(),
        runtime.random);
    REQUIRE(exactMatches.size() == 1);
    REQUIRE(exactMatches.front().bound != nullptr);
    CHECK(exactMatches.front().bound->castScope == cast.castId);
    CHECK(exactMatches.front().bound->binding.sourceId == sourceMagic.sourceId);
    CHECK(exactMatches.front().bound->binding.ownerUnitId == 1);
    CHECK(exactMatches.front().bound->binding.runtimeInstanceId == borrowedInstanceId);
    REQUIRE(exactMatches.front().bound->rule().actions.size() == 1);
    const auto& exactAction = std::get<ModifyCastAction>(
        exactMatches.front().bound->rule().actions.front().value);
    REQUIRE(exactAction.rangeMode);
    CHECK(*exactAction.rangeMode == CastRangeMode::Ranged);

    const auto plannedContext = plannedEvent.context();
    auto unrelatedContext = EffectEventData{
        plannedContext.event, plannedContext.header, plannedContext.payload };
    std::get<CastPlanEventData>(unrelatedContext.payload).provenance = ultimateCast(751);
    CHECK(BattleEffectSystem().queryExactRuntimeRules(
              runtime.effectRules,
              unrelatedContext,
              runtime.random).empty());

    const auto committed = bridge.dispatch(
        runtime,
        { .frame = 6, .eventOrdinal = 151, .ownerUnitId = 1 },
        EffectEvent::UltimateCommitted,
        CastCommitEventData{ .provenance = cast, .targetUnitId = 2 });
    REQUIRE(committed.commands.size() == 1);
    CHECK(resourceAmounts(committed) == std::vector{ 49 });
    CHECK(committed.commands.front().metadata.binding.sourceId == sourceMagic.sourceId);
    CHECK(committed.commands.front().metadata.binding.runtimeInstanceId == borrowedInstanceId);
    CHECK(runtime.effectRules.castScopedRuleCount(cast.castId) == 3);

    bridge.dispatch(
        runtime,
        { .frame = 7, .eventOrdinal = 152, .ownerUnitId = 1 },
        EffectEvent::CastSettled,
        CastAggregateEventData{ .provenance = cast, .originalTargetUnitId = 2 });
    CHECK(runtime.effectRules.castScopedRuleCount(cast.castId) == 0);
    CHECK(BattleEffectSystem().queryExactRuntimeRules(
              runtime.effectRules,
              plannedEvent.context(),
              runtime.random).empty());
}

TEST_CASE("BattleEffectEventBridge honours borrowed source count and cancellation cleanup",
          "[battle][effect][bridge][borrow]")
{
    for (const auto [star, expectedSources] : std::array{
             std::pair{ 1, std::size_t{ 1 } },
             std::pair{ 2, std::size_t{ 1 } },
             std::pair{ 3, std::size_t{ 2 } },
         })
    {
        CAPTURE(star);
        BattleRuntimeState runtime;
        runtime.gridTransform.tileWidth = 32.0;
        auto caster = runtimeUnit(1, 0, 100, 100);
        caster.core.star = star;
        runtime.units.append(std::move(caster));
        runtime.units.append(runtimeUnit(2, 1, 100, 100));
        runtime.units.append(runtimeUnit(3, 1, 100, 100));
        auto dead = runtimeUnit(4, 1, 0, 100);
        dead.core.alive = false;
        runtime.units.append(std::move(dead));

        runtime.effectRules.append(
            binding(EffectSourceKind::Magic, 43, 1, 0),
            borrowRule());
        runtime.effectRules.append(
            binding(EffectSourceKind::Magic, 71, 2, 1),
            resourceRule(10, EffectEvent::HitBeforeDamage, 21));
        runtime.effectRules.append(
            binding(EffectSourceKind::Magic, 72, 3, 1),
            resourceRule(10, EffectEvent::HitBeforeDamage, 22));
        runtime.effectRules.append(
            binding(EffectSourceKind::Magic, 73, 4, 1),
            resourceRule(10, EffectEvent::HitBeforeDamage, 23));

        const auto cast = ultimateCast(800 + static_cast<std::uint64_t>(star));
        BattleEffectEventBridge bridge;
        const auto planned = bridge.dispatch(
            runtime,
            { .frame = 1, .eventOrdinal = 200, .ownerUnitId = 1 },
            EffectEvent::CastPlanned,
            CastPlanEventData{ .provenance = cast, .preferredTargetUnitId = 2 });
        REQUIRE(planned.commands.size() == 1);
        const auto& borrow = std::get<StateMachineEffectCommand>(
            planned.commands.front().value);
        CHECK(std::get<BorrowEffectRulesCommand>(borrow.value).sourceUnitIds.size() == expectedSources);
        CHECK(std::ranges::find(std::get<BorrowEffectRulesCommand>(borrow.value).sourceUnitIds, 4)
            == std::get<BorrowEffectRulesCommand>(borrow.value).sourceUnitIds.end());
        CHECK(runtime.effectRules.castScopedRuleCount(cast.castId) == expectedSources);

        bridge.releaseCastScopedRules(runtime, cast.castId);
        CHECK(runtime.effectRules.castScopedRuleCount(cast.castId) == 0);
    }
}

TEST_CASE("Poison settlement prediction defers later status mutations only for scheduled damage",
          "[battle][effect][bridge][poison][continuation]")
{
    auto runtime = runtimeWithTwoUnits();
    const bool scheduled = GENERATE(true, false);
    const auto source = binding(EffectSourceKind::Magic, 90, 1, 0);
    auto behavior = std::make_shared<StatusBehaviorDefinition>(*Test::poisonStatusBehavior(10));
    auto later = resourceRule(91, EffectEvent::HitBeforeDamage, 99);
    later.observation = EffectObservationScope::StatusHolderEventTarget;
    later.selector.kind = EffectSelectorKind::StatusHolder;
    behavior->rules.push_back(later);
    auto& effects = runtime.units.require(2).status.effects;
    effects.statuses.push_back({
        .kind = BattleStatusKind::Poison,
        .producer = StatusProducerKey{ source, EffectRuleId{ 90 }, 0 },
        .producerFamily = StatusProducerFamilyKey{
            source.kind, source.sourceId, source.ownerUnitId, EffectRuleId{ 90 }, 0 },
        .familyLocalLimit = 1,
        .behavior = behavior,
        .behaviorRuntime = std::vector(behavior->rules.size(), EffectRuleRuntimeState{}),
        .sourceUnitId = 1,
        .remainingFrames = scheduled ? 40 : 1,
        .maximumFrames = 40,
        .stacks = 1,
        .origin = BattleStatusEffectOrigin{ source, EffectRuleId{ 90 }, 100 },
        .appliedSequence = effects.nextStatusSequence++,
    });
    effects.statuses.front().behaviorRuntime.front().intervalFramesRemaining = 2;
    EffectRule settle;
    settle.id = EffectRuleId{ 1 };
    settle.event = EffectEvent::HitBeforeDamage;
    settle.selector.kind = EffectSelectorKind::HitTarget;
    settle.actions.push_back(action(SettleRemainingStatusDamageAction{}));
    RemoveStatusAction remove;
    remove.statuses = { BattleStatusKind::Poison };
    settle.actions.push_back(action(remove));
    runtime.effectRules.append(binding(EffectSourceKind::Combo, 1, 1, 0), settle);
    const auto dispatched = BattleEffectEventBridge().dispatch(
        runtime, { .frame = 1, .eventOrdinal = 1, .ownerUnitId = 1 },
        EffectEvent::HitBeforeDamage,
        HitEventData{
            .provenance = attackProvenance(ultimateCast(1, 90)),
            .targetUnitId = 2,
            .originalTargetUnitId = 2,
            .damageKind = BattleDamageKind::Skill,
        });
    CHECK(dispatched.commands.size() == (scheduled ? 3 : 2));
    REQUIRE(effects.statuses.size() == 1);
    const auto reduction = BattleEffectCommandSystem().reduce(runtime, dispatched.commands.front());
    if (scheduled)
    {
        const auto& prepared = std::get<BattleEffectDamageRequestOutput>(reduction.entries.front().value);
        CHECK(prepared.request.baseDamage == 9);
        CHECK(prepared.request.preResolvedModifierPolicy == BattlePreResolvedModifierPolicy::DefenderTypedStatuses);
    }
    else
    {
        CHECK(std::holds_alternative<BattleSkippedEffectResult>(reduction.entries.front().value));
    }
}


TEST_CASE("Clear melody shields persist, replenish their own pool and count only natural casts",
          "[battle][effect][lore-equipment]")
{
    auto runtime = runtimeWithTwoUnits();
    runtime.units.requireCore(1).vitals = {900, 1000, 100, 100};
    runtime.units.append(runtimeUnit(3, 0, 300, 1000));
    runtime.units.requireCore(3).shield = 50;
    std::vector<GameplayEffect> effects;
    std::vector<EffectRule> rules;
    std::uint64_t nextId = 100;
    REQUIRE(parseGameplayEffects(YAML::Load(
        "[{類型: 清音護心, 出招次數: 3, 生命護盾百分比: 12}]"),
        effects, rules, nextId, "測試"));
    runtime.effectRules.append(binding(EffectSourceKind::Equipment, 241, 1, 0), rules.front());
    BattleEffectEventBridge bridge;
    int ordinal{};
    const auto cast = [&](CastOriginKind origin = CastOriginKind::Normal)
    {
        auto provenance = ultimateCast(++ordinal);
        provenance.origin = origin;
        auto result = bridge.dispatch(runtime,
            {.frame = ordinal * 100, .eventOrdinal = static_cast<std::uint64_t>(ordinal), .ownerUnitId = 1},
            EffectEvent::AttackCommitted, CastCommitEventData{.provenance = provenance, .targetUnitId = 2});
        BattleEffectCommandSystem{}.reduce(runtime, result.commands);
        return result;
    };
    CHECK(cast().commands.empty());
    CHECK(cast(CastOriginKind::FreeRepeat).commands.empty());
    CHECK(cast(CastOriginKind::CopiedAttack).commands.empty());
    CHECK(cast().commands.empty());
    REQUIRE(cast().commands.size() == 1);
    CHECK(runtime.units.requireCore(3).shield == 170);
    CHECK(runtime.units.requireCore(1).shield == 0);
    cast(); cast(); cast();
    CHECK(runtime.units.requireCore(3).shield == 170);
    auto defense = runtime.units.require(3).damageState(0);
    defense.shield = 100;
    runtime.units.writeDamageUnit(defense);
    cast(); cast(); cast();
    CHECK(runtime.units.requireCore(3).shield == 170);
    runtime.units.requireCore(1).vitals.hp = 100;
    cast(); cast(); cast();
    CHECK(runtime.units.requireCore(1).shield == 120);
    CHECK(runtime.units.requireCore(3).shield == 170);
}

TEST_CASE("Five wheel volley counts natural casts and selects distinct enemies",
          "[battle][effect][lore-equipment]")
{
    auto runtime = runtimeWithTwoUnits();
    runtime.units.append(runtimeUnit(3, 1, 100, 100));
    std::vector<GameplayEffect> effects;
    std::vector<EffectRule> rules;
    std::uint64_t nextId = 100;
    REQUIRE(parseGameplayEffects(YAML::Load(
        "[{類型: 五輪齊發, 出招次數: 3, 目標數: 5, 傷害百分比: 40}]"),
        effects, rules, nextId, "測試"));
    runtime.effectRules.append(binding(EffectSourceKind::Equipment, 242, 1, 0), rules.front());
    BattleEffectEventBridge bridge;
    for (int i = 1; i <= 3; ++i)
    {
        auto cast = ultimateCast(i);
        cast.origin = CastOriginKind::Normal;
        const auto result = bridge.dispatch(runtime, {.frame = i, .eventOrdinal = 1, .ownerUnitId = 1},
            EffectEvent::AttackCommitted, CastCommitEventData{.provenance = cast, .targetUnitId = 2});
        if (i < 3) CHECK(result.commands.empty());
        else
        {
            REQUIRE(result.commands.size() == 2);
            CHECK(result.commands[0].metadata.targetUnitId != result.commands[1].metadata.targetUnitId);
            for (const auto& command : result.commands)
            {
                const auto& wheel = std::get<ModifyAttackEffectCommand>(command.value);
                CHECK(wheel.propagation == CastPropagationPolicy::NoEffectRules);
                CHECK(wheel.strengthPct == 40);
                REQUIRE(wheel.independentProjectile);
            }
        }
    }
}

TEST_CASE("Brahma shield triggers only on natural ultimates and replenishes its own pool",
          "[battle][effect][lore-equipment][tianlong]")
{
    auto runtime = runtimeWithTwoUnits();
    runtime.units.requireCore(1).vitals = {500, 1000, 100, 100};
    runtime.units.requireCore(1).shield = 30;
    std::vector<GameplayEffect> effects;
    std::vector<EffectRule> rules;
    std::uint64_t nextId = 100;
    REQUIRE(parseGameplayEffects(YAML::Load("[{類型: 梵音護體, 生命護盾百分比: 8}]"),
        effects, rules, nextId, "測試"));
    runtime.effectRules.append(binding(EffectSourceKind::Equipment, 900, 1, 0), rules.front());
    const auto cast = [&](int ordinal, EffectEvent event, CastOriginKind origin)
    {
        auto provenance = ultimateCast(ordinal);
        provenance.origin = origin;
        auto result = BattleEffectEventBridge{}.dispatch(runtime,
            {.frame = ordinal, .eventOrdinal = static_cast<std::uint64_t>(ordinal), .ownerUnitId = 1},
            event, CastCommitEventData{.provenance = provenance, .targetUnitId = 2});
        BattleEffectCommandSystem{}.reduce(runtime, result.commands);
        return result;
    };
    CHECK(cast(1, EffectEvent::AttackCommitted, CastOriginKind::Normal).commands.empty());
    CHECK(cast(2, EffectEvent::UltimateCommitted, CastOriginKind::FreeRepeat).commands.empty());
    CHECK(runtime.units.requireCore(1).shield == 30);
    REQUIRE(cast(3, EffectEvent::UltimateCommitted, CastOriginKind::Ultimate).commands.size() == 1);
    CHECK(runtime.units.requireCore(1).shield == 110);
    cast(4, EffectEvent::UltimateCommitted, CastOriginKind::Ultimate);
    CHECK(runtime.units.requireCore(1).shield == 110);
    auto damage = runtime.units.require(1).damageState(0);
    damage.shield = 50;
    runtime.units.writeDamageUnit(damage);
    cast(5, EffectEvent::UltimateCommitted, CastOriginKind::Ultimate);
    CHECK(runtime.units.requireCore(1).shield == 110);
}

TEST_CASE("Withering bloom alternates natural ultimates and heals self plus the lowest other ally",
          "[battle][effect][lore-equipment][tianlong]")
{
    auto runtime = runtimeWithTwoUnits();
    runtime.units.requireCore(1).vitals = {100, 1000, 100, 100};
    runtime.units.append(runtimeUnit(3, 0, 300, 2000));
    runtime.units.append(runtimeUnit(4, 0, 200, 1000));
    std::vector<GameplayEffect> effects;
    std::vector<EffectRule> rules;
    std::uint64_t nextId = 100;
    REQUIRE(parseGameplayEffects(YAML::Load(
        "[{類型: 枯榮禪境, 減傷百分比: 30, 持續幀數: 60, 生命治療百分比: 8}]"),
        effects, rules, nextId, "測試"));
    for (const auto& rule : rules)
        runtime.effectRules.append(binding(EffectSourceKind::EquipmentSynergy, 900, 1, 0), rule);
    int ordinal{};
    const auto cast = [&](CastOriginKind origin = CastOriginKind::Ultimate)
    {
        auto provenance = ultimateCast(++ordinal);
        provenance.origin = origin;
        auto result = BattleEffectEventBridge{}.dispatch(runtime,
            {.frame = ordinal, .eventOrdinal = static_cast<std::uint64_t>(ordinal), .ownerUnitId = 1},
            EffectEvent::UltimateCommitted, CastCommitEventData{.provenance = provenance, .targetUnitId = 2});
        BattleEffectCommandSystem{}.reduce(runtime, result.commands);
        return result;
    };
    REQUIRE(cast().commands.size() == 1);
    REQUIRE(runtime.effectCommands.attributeModifiers.size() == 1);
    CHECK(runtime.effectCommands.attributeModifiers.front().amount == 30);
    CHECK(runtime.effectCommands.attributeModifiers.front().expiresFrameExclusive == 61);
    CHECK(runtime.units.requireCore(1).vitals.hp == 100);
    CHECK(cast(CastOriginKind::FreeRepeat).commands.empty());
    REQUIRE(cast().commands.size() == 2);
    CHECK(runtime.units.requireCore(1).vitals.hp == 180);
    CHECK(runtime.units.requireCore(3).vitals.hp == 460);
    CHECK(runtime.units.requireCore(4).vitals.hp == 200);
    REQUIRE(cast().commands.size() == 1);
    CHECK(runtime.effectCommands.attributeModifiers.size() == 1);
    CHECK(runtime.effectCommands.attributeModifiers.front().expiresFrameExclusive == 64);
    runtime.units.requireCore(3).alive = false;
    runtime.units.requireCore(4).alive = false;
    REQUIRE(cast().commands.size() == 1);
    CHECK(runtime.units.requireCore(1).vitals.hp == 260);
    runtime.units.requireCore(3).alive = true;
    REQUIRE(cast().commands.size() == 1);
    REQUIRE(cast().commands.size() == 2);
    CHECK(runtime.units.requireCore(1).vitals.hp == 340);
    CHECK(runtime.units.requireCore(3).vitals.hp == 620);
}

TEST_CASE("Yang finger heals once per natural cast by capped distinct enemy count",
          "[battle][effect][lore-equipment][tianlong]")
{
    auto runtime = runtimeWithTwoUnits();
    runtime.units.requireCore(1).vitals = {600, 1000, 100, 100};
    runtime.units.append(runtimeUnit(3, 0, 300, 2000));
    std::vector<GameplayEffect> effects;
    std::vector<EffectRule> rules;
    std::uint64_t nextId = 100;
    REQUIRE(parseGameplayEffects(YAML::Load(
        "[{類型: 一陽濟世, 每名敵人治療百分比: 3, 敵人數上限: 3}]"),
        effects, rules, nextId, "測試"));
    for (const auto& rule : rules)
        runtime.effectRules.append(binding(EffectSourceKind::EquipmentSynergy, 900, 1, 0), rule);
    int ordinal{};
    const auto settle = [&](std::set<int> hits, CastOriginKind origin = CastOriginKind::Normal)
    {
        auto provenance = ultimateCast(++ordinal);
        provenance.origin = origin;
        CastAggregateEventData payload;
        payload.provenance = provenance;
        payload.aggregate.distinctHitUnitIds = std::move(hits);
        auto result = BattleEffectEventBridge{}.dispatch(runtime,
            {.frame = ordinal, .eventOrdinal = static_cast<std::uint64_t>(ordinal), .ownerUnitId = 1},
            EffectEvent::CastSettled, std::move(payload));
        BattleEffectCommandSystem{}.reduce(runtime, result.commands);
        return result;
    };
    CHECK(settle({}).commands.empty());
    REQUIRE(settle({2, 2, 2}).commands.size() == 1);
    CHECK(runtime.units.requireCore(3).vitals.hp == 360);
    REQUIRE(settle({2, 4}).commands.size() == 1);
    CHECK(runtime.units.requireCore(3).vitals.hp == 480);
    REQUIRE(settle({2, 4, 5, 6}, CastOriginKind::Ultimate).commands.size() == 1);
    CHECK(runtime.units.requireCore(3).vitals.hp == 660);
    CHECK(settle({2, 4, 5}, CastOriginKind::FreeRepeat).commands.empty());
    CHECK(settle({2, 4, 5}, CastOriginKind::AssistedAttack).commands.empty());
    runtime.units.requireCore(1).vitals.hp = 100;
    REQUIRE(settle({2}).commands.size() == 1);
    CHECK(runtime.units.requireCore(1).vitals.hp == 130);
    CHECK(runtime.units.requireCore(3).vitals.hp == 660);
}

TEST_CASE("Emergency berserk heals once below its threshold and shares the timed Mingjiao effects",
          "[battle][effect][bridge][berserk][regression]")
{
    std::vector<GameplayEffect> effects;
    std::vector<EffectRule> rules;
    std::uint64_t id{};
    REQUIRE(parseGameplayEffects(YAML::Load(R"(
- 類型: 低血緊急回血狂暴
  生命門檻百分比: 20
  治療生命百分比: 20
  暴擊百分比: 100
  攻速加成百分比: 30
  吸血百分比: 100
  持續幀數: 50
)"), effects, rules, id, "低血狂暴測試"));
    auto runtime = runtimeWithTwoUnits();
    auto& owner = runtime.units.require(1);
    owner.core.vitals = {200, 1000, 100, 100};
    owner.core.animation.cooldown = 83;
    auto ownerStatus = owner.statusDamageState();
    BattleStatusSystem(runtime.status.config).apply(
        ownerStatus, {.kind = BattleStatusKind::Stun, .durationFrames = 80});
    owner.writeStatusDamageResult(ownerStatus);
    runtime.effectRules.append(binding(EffectSourceKind::Combo, 7, 1, 0), rules);
    const auto advance = [&](int frame)
    {
        BattleEffectEventBridge bridge;
        const auto event = bridge.makeEvent(runtime,
            {.frame = frame, .eventOrdinal = static_cast<std::uint64_t>(frame), .ownerUnitId = 1},
            EffectEvent::FrameAdvanced, FrameTickEventData{.deltaFrames = 1});
        auto dispatched = bridge.dispatchFrameAdvanced(runtime, event);
        BattleEffectCommandSystem().reduce(runtime, dispatched.commands);
        return dispatched.commands.size();
    };
    CHECK(advance(1) == 0);
    CHECK(owner.status.effects.has(BattleStatusKind::Stun));
    owner.core.vitals.hp = 199;
    CHECK(advance(2) == 6);
    CHECK(owner.core.vitals.hp == 399);
    CHECK(owner.core.animation.cooldown == 0);
    CHECK_FALSE(owner.status.effects.has(BattleStatusKind::Stun));
    // 與完整幀流程相同：每幀開始效果先結算，再遞減狀態計時。
    BattleStatusSystem(runtime.status.config).tick(runtime.units);
    CHECK(owner.status.effects.remainingFrames(BattleStatusKind::Berserk) == 50);
    CHECK_FALSE(runtime.units.require(2).status.effects.has(BattleStatusKind::Berserk));
    const auto attribute = [&](BattleAttribute kind, int frame) {
        return BattleEffectCommandSystem::queryAttribute(runtime,
            {.unitId = 1, .attribute = kind, .baseValue = 0, .frame = frame});
    };
    CHECK(attribute(BattleAttribute::CriticalChance, 2) == 100);
    CHECK(attribute(BattleAttribute::AttackSpeed, 2) == 30);
    const auto attackDamage = [&] (int frame) {
        const auto self = makeEffectUnitSnapshot(runtime, owner);
        const auto enemy = makeEffectUnitSnapshot(runtime, runtime.units.require(2));
        return BattleEffectEventBridge().dispatch(runtime,
            {.frame = frame, .eventOrdinal = 100, .ownerUnitId = 1}, EffectEvent::DamageResolved,
            DamageResultEventData{
                .origin = EffectAttackDamageOrigin{attackProvenance(ultimateCast(1))},
                .attackerBefore = self, .defenderBefore = enemy, .defenderAfter = enemy,
                .resolvedDamage = 100, .finalHpDamage = 60, .damageKind = BattleDamageKind::Skill});
    };
    auto healed = attackDamage(2);
    REQUIRE(healed.commands.size() == 1);
    CHECK(std::get<ChangeResourceEffectCommand>(healed.commands.front().value).resolvedAmount() == 60);
    BattleEffectCommandSystem().reduce(runtime, healed.commands);
    CHECK(owner.core.vitals.hp == 459);
    owner.core.vitals.hp = 100;
    CHECK(advance(3) == 0);
    CHECK(owner.core.vitals.hp == 100);
    for (int elapsed = 0; elapsed < 49; ++elapsed) BattleStatusSystem(runtime.status.config).tick(runtime.units);
    CHECK(owner.status.effects.remainingFrames(BattleStatusKind::Berserk) == 1);
    CHECK(attribute(BattleAttribute::CriticalChance, 51) == 100);
    BattleStatusSystem(runtime.status.config).tick(runtime.units);
    CHECK_FALSE(owner.status.effects.has(BattleStatusKind::Berserk));
    CHECK(attribute(BattleAttribute::CriticalChance, 52) == 0);
    CHECK(attribute(BattleAttribute::AttackSpeed, 52) == 0);
    CHECK(attackDamage(52).commands.empty());
    CHECK(advance(52) == 0);
}

TEST_CASE("Low health combat bonuses use strict thresholds and expire after recovery",
          "[battle][effect][bridge][low-health][regression]")
{
    const bool percent = GENERATE(false, true);
    std::vector<GameplayEffect> effects;
    std::vector<EffectRule> rules;
    std::uint64_t id{};
    REQUIRE(parseGameplayEffects(YAML::Load(percent
        ? "[{類型: 低血攻防百分比加成, 生命門檻百分比: 50, 攻防百分比: 50}]"
        : "[{類型: 低血攻防加成, 生命門檻百分比: 50, 攻防點數: 50}]"),
        effects, rules, id, "低血攻防測試"));
    auto runtime = runtimeWithTwoUnits();
    auto& owner = runtime.units.require(1);
    owner.core.vitals = {50, 100, 0, 0};
    runtime.effectRules.append(binding(EffectSourceKind::Combo, 7, 1, 0), rules);
    const auto advance = [&](int frame) {
        BattleEffectEventBridge bridge;
        const auto event = bridge.makeEvent(runtime,
            {.frame = frame, .eventOrdinal = static_cast<std::uint64_t>(frame), .ownerUnitId = 1},
            EffectEvent::FrameAdvanced, FrameTickEventData{.deltaFrames = 1});
        auto dispatched = bridge.dispatchFrameAdvanced(runtime, event);
        BattleEffectCommandSystem().reduce(runtime, dispatched.commands);
    };
    const auto value = [&](BattleAttribute kind, int frame) {
        return BattleEffectCommandSystem::queryAttribute(runtime,
            {.unitId = 1, .attribute = kind, .baseValue = 120, .frame = frame});
    };
    advance(1);
    CHECK(value(BattleAttribute::Attack, 1) == 120);
    owner.core.vitals.hp = 49;
    advance(2);
    CHECK(value(BattleAttribute::Attack, 2) == (percent ? 180 : 170));
    CHECK(value(BattleAttribute::Defence, 2) == (percent ? 180 : 170));
    advance(3);
    CHECK(value(BattleAttribute::Attack, 3) == (percent ? 180 : 170));
    owner.core.vitals.hp = 50;
    advance(4);
    CHECK(value(BattleAttribute::Attack, 4) == 120);
    CHECK(value(BattleAttribute::Defence, 4) == 120);
}
