#ifndef KYS_SRC_CHESS_GAMEPLAY_EFFECT_H
#define KYS_SRC_CHESS_GAMEPLAY_EFFECT_H

#include "ChessBattleEffectTypes.h"
#include "ChessBattleTerms.h"
#include "ChessDiagnostics.h"

#include <memory>
#include <span>
#include <string>
#include <vector>

namespace YAML
{
class Node;
}

namespace KysChess
{

enum class EffectDescriptionStyle
{
    Full,
    Compact
};

class EffectDescriptionContext
{
public:
    using DurationFormatter = std::string (*)(int);

    EffectDescriptionContext(EffectDescriptionStyle style,
        DurationFormatter formatDuration = BattleTerms::formatBattleSeconds)
        : style_(style), formatDuration_(formatDuration) {}

    bool operator==(EffectDescriptionStyle style) const { return style_ == style; }
    std::string duration(int frames) const { return formatDuration_(frames); }
    EffectDescriptionContext withStyle(EffectDescriptionStyle style) const { return {style, formatDuration_}; }

private:
    EffectDescriptionStyle style_;
    DurationFormatter formatDuration_;
};

// Immutable gameplay definition. Compiled rules feed the existing battle scheduler; descriptions read only this definition.
class GameplayEffectDefinition
{
public:
    virtual ~GameplayEffectDefinition() = default;
    virtual std::string_view name() const = 0;
    virtual std::vector<EffectRule> buildRules() const = 0;
    virtual std::string describe(EffectDescriptionContext context) const = 0;
    virtual std::string describeWithGlossary(EffectDescriptionContext) const { return {}; }
};

struct GameplayEffectParameter
{
    std::string_view name;
    int minimum{ };
    int maximum{ };
    std::span<const std::string_view> choices{ };
    std::optional<int> defaultValue;
};

struct GameplayEffectRegistration
{
    std::string_view name;
    std::span<const GameplayEffectParameter> parameters;
    GameplayEffect (*create)(std::span<const int> values);
    GameplayEffect (*doubled)(const GameplayEffectDefinition& original);
};

std::span<const GameplayEffectRegistration> gameplayEffectCatalog();

std::vector<EffectRule> doubledGameplayEffectRules(
    std::span<const GameplayEffect> effects, std::span<const EffectRule> originalRules);

bool parseGameplayEffects(const YAML::Node& node, std::vector<GameplayEffect>& effects, std::vector<EffectRule>& rules,
    std::uint64_t& nextRuleId, const std::string& context,
    const ChessDiagnosticSink& diagnostics = { });

}    // namespace KysChess

#endif // KYS_SRC_CHESS_GAMEPLAY_EFFECT_H
