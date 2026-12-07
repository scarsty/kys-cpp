#include "ChessEffectDescription.h"

#include <cassert>
#include <charconv>

namespace KysChess
{
namespace
{
// Delimit exact frame counts while composing effect descriptions with std::format.
// Resolve the tokens to ordinary seconds text and spans before exposing the descriptions.
constexpr char durationDelimiter = '\x1f';

std::string durationToken(int frames)
{
    return std::format("{}{}{}", durationDelimiter, frames, durationDelimiter);
}

ChessAnnotatedText annotateEffectText(std::string_view source)
{
    ChessAnnotatedText result;
    std::size_t cursor = 0;
    for (auto start = source.find(durationDelimiter); start != std::string_view::npos;
         start = source.find(durationDelimiter, cursor))
    {
        const auto end = source.find(durationDelimiter, start + 1);
        assert(end != std::string_view::npos);
        int frames{};
        [[maybe_unused]] const auto parsed =
            std::from_chars(source.data() + start + 1, source.data() + end, frames);
        assert(parsed.ec == std::errc{} && parsed.ptr == source.data() + end);

        result.text += source.substr(cursor, start - cursor);
        appendChessDuration(result, frames);
        cursor = end + 1;
    }
    result.text += source.substr(cursor);
    annotateChessGlossaryTerms(result);
    return result;
}
}

RenderedEffectDescription describeGameplayEffects(std::span<const GameplayEffect> effects, EffectDescriptionStyle style)
{
    RenderedEffectDescription result;
    if (effects.empty()) { return result; }
    RenderedEffectDescriptionSection section;
    const EffectDescriptionContext context{style, durationToken};
    for (const auto& effect : effects)
    {
        assert(effect);
        auto text = annotateEffectText(effect->describe(context));
        assert(!text.text.empty());
        RenderedEffectDescriptionBlock block;
        block.rows.push_back({
            .kind = EffectDescriptionRowKind::Prose,
            .text = std::move(text.text),
            .breakBefore
            = section.blocks.empty() ? EffectDescriptionSemanticBreak::None : EffectDescriptionSemanticBreak::Block,
            .wrapping = DisplayTextWrapping::Prose,
            .terms = std::move(text.terms),
            .glossary = annotateEffectText(effect->describeWithGlossary(context)),
        });
        section.blocks.push_back(std::move(block));
    }
    result.sections.push_back(std::move(section));
    return result;
}

RenderedEffectDescription describeGameplayEffectsAndManagementRules(
    std::span<const GameplayEffect> effects,
    std::span<const ChessNonBattleRule> managementRules,
    EffectDescriptionStyle style)
{
    auto result = describeGameplayEffects(effects, style);
    for (const auto& rule : managementRules)
    {
        appendStandaloneDescriptionRow(
            result,
            chessNonBattleRuleDescription(rule));
    }
    return result;
}

void appendStandaloneDescriptionRow(
    RenderedEffectDescription& description,
    std::string text)
{
    const bool followsExistingContent = !description.sections.empty();
    if (description.sections.empty()) description.sections.emplace_back();
    RenderedEffectDescriptionBlock block;
    auto terms = chessEffectTerms(text);
    block.rows.push_back({
        .kind = EffectDescriptionRowKind::Prose,
        .text = std::move(text),
        .indent = 0,
        .breakBefore = followsExistingContent
            ? EffectDescriptionSemanticBreak::Block
            : EffectDescriptionSemanticBreak::None,
        .terms = std::move(terms),
    });
    description.sections.back().blocks.push_back(std::move(block));
}

std::vector<std::string> effectDescriptionTextRows(const RenderedEffectDescription& rendered)
{
    std::vector<std::string> result;
    for (const auto& section : rendered.sections)
    {
        if (section.heading) { result.push_back(*section.heading); }
        for (const auto& block : section.blocks)
        {
            for (const auto& row : block.rows) { result.push_back(row.text); }
        }
    }
    return result;
}

std::string joinEffectDescriptionRows(const RenderedEffectDescription& rendered, std::string_view separator)
{
    std::string result;
    for (const auto& row : effectDescriptionTextRows(rendered))
    {
        if (!result.empty()) { result += separator; }
        result += row;
    }
    return result;
}

}    // namespace KysChess
