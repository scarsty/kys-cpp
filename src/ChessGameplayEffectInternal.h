#ifndef KYS_SRC_CHESS_GAMEPLAY_EFFECT_INTERNAL_H
#define KYS_SRC_CHESS_GAMEPLAY_EFFECT_INTERNAL_H

#include "ChessBattleEffectSemantics.h"
#include "ChessBattleTerms.h"
#include "ChessGameplayEffect.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <format>
#include <limits>
#include <utility>

namespace KysChess::GameplayEffects
{

// Compact descriptions follow "<trigger>: <effect>", with chance after the colon and durations in seconds.
// Use "+N ATK / +N DEF" style for attack/defense and "<stat>+N" for others; keep runtime details in full descriptions only.
inline std::string compactAttributeDescription(BattleAttribute attribute, int amount, bool percent)
{
    const auto unit = percent ? "%" : "";
    switch (attribute)
    {
    case BattleAttribute::Attack: return std::format("{:+}{}攻", amount, unit);
    case BattleAttribute::Defence: return std::format("{:+}{}防", amount, unit);
    case BattleAttribute::Speed: return std::format("速度{:+}{}", amount, unit);
    case BattleAttribute::BlockChance: return std::format("格擋{:+}{}", amount, unit);
    case BattleAttribute::DodgeChance: return std::format("閃避{:+}{}", amount, unit);
    case BattleAttribute::CriticalChance: return std::format("暴擊{:+}{}", amount, unit);
    case BattleAttribute::CriticalDamage: return std::format("暴傷{:+}{}", amount, unit);
    default: std::unreachable();
    }
}

// Fields describe only numeric values and bounded gameplay options, never exposing runtime triggers, conditions, or state machines.
template <class T>
struct Parameter
{
    GameplayEffectParameter info;
    int T::* member;
    // Marks effect magnitude only; trigger thresholds, intervals, and options are not scaled by neigong doubling.
    bool doubled = false;
};

template <class T>
GameplayEffectRegistration registration()
{
    // Each effect type has a single registration entry.
    static constexpr auto parameters = []
    {
        std::array<GameplayEffectParameter, T::Parameters.size()> result{ };
        for (std::size_t i = 0; i < result.size(); ++i) { result[i] = T::Parameters[i].info; }
        return result;
    }();
    return { T::Name,
        parameters,
        [](std::span<const int> values) -> GameplayEffect
        {
            assert(values.size() == T::Parameters.size());
            auto effect = std::make_shared<T>();
            for (std::size_t i = 0; i < T::Parameters.size(); ++i) { effect.get()->*T::Parameters[i].member = values[i]; }
            return effect;
        },
        [](const GameplayEffectDefinition& original) -> GameplayEffect
        {
            auto effect = std::make_shared<T>(static_cast<const T&>(original));
            for (const auto& parameter : T::Parameters)
            {
                if (parameter.doubled)
                {
                    auto& value = effect.get()->*parameter.member;
                    value = std::clamp(value * 2, parameter.info.minimum, parameter.info.maximum);
                }
            }
            return effect;
        } };
}

inline std::vector<EffectAction> berserkActions(
    int criticalPercent, int attackSpeedPercent, int lifestealPercent, int frames, bool appliedBeforeStatusTick = false)
{
    auto behavior = std::make_shared<StatusBehaviorDefinition>();
    behavior->rules = { EffectRule{
        .id = EffectRuleId{ 1 },
        .event = EffectEvent::DamageResolved,
        .observation = EffectObservationScope::StatusHolderEventSource,
        .selector = EffectSelector{ .kind = EffectSelectorKind::StatusHolder },
        .conditions = { DamagePerspectiveCondition{ }, DamageOriginIsAttackCondition{ } },
        .actions = { EffectAction{ .value = ChangeResourceAction{
                                       .amount = EffectNumber{ .base = EffectNumberBase::FinalHpDamage, .percent = lifestealPercent },
                                       .healKind = EffectHealKind::Lifesteal } } } } };
    return {
        EffectAction{ .value = ChangeResourceAction{
                          .resource = BattleResource::ActiveCooldown,
                          .amount = EffectNumber{ .base = EffectNumberBase::TargetCurrentCooldown, .percent = 100 },
                          .kind = ResourceChangeKind::Remove } },
        EffectAction{ .value = RemoveStatusAction{ .statuses = { BattleStatusKind::Stun } } }, EffectAction{ .value = ModifyAttributeAction{ .attribute = BattleAttribute::CriticalChance, .amount = EffectNumber{ .flat = criticalPercent }, .operation = AttributeOperation::PercentagePointAdd, .durationFrames = frames } }, EffectAction{ .value = ModifyAttributeAction{ .attribute = BattleAttribute::AttackSpeed, .amount = EffectNumber{ .flat = attackSpeedPercent }, .operation = AttributeOperation::PercentagePointAdd, .durationFrames = frames } }, EffectAction{ .value = ApplyStatusAction{ .status = BattleStatusKind::Berserk,
                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                        // Frame-start effects decrement status timers on the same frame; add 1 tick back so expiry matches the attribute modifier.
                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                        .durationFrames = frames + (appliedBeforeStatusTick ? 1 : 0),
                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                        .reapplication = StatusReapplicationPolicy::RefreshDuration,
                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                        .behavior = std::move(behavior) } }
    };
}

inline std::string berserkDescription(EffectDescriptionContext context,
    int criticalPercent, int attackSpeedPercent, int lifestealPercent, int frames)
{
    return std::format("立即準備下次出招並解除眩暈。狂暴{}，暴擊率+{}%、攻速+{}%、攻擊吸血{}%",
        context.duration(frames), criticalPercent, attackSpeedPercent, lifestealPercent);
}

inline ChangeResourceAction recoveryAmount(BattleResource resource, int flat, int perStar, int maxHpPercent,
    EffectNumberBase hpBase = EffectNumberBase::TargetMaxHp)
{
    ChangeResourceAction action{
        .resource = resource,
        .amount = EffectNumber{ .base = hpBase, .flat = flat, .percent = maxHpPercent },
        .kind = resource == BattleResource::Hp ? ResourceChangeKind::Restore : ResourceChangeKind::Grant
    };
    if (perStar != 0)
    {
        action.additionalAmount = EffectNumber{ .base = EffectNumberBase::SourceStar, .percent = perStar * 100 };
    }
    return action;
}

inline std::string recoveryDescription(int flat, int perStar, int maxHpPercent)
{
    std::string result;
    const auto append = [&](std::string term)
    {
        if (!result.empty())
        {
            result += "+";
        }
        result += term;
    };
    if (flat != 0)
    {
        append(std::to_string(flat));
    }
    if (perStar != 0)
    {
        append(std::format("{}×星級", perStar));
    }
    if (maxHpPercent != 0)
    {
        append(std::format("血上限{}%", maxHpPercent));
    }
    return result.empty() ? "0" : result;
}

inline std::string recoveryDurationDescription(EffectDescriptionContext context, int flatTicks, int perStarTicks)
{
    std::string result;
    const auto append = [&](std::string term)
    {
        if (!result.empty())
        {
            result += "+";
        }
        result += term;
    };
    if (flatTicks != 0)
    {
        append(context.duration(flatTicks));
    }
    if (perStarTicks != 0)
    {
        append(std::format("{}×星級", context.duration(perStarTicks)));
    }
    return result.empty() ? context.duration(0) : result;
}

inline ApplyStatusAction catalogStatus(ApplyStatusAction action)
{
    action.behavior = makeCatalogOwnedStatusBehavior(action);
    return action;
}


}    // namespace KysChess::GameplayEffects

#endif // KYS_SRC_CHESS_GAMEPLAY_EFFECT_INTERNAL_H
