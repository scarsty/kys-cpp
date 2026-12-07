#include "BattleSceneInspector.h"

#include "BattlePieceInspector.h"
#include "BattleReport.h"
#include "ChessGameContent.h"
#include "ChessUiStyle.h"
#include "UIRenderer.h"
#include "battle/BattleCastSystem.h"
#include "battle/BattleCoreActions.h"

#include <cmath>
#include <limits>

namespace
{
namespace Ui = KysChess::ChessUiStyle;

void drawResourceBar(UiRect frame, int value, int maximum, Color color, const char* name)
{
    Ui::label(name, Ui::Type::metadata, frame.x, frame.y, Ui::muted, 56);
    const auto amount = std::format("{} / {}", value, maximum);
    const int width = Font::getTextDrawSize(amount) * Ui::Type::body / 2;
    Ui::label(amount, Ui::Type::body, frame.x + frame.w - width, frame.y, Ui::ink, width);
    const int barY = frame.y + 24;
    UIRenderer::getInstance()->fillRoundedRect(Ui::quietFill, frame.x, barY, frame.w, 12, 3);
    // Units with zero max MP still display an empty MP bar and numeric readout.
    const int fill = maximum > 0 ? int(std::int64_t(frame.w) * std::clamp(value, 0, maximum) / maximum) : 0;
    if (fill > 0)
    {
        UIRenderer::getInstance()->fillRoundedRect(color, frame.x, barY, fill, 12, 3);
    }
}

const char* effectLifetimeLabel(KysChess::BattleEffectLifetime lifetime)
{
    using KysChess::BattleEffectLifetime;
    switch (lifetime)
    {
    case BattleEffectLifetime::Timed: return "限時";
    case BattleEffectLifetime::Consumable: return "可消耗";
    case BattleEffectLifetime::Ongoing: return "常駐";
    }
    std::unreachable();
}

struct EffectCard
{
    std::vector<KysChess::PanelTextPhysicalLine> lines;
    std::vector<KysChess::PanelTextPhysicalLine> metadata;
    int height{};
};
}

int battleScenePieceAtPoint(std::span<const BattleScenePieceHitTarget> targets, UiPoint point)
{
    // In crowded clusters, pick the unit center closest to the cursor instead of breaking ties by unit ID.
    int selected = -1;
    float nearest = std::numeric_limits<float>::max();
    for (const auto& target : targets)
    {
        const auto& rect = target.frame;
        if (!rect.contains(point))
        {
            continue;
        }
        const float distance = std::hypot(point.x - rect.x - rect.w / 2, point.y - rect.y - rect.h / 2);
        if (distance < nearest)
        {
            selected = target.unitId;
            nearest = distance;
        }
    }
    return selected;
}

void drawBattleScenePieceOutline(UiFloatRect frame, Color color)
{
    UIRenderer::getInstance()->drawRoundedRect(color, int(frame.x), int(frame.y), int(frame.w), int(frame.h), 6);
}

std::vector<KysChess::ChessTermMark> drawBattleSceneInspector(
    const KysChess::Battle::BattleRuntimeState& runtime,
    const KysChess::ChessGameContent& content,
    const BattleReport& report,
    std::span<const BattleScenePieceHitTarget> targets,
    int inspectedUnitId,
    BattleInspectorLayout& layout,
    int uiWidth)
{
    using namespace KysChess;
    using namespace KysChess::Battle;
    if (inspectedUnitId < 0)
    {
        Ui::panel(440, 660, 400, 44);
        Ui::controlLabel({440, 660, 400, 44}, "點選棋子查看屬性與狀態", 18, Ui::muted, Ui::Icon::Eye);
        return {};
    }
    const auto& unit = runtime.units.requireCore(inspectedUnitId);
    for (const auto& target : targets)
    {
        if (target.unitId != inspectedUnitId) continue;
        drawBattleScenePieceOutline(target.frame, Ui::gold);
    }

    const auto effects = battlePieceEffectRows(runtime, unit.id);
    std::vector<EffectCard> cards;
    std::vector<int> heights;
    for (const auto& effect : effects)
    {
        ChessAnnotatedText value{.text = effect.value};
        if (effect.durationBudgetFrames)
        {
            value.text = "剩餘可抵銷 ";
            appendChessDuration(value, *effect.durationBudgetFrames);
        }
        if (!effect.quantity.empty()) value.text += (value.text.empty() ? "" : " · ") + effect.quantity;
        std::vector<PanelTextSourceRow> rows;
        if (!value.text.empty())
            rows.push_back({.text = std::move(value.text), .terms = std::move(value.terms)});
        if (!effect.detail.empty())
            rows.push_back({.text = effect.detail});
        auto lines = layoutPanelText(rows, 224, 16, true).lines;

        ChessAnnotatedText metadata{.text = effect.source.empty() ? "" : "來源 " + effect.source};
        if (effect.remainingFrames)
        {
            metadata.text += metadata.text.empty() ? "剩 " : " · 剩 ";
            appendChessDuration(metadata, *effect.remainingFrames);
        }
        std::vector<PanelTextPhysicalLine> metadataLines;
        if (!metadata.text.empty())
        {
            const PanelTextSourceRow row{.text = std::move(metadata.text), .terms = std::move(metadata.terms)};
            metadataLines = layoutPanelText(std::span(&row, 1), 224, 14, true).lines;
        }
        const int height = 36 + int(lines.size()) * 20 + int(metadataLines.size()) * 18;
        heights.push_back(height);
        cards.push_back({std::move(lines), std::move(metadataLines), height});
    }
    layout = makeBattleInspectorLayout(heights, layout.page);
    auto controls = makeBattleControlLayout(uiWidth);
    addBattleInspectorControls(controls, layout);
    const auto pointer = PointerInput::instance().logicalPointerUiPosition();
    std::vector<ChessTermMark> marks;
    const auto drawText = [&](const PanelTextPhysicalLine& line, int x, int y, Color color)
    {
        auto links = drawChessTermLine(line, x, y, color);
        marks.insert(marks.end(), links.begin(), links.end());
    };
    const auto control = [&](BattleControlId id, UiRect frame, Ui::Icon icon, bool disabled)
    {
        const Ui::ControlState state{.hovered = controls.hitTest(pointer) == id, .disabled = disabled};
        Ui::controlSurface(frame, state);
        Ui::controlLabel(frame, {}, 18, Ui::controlText(state), icon, Ui::controlText(state));
    };

    const auto summary = BattleInspectorLayout::summary;
    Ui::panel(summary.x, summary.y, summary.w, summary.h);
    // Share panel and dividers; align resource, attribute, and combat-stat columns cleanly instead of mixing card styles.
    UIRenderer::getInstance()->fillColor(Ui::line, 624, 576, 1, 112);
    UIRenderer::getInstance()->fillColor(Ui::line, 936, 576, 1, 112);
    Ui::asset("head", unit.headId, {320, 576, 64, 64});
    Ui::label(unit.name, Ui::Type::sectionTitle, 396, 576, Ui::gold, 216);
    Ui::label(std::format("{} · {}星{}{}", unit.team == 0 ? "我方" : "敵方", unit.star,
        unit.cloneSourceUnitId >= 0 ? " · 分身" : "", unit.alive ? "" : " · 已退場"),
        Ui::Type::metadata, 396, 608, unit.alive ? Ui::muted : Ui::negative, 216);
    Ui::label(unit.skillNames, Ui::Type::metadata, 320, 646, Ui::ink, 296);

    const auto equipment = [&](int id, Ui::Icon symbol, int x, const char* empty)
    {
        if (id >= 0)
        {
            Ui::asset("item", id, {x, 676, 20, 20});
            Ui::label(content.items().at(id).name, Ui::Type::metadata, x + 28, 678, Ui::ink, 116);
        }
        else
        {
            Ui::asset("chess-preparation", Ui::iconId(symbol), {x, 676, 20, 20}, false, Ui::muted);
            Ui::label(empty, Ui::Type::metadata, x + 28, 678, Ui::muted, 116);
        }
    };
    equipment(unit.weaponId, Ui::Icon::Sword, 320, "未裝備武器");
    equipment(unit.armorId, Ui::Icon::Armor, 472, "未裝備防具");

    drawResourceBar({644, 576, 272, 36}, unit.vitals.hp, unit.vitals.maxHp, {38, 170, 76, 255}, "生命");
    drawResourceBar({644, 624, 272, 36}, unit.vitals.mp, unit.vitals.maxMp, {38, 112, 224, 255}, "內力");
    if (unit.alive && unit.animation.cooldown > 0)
    {
        ChessAnnotatedText cooldown{.text = "下次出招 "};
        appendChessDuration(cooldown, unit.animation.cooldown, true);
        drawText({.text = std::move(cooldown.text), .fontSize = Ui::Type::metadata,
            .terms = std::move(cooldown.terms)}, 644, 678, Ui::muted);
    }
    else
        Ui::label(unit.alive ? "出招就緒" : "已退場", Ui::Type::metadata, 644, 678, Ui::muted, 156);
    Ui::asset("chess-status", int(BattleEffectIcon::Shield), {808, 676, 20, 20}, false, Ui::context);
    Ui::label(std::to_string(unit.shield), Ui::Type::metadata, 836, 678, Ui::context, 80);

    const auto stat = [&](const char* name, std::string value, int x, int y, int width, Color color)
    {
        Ui::label(name, Ui::Type::metadata, x, y, Ui::muted, width);
        Ui::label(value, Ui::Type::sectionTitle, x, y + 24, color, width);
    };
    const int liveAttack = effectAdjustedAttribute(runtime, unit.id, BattleAttribute::Attack, unit.stats.attack);
    const int liveDefence = effectAdjustedAttribute(runtime, unit.id, BattleAttribute::Defence, unit.stats.defence);
    const int liveSpeed = effectAndAreaAdjustedSpeed(runtime, unit.id, unit.stats.speed);
    const double liveAps = KysChess::Battle::CoreDetail::battleRuntimeUnitAttackSpeed(runtime, unit.id);
    stat("攻擊", std::to_string(liveAttack), 956, 576, 68, Ui::ink);
    stat("防禦", std::to_string(liveDefence), 1028, 576, 68, Ui::ink);
    stat("輕功", std::to_string(liveSpeed), 1100, 576, 68, Ui::ink);
    stat("攻速", std::format("{:.2f}", liveAps), 1172, 576, 80, Ui::context);
    const auto found = report.stats().find(unit.id);
    // Units that have neither dealt nor taken damage have no combat-stat entry yet.
    const int dealt = found == report.stats().end() ? 0 : found->second.damageDealt;
    const int taken = found == report.stats().end() ? 0 : found->second.damageTaken;
    stat("造成傷害", std::to_string(dealt), 956, 648, 140, Ui::gold);
    stat("承受傷害", std::to_string(taken), 1108, 648, 140, Ui::negative);

    const auto frame = layout.effects;
    Ui::panel(frame.x, frame.y, frame.w, frame.h);
    const int negativeCount = int(std::count_if(effects.begin(), effects.end(), [](const auto& effect) { return effect.negative; }));
    Ui::label(std::format("增益 {}", int(effects.size()) - negativeCount), 18, 28, frame.y + 10, Ui::positive, 120);
    Ui::label(std::format("減益 {}", negativeCount), 18, 160, frame.y + 10, Ui::negative, 120);
    if (effects.empty())
        Ui::controlLabel({28, frame.y + BattleInspectorLayout::effectHeader, 252, 28}, "目前無增益或減益", 16, Ui::muted);

    const auto& page = layout.pages[layout.page];
    int y = frame.y + BattleInspectorLayout::effectHeader;
    for (int row = page.firstRow; row < page.firstRow + page.rowCount; ++row)
    {
        const auto& card = cards[row];
        const auto& effect = effects[row];
        const Color color = effect.negative ? Ui::negative : Ui::positive;
        Ui::panel(28, y, 252, card.height, Ui::quietFill);
        UIRenderer::getInstance()->fillColor(color, 28, y + 8, 2, card.height - 16);
        Ui::asset("chess-status", int(effect.icon), {36, y + 6, 24, 24}, false, color);
        Ui::label(effect.name, 18, 68, y + 6, Ui::ink, 144);
        const Color lifetimeColor = effect.lifetime == BattleEffectLifetime::Timed ? Ui::context : Ui::muted;
        Ui::label(effectLifetimeLabel(effect.lifetime), 14, 224, y + 8, lifetimeColor, 48);
        int lineY = y + 30;
        for (const auto& line : card.lines)
        {
            drawText(line, 40, lineY, color);
            lineY += 20;
        }
        for (const auto& line : card.metadata)
        {
            drawText(line, 40, lineY, Ui::muted);
            lineY += 18;
        }
        y += card.height + BattleInspectorLayout::effectGap;
    }
    if (layout.pages.size() > 1)
    {
        control(BattleControlId::InspectorPrevious, BattleInspectorLayout::previous, Ui::Icon::Up, layout.page == 0);
        control(BattleControlId::InspectorNext, BattleInspectorLayout::next, Ui::Icon::Down,
            layout.page + 1 == int(layout.pages.size()));
        Ui::controlLabel({144, 656, 96, 36}, std::format("{} / {} 頁", layout.page + 1, layout.pages.size()),
            16, Ui::muted);
    }
    return marks;
}
