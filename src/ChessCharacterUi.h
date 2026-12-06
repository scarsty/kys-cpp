#pragma once

#include "ChessGlossaryUi.h"

#include "ChessCharacterPresentation.h"
#include "ChessUiStyle.h"
#include "UIRenderer.h"
#include "UiGeometry.h"

namespace KysChess
{
inline void drawChessCharacterIdentity(const ChessCharacterPresentation& character, UiRect frame, int size)
{
    using namespace ChessUiStyle;
    const int portrait = frame.h;
    asset("head", character.headId, { frame.x, frame.y, portrait, portrait });
    if (character.banned)
    {
        bannedOutline({ frame.x, frame.y, portrait, portrait });
    }
    const int x = frame.x + portrait + 12;
    const int width = frame.w - portrait - 12 - (character.growthSummary ? 68 : 0);
    label(character.name, size, x, frame.y + 2, ink, width);
    const bool showContext = character.context != "商店預覽" && character.context != "圖鑑預覽";
    label((character.showCost ? std::format("{} · {}星", chessPieceCostLabel(character.printedCost, character.cost), character.star) : std::format("{}星", character.star))
            + (frame.h < 78 && showContext ? " · " + character.context : ""),
        size * 3 / 4,
        x, frame.y + size + 10, chessPieceTierColor(character.cost), width);
    if (showContext && frame.h >= 78)
    {
        label(character.context, size * 3 / 4, x, frame.y + size * 2 + 10,
            character.banned ? negative : muted, width);
    }
}

inline ChessInfoCardContent chessCharacterStatInfo(
    const ChessCharacterPresentation& character, int statIndex, std::string_view name, int value)
{
    using namespace ChessUiStyle;
    const auto safeValue = std::max(0, value);
    switch (statIndex)
    {
    case 0:
        return { .title = std::format("生命 · {}", value),
            .description = "最大生命值。歸零時角色退場。",
            .titleColor = positive };
    case 1:
        return { .title = std::format("攻擊 · {}", value),
            .description = "決定普通攻擊與絕招的基礎傷害。",
            .titleColor = negative };
    case 2:
        return { .title = std::format("防禦 · {}", value),
            .description = "降低受到物理與武學攻擊的傷害；純粹與流血傷害不受防禦減免。",
            .titleColor = ink };
    case 3:
        return { .title = std::format("輕功 · {}", value),
            .description = std::format(
                "同時影響移動速度與出招攻速。\n目前輕功提供 +{:.2f}/秒 基礎攻速（每 25 點 +0.10/秒）。",
                safeValue * 0.004),
            .titleColor = context };
    case 4:
    case 5:
    case 6:
    case 7:
    {
        const int magicType = statIndex - 3;
        const bool used = character.activeMagicTypes[magicType];
        const std::string description = used
            ? std::format(
                "本星招式使用{}，提供 +{:.2f}/秒 基礎攻速（每 25 點 +0.10/秒）。\n"
                "攻防對抗：雙方{}每差 4 點增減 1% 傷害（上限 ±15%）。",
                name, safeValue * 0.004, name)
            : std::format(
                "本星招式未使用（仍參與防禦對抗：承受同類{}武學時，雙方每差 4 點增減 1% 傷害，上限 ±15%）。",
                name);
        return { .title = std::format("{} · {}", name, value),
            .description = description,
            .titleColor = used ? gold : muted };
    }
    default:
        return { .title = std::format("{} · {}", name, value), .description = {}, .titleColor = ink };
    }
}

inline void drawChessCharacterStatCell(const ChessCharacterPresentation& character,
    const std::pair<std::string, int>& stat, int index, UiRect cell, int size)
{
    using namespace ChessUiStyle;
    const bool isWeapon = index >= 4 && index <= 7;
    const bool activeWeapon = isWeapon && character.activeMagicTypes[index - 3];
    const Color labelColor = activeWeapon ? gold : muted;
    const Color valueColor = index == 0 ? positive :
        index == 1                      ? negative :
        index == 3                      ? context :
        isWeapon                        ? (activeWeapon ? gold : muted) :
                                          ink;
    label(stat.first, size * 3 / 4, cell.x, cell.y, labelColor, cell.w - 8);
    label(std::to_string(stat.second), size, cell.x, cell.y + size, valueColor, cell.w - 8);
}

inline void drawChessCharacterStats(const ChessCharacterPresentation& character, UiRect frame,
    int columns, int count, int size)
{
    const auto stats = chessCharacterStats(character.stats);
    const int width = frame.w / columns, height = frame.h / ((count + columns - 1) / columns);
    for (int i = 0; i < count; ++i)
    {
        const UiRect cell{ frame.x + i % columns * width, frame.y + i / columns * height, width, height };
        drawChessCharacterStatCell(character, stats[i], i, cell, size);
    }
}

// Summary and full views share item IDs, icons, values, and semantic colors; each container paginates full effects.
inline void drawChessCharacterEntry(const ChessCharacterEntry& entry, UiRect frame, int size, bool stacked = false)
{
    using namespace ChessUiStyle;
    const int art = std::min(frame.h - 8, size + 12);
    int x = frame.x + 4;
    if (!entry.imageGroup.empty() || entry.ultimate)
    {
        asset(entry.ultimate ? "chess-preparation" : entry.imageGroup,
            entry.ultimate ? iconId(Icon::Ultimate) : entry.imageId,
            { x, frame.y + 4, art, art });
        x += art + 8;
    }
    const auto color = entry.ultimate ? gold : entry.active ? positive :
                                                              ink;
    const auto title = entry.title + (entry.ultimate && stacked ? " · 絕招" : "");
    const auto& value = entry.value;
    const int valueSize = entry.imageGroup == "chess-synergies" ? size + 2 : size - 2;
    const int formIconSize = size;
    const int formIconSpace = formIconSize + 4;
    const std::string formText = entry.attackForm
        ? (stacked
            ? std::format("{} · {}", chessAttackFormLabel(*entry.attackForm), chessMagicTypeLabel(entry.magicType))
            : std::string(chessAttackFormLabel(*entry.attackForm)))
        : std::string{};
    const int styleWidth = entry.attackForm ? formIconSpace + displayTextAdvance(formText, valueSize) + 8 : 0;
    const int valueWidth = Font::getTextDrawSize(value) * valueSize / 2 + 12 + styleWidth;
    label(title, size, x, frame.y + 6, color,
        frame.x + frame.w - x - (stacked ? 8 : valueWidth));
    const int valueX = stacked ? x : frame.x + frame.w - valueWidth;
    const int valueY = frame.y + (stacked ? size + 12 : 6);
    if (entry.attackForm)
    {
        asset("chess-preparation", iconId(attackFormIcon(*entry.attackForm)),
            {valueX, valueY - 1, formIconSize, formIconSize}, false, ink);
        label(formText, valueSize, valueX + formIconSpace, valueY,
            muted, styleWidth - formIconSpace);
    }
    label(value, valueSize, valueX + styleWidth, valueY,
        entry.imageGroup == "chess-synergies" && entry.active ? positive : muted,
        (stacked ? frame.x + frame.w - x : valueWidth) - styleWidth);
}

inline void drawChessCharacterSynergyIcon(const ChessCharacterEntry& entry, UiRect frame)
{
    using namespace ChessUiStyle;
    const int iconSize = std::min(28, frame.h - 8);
    asset(entry.imageGroup, entry.imageId,
        { frame.x + 2, frame.y + (frame.h - iconSize) / 2, iconSize, iconSize });
    label(entry.value, 16, frame.x + 34, frame.y + (frame.h - 16) / 2,
        entry.active ? positive : muted, frame.w - 34);
}

struct ChessInspectorControl
{
    UiRect frame{ };
    std::string label;
    std::optional<ChessUiStyle::Icon> icon;
    bool selected{ };
    bool action{ };
    int section = -1;
    int entry = -1;
    int pageStep{ };
    int entryStep{ };
    std::optional<int> comboId;
    std::string tooltip;
    std::optional<int> equipmentSlot;
    int growthIndex = -1;
    int infoIndex = -1;
    std::optional<ChessInfoCardContent> infoCard;
    UIRenderer::Drawing drawing;
};

struct ChessInspectorContent
{
    UIRenderer::Drawing drawing;
    std::vector<ChessInspectorControl> controls;
    std::vector<ChessTermMark> glossaryMarks;
};

inline void applyChessInspectorControl(ChessCharacterInspectorState& state, const ChessInspectorControl& control)
{
    if (control.entryStep)
    {
        state.entry += control.entryStep;
        state.page = 0;
    }
    else if (control.pageStep)
    {
        state.page += control.pageStep;
    }
    else if (control.section >= 0)
    {
        state.showSection(control.section, control.entry);
    }
    else
    {
        state.expanded = false;
    }
}

// Management, compendium, and expedition share one inspector; each container only handles input, focus, and its own action buttons.
inline ChessInspectorContent composeChessCharacterInspector(const ChessCharacterPresentation& character,
    UiRect frame, ChessCharacterInspectorState& state,
    std::optional<UiRect> navigationFrame = std::nullopt, bool glossary = false)
{
    using namespace ChessUiStyle;
    ChessInspectorContent content;
    {
        auto recording = UIRenderer::getInstance()->record(content.drawing);
        auto body = UiGeometry::inset(frame, 12);
        const auto footer = UiGeometry::takeBottom(body, 44);
        const auto identity = UiGeometry::takeTop(body, 78, state.expanded ? 12 : 6);
        const int x = identity.x, y = identity.y, width = identity.w;
        const int size = 24;
        drawChessCharacterIdentity(character, identity, size);
        if (character.growthSummary)
        {
            const auto growth = *character.growthSummary;
            for (int i = 0; i < (growth.showLuck ? 2 : 1); ++i)
            {
                const UiRect area{ x + width - 64, y + i * 32, 64, 30 };
                const auto symbol = i == 0 ? Icon::Victory : Icon::Luck;
                const auto value = std::to_string(i == 0 ? growth.fightsWon : growth.luckStacks);
                content.controls.push_back({ .frame = area, .section = 0,
                    .tooltip = i == 0 ? std::format("勝場 {} · 已計入屬性成長", growth.fightsWon)
                                      : std::format("賭運 {} 層 · 免死與戰鬥重擲機率 {}%", growth.luckStacks, growth.luckChance),
                    .growthIndex = i });
                auto controlRecording = UIRenderer::getInstance()->record(content.controls.back().drawing);
                asset("chess-preparation", iconId(symbol), { area.x, area.y + 3, 24, 24 }, false, gold);
                label(value, 16, area.x + 28, area.y + 7, ink, area.w - 28);
            }
        }
        if (!state.expanded)
        {
            drawChessCharacterStats(character, UiGeometry::takeTop(body, 56, 4), 4, 4, size);
            const auto abilities = UiGeometry::takeTop(body, 86, 8);
            for (int i = 0; i < std::min(2, static_cast<int>(character.abilities.size())); ++i)
            {
                const int index = i == 1 ? static_cast<int>(character.abilities.size()) - 1 : 0;
                const UiRect area{ x, abilities.y + i * 44, width, 42 };
                content.controls.push_back({ .frame = area, .section = 1, .entry = index, .tooltip = character.abilities[index].tooltip });
                auto controlRecording = UIRenderer::getInstance()->record(content.controls.back().drawing);
                drawChessCharacterEntry(character.abilities[index], area, 20, false);
            }
            const auto equipmentRow = UiGeometry::takeTop(body, 54, 4);
            for (int slot = 0; slot < 2; ++slot)
            {
                const auto area = UiGeometry::gridCell(equipmentRow, slot, 2, 1, { 8, 0 });
                auto equipment = character.equipment[slot];
                const bool pick = character.equipmentEditable && equipment.id < 0;
                content.controls.push_back({ .frame = area, .section = 2, .entry = slot, .tooltip = pick ? (slot == 0 ? "選擇武器" : "選擇防具") : equipment.id < 0 ? (slot == 0 ? "未裝備武器" : "未裝備防具") :
                                                                                                                                                                      "查看裝備效果",
                    .equipmentSlot = pick ? std::optional(slot) : std::nullopt });
                auto controlRecording = UIRenderer::getInstance()->record(content.controls.back().drawing);
                if (equipment.id < 0)
                {
                    controlLabel(area, character.equipmentEditable ? equipment.title : "—", 16,
                        muted, slot == 0 ? Icon::Sword : Icon::Armor, muted);
                }
                else
                {
                    drawChessCharacterEntry(equipment, area, 18, true);
                }
            }
            const int synergyCount = static_cast<int>(character.synergies.size());
            const bool compactSynergies = synergyCount > 4;
            const int synergyColumns = compactSynergies ? 3 : 2;
            const int synergyRowHeight = compactSynergies ? std::min(52, 104 / ((synergyCount + 2) / 3)) : 52;
            for (int i = 0; i < synergyCount; ++i)
            {
                const UiRect area{ x + i % synergyColumns * (width + 8) / synergyColumns,
                    body.y + i / synergyColumns * synergyRowHeight,
                    (width + 8) / synergyColumns - 8, synergyRowHeight - 2 };
                content.controls.push_back({ .frame = area, .section = 3, .entry = i, .tooltip = character.synergies[i].tooltip });
                auto controlRecording = UIRenderer::getInstance()->record(content.controls.back().drawing);
                if (compactSynergies)
                {
                    const auto synergy = character.synergies[i];
                    drawChessCharacterSynergyIcon(synergy, area);
                }
                else
                {
                    drawChessCharacterEntry(character.synergies[i], area, 18, true);
                }
            }
            content.controls.push_back({ .frame = navigationFrame.value_or(footer),
                .label = "詳細資料",
                .icon = Icon::List,
                .action = true,
                .section = 0 });
        }
        else
        {
            const auto summaryButton = navigationFrame.value_or(UiRect{x + width - 148, footer.y, 148, 44});
            const auto tabs = UiGeometry::takeTop(body, 44, 16);
            constexpr std::array names{ "屬性", "武學", "裝備", "羈絆" };
            for (int i = 0; i < 4; ++i)
            {
                content.controls.push_back({ .frame = { x + i * width / 4, tabs.y, width / 4 - 4, tabs.h },
                    .label = names[i],
                    .selected = state.section == i,
                    .section = i });
            }
            int pageCount = 1;
            if (state.section == 0)
            {
                const auto stats = UiGeometry::takeTop(body, 132, 12);
                std::vector<std::pair<std::string, int>> gains;
                if (character.growthSummary)
                {
                    for (const auto& stat : chessCharacterStats(character.growthSummary->stats))
                    {
                        if (stat.second != 0)
                        {
                            gains.push_back(stat);
                        }
                    }
                }
                const int growthRowHeight = 34;
                int contextHeight = character.statsNote.empty() ? 0 : 48;
                if (character.growthSummary)
                {
                    contextHeight = 28 + std::max(1, (static_cast<int>(gains.size()) + 3) / 4) * growthRowHeight;
                }
                const bool contextPage = contextHeight > body.h;
                pageCount = contextPage ? 2 : 1;
                state.page = std::clamp(state.page, 0, pageCount - 1);
                if (!contextPage || state.page == 0)
                {
                    const auto statList = chessCharacterStats(character.stats);
                    const int columns = 4;
                    const int cellW = stats.w / columns;
                    const int cellH = stats.h / 2;
                    for (int i = 0; i < 8; ++i)
                    {
                        const UiRect cell{ stats.x + i % columns * cellW, stats.y + i / columns * cellH, cellW - 4, cellH - 4 };
                        auto info = chessCharacterStatInfo(character, i, statList[i].first, statList[i].second);
                        const std::string tip = info.title + "\n" + info.description;
                        content.controls.push_back({ .frame = cell,
                            .tooltip = tip,
                            .infoIndex = i,
                            .infoCard = std::move(info) });
                        auto controlRecording = UIRenderer::getInstance()->record(content.controls.back().drawing);
                        drawChessCharacterStatCell(character, statList[i], i, cell, size);
                    }
                }
                if (!contextPage || state.page == 1)
                {
                    const int top = contextPage ? stats.y : body.y;
                    if (character.growthSummary)
                    {
                        label("勝場加成", 18, x, top, gold, width);
                        if (gains.empty())
                        {
                            label("尚無加成", 16, x, top + 28, muted, width);
                        }
                        for (int i = 0; i < static_cast<int>(gains.size()); ++i)
                        {
                            const int px = x + (i % 4) * width / 4, py = top + 28 + (i / 4) * growthRowHeight;
                            label(gains[i].first, 14, px, py, muted, width / 4 - 8);
                            label(std::format("{:+}", gains[i].second), 16, px, py + 16, positive, width / 4 - 8);
                        }
                    }
                    else
                    {
                        label(character.statsNote, 15, x, top, muted, width, 2);
                    }
                }
            }
            else
            {
                const std::span<const ChessCharacterEntry> entries = state.section == 1 ? std::span(character.abilities) : state.section == 3 ? std::span(character.synergies) :
                                                                                                                                                std::span<const ChessCharacterEntry>(character.equipment);
                const int textSize = state.section == 1 ? Type::body : 19;
                state.entry = std::clamp(state.entry, 0, std::max(0, static_cast<int>(entries.size()) - 1));
                if (entries.empty())
                {
                    label("無", textSize, x, body.y, muted, width);
                }
                else
                {
                    const auto& selected = entries[state.entry];
                    const int navWidth = 40;
                    const auto heading = UiGeometry::takeTop(body, 64, 8);
                    if (state.entry > 0)
                    {
                        content.controls.push_back({ .frame = { x, heading.y, navWidth, heading.h },
                            .icon = Icon::Left,
                            .entryStep = -1,
                            .tooltip = std::string("上一項") + names[state.section] });
                    }
                    if (state.entry + 1 < static_cast<int>(entries.size()))
                    {
                        content.controls.push_back({ .frame = { x + width - navWidth, heading.y, navWidth, heading.h },
                            .icon = Icon::Right,
                            .entryStep = 1,
                            .tooltip = std::string("下一項") + names[state.section] });
                    }
                    drawChessCharacterEntry(selected, { x + navWidth + 4, heading.y, width - navWidth * 2 - 8, heading.h }, 20, true);
                    body.h -= 8;    // Leave spacing above the bottom pagination and collapse buttons.
                    if (state.section == 2 && character.equipmentEditable)
                    {
                        content.controls.push_back({ .frame = UiGeometry::takeBottom(body, 44, 8),
                            .label = selected.id < 0 ? "選擇裝備" : "更換裝備",
                            .icon = Icon::Bag,
                            .action = true,
                            .equipmentSlot = state.entry });
                    }
                    if (state.section == 3)
                    {
                        content.controls.push_back({ .frame = UiGeometry::takeBottom(body, 44, 8),
                            .label = "羈絆一覽",
                            .icon = Icon::Link,
                            .action = true,
                            .comboId = selected.id });
                    }
                    auto rows = selected.details;
                    std::optional<std::size_t> rangeRow;
                    std::optional<std::size_t> dashRow;
                    std::string rangeValue;
                    std::string speedValue;
                    std::string dashValue;
                    if (selected.attackReachPixels)
                    {
                        assert(!rows.empty());
                        rangeRow = rows.size() - 1;
                        rangeValue = std::format("{:.0f} 像素", *selected.attackReachPixels);
                        if (selected.attackSpeed)
                            speedValue = std::format("{:.2f}/秒", *selected.attackSpeed);
                        const int spacingBefore = std::exchange(rows.back().spacingBefore, 0);
                        rows.insert(rows.end() - 1, {
                                                        .text = "出招距離 " + rangeValue,
                                                        .fontSizeDelta = Type::metadata - textSize,
                                                        .spacingBefore = spacingBefore,
                                                        .spacingAfter = selected.dashAttackSpeed ? 4 : 8,
                                                    });
                        if (selected.dashAttackSpeed)
                        {
                            dashRow = rows.size() - 1;
                            dashValue = std::format("{:.2f}/秒", *selected.dashAttackSpeed);
                            rows.insert(rows.end() - 1, {
                                                            .text = "衝刺攻速 " + dashValue,
                                                            .fontSizeDelta = Type::metadata - textSize,
                                                            .spacingBefore = 0,
                                                            .spacingAfter = 8,
                                                        });
                        }
                    }
                    auto layout = layoutPanelText(rows, body.w - 8, textSize, glossary);
                    const auto pages = paginatePanelText(layout, body.h);
                    pageCount = static_cast<int>(pages.size());
                    state.page = std::clamp(state.page, 0, pageCount - 1);
                    for (const auto& line : pages[state.page])
                    {
                        const int lineX = body.x + line.indentPixels, lineY = body.y + line.y;
                        if (rangeRow == line.sourceRow)
                        {
                            const int valueX = lineX + displayTextAdvance("出招距離", line.fontSize) + Spacing::gap;
                            label("出招距離", line.fontSize, lineX, lineY, muted, width - line.indentPixels);
                            label(rangeValue, line.fontSize, valueX, lineY, gold, width - (valueX - x));
                            if (selected.attackSpeed)
                            {
                                const std::string speedLbl = selected.attackSpeedLabel.empty()
                                    ? std::string("攻速") : selected.attackSpeedLabel;
                                const int labelW = displayTextAdvance(speedLbl, line.fontSize);
                                const int valueW = displayTextAdvance(speedValue, line.fontSize);
                                const int speedTotalW = labelW + Spacing::gap + valueW;
                                const int speedX = std::max(
                                    valueX + displayTextAdvance(rangeValue, line.fontSize) + 12,
                                    body.x + body.w - speedTotalW - 4);
                                const UiRect speedHit{ speedX - 2, lineY - 2, speedTotalW + 4, line.fontSize + 6 };
                                content.controls.push_back({
                                    .frame = speedHit,
                                    .tooltip = selected.attackSpeedDetail,
                                    .infoIndex = 100,
                                    .infoCard = ChessInfoCardContent{
                                        .title = speedLbl + " · " + speedValue,
                                        .description = selected.attackSpeedDetail,
                                        .titleColor = context,
                                    },
                                });
                                auto controlRecording = UIRenderer::getInstance()->record(content.controls.back().drawing);
                                label(speedLbl, line.fontSize, speedX, lineY, context, labelW + 4);
                                label(speedValue, line.fontSize, speedX + labelW + Spacing::gap, lineY, context, valueW + 4);
                                const int bottom = lineY + line.fontSize;
                                auto* renderer = UIRenderer::getInstance();
                                for (int dot = speedX + 1; dot < speedX + speedTotalW - 2; dot += 5)
                                    renderer->drawLine(context, {float(dot), float(bottom)}, {float(dot + 2), float(bottom)});
                            }
                        }
                        else if (dashRow == line.sourceRow)
                        {
                            const int valueX = lineX + displayTextAdvance("衝刺攻速", line.fontSize) + Spacing::gap;
                            label("衝刺攻速", line.fontSize, lineX, lineY, muted, width - line.indentPixels);
                            label(dashValue, line.fontSize, valueX, lineY, context, width - (valueX - x));
                        }
                        else
                        {
                            auto marks = drawChessTermLine(line, lineX, lineY, panelTextColor(line.tone));
                            content.glossaryMarks.insert(content.glossaryMarks.end(), marks.begin(), marks.end());
                        }
                    }
                }
            }
            if (pageCount > 1)
            {
                const int buttonWidth = 44, height = 44;
                if (state.page > 0)
                {
                    content.controls.push_back({ .frame = { x, footer.y, buttonWidth, height }, .icon = Icon::Up, .pageStep = -1 });
                }
                label(std::format("{} / {}", state.page + 1, pageCount), 16, x + buttonWidth + 8, footer.y + 13, muted, 68);
                if (state.page + 1 < pageCount)
                {
                    content.controls.push_back({ .frame = { x + buttonWidth + 76, footer.y, buttonWidth, height }, .icon = Icon::Down, .pageStep = 1 });
                }
            }
            content.controls.push_back({ .frame = summaryButton,
                .label = "角色摘要",
                .icon = Icon::Collapse,
                .action = true });
        }
    }
    return content;
}
}    // namespace KysChess
