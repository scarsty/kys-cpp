#pragma once

#include "ChessBattleEffectTypes.h"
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

// Immutable gameplay definition. Compiled rules feed the existing battle scheduler; descriptions read only this definition.
class GameplayEffectDefinition
{
public:
    virtual ~GameplayEffectDefinition() = default;
    virtual std::string_view name() const = 0;
    virtual std::vector<EffectRule> buildRules() const = 0;
    virtual std::string describe(EffectDescriptionStyle style) const = 0;
    virtual std::string describeWithGlossary() const { return {}; }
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
