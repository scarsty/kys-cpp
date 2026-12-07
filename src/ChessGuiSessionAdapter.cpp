#include "ChessGuiSessionAdapter.h"
#include "Save.h"
#include "UIRenderer.h"
#include "UiFlow.h"
#include "UiScreen.h"

#include "Audio.h"
#include "BattleLogPresenter.h"
#include "BattleLogView.h"
#include "BattleSceneHades.h"
#include "BattleStatsView.h"
#include "BattlefieldData.h"
#include "Button.h"
#include "ChessBattleAnalysis.h"
#include "ChessBattleMapCatalog.h"
#include "ChessBattleOverview.h"
#include "ChessCatalogQueries.h"
#include "ChessCombo.h"
#include "ChessContextMenu.h"
#include "ChessEffectDescription.h"
#include "ChessEftIds.h"
#include "ChessGameGuide.h"
#include "ChessGuiBattleFlow.h"
#include "ChessManagementRules.h"
#include "ChessMenuFormatting.h"
#include "ChessPreparationScreen.h"
#include "ChessPreparedBattleAnalysis.h"
#include "ChessPresentationHelpers.h"
#include "ChessProgressionRules.h"
#include "ChessPvp.h"
#include "ChessSelectionScreen.h"
#include "ChessSessionCheckpoint.h"
#include "ChessStandaloneBattle.h"
#include "ChessSystemSettingsMenu.h"
#include "ChessUiCommon.h"
#include "ChessUiStyle.h"
#include "Engine.h"
#include "ExternalJsonFileTransfer.h"
#include "GameSave.h"
#include "GameUtil.h"
#include "InputBox.h"
#include "Menu.h"
#include "ScenePreloader.h"
#include "SystemSettings.h"
#include "Talk.h"
#include "TextBox.h"
#include "TextureManager.h"
#include "UISave.h"
#include "battle/BattlePresentationVisuals.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cassert>
#include <charconv>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <format>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace KysChess
{

namespace
{

struct SessionMenuData
{
    std::vector<ChessSelectionItem> cards;
    bool browseOnly{};
    bool commandMode{};
    bool shortChoice{};
    bool shopMode{};
    bool overviewMode{};
    bool doubleClickConfirms{};
    std::string actionLabel = "選擇";
    std::string headerNote;
    ChessSelectionPosition* position{};
    std::optional<ChessSelectionLineupPanel> lineup;
};

const char* tierLabel(int tier)
{
    static constexpr std::array<const char*, 5> labels{
        "一費", "二費", "三費", "四費", "五費",
    };
    return labels[std::clamp(tier, 1, 5) - 1];
}

Color effectCatalogSourceColor(ChessEffectCatalogSource source)
{
    switch (source)
    {
    case ChessEffectCatalogSource::Magic: return {255, 140, 255, 255};
    case ChessEffectCatalogSource::Equipment: return {255, 220, 100, 255};
    case ChessEffectCatalogSource::EquipmentSynergy: return {255, 170, 100, 255};
    case ChessEffectCatalogSource::Neigong: return {120, 255, 160, 255};
    case ChessEffectCatalogSource::ComboThreshold: return {130, 210, 255, 255};
    }
    std::unreachable();
}

ChessSelectionImage effectCatalogImage(const ChessGameContent& content, const ChessEffectCatalogEntry& entry)
{
    switch (entry.source)
    {
    case ChessEffectCatalogSource::Magic:
        for (const auto& [id, item] : content.items())
            if (item.magicId == entry.sourceId) return {"item", id};
        switch (entry.sourceId)
        {
        case 126: // 五郎棍法
        case 127: // 青囊奇術
        case 133: // 一氣化三清
        case 134: // 浣花流水劍
        case 137: // 赤練神掌
            return {"chess-magic-icons", entry.sourceId};
        }
        return chessSelectionIcon(ChessUiStyle::Icon::Ultimate);
    case ChessEffectCatalogSource::Equipment:
    case ChessEffectCatalogSource::EquipmentSynergy:
        return {"item", entry.sourceId};
    case ChessEffectCatalogSource::Neigong:
    {
        const auto found = std::ranges::find(content.neigong(), entry.sourceId, &NeigongDef::magicId);
        assert(found != content.neigong().end());
        return {"item", found->itemId};
    }
    case ChessEffectCatalogSource::ComboThreshold:
    {
        const auto found = std::ranges::find(content.combos(), entry.sourceId, &ComboDef::id);
        assert(found != content.combos().end());
        return {"chess-synergies", found->iconId};
    }
    }
    std::unreachable();
}

std::optional<ChessLegalActionDescriptor> legalAction(
    const ChessGameSession& session,
    ChessActionType type)
{
    const auto legal = session.legalActions();
    const auto found = std::ranges::find(legal, type, &ChessLegalActionDescriptor::type);
    return found == legal.end() ? std::nullopt : std::optional(*found);
}

std::string lateBloomerBattleFeedback(const ChessGameSession& session, const ChessActionResult& result)
{
    std::string message;
    for (const auto& event : result.events)
        if (event.type == ChessSemanticEventType::LateBloomerEvolved)
            message += std::format("{}突破四星！\n", session.content().role(event.secondaryId)->Name);
    message += ChessProgressionRules::lateBloomerReminder(session.state(), session.content());
    return message;
}

[[nodiscard]] UiTask<void> showBattleCompletionMessage(UiFlow& ui, const ChessGameSession& session, const ChessActionResult& result, std::string message)
{
    const auto feedback = lateBloomerBattleFeedback(session, result);
    if (!feedback.empty()) message += "\n\n" + feedback;
    co_await showChessMessage(ui, message, 32, true);
}

[[nodiscard]] UiTask<void> showCampaignVictoryFeedback(UiFlow& ui,
                                                       const ChessGameSession& session,
                                                       const ChessActionResult& result,
                                                       int oldLevel)
{
    const auto gold = std::ranges::find(
        result.events,
        ChessSemanticEventType::GoldAwarded,
        &ChessSemanticEvent::type);
    const auto experience = std::ranges::find(
        result.events,
        ChessSemanticEventType::ExperienceAwarded,
        &ChessSemanticEvent::type);
    assert(gold != result.events.end() && experience != result.events.end());
    const int comboBonus = gold->value - gold->primaryId - gold->secondaryId;
    const auto& state = session.state();
    const auto& balance = session.content().balance();
    const std::string levelMessage = state.level > oldLevel
        ? std::format(" 升級！等級{}", state.level + 1)
        : std::string{};
    const bool nextIsBoss = balance.bossInterval > 0
        && (state.fight + 1) % balance.bossInterval == 0;
    const std::string nextInformation = state.campaignComplete
        ? " 通關！"
        : nextIsBoss
            ? std::format(" 下一關：第{}關(Boss)", state.fight + 1)
            : std::format(" 下一關：第{}關", state.fight + 1);
    const std::string interestMessage = gold->secondaryId > 0
        ? std::format("(利息+${})", gold->secondaryId)
        : std::string{};
    const std::string comboMessage = comboBonus > 0
        ? chessVictoryComboBonusText(session.content(), *gold, comboBonus)
        : std::string{};
    co_await showBattleCompletionMessage(ui, session, result, std::format("勝利！獲得${}{}{} 經驗+{}{}{}", gold->primaryId, interestMessage, comboMessage, experience->value, levelMessage, nextInformation));
}

std::function<void(int, UiRect)> makeBattleMapPreviewPanel(
    const ChessGameSession& session,
    std::vector<int> mapIds)
{
    return [&session, mapIds = std::move(mapIds)](int row, UiRect panelFrame)
    {
        if (row < 0 || row >= static_cast<int>(mapIds.size()))
        {
            return;
        }
        const int mapId = mapIds[row];
        const auto map = session.content().battleMaps().find(mapId);
        assert(map != session.content().battleMaps().end());
        const auto battlefield = session.content().battlefields().find(map->second.battlefieldId);
        const BattlefieldData terrain(
            battlefield == session.content().battlefields().end() ? nullptr : &battlefield->second);
        const auto* catalog = ChessBattleMapCatalog::find(mapId);

        PanelTextCursor cursor{Font::getInstance(), panelFrame.x + 12, panelFrame.y + 10};
        cursor.line(chessBattleMapDisplayName(session.content(), mapId), 25, ChessUiStyle::gold, 4);
        cursor.line(
            std::format(
                "我方上限{}　敵軍上限{}",
                catalog ? catalog->teammatePositions.size() : map->second.teammateX.size(),
                catalog ? catalog->enemyCapacity : map->second.enemyX.size()),
            18,
            ChessUiStyle::ink,
            6);

        std::vector<Point> allyPositions;
        if (catalog)
        {
            allyPositions = catalog->teammatePositions;
        }
        else
        {
            for (std::size_t index = 0;
                 index < std::min(map->second.teammateX.size(), map->second.teammateY.size());
                 ++index)
            {
                allyPositions.push_back({map->second.teammateX[index], map->second.teammateY[index]});
            }
        }
        std::vector<Point> enemyPositions;
        for (std::size_t index = 0;
             index < std::min(map->second.enemyX.size(), map->second.enemyY.size());
             ++index)
        {
            enemyPositions.push_back({map->second.enemyX[index], map->second.enemyY[index]});
        }
        assert(!allyPositions.empty() || !enemyPositions.empty());
        int minimumX = BattlefieldData::CoordinateCount - 1;
        int maximumX = 0;
        int minimumY = BattlefieldData::CoordinateCount - 1;
        int maximumY = 0;
        const auto include = [&](const Point& point) {
            minimumX = std::min(minimumX, point.x);
            maximumX = std::max(maximumX, point.x);
            minimumY = std::min(minimumY, point.y);
            maximumY = std::max(maximumY, point.y);
        };
        for (const auto& point : allyPositions) include(point);
        for (const auto& point : enemyPositions) include(point);
        constexpr int padding = 3;
        minimumX = std::max(0, minimumX - padding);
        maximumX = std::min(BattlefieldData::CoordinateCount - 1, maximumX + padding);
        minimumY = std::max(0, minimumY - padding);
        maximumY = std::min(BattlefieldData::CoordinateCount - 1, maximumY + padding);

        const int columns = maximumX - minimumX + 1;
        const int rows = maximumY - minimumY + 1;
        const int availableWidth = panelFrame.w - 24;
        const int availableHeight = panelFrame.y + panelFrame.h - cursor.y - 10;
        const int halfWidth = std::max(2, std::min(
            availableWidth / std::max(2, columns + rows + 2),
            availableHeight * 2 / std::max(2, columns + rows + 2)));
        const int halfHeight = std::max(1, halfWidth / 2);
        const int originX = panelFrame.x + panelFrame.w / 2;
        const int originY = cursor.y + halfHeight + std::max(
            0,
            (availableHeight - (columns + rows) * halfHeight) / 2);
        const auto contains = [](const std::vector<Point>& positions, int x, int y) {
            return std::ranges::any_of(positions, [&](const Point& point) {
                return point.x == x && point.y == y;
            });
        };
        const auto drawDiamond = [](int centerX, int centerY, int halfW, int halfH, Color color) {
            for (int offsetY = -halfH; offsetY <= halfH; ++offsetY)
            {
                const float scale = 1.0f - static_cast<float>(std::abs(offsetY)) / static_cast<float>(halfH + 1);
                const int span = std::max(1, static_cast<int>(std::round(halfW * scale)));
                UIRenderer::getInstance()->fillColor(color, centerX - span, centerY + offsetY, span * 2 + 1, 1);
            }
        };
        for (int y = minimumY; y <= maximumY; ++y)
        {
            for (int x = minimumX; x <= maximumX; ++x)
            {
                Color color = terrain.canWalk(x, y)
                    ? Color{90, 120, 80, 255}
                    : Color{75, 68, 58, 255};
                if (contains(enemyPositions, x, y)) color = {220, 90, 90, 255};
                if (contains(allyPositions, x, y)) color = {90, 190, 235, 255};
                const int localX = x - minimumX;
                const int localY = y - minimumY;
                drawDiamond(
                    originX + (localX - localY) * halfWidth,
                    originY + (localX + localY) * halfHeight,
                    halfWidth,
                    halfHeight,
                    color);
            }
        }
    };
}

ChessSelectionItem roleCard(const ChessGameSession& session, int roleId, int star = 1, int instanceId = -1,
    ChessCharacterContext context = ChessCharacterContext::Catalogue)
{
    auto character = buildChessCharacterPresentation(session.content(), session.state(), roleId, star, instanceId, context);
    const auto costLabel = chessPieceCostLabel(character.printedCost, character.cost);
    ChessSelectionItem item{
        .title = character.name,
        .subtitle = context == ChessCharacterContext::BackboneOpening ? std::string{} : character.context,
        .badge = instanceId < 0 && character.cost != character.printedCost
            ? costLabel : std::format("{} · {}星", costLabel, character.star),
        .image = {"head", character.headId},
        .accent = chessPieceTierColor(character.cost),
        .category = context == ChessCharacterContext::BackboneOpening
            ? std::format("原{}費", character.printedCost) : std::format("{}費", character.cost),
        .key = instanceId < 0 ? std::format("role:{}", roleId) : std::format("piece:{}:{}", instanceId, star),
    };
    const auto stats = chessCharacterStats(character.stats);
    for (int i = 0; i < 4; ++i) item.facts.emplace_back(stats[i].first, std::to_string(stats[i].second));
    for (const auto& ability : character.abilities)
    {
        if (!item.summary.empty()) item.summary += " · ";
        item.summary += ability.title;
    }
    item.character = std::move(character);
    item.comboSource = [&session]
    {
        return ChessComboBrowseData{ &session.content(), &session.state() };
    };
    return item;
}

std::vector<ChessSelectionItem> roleCards(const ChessGameSession& session, const std::vector<int>& roles)
{
    std::vector<ChessSelectionItem> cards;
    for (const int roleId : roles)
        cards.push_back(roleCard(session, roleId, 1, -1, ChessCharacterContext::RunPool));
    return cards;
}

ChessSelectionItem equipmentCard(const ChessGameSession& session, const EquipmentDef& equipment, int instanceId = -1)
{
    const auto metadata = chessEquipmentMetadata(session.content(), equipment.itemId, EffectDescriptionStyle::Compact);
    ChessSelectionItem card{
        .title = metadata.name,
        .subtitle = chessEquipmentTypeName(equipment.equipType),
        .badge = chessRewardTierLabel(equipment.tier),
        .image = {"item", equipment.itemId},
        .accent = chessRewardTierColor(equipment.tier),
        .category = chessEquipmentTypeName(equipment.equipType),
        .key = instanceId < 0 ? std::format("item:{}", equipment.itemId) : std::format("equipment:{}", instanceId),
    };
    for (const auto& row : panelTextRowsForEquipment(metadata))
        if (row.fontSizeDelta == 0 && !row.text.empty()) { card.summary = row.text; break; }
    card.effectRows = panelTextRowsForEquipment(chessEquipmentMetadata(session.content(), equipment.itemId, EffectDescriptionStyle::Full));
    return card;
}

ChessSelectionItem neigongCard(const ChessGameSession& session, const NeigongDef& neigong)
{
    ChessSelectionItem card{
        .title = neigong.name,
        .subtitle = session.state().obtainedNeigongIds.contains(neigong.magicId) ? "已獲得" : "",
        .badge = chessRewardTierLabel(neigong.tier),
        .image = {"item", neigong.itemId},
        .accent = chessRewardTierColor(neigong.tier),
        .category = chessRewardTierLabel(neigong.tier),
        .summary = joinEffectDescriptionRows(describeGameplayEffects(neigong.effects, EffectDescriptionStyle::Compact), " · "),
    };
    card.effectRows = panelTextRowsForEffectDescription(describeGameplayEffects(neigong.effects, EffectDescriptionStyle::Full));
    for (auto& row : card.effectRows) row.tone = PanelTextTone::Effect;
    return card;
}

ChessSelectionItem comboCard(const ChessGameSession& session, const ComboDef& combo)
{
    const auto progress = evaluateChessComboProgress(session.state(), session.content(), combo);
    ChessSelectionItem card{
        .title = combo.name,
        .subtitle = progress.active ? "已啟動" : "",
        .badge = formatChessComboProgressCount(progress),
        .image = {"chess-synergies", combo.iconId},
        .accent = progress.active ? ChessUiStyle::positive : ChessUiStyle::muted,
        .category = progress.active ? "已啟動" : "未啟動",
        .relatedTitle = "羈絆成員",
        .expandEffectRows = true,
    };
    const int threshold = progress.activeThresholdIndex >= 0 ? progress.activeThresholdIndex : 0;
    if (!combo.thresholds.empty())
    {
        const auto& tier = combo.thresholds[threshold];
        card.facts = {{"人數", std::format("{} / {}", progress.effectiveCount, progress.displayTargetCount)}, {"階段", tier.name}};
        card.summary = joinEffectDescriptionRows(describeGameplayEffectsAndManagementRules(
            tier.effects, tier.managementRules, EffectDescriptionStyle::Compact), " · ");
    }
    for (const int id : combo.memberRoleIds)
        if (const auto* role = session.content().role(id)) card.related.push_back({"head", role->HeadID});
    for (const auto& tier : combo.thresholds)
    {
        card.effectRows.push_back({.text = std::format("{} 人 · {}", tier.count, tier.name),
            .spacingBefore = 8, .spacingAfter = 4, .tone = PanelTextTone::Heading});
        auto rows = panelTextRowsForEffectDescription(describeGameplayEffectsAndManagementRules(
            tier.effects, tier.managementRules, EffectDescriptionStyle::Full));
        card.effectRows.insert(card.effectRows.end(), std::make_move_iterator(rows.begin()), std::make_move_iterator(rows.end()));
    }
    card.effectRows.push_back({.text = "羈絆成員", .spacingBefore = 8, .spacingAfter = 4, .tone = PanelTextTone::Heading});
    std::string members;
    for (const int id : combo.memberRoleIds)
        if (const auto* role = session.content().role(id)) members += role->Name + "　";
    if (!members.empty())
        card.effectRows.push_back({.text = std::move(members), .wrapping = DisplayTextWrapping::Prose});
    return card;
}

void configureSelection(ChessSelectionScreen& menu, const SessionMenuData& data)
{
    menu.setBrowseOnly(data.browseOnly);
    menu.setShopMode(data.shopMode);
    menu.setDoubleClickConfirms(data.doubleClickConfirms);
    menu.setCommandMode(data.commandMode);
    if (data.shortChoice)
    {
        menu.setShortChoiceMode();
    }
    if (data.overviewMode)
    {
        menu.setOverviewMode();
    }
    menu.setActionLabel(data.actionLabel);
    menu.setHeaderNote(data.headerNote);
    if (data.lineup)
    {
        menu.setLineupContext(*data.lineup);
    }
    if (data.position)
    {
        menu.restorePosition(*data.position);
    }
    menu.setSearchEnabled(data.cards.size() > 12);
}

UiTask<void> showReadOnlyLineupDrawer(UiFlow ui, const ChessGameSession& session, int initialTab,
    std::optional<ChessRewardItemImpact> impact = std::nullopt)
{
    const auto& state = session.state();
    const auto& content = session.content();
    const auto summary = buildChessRewardLineupContext(state, content);
    const auto combos = chessPreparationCombos(state, content);
    const auto comboSource = [&session] { return ChessComboBrowseData{ &session.content(), &session.state() }; };

    std::vector<ChessSelectionItem> tabs;

    // Tab 0: Deployed & Bench (clickable rows open read-only character inspector on the right).
    {
        ChessSelectionItem tab{
            .title = std::format("出戰與替補 ({})", state.roster.size()),
            .subtitle = std::format("出戰 {}/{} · 替補 {} · 點擊棋子檢視詳細屬性",
                summary.deployedCount, summary.deployedLimit, summary.bench.size()),
            .comboSource = comboSource,
            .key = "lineup:roster",
        };
        ChessOverviewColumn unitsCol{ .width = 540 };
        unitsCol.rows.push_back({ .text = std::format("出戰陣容（{}/{}）", summary.deployedCount, summary.deployedLimit),
            .color = ChessUiStyle::gold, .heading = true });
        const auto addUnitRow = [&](const ChessRewardLineupUnit& unit)
        {
            std::string gear;
            if (!unit.weaponName.empty()) gear += unit.weaponName;
            if (!unit.armorName.empty())
            {
                if (!gear.empty()) gear += " / ";
                gear += unit.armorName;
            }
            std::string tagPrefix;
            Color rowColor = unit.deployed ? ChessUiStyle::ink : ChessUiStyle::muted;
            if (impact)
            {
                if (const auto tag = impact->unitFloatTags.find(unit.instanceId); tag != impact->unitFloatTags.end())
                    tagPrefix = std::format("[{}] ", tag->second);
                if (const auto hl = impact->unitHighlights.find(unit.instanceId); hl != impact->unitHighlights.end())
                {
                    if (hl->second == ChessRewardUnitHighlight::Merge || hl->second == ChessRewardUnitHighlight::Target)
                        rowColor = ChessUiStyle::gold;
                    else if (hl->second == ChessRewardUnitHighlight::Exclusive)
                        rowColor = ChessUiStyle::exclusive;
                    else if (hl->second == ChessRewardUnitHighlight::EmptySlot)
                        rowColor = ChessUiStyle::context;
                }
            }
            const std::string line = gear.empty()
                ? std::format("{}{} {}★ · {}費", tagPrefix, unit.name, unit.star, unit.cost)
                : std::format("{}{} {}★ · {}", tagPrefix, unit.name, unit.star, gear);
            unitsCol.rows.push_back({
                .text = line,
                .color = rowColor,
                .inspect = [&session, id = unit.instanceId]
                {
                    const auto& piece = session.state().roster.at(id);
                    auto presentation = buildChessCharacterPresentation(
                        session.content(), session.state(), piece.roleId, piece.star, piece.instanceId,
                        ChessCharacterContext::Owned);
                    presentation.equipmentEditable = false;
                    return presentation;
                },
            });
        };
        if (summary.deployed.empty())
            unitsCol.rows.push_back({ .text = "目前無出戰棋子", .color = ChessUiStyle::muted });
        for (const auto& unit : summary.deployed) addUnitRow(unit);

        if (!summary.bench.empty())
        {
            unitsCol.rows.push_back({ .text = std::format("替補席（{}）", summary.bench.size()),
                .color = ChessUiStyle::gold, .heading = true });
            for (const auto& unit : summary.bench) addUnitRow(unit);
        }

        ChessOverviewColumn infoCol{ .width = 620 };
        infoCol.rows.push_back({ .text = "陣容概況", .color = ChessUiStyle::gold, .heading = true });
        infoCol.rows.push_back({ .text = std::format("金幣：${} · 等級：Lv.{} · 已獲內功：{} · 行囊裝備：{}",
            state.money, state.level, summary.obtainedNeigongCount, summary.unequippedEquipmentCount),
            .color = ChessUiStyle::ink });
        infoCol.rows.push_back({ .text = "已啟動羈絆", .color = ChessUiStyle::gold, .heading = true });
        bool anyActive = false;
        for (const auto& entry : combos)
        {
            if (!entry.progress.active) continue;
            anyActive = true;
            const auto& tier = entry.definition->thresholds[entry.progress.activeThresholdIndex];
            infoCol.rows.push_back({
                .text = std::format("{} {} · {}", entry.definition->name,
                    formatChessComboProgressCount(entry.progress), tier.name),
                .color = ChessUiStyle::positive,
            });
        }
        if (!anyActive)
            infoCol.rows.push_back({ .text = "尚無已啟動羈絆", .color = ChessUiStyle::muted });
        infoCol.rows.push_back({ .text = "點擊左側任一棋子可於此處檢視完整屬性、技能與裝備",
            .color = ChessUiStyle::context, .heading = true });

        tab.overview.push_back(std::move(unitsCol));
        tab.overview.push_back(std::move(infoCol));
        tabs.push_back(std::move(tab));
    }

    // Tab 1: Synergies overview.
    {
        ChessSelectionItem tab{
            .title = "羈絆一覽",
            .subtitle = "目前陣容已啟動與累積中的羈絆",
            .comboSource = comboSource,
            .key = "lineup:combos",
        };
        ChessOverviewColumn activeCol{ .width = 560 };
        activeCol.rows.push_back({ .text = "已啟動羈絆", .color = ChessUiStyle::gold, .heading = true });
        bool anyActive = false;
        for (const auto& entry : combos)
        {
            if (!entry.progress.active) continue;
            anyActive = true;
            const auto& tier = entry.definition->thresholds[entry.progress.activeThresholdIndex];
            activeCol.rows.push_back({
                .text = std::format("{} {} · {}", entry.definition->name,
                    formatChessComboProgressCount(entry.progress), tier.name),
                .color = ChessUiStyle::positive,
                .heading = true,
            });
            const auto effect = joinEffectDescriptionRows(
                describeGameplayEffectsAndManagementRules(tier.effects, tier.managementRules, EffectDescriptionStyle::Compact),
                " · ");
            if (!effect.empty())
                activeCol.rows.push_back({ .text = effect, .color = ChessUiStyle::ink });
        }
        if (!anyActive)
            activeCol.rows.push_back({ .text = "尚無已啟動羈絆", .color = ChessUiStyle::muted });

        ChessOverviewColumn progressCol{ .width = 600 };
        progressCol.rows.push_back({ .text = "未啟動（累積中）", .color = ChessUiStyle::gold, .heading = true });
        bool anyProgress = false;
        for (const auto& entry : combos)
        {
            if (entry.progress.active || entry.progress.effectiveCount <= 0) continue;
            anyProgress = true;
            std::string detail;
            if (!entry.definition->thresholds.empty())
            {
                const auto& firstTier = entry.definition->thresholds.front();
                detail = joinEffectDescriptionRows(
                    describeGameplayEffectsAndManagementRules(firstTier.effects, firstTier.managementRules, EffectDescriptionStyle::Compact),
                    " · ");
            }
            progressCol.rows.push_back({
                .text = std::format("{} {}", entry.definition->name, formatChessComboProgressCount(entry.progress)),
                .color = ChessUiStyle::context,
                .heading = true,
            });
            if (!detail.empty())
                progressCol.rows.push_back({ .text = detail, .color = ChessUiStyle::muted });
        }
        if (!anyProgress)
            progressCol.rows.push_back({ .text = "目前無累積中的未啟動羈絆", .color = ChessUiStyle::muted });

        tab.overview.push_back(std::move(activeCol));
        tab.overview.push_back(std::move(progressCol));
        tabs.push_back(std::move(tab));
    }

    // Tab 2: Obtained Neigongs & Equipment inventory.
    {
        ChessSelectionItem tab{
            .title = std::format("內功與裝備 ({}/{})", summary.obtainedNeigongCount, state.equipmentInventory.size()),
            .subtitle = "已獲得內功對全體自動生效 · 行囊裝備可於整備階段配戴",
            .comboSource = comboSource,
            .key = "lineup:build",
        };
        ChessOverviewColumn neigongCol{ .width = 560 };
        neigongCol.rows.push_back({ .text = std::format("已獲得內功（{}）", summary.obtainedNeigongCount),
            .color = ChessUiStyle::gold, .heading = true });
        if (state.obtainedNeigongIds.empty())
        {
            neigongCol.rows.push_back({ .text = "尚未獲得任何內功", .color = ChessUiStyle::muted });
        }
        else
        {
            for (const auto& neigong : content.neigong())
            {
                if (!state.obtainedNeigongIds.contains(neigong.magicId)) continue;
                neigongCol.rows.push_back({
                    .text = std::format("{}（{}）", neigong.name, chessRewardTierLabel(neigong.tier)),
                    .color = chessRewardTierColor(neigong.tier),
                    .heading = true,
                });
                const auto desc = joinEffectDescriptionRows(
                    describeGameplayEffects(neigong.effects, EffectDescriptionStyle::Compact), " · ");
                if (!desc.empty())
                    neigongCol.rows.push_back({ .text = desc, .color = ChessUiStyle::ink });
            }
        }

        ChessOverviewColumn equipCol{ .width = 600 };
        equipCol.rows.push_back({ .text = "已配戴裝備", .color = ChessUiStyle::gold, .heading = true });
        bool anyEquipped = false;
        for (const auto& [instanceId, eq] : state.equipmentInventory)
        {
            if (eq.assignedChessInstanceId < 0) continue;
            const auto* def = equipmentDefinition(content, eq.itemId);
            const auto* holder = rosterPiece(state, eq.assignedChessInstanceId);
            const auto* role = holder ? content.role(holder->roleId) : nullptr;
            if (!def || !role) continue;
            anyEquipped = true;
            equipCol.rows.push_back({
                .text = std::format("{}（{}） → {} {}★", chessItemDisplayName(content, eq.itemId),
                    chessEquipmentTypeName(def->equipType), role->Name, holder->star),
                .color = ChessUiStyle::ink,
            });
        }
        if (!anyEquipped)
            equipCol.rows.push_back({ .text = "尚無已配戴裝備", .color = ChessUiStyle::muted });

        equipCol.rows.push_back({ .text = std::format("行囊閒置裝備（{}）", summary.unequippedEquipmentCount),
            .color = ChessUiStyle::gold, .heading = true });
        bool anyBag = false;
        for (const auto& [instanceId, eq] : state.equipmentInventory)
        {
            if (eq.assignedChessInstanceId >= 0) continue;
            const auto* def = equipmentDefinition(content, eq.itemId);
            if (!def) continue;
            anyBag = true;
            equipCol.rows.push_back({
                .text = std::format("{} · {} · {}", chessItemDisplayName(content, eq.itemId),
                    chessRewardTierLabel(def->tier), chessEquipmentTypeName(def->equipType)),
                .color = chessRewardTierColor(def->tier),
            });
        }
        if (!anyBag)
            equipCol.rows.push_back({ .text = "行囊中無閒置裝備", .color = ChessUiStyle::muted });

        tab.overview.push_back(std::move(neigongCol));
        tab.overview.push_back(std::move(equipCol));
        tabs.push_back(std::move(tab));
    }

    ChessSelectionScreen drawer("目前陣容（唯讀）", std::move(tabs));
    drawer.setTabbedMode();
    drawer.setHeaderNote("選獎期間僅供查閱 · 不可調整出戰、出售或穿脫裝備");
    drawer.setSelectedItem(std::clamp(initialTab, 0, 2));
    co_await ui.run(drawer);
}

ChessSelectionLineupPanel buildRewardLineupContext(const ChessGameSession& session, int defaultDrawerTab)
{
    ChessSelectionLineupPanel panel;
    panel.context = buildChessRewardLineupContext(session.state(), session.content());
    panel.context.defaultDrawerTab = defaultDrawerTab;
    panel.inspectUnit = [&session](int instanceId)
    {
        const auto& piece = session.state().roster.at(instanceId);
        auto presentation = buildChessCharacterPresentation(
            session.content(), session.state(), piece.roleId, piece.star, piece.instanceId,
            ChessCharacterContext::Owned);
        presentation.equipmentEditable = false;
        return presentation;
    };
    panel.openDrawer = [&session](UiFlow ui, int tab, std::optional<ChessRewardItemImpact> impact) -> UiTask<void>
    {
        co_await showReadOnlyLineupDrawer(std::move(ui), session, tab, std::move(impact));
    };
    panel.comboSource = [&session]
    {
        return ChessComboBrowseData{ &session.content(), &session.state() };
    };
    return panel;
}

[[nodiscard]] UiTask<int> runSelection(UiFlow& ui,
    const std::string& title,
    const SessionMenuData& data,
    std::function<void(int, UiRect)> detailRenderer = { },
    bool exitable = true)
{
    if (data.cards.empty())
    {
        co_return -1;
    }
    ChessSelectionScreen menu(title, data.cards);
    configureSelection(menu, data);
    menu.setExitable(exitable);
    menu.setDetailRenderer(std::move(detailRenderer));
    const int result = co_await ui.run(menu);
    if (data.position)
    {
        *data.position = menu.position();
    }
    co_return result;
}

[[nodiscard]] UiTask<std::optional<ChessContextMenuAction>> runContextActionMenu(UiFlow& ui,
                                                                                 const std::string& title, const std::vector<ChessContextMenuItem>& items, ChessSelectionPosition& position)
{
    SessionMenuData data;
    data.position = &position;
    data.commandMode = true;
    for (const auto& item : items)
    {
        using Icon = ChessUiStyle::Icon;
        Icon icon = Icon::Book;
        switch (item.action)
        {
        case ChessContextMenuAction::RerollBattleSeed: icon = Icon::Dice; break;
        case ChessContextMenuAction::ManageBans: icon = Icon::Ban; break;
        case ChessContextMenuAction::ViewCombos: icon = Icon::Link; break;
        case ChessContextMenuAction::ViewChessPool: icon = Icon::Character; break;
        case ChessContextMenuAction::ViewNeigong: icon = Icon::Cultivation; break;
        case ChessContextMenuAction::ViewEffects: icon = Icon::Spark; break;
        case ChessContextMenuAction::OpenEquipmentMenu:
        case ChessContextMenuAction::ShowEquipmentInventory: icon = Icon::Bag; break;
        case ChessContextMenuAction::ShowSystemSettings: icon = Icon::Sliders; break;
        case ChessContextMenuAction::LoadProgress: icon = Icon::Load; break;
        case ChessContextMenuAction::SaveProgress: icon = Icon::Save; break;
        case ChessContextMenuAction::ShowGameGuide: icon = Icon::Book; break;
        case ChessContextMenuAction::ShowExpeditionChallenge: icon = Icon::Mountain; break;
        case ChessContextMenuAction::ReturnToTitle: icon = Icon::Home; break;
        default: break;
        }
        data.cards.push_back({.title = item.label, .image = chessSelectionIcon(icon),
            .key = std::format("command:{}", static_cast<int>(item.action))});
    }
    const int result = co_await runSelection(ui, title, data);
    if (result < 0)
    {
        co_return std::nullopt;
    }
    assert(result < static_cast<int>(items.size()));
    co_return items[result].action;
}

[[nodiscard]] UiTask<int> runSaveSlotMenu(UiFlow& ui, UISave::Mode mode)
{
    UISave menu(mode);
    co_return co_await ui.run(menu);
}

[[nodiscard]] UiTask<bool> confirmReturnToTitle(UiFlow& ui)
{
    co_return co_await runChessChoiceMenu(ui, "返回開頭？", { "返回開頭", "取消" },
                                          ChessChoiceStyle::DestructiveConfirmation)
        == 0;
}

class ChessPvpUiButton : public Button
{
public:
    ChessPvpUiButton(std::string text, int width, int height, int fontSize = 22)
    {
        resize_with_text_ = false;
        setText(std::move(text)).setFontSize(fontSize).setSize(width, height);
    }

    void setSelected(bool selected) { selected_ = selected; }
    void setFillColor(Color color) { fill_ = color; }

    void draw() override
    {
        Color fill = fill_;
        if (selected_)
        {
            fill = ChessUiStyle::activeFill;
        }
        else if (getState() == NodePass)
        {
            fill = {115, 98, 67, 130};
        }
        else if (getState() == NodePress)
        {
            fill = {132, 111, 69, 180};
        }
        UIRenderer::getInstance()->fillRoundedRect(fill, x_, y_, w_, h_, 7);
        if (selected_)
        {
            UIRenderer::getInstance()->fillColor(ChessUiStyle::gold, x_ + 8, y_ + h_ - 2, w_ - 16, 2);
        }
        const int textWidth = font_size_ * Font::getTextDrawSize(text_) / 2;
        Font::getInstance()->draw(
            text_,
            font_size_,
            x_ + std::max(6, (w_ - textWidth) / 2),
            y_ + (h_ - font_size_) / 2,
            {245, 240, 225, 255});
    }

private:
    Color fill_ = ChessUiStyle::panelFill;
    bool selected_ = false;
};

const ChessPvpPiece* pvpPiece(const ChessPvpComposition& composition, int instanceId)
{
    const auto found = std::ranges::find(
        composition.pieces,
        instanceId,
        &ChessPvpPiece::chessInstanceId);
    return found == composition.pieces.end() ? nullptr : &*found;
}

std::string pvpSlotLabel(
    const ChessPvpComposition& composition,
    const ChessGameContent& content,
    int slot)
{
    assert(slot >= 0 && slot < static_cast<int>(composition.formationSlots.size()));
    const int instanceId = composition.formationSlots[slot];
    if (instanceId < 0)
    {
        return std::format("{:02} 空位", slot + 1);
    }
    const auto* piece = pvpPiece(composition, instanceId);
    assert(piece);
    const auto* role = content.role(piece->roleId);
    assert(role);
    return std::format("{:02} {}★{}", slot + 1, role->Name, piece->star);
}

constexpr int kPvpFormationTop = 158;
constexpr int kPvpFormationPanelWidth = 535;
constexpr int kPvpFormationPanelHeight = 252;
constexpr int kPvpFormationSlotWidth = 145;
constexpr int kPvpFormationSlotHeight = 54;

std::array<Point, kChessFormationSlotCount> makeFormationUiOffsets(
    const std::array<Point, kChessFormationSlotCount>& positions)
{
    int minimumX = positions.front().x;
    int maximumX = positions.front().x;
    int minimumY = positions.front().y;
    int maximumY = positions.front().y;
    for (const auto& position : positions)
    {
        minimumX = std::min(minimumX, position.x);
        maximumX = std::max(maximumX, position.x);
        minimumY = std::min(minimumY, position.y);
        maximumY = std::max(maximumY, position.y);
    }

    assert(minimumX < maximumX && minimumY < maximumY);
    std::array<Point, kChessFormationSlotCount> result{};
    for (int slot = 0; slot < kChessFormationSlotCount; ++slot)
    {
        result[slot] = {
            (positions[slot].x - minimumX)
                * (kPvpFormationPanelWidth - kPvpFormationSlotWidth)
                / (maximumX - minimumX),
            (positions[slot].y - minimumY)
                * (kPvpFormationPanelHeight - kPvpFormationSlotHeight)
                / (maximumY - minimumY),
        };
    }
    return result;
}

const std::array<Point, kChessFormationSlotCount>& formationUiOffsets(
    bool opponentSide)
{
    static const auto local = makeFormationUiOffsets(
        ChessPvpMapLayout::localFormation());
    static const auto opponent = makeFormationUiOffsets(
        ChessPvpMapLayout::opponentFormation());
    return opponentSide ? opponent : local;
}

void drawPvpFormationFrame(
    int originX,
    int originY,
    bool opponentSide)
{
    UIRenderer::getInstance()->fillRoundedRect(
        ChessUiStyle::quietFill,
        originX - 8,
        originY - 8,
        kPvpFormationPanelWidth + 16,
        kPvpFormationPanelHeight + 16,
        8);

    auto* font = Font::getInstance();
    const Color guideColor{175, 185, 185, 255};
    font->draw(opponentSide ? "← 前線" : "後方", 18, originX + 38, originY - 31, guideColor);
    font->draw("中陣", 18, originX + 236, originY - 31, guideColor);
    font->draw(opponentSide ? "後方" : "前線 →", 18, originX + 420, originY - 31, guideColor);
}

void drawPvpFormation(
    const ChessPvpComposition& composition,
    const ChessGameContent& content,
    int originX,
    int originY,
    bool opponentSide,
    Color occupiedColor)
{
    drawPvpFormationFrame(originX, originY, opponentSide);
    const auto& offsets = formationUiOffsets(opponentSide);
    for (int slot = 0; slot < kChessFormationSlotCount; ++slot)
    {
        const auto offset = offsets[slot];
        const bool occupied = composition.formationSlots[slot] >= 0;
        Color fill = occupied ? occupiedColor : Color{18, 18, 18, 210};
        fill.a = 210;
        UIRenderer::getInstance()->fillRoundedRect(
            fill,
            originX + offset.x,
            originY + offset.y,
            kPvpFormationSlotWidth,
            kPvpFormationSlotHeight,
            7);
        Font::getInstance()->draw(
            pvpSlotLabel(composition, content, slot),
            18,
            originX + offset.x + 7,
            originY + offset.y + 17,
            {245, 240, 225, 255});
    }
}

[[nodiscard]] UiTask<std::optional<std::uint32_t>> editPvpBattleSeed(UiFlow& ui, std::uint32_t current);
bool copyPvpBattleSeed(std::uint32_t seed, std::string& error);
std::optional<std::uint32_t> pastePvpBattleSeed(std::string& error);
std::uint32_t nextPvpBattleSeed();
std::string pvpExportFilename();

enum class OfflinePvpAction
{
    Export,
    Import,
    Start,
    Back,
};

[[nodiscard]] UiTask<std::optional<ChessPvpComposition>> importAndVerifyPvpOpponent(UiFlow& ui,
                                                                                    std::shared_ptr<const ChessGameContent> content);
[[nodiscard]] UiTask<std::optional<ChessPvpSaveVerificationResult>> runPvpSaveVerification(UiFlow& ui,
                                                                                           std::shared_ptr<const ChessGameContent> content,
                                                                                           std::string_view payload,
                                                                                           std::string targetLabel,
                                                                                           std::string_view operation);

void drawOfflineBattlePresentation(
    const ChessPvpComposition& local,
    const std::optional<ChessPvpComposition>& opponent,
    const ChessGameContent& content,
    std::uint32_t battleSeed)
{
    auto* engine = Engine::getInstance();
    ChessUiStyle::page("離線對戰");
    ChessUiStyle::panel(24, 76, 572, 398);
    ChessUiStyle::panel(684, 76, 572, 398);
    ChessUiStyle::panel(304, 476, 672, 132);
    ChessUiStyle::panel(16, 620, 1248, 84);
    auto* font = Font::getInstance();
    font->draw("我的陣形", 24, 240, 80, ChessUiStyle::context);
    font->draw("對手陣形", 24, 875, 80, ChessUiStyle::negative);
    drawPvpFormationFrame(45, kPvpFormationTop, false);
    if (opponent)
    {
        drawPvpFormation(*opponent, content, 700, kPvpFormationTop, true, {64, 45, 39, 200});
        font->draw("已驗證", 20, 925, 418, ChessUiStyle::positive);
    }
    else
    {
        drawPvpFormationFrame(700, kPvpFormationTop, true);
        font->draw("尚未匯入對手存檔", 24, 835, 225, {210, 210, 200, 255});
    }
    font->draw("VS", 28, 618, 230, ChessUiStyle::gold);
    font->draw(
        std::format("我方出戰 {} 名", local.pieces.size()),
        20,
        235,
        445,
        local.pieces.empty() ? ChessUiStyle::negative : Color{220, 220, 210, 255});
    const auto seedText = std::format("戰鬥種子：{}", battleSeed);
    const int seedTextWidth = 22 * Font::getTextDrawSize(seedText) / 2;
    font->draw(
        seedText,
        22,
        (engine->getUIWidth() - seedTextWidth) / 2,
        480,
        ChessUiStyle::gold);
}

}    // namespace

class ChessOfflineBattleScreenNode : public UiScreen<int, UiFocusGroup>
{
private:
    UiTask<void> selectAction(UiFlow ui, int selected);

public:
    ChessOfflineBattleScreenNode(
        ChessGuiSessionAdapter& controller,
        ChessPvpComposition local,
        std::optional<ChessPvpComposition> opponent,
        ChessGameSession& session,
        std::uint32_t battleSeed,
        std::vector<OfflinePvpAction> actionIds,
        std::vector<std::string> actionLabels) : controller_(controller),
                                                 local_(std::move(local)),
                                                 opponent_(std::move(opponent)),
                                                 session_(session),
                                                 content_(session.content()),
                                                 battleSeed_(battleSeed),
                                                 actions_(std::move(actionIds))
    {
        setBackgroundPolicy(UiBackground::SceneOnly);
        assert(actions_.size() == actionLabels.size());

        for (int slot = 0; slot < kChessFormationSlotCount; ++slot)
        {
            const auto offset = formationUiOffsets(false)[slot];
            addChild(
                std::make_unique<ChessPvpUiButton>("", kPvpFormationSlotWidth, kPvpFormationSlotHeight, 18),
                45 + offset.x, kPvpFormationTop + offset.y);
        }
        constexpr int seedActionWidth = 140;
        constexpr int seedActionGap = 14;
        const std::array<std::string_view, ChessOfflineBattleScreenNode::kSeedActionCount> seedActions{
            "編輯種子",
            "複製種子",
            "貼上種子",
            "重擲種子",
        };
        const int seedActionTotalWidth = ChessOfflineBattleScreenNode::kSeedActionCount * seedActionWidth
            + (ChessOfflineBattleScreenNode::kSeedActionCount - 1) * seedActionGap;
        int seedActionX = (1280 - seedActionTotalWidth) / 2;
        for (const auto& action : seedActions)
        {
            addChild(std::make_unique<ChessPvpUiButton>(std::string(action), seedActionWidth, 48, 20),
                     seedActionX, 520);
            seedActionX += seedActionWidth + seedActionGap;
        }

        const int count = static_cast<int>(actionLabels.size());
        const int width = std::min(220, (1180 - (count - 1) * 14) / std::max(1, count));
        const int totalWidth = count * width + (count - 1) * 14;
        int x = (1280 - totalWidth) / 2;
        for (const auto& label : actionLabels)
        {
            addChild(std::make_unique<ChessPvpUiButton>(label, width, 58, 22), x, 635);
            x += width + 14;
        }
        for (int i = 0; i < getChildCount(); ++i)
        {
            getChild(i)->onClick([this, i](UiFlow ui)
                {
                    return selectAction(std::move(ui), i);
                });
        }
        onBack([this] -> UiTask<void>
            {
                if (selectedSlot_)
                {
                    selectedSlot_.reset();
                    refreshFormationButtons();
                }
                else
                {
                    co_await complete(-1);
                }
                co_return;
            });
        refreshFormationButtons();
        focusChild(0);
    }

    std::uint32_t battleSeed() const { return battleSeed_; }

    std::optional<OfflinePvpAction> selectedAction(int selection) const
    {
        if (selection < 0)
        {
            return std::nullopt;
        }
        assert(selection < static_cast<int>(actions_.size()));
        return actions_[selection];
    }
    std::optional<ChessPvpComposition> takeOpponent()
    {
        return std::move(opponent_);
    }

private:
    void draw() override
    {
        drawOfflineBattlePresentation(local_, opponent_, content_, battleSeed_);
        Font::getInstance()->draw(
            selectedSlot_
                ? std::format("已選第 {} 格，再選一格交換", *selectedSlot_ + 1)
                : "點選兩格交換陣位",
            20,
            195,
            418,
            selectedSlot_
                ? Color{255, 225, 130, 255}
                : Color{190, 205, 210, 255});
        if (!status_.empty())
        {
            const int statusWidth = 18 * Font::getTextDrawSize(status_) / 2;
            Font::getInstance()->draw(
                status_,
                18,
                (Engine::getInstance()->getUIWidth() - statusWidth) / 2,
                582,
                {130, 225, 160, 255});
        }
    }

private:
    static constexpr int kSeedActionCount = 4;

    std::optional<ChessAction> selectFormationSlot(int slot)
    {
        if (!selectedSlot_ || *selectedSlot_ == slot)
        {
            if (selectedSlot_)
            {
                selectedSlot_.reset();
            }
            else
            {
                selectedSlot_ = slot;
            }
            refreshFormationButtons();
            return std::nullopt;
        }
        auto formation = local_.formationSlots;
        std::swap(formation[*selectedSlot_], formation[slot]);
        return ChessAction{ .type = ChessActionType::SetFormation, .chessInstanceIds = std::move(formation) };
    }

    void applyFormationResult(const ChessActionResult& result)
    {
        if (result.accepted)
        {
            local_ = extractChessPvpComposition(session_);
            status_ = "陣形已更新";
        }
        selectedSlot_.reset();
        refreshFormationButtons();
    }

private:
    void refreshFormationButtons()
    {
        for (int slot = 0; slot < kChessFormationSlotCount; ++slot)
        {
            auto button = dynamic_cast<ChessPvpUiButton*>(getChild(slot));
            assert(button);
            button->setText(pvpSlotLabel(local_, content_, slot));
            button->setFillColor(local_.formationSlots[slot] >= 0 ? Color{ 64, 60, 45, 200 } : Color{ 18, 18, 18, 210 });
            button->setSelected(selectedSlot_ && *selectedSlot_ == slot);
        }
    }

    ChessGuiSessionAdapter& controller_;
    ChessPvpComposition local_;
    std::optional<ChessPvpComposition> opponent_;
    ChessGameSession& session_;
    const ChessGameContent& content_;
    std::uint32_t battleSeed_{ };
    std::string status_;
    std::vector<OfflinePvpAction> actions_;
    std::optional<int> selectedSlot_;
};

UiTask<void> ChessOfflineBattleScreenNode::selectAction(UiFlow ui, int selected)
{
    if (selected < 0)
    {
        co_return;
    }
    if (selected < kChessFormationSlotCount)
    {
        auto formation = selectFormationSlot(selected);
        focusChild(selected);
        if (formation)
        {
            const auto result = controller_.submitGuiAction(ui, *formation);
            if (!result.accepted)
            {
                co_await showChessMessage(ui, result.description);
            }
            applyFormationResult(result);
        }
        co_return;
    }

    const int control = selected - kChessFormationSlotCount;
    if (control >= ChessOfflineBattleScreenNode::kSeedActionCount)
    {
        const int actionIndex = control - ChessOfflineBattleScreenNode::kSeedActionCount;
        assert(actionIndex < static_cast<int>(actions_.size()));
        const auto action = actions_[actionIndex];
        if (action == OfflinePvpAction::Export)
        {
            const auto revision = static_cast<std::uint64_t>(
                std::chrono::system_clock::now().time_since_epoch().count());
            const auto checkpoint = ChessSessionCheckpoint::capture(
                session_,
                revision,
                "離線對戰匯出");
            const auto payload = checkpoint.serializeJson();
            if (payload.empty())
            {
                LOG(
                    "[離線對戰存檔匯出] 失敗（步驟：序列化檢查點）：未產生 JSON 內容\n");
                co_await showChessMessage(ui,
                    "匯出失敗：無法序列化目前的存檔",
                    28);
                focusChild(selected);
                co_return;
            }
            const auto verification = co_await runPvpSaveVerification(ui,
                session_.sharedContent(),
                payload,
                "我的存檔",
                "匯出前");
            if (!verification)
            {
                focusChild(selected);
                co_return;
            }
            if (!verification->valid)
            {
                co_await showChessMessage(ui, std::format("匯出前驗證失敗：{}", verification->message),
                    28);
                focusChild(selected);
                co_return;
            }
            const auto transfer = co_await ExternalJsonFileTransfer::exportJson(ui,
                "匯出離線對戰檢查點",
                pvpExportFilename(),
                payload);
            if (transfer.status == ExternalJsonTransferStatus::Error)
            {
                LOG(
                    "[離線對戰存檔匯出] 失敗（步驟：寫出外部檔案）：{}\n",
                    transfer.error);
                co_await showChessMessage(ui,
                    std::format("匯出失敗：{}", transfer.error),
                    28);
            }
            else if (transfer.status == ExternalJsonTransferStatus::Completed)
            {
                status_ = "已匯出離線對戰檢查點";
            }
            focusChild(selected);
            co_return;
        }
        if (action == OfflinePvpAction::Import)
        {
            if (auto imported = co_await importAndVerifyPvpOpponent(ui, session_.sharedContent()))
            {
                opponent_ = std::move(*imported);
                co_await complete(actionIndex);
            }
            else
            {
                focusChild(selected);
            }
            co_return;
        }
        co_await complete(actionIndex);
        co_return;
    }

    switch (control)
    {
    case 0:
        if (const auto edited = co_await editPvpBattleSeed(ui, battleSeed_))
        {
            battleSeed_ = *edited;
            status_ = "已更新戰鬥種子";
        }
        break;
    case 1:
    {
        std::string error;
        if (copyPvpBattleSeed(battleSeed_, error))
        {
            status_ = "已複製戰鬥種子";
        }
        else
        {
            co_await showChessMessage(ui, std::format("無法複製戰鬥種子：{}", error));
        }
        break;
    }
    case 2:
    {
        std::string error;
        if (const auto pasted = pastePvpBattleSeed(error))
        {
            battleSeed_ = *pasted;
            status_ = "已從剪貼簿貼上戰鬥種子";
        }
        else
        {
            co_await showChessMessage(ui, error);
        }
        break;
    }
    case 3:
    {
        auto rerolled = nextPvpBattleSeed();
        while (rerolled == battleSeed_)
        {
            rerolled = nextPvpBattleSeed();
        }
        battleSeed_ = rerolled;
        status_ = "已重擲戰鬥種子";
        break;
    }
    default:
        std::unreachable();
    }
    focusChild(selected);
}

namespace
{

class ChessPvpVerificationNode : public UiScreen<bool>
{
public:
    ChessPvpVerificationNode(
        std::shared_ptr<const ChessGameContent> content,
        std::string_view payload,
        std::string targetLabel)
        : verifier_(std::move(content), payload),
          targetLabel_(std::move(targetLabel))
    {
        setDimBackground(true);
        auto cancel = addChild<ChessPvpUiButton>("取消驗證", 220, 50, 24);
        cancel->setPosition(530, 635);
        cancel->onClick(
            [this]
            {
                return cancelVerification();
            });
        onBack([this]
            {
                return cancelVerification();
            });
    }

    void draw() override
    {
        UIRenderer::getInstance()->fillRoundedRect(ChessUiStyle::panelFill, 320, 12, 640, 54, 10);

        UIRenderer::getInstance()->fillRoundedRect(ChessUiStyle::panelFill, 250, 500, 780, 195, 12);

        auto* font = Font::getInstance();
        font->draw(
            std::format("離線對戰  >  驗證{}", targetLabel_),
            24,
            390,
            27,
            {175, 195, 205, 255});
        font->draw(
            std::format("正在驗證{}...", targetLabel_),
            28,
            495,
            520,
            {255, 220, 90, 255});
        const auto total = verifier_.totalActionCount();
        const auto completed = verifier_.completedActionCount();
        const auto current = total == 0 ? 0 : std::min(total, completed + 1);
        font->draw(
            std::format("操作 {} / {}", current, total),
            22,
            565,
            558,
            {225, 225, 215, 255});
        constexpr int progressWidth = 500;
        const int completedWidth = total == 0
            ? 0
            : static_cast<int>(progressWidth * completed / total);
        UIRenderer::getInstance()->fillRoundedRect({ 35, 40, 45, 255 }, 390, 595, progressWidth, 20, 5);
        if (completedWidth > 0)
        {
            UIRenderer::getInstance()->fillRoundedRect(
                ChessUiStyle::gold,
                390,
                595,
                completedWidth,
                20,
                5);
        }
        UIRenderer::getInstance()->drawRoundedRect({ 150, 165, 170, 255 }, 390, 595, progressWidth, 20, 5);
    }

    ChessPvpSaveVerificationResult takeVerificationResult()
    {
        assert(verifier_.finished());
        return verifier_.takeResult();
    }

private:
    ChessPvpSaveVerifier verifier_;
    std::string targetLabel_;
    UiTask<void> cancelVerification()
    {
        co_await complete(false);
        co_return;
    }

public:
    UiTask<void> verify(UiFlow ui)
    {
        while (!verifier_.finished())
        {
            co_await ui.nextAnimationTick();
            verifier_.step(160, 2400);
        }
        co_await complete(true);
    }
};

std::string_view pvpSaveValidationStep(ChessPvpSaveError error)
{
    switch (error)
    {
    case ChessPvpSaveError::None: return "完成驗證";
    case ChessPvpSaveError::Malformed: return "解析檢查點";
    case ChessPvpSaveError::VersionMismatch: return "檢查遊戲版本";
    case ChessPvpSaveError::HardModeRequired: return "檢查困難模式";
    case ChessPvpSaveError::ReplayVerificationFailed: return "驗證重播";
    case ChessPvpSaveError::UnrepresentableSnapshot: return "檢查穩定決策邊界";
    case ChessPvpSaveError::SnapshotStateMismatch: return "比對快照狀態";
    case ChessPvpSaveError::SnapshotRandomMismatch: return "比對隨機狀態";
    case ChessPvpSaveError::SnapshotHashMismatch: return "比對存檔完整性";
    case ChessPvpSaveError::InvalidFormation: return "檢查陣形";
    case ChessPvpSaveError::NoDeployedPieces: return "檢查出戰棋子";
    case ChessPvpSaveError::DeploymentLimitExceeded: return "調整出戰人數";
    }
    std::unreachable();
}

[[nodiscard]] UiTask<std::optional<ChessPvpSaveVerificationResult>> runPvpSaveVerification(UiFlow& ui,
                                                                                           std::shared_ptr<const ChessGameContent> content,
                                                                                           std::string_view payload,
                                                                                           std::string targetLabel,
                                                                                           std::string_view operation)
{
    ChessPvpVerificationNode verification(std::move(content), payload, std::move(targetLabel));
    if (!co_await ui.run(verification, verification.verify(ui)))
    {
        co_return std::nullopt;
    }

    auto result = verification.takeVerificationResult();
    if (!result.valid)
    {
        LOG(
            "[離線對戰存檔驗證] {}失敗（步驟：{}）：{}\n",
            operation,
            pvpSaveValidationStep(result.error),
            result.message);
    }
    co_return result;
}

[[nodiscard]] UiTask<std::optional<ChessPvpComposition>> importAndVerifyPvpOpponent(UiFlow& ui,
                                                                                    std::shared_ptr<const ChessGameContent> content)
{
    auto transfer = co_await ExternalJsonFileTransfer::importJson(ui, "匯入對手存檔");
    if (transfer.status == ExternalJsonTransferStatus::Cancelled)
    {
        co_return std::nullopt;
    }
    if (transfer.status == ExternalJsonTransferStatus::Error)
    {
        co_await showChessMessage(ui,
                                  std::format("匯入失敗：{}", transfer.error),
                                  28);
        co_return std::nullopt;
    }

    auto verified = co_await runPvpSaveVerification(ui,
                                                    std::move(content),
                                                    transfer.text,
                                                    "對手存檔",
                                                    "匯入");
    if (!verified)
    {
        co_return std::nullopt;
    }
    if (!verified->valid)
    {
        co_await showChessMessage(ui,
                                  std::format("匯入驗證失敗：{}", verified->message),
                                  28);
        co_return std::nullopt;
    }
    co_return std::move(verified->composition);
}

std::string pvpExportFilename()
{
    const auto now = std::chrono::system_clock::now();
    const std::time_t value = std::chrono::system_clock::to_time_t(now);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &value);
#else
    localtime_r(&value, &local);
#endif
    return std::format(
        "kys-opponent-{:04}-{:02}-{:02}-{:02}-{:02}.json",
        local.tm_year + 1900,
        local.tm_mon + 1,
        local.tm_mday,
        local.tm_hour,
        local.tm_min);
}

std::optional<std::uint32_t> parsePvpBattleSeed(std::string_view text)
{
    while (!text.empty()
        && std::isspace(static_cast<unsigned char>(text.front())))
    {
        text.remove_prefix(1);
    }
    while (!text.empty()
        && std::isspace(static_cast<unsigned char>(text.back())))
    {
        text.remove_suffix(1);
    }
    if (text.empty())
    {
        return std::nullopt;
    }

    std::uint64_t value{};
    const auto [end, error] = std::from_chars(
        text.data(),
        text.data() + text.size(),
        value);
    if (error != std::errc{}
        || end != text.data() + text.size()
        || value > std::numeric_limits<std::uint32_t>::max())
    {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(value);
}

std::string invalidPvpBattleSeedMessage()
{
    return std::format(
        "戰鬥種子必須是 0 至 {} 的整數",
        std::numeric_limits<std::uint32_t>::max());
}

[[nodiscard]] UiTask<std::optional<std::uint32_t>> editPvpBattleSeed(UiFlow& ui, std::uint32_t current)
{
    InputBox input(std::format("目前種子 {}，請輸入新的戰鬥種子：", current), 26);
    const auto text = co_await ui.run(input);
    if (!text)
    {
        co_return std::nullopt;
    }
    const auto parsed = parsePvpBattleSeed(*text);
    if (!parsed)
    {
        co_await showChessMessage(ui, invalidPvpBattleSeedMessage());
    }
    co_return parsed;
}

bool copyPvpBattleSeed(std::uint32_t seed, std::string& error)
{
    const auto text = std::to_string(seed);
    if (!SDL_SetClipboardText(text.c_str()))
    {
        error = SDL_GetError();
        return false;
    }
    return true;
}

std::optional<std::uint32_t> pastePvpBattleSeed(std::string& error)
{
    char* clipboard = SDL_GetClipboardText();
    if (!clipboard)
    {
        error = SDL_GetError();
        return std::nullopt;
    }
    const std::string text(clipboard);
    SDL_free(clipboard);
    const auto parsed = parsePvpBattleSeed(text);
    if (!parsed)
    {
        error = invalidPvpBattleSeedMessage();
    }
    return parsed;
}

std::uint32_t nextPvpBattleSeed()
{
    static std::uint32_t previous = static_cast<std::uint32_t>(
        std::chrono::high_resolution_clock::now().time_since_epoch().count());
    return ++previous;
}

void autoSavePostBattleGuiState(UiFlow& ui, const ChessGameSession& session, ChessSessionPhase previousPhase)
{
    if (session.isPostBattleAutosavePoint(previousPhase))
    {
        saveGame(ui, Save::AutoSlot);
    }
}

}

ChessActionResult ChessGuiSessionAdapter::submitGuiAction(UiFlow& ui, const ChessAction& action)
{
    const auto previousPhase = session_.state().phase;
    auto result = session_.beginAction(action);
    if (result.accepted)
    {
        autoSavePostBattleGuiState(ui, session_, previousPhase);
    }
    return result;
}

UiTask<void> ChessGuiSessionAdapter::showBanManagement(UiFlow& ui)
{
    const int maximum = ChessManagementRules::maximumBanCount(session_.state(), session_.content());
    ChessSelectionPosition position;
    for (;;)
    {
        const auto observation = session_.observe();
        if (observation.seenRoles.empty())
        {
            co_await showChessMessage(ui, "尚未遇到可封禁的棋子；商店出現的角色會收錄到封禁清單");
            co_return;
        }

        const auto rows = buildChessBanManagementRows(observation, session_.content());
        SessionMenuData data;
        data.position = &position;
        std::vector<int> roleIds;
        for (const auto& row : rows)
            roleIds.push_back(row.roleId);
        data.cards = roleCards(session_, roleIds);
        data.actionLabel = "封禁";
        data.doubleClickConfirms = true;
        data.headerNote = std::format("已禁 {}/{} · 剩餘 {} · 雙擊棋子或選取後按封禁 · 本局永久",
            observation.bans.size(), maximum, std::max(0, maximum - static_cast<int>(observation.bans.size())));
        for (int i = 0; i < static_cast<int>(rows.size()); ++i)
        {
            data.cards[i].subtitle = rows[i].banned ? "已封禁 · 本局永久"
                : static_cast<int>(observation.bans.size()) >= maximum ? "封禁名額已滿" : "可封禁";
            data.cards[i].character->context = data.cards[i].subtitle;
            data.cards[i].actionEnabled = !rows[i].banned && static_cast<int>(observation.bans.size()) < maximum;
        }

        const int bannedCount = static_cast<int>(observation.bans.size());
        const int choice = co_await runSelection(ui, "封禁管理", data);
        if (choice < 0)
        {
            co_return;
        }
        assert(!rows[choice].banned && bannedCount < maximum);

        ChessAction action;
        action.type = ChessActionType::AddBan;
        action.roleId = rows[choice].roleId;
        const auto result = submitGuiAction(ui, action);
        if (!result.accepted)
        {
            co_await showChessMessage(ui, result.description);
            continue;
        }
    }
}

UiTask<bool> ChessGuiSessionAdapter::chooseForcedBans(UiFlow& ui)
{
    const auto pending = session_.state().pendingRewards.front();
    assert(pending.kind == ChessRewardKind::ForcedBan);
    std::vector<int> roleIds;
    for (const auto& option : pending.options) roleIds.push_back(option.value);
    ChessSelectionPosition position;
    for (;;)
    {
        SessionMenuData data;
        data.position = &position;
        data.cards = roleCards(session_, roleIds);
        data.actionLabel = "封禁";
        data.doubleClickConfirms = true;
        const int remaining = session_.state().pendingRewards.front().parameter;
        data.headerNote = std::format(
            "≤{}費 · 剩餘 {}/{} · 雙擊棋子或選取後按封禁 · 本局永久",
            pending.eligibleTiers.front(), remaining, pending.choiceCount);
        for (auto& card : data.cards)
        {
            card.actionEnabled = !card.character->banned;
            card.subtitle = card.character->banned ? "已封禁 · 本局永久" : "可封禁";
            card.character->context = card.subtitle;
        }
        if (!session_.state().roster.empty())
        {
            auto lineup = buildRewardLineupContext(session_, 0);
            const auto combos = chessPreparationCombos(session_.state(), session_.content());
            for (std::size_t i = 0; i < roleIds.size(); ++i)
            {
                auto impact = evaluateChessForcedBanImpact(session_.state(), combos, roleIds[i]);
                if (!impact.inspectorNote.empty() && !data.cards[i].character->banned)
                {
                    data.cards[i].character->statsNote = impact.inspectorNote;
                }
                lineup.context.itemImpacts.push_back(std::move(impact));
            }
            data.lineup = std::move(lineup);
        }
        ChessSelectionScreen view("禁棋選擇", data.cards);
        configureSelection(view, data);
        int choice{ };
        for (;;)
        {
            choice = co_await ui.run(view);
            if (choice >= 0)
            {
                break;
            }
            const int confirmation = co_await runChessChoiceMenu(ui, "放棄本次禁棋機會？", { std::format("確認放棄剩餘{}次（不會保留）", remaining), "繼續選擇" },
                                                                 ChessChoiceStyle::DestructiveConfirmation);
            if (confirmation == 0)
            {
                co_return false;
            }
        }
        position = view.position();
        const auto result = submitGuiAction(ui, { .type = ChessActionType::AddBan, .roleId = roleIds[choice] });
        if (!result.accepted)
        {
            co_await showChessMessage(ui, result.description);
        }
        if (session_.state().phase != ChessSessionPhase::RewardChoice
            || session_.state().pendingRewards.front().id != pending.id)
        {
            co_return true;
        }
    }
}

UiTask<void> ChessGuiSessionAdapter::showEquipmentMenu(UiFlow& ui)
{
    const bool legendaryUnlocked = ChessManagementRules::legendaryShopUnlocked(session_.state(), session_.content());
    if (!legendaryUnlocked)
    {
        co_await showEquipmentInventory(ui);
        co_return;
    }
    ChessSelectionPosition position;
    for (;;)
    {
        const auto items = buildChessEquipmentMenu(legendaryUnlocked);
        SessionMenuData data;
        data.position = &position;
        data.commandMode = true;
        for (const auto& item : items)
        {
            const bool legendary = item.action == ChessContextMenuAction::BuyLegendaryEquipment;
            data.cards.push_back({
                .title = item.label + (legendary ? std::format(" ${}", session_.content().balance().legendaryShop.price) : ""),
                .image = chessSelectionIcon(ChessUiStyle::Icon::Book),
                .accent = legendary ? Color{255, 140, 255, 255} : ChessUiStyle::ink,
                .key = std::format("command:{}", static_cast<int>(item.action)),
            });
        }
        const int selected = co_await runSelection(ui, std::format("裝備管理　${}", session_.state().money), data);
        if (selected < 0)
        {
            co_return;
        }
        switch (items[selected].action)
        {
        case ChessContextMenuAction::ShowEquipmentInventory:
            co_await showEquipmentInventory(ui);
            break;
        case ChessContextMenuAction::BuyLegendaryEquipment:
        {
            if (co_await openPreparationCommand(ui, items[selected].action))
            {
                co_return;
            }
            break;
        }
        default:
            assert(false);
            co_return;
        }
    }
}

UiTask<void> ChessGuiSessionAdapter::showEquipmentInventory(UiFlow& ui)
{
    struct Row
    {
        const EquipmentDef* definition{};
        int instanceId = -1;
        bool owned{};
    };
    ChessSelectionPosition position;
    for (;;)
    {
        SessionMenuData data;
        data.position = &position;
        std::vector<Row> rows;
        for (const auto& definition : session_.content().equipment())
        {
            std::vector<const ChessEquipmentInstance*> instances;
            for (const auto& [instanceId, instance] : session_.state().equipmentInventory)
            {
                if (instance.itemId == definition.itemId)
                {
                    instances.push_back(&instance);
                }
            }
            if (instances.empty())
            {
                rows.push_back({&definition, -1, false});
                continue;
            }
            for (const auto* instance : instances)
            {
                rows.push_back({&definition, instance->instanceId, true});
            }
        }

        std::stable_sort(rows.begin(), rows.end(), [](const Row& left, const Row& right) {
            return chessEquipmentMenuOrderLess(
                {left.owned, left.definition->tier, left.definition->itemId},
                {right.owned, right.definition->tier, right.definition->itemId});
        });

        for (const auto& row : rows)
        {
            const auto* instance = equipmentInstance(session_.state(), row.instanceId);
            auto card = equipmentCard(session_, *row.definition, row.instanceId);
            card.subtitle = !row.owned ? "未持有" : instance && instance->assignedChessInstanceId >= 0 ? "已裝備" : "行囊";
            data.cards.push_back(std::move(card));
        }
        const int selected = co_await runSelection(ui, "裝備一覽", data);
        if (selected < 0)
        {
            co_return;
        }
        if (rows[selected].instanceId < 0)
        {
            continue;
        }
        const auto descriptor = legalAction(session_, ChessActionType::Equip);
        if (!descriptor)
        {
            co_await showChessMessage(ui, "目前沒有可裝備的棋子");
            continue;
        }
        ChessLegalActionDescriptor selectedEquipment = *descriptor;
        selectedEquipment.candidateIds = {rows[selected].instanceId};
        co_await chooseEquipment(ui, selectedEquipment);
    }
}

UiTask<void> ChessGuiSessionAdapter::chooseEquipment(UiFlow& ui, const ChessLegalActionDescriptor& descriptor)
{
    assert(descriptor.candidateIds.size() == 1 || !descriptor.candidateIds.empty());
    int equipmentId = descriptor.candidateIds.front();
    if (descriptor.candidateIds.size() > 1)
    {
        SessionMenuData equipmentData;
        for (const int id : descriptor.candidateIds)
        {
            const auto* instance = equipmentInstance(session_.state(), id);
            assert(instance);
            equipmentData.cards.push_back(equipmentCard(session_, *equipmentDefinition(session_.content(), instance->itemId), instance->instanceId));
        }
        const int choice = co_await runSelection(ui, "選擇裝備", equipmentData);
        if (choice < 0)
        {
            co_return;
        }
        equipmentId = descriptor.candidateIds[choice];
    }

    const auto observation = session_.observe();
    SessionMenuData pieceData;
    for (const auto& piece : observation.roster)
        pieceData.cards.push_back(roleCard(session_, piece.roleId, piece.star, piece.instanceId));
    pieceData.actionLabel = "裝備";
    const int selected = co_await runSelection(ui, "選擇棋子", pieceData);
    if (selected < 0)
    {
        co_return;
    }
    ChessAction action;
    action.type = ChessActionType::Equip;
    action.equipmentInstanceId = equipmentId;
    action.targetChessInstanceId = observation.roster[selected].instanceId;
    const auto result = submitGuiAction(ui, action);
    if (!result.accepted)
    {
        co_await showChessMessage(ui, result.description);
    }
}

UiTask<void> ChessGuiSessionAdapter::chooseLegendary(UiFlow& ui, const ChessLegalActionDescriptor& descriptor)
{
    ChessSelectionPosition position;
    for (;;)
    {
        SessionMenuData data;
        data.position = &position;
        data.shopMode = true;
        for (const int itemId : descriptor.candidateIds)
        {
            const auto* definition = equipmentDefinition(session_.content(), itemId);
            assert(definition);
            auto card = equipmentCard(session_, *definition);
            card.subtitle = std::format("{} 金", session_.content().balance().legendaryShop.price);
            data.cards.push_back(std::move(card));
        }
        const int choice = co_await runSelection(ui, std::format("神兵商店　${}", session_.state().money), data);
        if (choice < 0)
        {
            co_return;
        }
        ChessAction action;
        action.type = ChessActionType::BuyLegendaryEquipment;
        action.itemId = descriptor.candidateIds[choice];
        const auto result = submitGuiAction(ui, action);
        if (!result.accepted)
        {
            co_await showChessMessage(ui, "金錢不足，無法購買神兵");
        }
        else
        {
            const auto* item = session_.content().item(action.itemId);
            co_await showChessMessage(ui, std::format("消費${}，獲得神兵：{}", session_.content().balance().legendaryShop.price, item ? item->name : "???"));
        }
    }
}

UiTask<void> ChessGuiSessionAdapter::showOverviewMenu(UiFlow& ui)
{
    const auto items = buildChessOverviewMenu();
    ChessSelectionPosition position;
    for (;;)
    {
        const auto action = co_await runContextActionMenu(ui, "圖簽", items, position);
        if (!action)
        {
            co_return;
        }
        switch (*action)
        {
        case ChessContextMenuAction::ViewCombos:
            co_await viewCombos(ui);
            break;
        case ChessContextMenuAction::ViewChessPool:
            co_await viewChessPool(ui);
            break;
        case ChessContextMenuAction::ViewNeigong:
            co_await viewNeigong(ui);
            break;
        case ChessContextMenuAction::ViewEffects:
            co_await viewEffects(ui);
            break;
        default: assert(false); break;
        }
    }
}

UiTask<void> ChessGuiSessionAdapter::showSystemMenu(UiFlow& ui)
{
    co_await runSystemMenu(ui);
}

UiTask<void> ChessGuiSessionAdapter::showOfflineBattle(UiFlow& ui)
{
    const auto readiness = ChessManagementRules::deploymentReadiness(session_.state(), session_.content());
    if (readiness != ChessRuleErrorCode::None)
    {
        co_await showChessMessage(ui, ChessGameSession::errorDescription(readiness));
        co_return;
    }
    if (session_.state().phase != ChessSessionPhase::Management)
    {
        co_await showChessMessage(ui, "離線對戰只能在整備階段使用");
        co_return;
    }
    if (session_.content().difficulty() != Difficulty::Hard)
    {
        co_await showChessMessage(ui, "離線對戰只能使用困難模式進度");
        co_return;
    }

    std::optional<ChessPvpComposition> opponent;
    std::uint32_t battleSeed = nextPvpBattleSeed();
    int activeChild{};
    for (;;)
    {
        assert(ChessManagementRules::formationIsValid(
            session_.state(),
            session_.state().formationSlots));
        auto local = extractChessPvpComposition(session_);
        const bool canStart = ChessManagementRules::deploymentReadiness(session_.state(), session_.content()) == ChessRuleErrorCode::None
            && opponent
            && ChessManagementRules::formationIsValid(
                session_.state(),
                local.formationSlots);

        std::vector<OfflinePvpAction> actionIds;
        std::vector<std::string> labels;
        const auto addAction = [&](OfflinePvpAction action, std::string label) {
            actionIds.push_back(action);
            labels.push_back(std::move(label));
        };
        addAction(OfflinePvpAction::Export, "匯出對戰檢查點");
        addAction(OfflinePvpAction::Import, opponent ? "匯入/替換對手" : "匯入對手存檔");
        if (canStart)
        {
            addAction(OfflinePvpAction::Start, "對戰");
        }
        addAction(OfflinePvpAction::Back, "返回");

        ChessOfflineBattleScreenNode screen(*this, local, opponent, session_, battleSeed, std::move(actionIds),
                                            std::move(labels));
        screen.focusChild(activeChild);
        const auto result = co_await ui.run(screen);

        activeChild = screen.focusedIndex();
        battleSeed = screen.battleSeed();
        const auto selected = screen.selectedAction(result);
        if (!selected || *selected == OfflinePvpAction::Back)
        {
            co_return;
        }

        switch (*selected)
        {
        case OfflinePvpAction::Import:
            opponent = screen.takeOpponent();
            break;
        case OfflinePvpAction::Start:
        {
            assert(opponent && canStart);
            local = extractChessPvpComposition(session_);
            ChessStandaloneBattleRequest request;
            request.stableBattleId = "offline_pvp";
            request.rootSeed = battleSeed;
            request.battleSeed = battleSeed;
            request.mapId = ChessPvpMapLayout::BattleId;
            request.layout = PreparedChessBattleLayout::PvpArena;
            request.options = session_.state().options;
            request.teams[0] = chessStandaloneBattleTeam(local);
            request.teams[1] = chessStandaloneBattleTeam(*opponent);

            std::string error;
            auto build = ChessStandaloneBattle::prepare(
                session_.sharedContent(),
                request,
                error);
            if (!build)
            {
                co_await showChessMessage(ui, error);
                break;
            }
            const auto campaignState = session_.state();
            const auto campaignRandom = session_.random().state();
            const auto campaignReplaySize = session_.journal().decisions().size();
            auto battleSession = std::move(*build).createSession();
            co_await ChessGuiSessionAdapter(*battleSession, { local.talent, opponent->talent }).runPreparedBattle(ui);
            assert(session_.state() == campaignState);
            assert(session_.random().state() == campaignRandom);
            assert(session_.journal().decisions().size() == campaignReplaySize);
            break;
        }
        case OfflinePvpAction::Export:
        case OfflinePvpAction::Back:
            std::unreachable();
        }
    }
}

UiTask<bool> ChessGuiSessionAdapter::runSystemMenu(UiFlow& ui)
{
    ChessSelectionPosition position;
    for (;;)
    {
        const auto action = co_await runContextActionMenu(ui, "系統選單", buildChessSystemMenu(), position);
        if (!action)
        {
            co_return false;
        }
        switch (*action)
        {
        case ChessContextMenuAction::LoadProgress:
            if (co_await runSaveSlotMenu(ui, UISave::Mode::Load) >= 0)
            {
                co_return true;
            }
            break;
        case ChessContextMenuAction::SaveProgress:
            co_await runSaveSlotMenu(ui, UISave::Mode::Save);
            break;
        case ChessContextMenuAction::ShowSystemSettings:
            co_await showSystemSettings(ui);
            break;
        case ChessContextMenuAction::ShowGameGuide:
            co_await showGameGuide(ui);
            break;
        case ChessContextMenuAction::ReturnToTitle:
            if (co_await confirmReturnToTitle(ui))
            {
                ui.returnToTitle();
                co_return true;
            }
            break;
        default:
            assert(false);
            break;
        }
    }
}

UiTask<void> ChessGuiSessionAdapter::showEnemyReroll(UiFlow& ui)
{
    const int cost = session_.content().balance().enemyRerollCost;
    if (co_await runChessChoiceMenu(ui,
                                    "逆天改命 · 重抽下場敵軍，地圖可能不變",
                                    { std::format("花費 ${} 重抽", cost), "取消" }, ChessChoiceStyle::Confirmation)
        == 0)
    {
        ChessAction action;
        action.type = ChessActionType::RerollEnemySeed;
        const auto result = submitGuiAction(ui, action);
        if (!result.accepted)
        {
            co_await showChessMessage(ui, std::format("金幣不足，需要${}！", cost));
        }
        else
        {
            co_await showChessMessage(ui, std::format("花費${}逆天改命！下場戰鬥的敵人陣容和隨機種子已改變（地圖不保證改變）", cost));
        }
    }
}

UiTask<void> ChessGuiSessionAdapter::viewCombos(UiFlow& ui)
{
    co_await showChessComboOverview(ui, session_.content(), session_.state());
}

UiTask<void> ChessGuiSessionAdapter::viewChessPool(UiFlow& ui)
{
    SessionMenuData data;
    data.browseOnly = true;
    std::set<int> owned;
    for (const auto& [instanceId, piece] : session_.state().roster)
    {
        owned.insert(piece.roleId);
    }
    for (const int roleId : buildChessPoolBrowseOrder(session_.content()))
    {
        auto card = roleCard(session_, roleId);
        card.subtitle = owned.contains(roleId) ? "已招募 · 圖鑑預覽" : "圖鑑預覽";
        card.favorite = Save::getInstance()->chessFavorites().contains(roleId);
        card.toggleFavorite = [roleId] { return Save::getInstance()->toggleChessFavorite(roleId); };
        data.cards.push_back(std::move(card));
    }
    co_await runSelection(ui, "棋子一覽", data);
}

UiTask<void> ChessGuiSessionAdapter::viewNeigong(UiFlow& ui)
{
    SessionMenuData data;
    data.browseOnly = true;
    for (const auto& neigong : session_.content().neigong())
    {
        data.cards.push_back(neigongCard(session_, neigong));
    }
    co_await runSelection(ui, "內功一覽", data);
}

UiTask<void> ChessGuiSessionAdapter::viewEffects(UiFlow& ui)
{
    auto entries = chessEffectCatalog(session_.content());
    SessionMenuData data;
    data.browseOnly = true;
    for (const auto& entry : entries)
    {
        data.cards.push_back({
            .title = entry.sourceName,
            .subtitle = std::format("效果 {} / {}", entry.ruleOrdinal, entry.sourceRuleCount),
            .badge = chessEffectCatalogSourceLabel(entry.source),
            .image = effectCatalogImage(session_.content(), entry),
            .accent = effectCatalogSourceColor(entry.source),
            .category = chessEffectCatalogSourceLabel(entry.source),
            .summary = joinEffectDescriptionRows(entry.effects, " · "),
            .effectRows = panelTextRowsForEffectDescription(entry.effects),
            .expandEffectRows = true,
        });
        if (!entry.sourceContext.empty())
            data.cards.back().effectRows.insert(data.cards.back().effectRows.begin(),
                {.text = entry.sourceContext, .spacingAfter = 8});
    }
    co_await runSelection(ui, "效果全覽", data);
}

UiTask<void> ChessGuiSessionAdapter::showGameGuide(UiFlow& ui)
{
    const auto sections = buildChessGameGuideSections(session_.content(), session_.state().talent);
    std::vector<ChessSelectionItem> items;
    for (const auto& section : sections)
    {
        ChessSelectionItem item{.title = section.title,
            .subtitle = std::format("本局規則 · {} · {}", chessDifficultyDisplayName(session_.content().difficulty()),
                chessTalentName(session_.state().talent))};
        ChessOverviewColumn column{.width = 1200};
        for (const auto& line : section.lines)
            column.rows.push_back({.text = line.text, .color = line.tone == ChessGameGuideLineTone::Highlight ? ChessUiStyle::gold
                : line.tone == ChessGameGuideLineTone::Information ? ChessUiStyle::context : ChessUiStyle::ink,
                .terms = chessEffectTerms(line.text)});
        item.overview.push_back(std::move(column));
        items.push_back(std::move(item));
    }
    ChessSelectionScreen screen("遊戲說明", std::move(items));
    screen.setTabbedMode();
    co_await ui.run(screen);
}

UiTask<void> ChessGuiSessionAdapter::showSystemSettings(UiFlow& ui)
{
    const auto original = SystemSettings::getInstance()->snapshot();
    ChessSystemSettingsMenu menu(original);
    bool saved{};
    UiScopeExit restore(
        [&]
        {
            if (!saved)
                SystemSettings::getInstance()->update(original, false);
        });
    if (auto edited = co_await ui.run(menu))
    {
        SystemSettings::getInstance()->update(*edited);
        saved = true;
    }
}

UiTask<void> ChessGuiSessionAdapter::chooseChallenge(UiFlow& ui, const ChessLegalActionDescriptor& descriptor)
{
    ChessSelectionPosition position;
    for (;;)
    {

        SessionMenuData data;
        data.position = &position;
        data.actionLabel = "挑戰";
        data.overviewMode = true;
        data.headerNote = "不推進主線 · 僅首勝領獎與累計勝場 · 獎勵依條件提供";
        for (const auto& name : descriptor.candidateStableIds)
        {
            const auto found = std::ranges::find(
                session_.content().balance().challenges,
                name,
                &BalanceConfig::ChallengeDef::name);
            assert(found != session_.content().balance().challenges.end());
            const bool complete = session_.state().completedChallengeNames.contains(name);
            ChessSelectionItem card{
                .title = found->name,
                .subtitle = found->description,
                .badge = complete ? "已完成" : "未完成",
                .image = chessSelectionIcon(ChessUiStyle::Icon::Mountain),
                .accent = complete ? ChessUiStyle::positive : ChessUiStyle::gold,
                .key = name,
            };
            const auto metadata = chessChallengeMetadata(session_.content(), *found);
            auto analysis = std::make_shared<std::optional<ChessPreparedBattleAnalysis>>();
            const auto enemyAnalysis = [this, challenge = &*found, analysis]() -> const ChessPreparedBattleAnalysis& {
                if (!*analysis) *analysis = analyzeChessChallengeEnemies(session_.content(), *challenge);
                return **analysis;
            };
            ChessOverviewColumn enemies{.width = 540};
            enemies.rows.push_back({.text = std::format("{} 人", metadata.enemies.size()),
                .color = ChessUiStyle::context, .heading = true,
                .synergies = [this, enemyAnalysis] {
                    std::vector<ChessCharacterEntry> entries;
                    for (const auto& synergy : enemyAnalysis().enemySynergies)
                    {
                        const auto combo = std::ranges::find(session_.content().combos(), synergy.comboId, &ComboDef::id);
                        assert(combo != session_.content().combos().end());
                        entries.push_back({.id = combo->id, .title = combo->name, .value = chessComboCountWithoutStatus(synergy),
                            .imageGroup = "chess-synergies", .imageId = combo->iconId, .active = synergy.active,
                            .tooltip = combo->name});
                    }
                    return entries;
                }});
            for (int i = 0; i < static_cast<int>(metadata.enemies.size()); ++i)
            {
                const auto& enemy = metadata.enemies[i];
                std::string equipment;
                if (enemy.weapon) equipment += " · " + enemy.weapon->name;
                if (enemy.armor) equipment += " · " + enemy.armor->name;
                enemies.rows.push_back({.text = chessStars(enemy.star) + equipment,
                    .inspect = [this, enemyAnalysis, i] {
                        const auto& battle = enemyAnalysis();
                        return buildChessBattleCharacterPresentation(session_.content(), battle.units[i], battle.enemySynergies);
                    },
                    .prefix = std::pair{enemy.name + " ", chessPieceTierColor(session_.content().role(enemy.roleId)->Cost)}});
            }
            ChessOverviewColumn rewards{.width = 380};
            rewards.rows.push_back({complete ? "首勝獎勵 · 已領取"
                : metadata.rewards.size() > 1 ? "首勝獎勵 · 擇一" : "首勝獎勵",
                complete ? ChessUiStyle::muted : ChessUiStyle::gold, true});
            for (int i = 0; i < static_cast<int>(metadata.rewards.size()); ++i)
                rewards.rows.push_back({std::format("{}. {}", i + 1, metadata.rewards[i]),
                    complete ? ChessUiStyle::muted : ChessUiStyle::ink});
            card.overview = {std::move(enemies), std::move(rewards)};
            card.comboSource = [this, enemyAnalysis]
            {
                const auto& battle = enemyAnalysis();
                return ChessComboBrowseData{
                    .content = &session_.content(),
                    .combos = battle.enemySynergies,
                    .units = battle.units,
                    .team = 1,
                    .title = "敵方羈絆",
                };
            };
            if (!found->enemies.empty())
                card.image = {"head", session_.content().role(found->enemies.front().roleId)->HeadID};
            data.cards.push_back(std::move(card));
        }
        const int choice = co_await runSelection(ui, "遠征挑戰", data);
        if (choice < 0)
        {
            co_return;
        }

        ChessAction action;
        action.type = ChessActionType::StartChallenge;
        action.challengeName = descriptor.candidateStableIds[choice];
        const auto result = submitGuiAction(ui, action);
        if (!result.accepted)
        {
            co_await showChessMessage(ui, result.error == ChessRuleErrorCode::DeploymentRequired ? "請先選擇出戰棋子" : result.description);
            continue;
        }
        co_await drainPreparedBattle(ui);
    }
}

UiTask<void> ChessGuiSessionAdapter::chooseReward(UiFlow& ui, const ChessLegalActionDescriptor& descriptor)
{
    (void)descriptor;
    for (;;)
    {
        assert(!session_.state().pendingRewards.empty());
        const auto pending = session_.state().pendingRewards.front();
        std::vector<ChessRewardOption> availableOptions;
        std::ranges::copy_if(
            pending.options,
            std::back_inserter(availableOptions),
            [&](const ChessRewardOption& option) {
                return option.goldCost <= session_.state().money;
            });
        SessionMenuData data;
        data.actionLabel = "領取";
        data.headerNote = std::format("持有 {} 金", session_.state().money);
        const bool backboneOpening = pending.kind == ChessRewardKind::BackboneConversion;
        if (backboneOpening)
        {
            data.actionLabel = "確認";
            data.headerNote = "本局永久生效 · 確認後開啟商店 · 棋子可經商店或符合條件的獎勵取得";
        }
        if (std::ranges::any_of(availableOptions, [](const auto& option) { return option.goldCost > 0; }))
            data.headerNote += " · 免費候選不扣款，額外候選需付費";
        const bool showLineup = !session_.state().roster.empty();
        std::optional<ChessSelectionLineupPanel> lineup;
        std::vector<ChessPreparationCombo> combos;
        if (showLineup)
        {
            const int defaultTab = (pending.kind == ChessRewardKind::Equipment || pending.kind == ChessRewardKind::InternalSkill)
                ? 2
                : (pending.kind == ChessRewardKind::Synergy ? 1 : 0);
            lineup = buildRewardLineupContext(session_, defaultTab);
            combos = chessPreparationCombos(session_.state(), session_.content());
        }
        for (const auto& option : availableOptions)
        {
            ChessRewardItemImpact impact;
            if (option.kind == ChessRewardKind::Equipment)
            {
                const auto* definition = equipmentDefinition(session_.content(), option.value);
                assert(definition);
                data.cards.push_back(equipmentCard(session_, *definition));
                if (showLineup) impact = evaluateChessEquipmentRewardImpact(session_.state(), session_.content(), *definition);
            }
            else if (option.kind == ChessRewardKind::InternalSkill)
            {
                const auto found = std::ranges::find(session_.content().neigong(), option.value, &NeigongDef::magicId);
                assert(found != session_.content().neigong().end());
                data.cards.push_back(neigongCard(session_, *found));
            }
            else if (option.kind == ChessRewardKind::Piece)
            {
                data.cards.push_back(roleCard(session_, option.value, 1, -1, ChessCharacterContext::RunPool));
                if (showLineup) impact = evaluateChessPieceRewardImpact(session_.state(), session_.content(), combos, option.value);
            }
            else if (backboneOpening)
            {
                if (option.value < 0)
                    data.cards.push_back({.title = "維持原棋池", .image = chessSelectionIcon(ChessUiStyle::Icon::Character),
                        .key = option.id});
                else
                    data.cards.push_back(roleCard(session_, option.value, 1, -1, ChessCharacterContext::BackboneOpening));
                if (lineup) lineup->context.itemImpacts.push_back(std::move(impact));
                continue;
            }
            else if (option.kind == ChessRewardKind::Synergy)
            {
                const auto combo = std::ranges::find(session_.content().combos(), option.value, &ComboDef::id);
                assert(combo != session_.content().combos().end());
                data.cards.push_back(comboCard(session_, *combo));
                if (showLineup) impact = evaluateChessSynergyRewardImpact(session_.state(), session_.content(), combos, option.value);
            }
            else if (option.kind == ChessRewardKind::StarUpgrade)
            {
                const auto& piece = session_.state().roster.at(option.value);
                data.cards.push_back(roleCard(session_, piece.roleId, option.value2, piece.instanceId));
                if (showLineup) impact = evaluateChessStarUpgradeRewardImpact(session_.state(), session_.content(), combos, option.value, option.value2);
            }
            else
            {
                const auto challenge = std::ranges::find(
                    session_.content().balance().challenges,
                    pending.challengeName,
                    &BalanceConfig::ChallengeDef::name);
                assert(challenge != session_.content().balance().challenges.end());
                const auto reward = std::ranges::find_if(challenge->rewards, [&](const auto& candidate) {
                    return chessChallengeRewardDescription(session_.content(), candidate) == option.id;
                });
                assert(reward != challenge->rewards.end());
                ChessSelectionItem card{.image = chessSelectionIcon(ChessUiStyle::Icon::Spark), .summary = option.id};
                using Type = BalanceConfig::ChallengeRewardType;
                switch (reward->type)
                {
                case Type::Gold:
                    card.title = std::format("+{} 金幣", reward->value);
                    card.image = chessSelectionIcon(ChessUiStyle::Icon::Coin);
                    break;
                case Type::GetPiece:
                    card.title = "招募棋子";
                    card.badge = std::format("最高{}費", reward->value);
                    card.image = chessSelectionIcon(ChessUiStyle::Icon::Character);
                    break;
                case Type::GetNeigong:
                    card.title = "獲得內功";
                    card.badge = std::format("最高{}階", reward->value);
                    card.image = chessSelectionIcon(ChessUiStyle::Icon::Cultivation);
                    break;
                case Type::StarUp1to2:
                case Type::StarUp2to3:
                    card.title = reward->type == Type::StarUp1to2 ? "★ → ★★" : "★★ → ★★★";
                    card.badge = std::format("最高{}費", reward->value);
                    card.image = chessSelectionIcon(ChessUiStyle::Icon::Up);
                    break;
                case Type::GetEquipment:
                    card.title = "獲得裝備";
                    card.badge = std::format("最高{}階", reward->value);
                    card.image = chessSelectionIcon(ChessUiStyle::Icon::Bag);
                    break;
                case Type::GetSpecificEquipment:
                    card.title = chessItemDisplayName(session_.content(), reward->value);
                    card.image = {"item", reward->value};
                    if (showLineup)
                    {
                        if (const auto* definition = equipmentDefinition(session_.content(), reward->value))
                            impact = evaluateChessEquipmentRewardImpact(session_.state(), session_.content(), *definition);
                    }
                    break;
                }
                data.cards.push_back(std::move(card));
            }
            auto& card = data.cards.back();
            if (!card.subtitle.empty()) card.subtitle += " · ";
            card.subtitle += option.goldCost > 0 ? std::format("額外候選 {} 金", option.goldCost) : "免費";
            card.actionLabel = option.goldCost > 0
                ? std::format("支付 {} 金", option.goldCost)
                : "免費領取";
            if (card.character && !impact.inspectorNote.empty())
            {
                if (card.character->statsNote.empty())
                    card.character->statsNote = impact.inspectorNote;
                else
                    card.character->statsNote += "\n" + impact.inspectorNote;
            }
            if (lineup) lineup->context.itemImpacts.push_back(std::move(impact));
        }
        if (lineup) data.lineup = std::move(lineup);
        data.shortChoice = pending.kind == ChessRewardKind::ChallengeReward
            && availableOptions.size() <= 3;
        std::string title = "選擇獎勵";
        if (pending.kind == ChessRewardKind::Equipment) title = "選擇裝備獎勵";
        else if (pending.kind == ChessRewardKind::InternalSkill) title = "內功對所有成員自動生效";
        else if (pending.kind == ChessRewardKind::Piece) title = "選擇棋子";
        else if (pending.kind == ChessRewardKind::Synergy) title = "合縱：選擇永久加點羈絆";
        else if (backboneOpening) title = "中堅開局轉換";
        else if (pending.kind == ChessRewardKind::StarUpgrade)
            title = chessStarUpgradeRewardTitle(session_.state(), pending);
        const int choice = co_await runSelection(ui, title, data, { }, false);
        if (choice < 0)
        {
            continue;
        }
        const auto selected = availableOptions[choice];
        ChessAction action;
        action.type = ChessActionType::ChooseReward;
        action.rewardId = selected.id;
        const auto result = submitGuiAction(ui, action);
        if (!result.accepted)
        {
            co_await showChessMessage(ui, result.description);
            continue;
        }
        if (pending.kind == ChessRewardKind::Equipment)
        {
            const auto* item = session_.content().item(selected.value);
            co_await showChessMessage(ui, std::format("獲得裝備：{}", item ? item->name : "???"));
        }
        else if (pending.kind == ChessRewardKind::InternalSkill)
        {
            const auto found = std::ranges::find(session_.content().neigong(), selected.value, &NeigongDef::magicId);
            assert(found != session_.content().neigong().end());
            co_await showChessMessage(ui, std::format("獲得內功：{}", found->name));
        }
        else if (pending.kind == ChessRewardKind::Piece)
        {
            const auto* role = session_.content().role(selected.value);
            assert(role);
            const bool merged = std::ranges::contains(result.events, ChessSemanticEventType::ChessMerged, &ChessSemanticEvent::type);
            const bool evolved = std::ranges::contains(result.events, ChessSemanticEventType::LateBloomerEvolved, &ChessSemanticEvent::type);
            co_await showChessMessage(ui, evolved ? std::format("{}突破四星！", role->Name) : merged ? std::format("{}升星！", role->Name) :
                                                                                                       std::format("獲得棋子：{}", role->Name));
            if (merged)
            {
                playChessUpgradeSound();
            }
        }
        else if (pending.kind == ChessRewardKind::StarUpgrade)
        {
            const auto merged = std::ranges::find(result.events, ChessSemanticEventType::ChessMerged, &ChessSemanticEvent::type);
            assert(merged != result.events.end());
            const auto* role = session_.content().role(merged->secondaryId);
            assert(role);
            const bool evolved = std::ranges::contains(result.events, ChessSemanticEventType::LateBloomerEvolved, &ChessSemanticEvent::type);
            int finalStar = selected.value2;
            for (const auto& event : result.events)
            {
                if (event.type == ChessSemanticEventType::ChessMerged)
                    finalStar = std::max(finalStar, event.value);
            }
            co_await showChessMessage(ui, evolved ? std::format("{}突破四星！", role->Name) : std::format("{}升星至{}★！", role->Name, finalStar));
        }
        else if (pending.kind == ChessRewardKind::ChallengeReward)
        {
            using RT = BalanceConfig::ChallengeRewardType;
            const auto type = static_cast<RT>(selected.value);
            if (type == RT::Gold)
            {
                co_await showChessMessage(ui, std::format("獲得{}金幣！", selected.value2));
            }
            else if (type == RT::GetSpecificEquipment)
            {
                const auto* item = session_.content().item(selected.value2);
                co_await showChessMessage(ui, std::format("獲得裝備：{}", item ? item->name : "???"));
            }
        }
        co_return;
    }
}

UiTask<void> ChessGuiSessionAdapter::chooseMap(UiFlow& ui, const ChessLegalActionDescriptor& descriptor)
{
    SessionMenuData data;
    data.actionLabel = "前往戰場";
    for (const int mapId : descriptor.candidateIds)
    {
        const auto* map = ChessBattleMapCatalog::find(mapId);
        data.cards.push_back({.title = chessBattleMapDisplayName(session_.content(), mapId),
            .image = chessSelectionIcon(ChessUiStyle::Icon::Mountain),
            .facts = map ? std::vector<std::pair<std::string, std::string>>{{"我方上限", std::to_string(map->teammatePositions.size())},
                {"敵方上限", std::to_string(map->enemyCapacity)}} : std::vector<std::pair<std::string, std::string>>{}});
    }
    const int choice = co_await runSelection(ui, "選擇戰場", data, makeBattleMapPreviewPanel(session_, descriptor.candidateIds), false);
    if (choice >= 0)
    {
        ChessAction action;
        action.type = ChessActionType::ChooseMap;
        action.mapId = descriptor.candidateIds[choice];
        const auto result = submitGuiAction(ui, action);
        if (!result.accepted)
        {
            co_await showChessMessage(ui, result.description);
        }
    }
}

UiTask<void> ChessGuiSessionAdapter::drainPreparedBattle(UiFlow& ui)
{
    std::optional<BattleAssetPrefetch> prefetch;
    while (session_.state().phase == ChessSessionPhase::BattlePreparation)
    {
        if (!prefetch) prefetch.emplace(session_);
        const auto legal = session_.legalActions();
        if (const auto map = std::ranges::find(legal, ChessActionType::ChooseMap, &ChessLegalActionDescriptor::type); map != legal.end())
        {
            co_await chooseMap(ui, *map);
            continue;
        }
        const int battleMusicId = co_await showChessBattleOverview(ui, session_, false, &*prefetch);
        prefetch.reset();
        assert(session_.state().preparedBattle);
        const auto prepared = *session_.state().preparedBattle;
        const bool repeatedChallenge = prepared.kind == PreparedChessBattleKind::Challenge
            && session_.state().completedChallengeNames.contains(prepared.stableBattleId);
        const int oldLevel = session_.state().level;
        const int battleFight = session_.state().fight;
        ChessActionResult actionResult{ };
        {
            BattleSceneHades battle(session_);
            co_await battle.run(ui, battleMusicId);
            assert(chessGuiBattleReadyForPostBattle(battle.completedSceneRun(), battle.completedActionResult()));
            assert(!session_.transitionPending());
            auto talents = teamTalents_;
            if (prepared.kind != PreparedChessBattleKind::Standalone)
            {
                talents[0] = session_.state().talent;
            }
            const auto context = prepared.layout == PreparedChessBattleLayout::PvpArena ?
                std::string("演武") :
                prepared.kind == PreparedChessBattleKind::Challenge ?
                std::format("挑戰 · {}", prepared.stableBattleId) :
                prepared.kind == PreparedChessBattleKind::Standalone ? std::string("獨立戰鬥") :
                                                                       std::format("第 {} 關", battleFight + 1);
            BattleStatsView stats(
                battle.makePostBattleSummary(), battle.getBattleReport(), session_.content(), prepared, talents,
                std::format("{} · {} · {}", context, chessDifficultyDisplayName(session_.content().difficulty()),
                    chessBattleMapDisplayName(session_.content(), prepared.chosenMapId)));
            co_await ui.run(stats);
            actionResult = *battle.completedActionResult();
        }
        autoSavePostBattleGuiState(ui, session_, ChessSessionPhase::BattlePreparation);
        if (prepared.kind == PreparedChessBattleKind::Standalone)
        {
            continue;
        }
        if (session_.state().lastBattleOutcome != Battle::BattleOutcome::PlayerVictory)
        {
            if (session_.state().lastBattleOutcome == Battle::BattleOutcome::Timeout)
            {
                co_await showBattleCompletionMessage(ui, session_, actionResult, std::format("{}。請調整陣容後再試", chessBattleOutcomeDescription(session_.state().lastBattleOutcome)));
            }
            else
            {
                co_await showBattleCompletionMessage(ui, session_, actionResult, prepared.kind == PreparedChessBattleKind::Challenge ? "挑戰失敗！請調整陣容後再試" : "戰鬥失敗！請調整陣容後再試");
            }
            continue;
        }
        if (prepared.kind == PreparedChessBattleKind::Challenge)
        {
            if (repeatedChallenge)
            {
                co_await showBattleCompletionMessage(ui, session_, actionResult, "挑戰勝利！(已領取過獎勵)");
            }
            else
            {
                co_await drainRewards(ui);
                if (!lateBloomerBattleFeedback(session_, actionResult).empty())
                {
                    co_await showBattleCompletionMessage(ui, session_, actionResult, "挑戰勝利！");
                }
            }
            continue;
        }

        co_await drainRewards(ui, true);
        co_await showCampaignVictoryFeedback(ui, session_, actionResult, oldLevel);
        const auto& legendaryShop = session_.content().balance().legendaryShop;
        if (session_.content().balance().talent(session_.state().talent).legendaryShop && legendaryShop.unlockFight > 0 && session_.state().fight == legendaryShop.unlockFight)
        {
            Talk unlockTalk(std::format("少俠既已闖過第{}"
                                        "關，老夫便為你開啟神兵商店。此後可由「神兵」天賦說明或「"
                                        "裝備」前往「神兵商店」，花費${}購買傳說裝備。",
                                        legendaryShop.unlockFight, legendaryShop.price),
                            116);
            co_await ui.run(unlockTalk);
        }
        co_await drainRewards(ui);
        if (session_.state().campaignComplete)
        {
            Talk outro(
                "少俠果然不凡！珍瓏棋局已破。若有興趣，可嘗試「遠征挑戰」，那裡有更強的對手等著你。"
                "當然，你也可以嘗試其他羈絆組合，探索更多可能。",
                115);
            outro.setBackgroundPolicy(UiBackground::SceneOnly);
            co_await ui.run(outro);
        }
    }
    co_await drainRewards(ui);
}

UiTask<void> ChessGuiSessionAdapter::drainRewards(UiFlow& ui, bool stopBeforeForcedBan)
{
    while (session_.state().phase == ChessSessionPhase::RewardChoice)
    {
        if (stopBeforeForcedBan
            && session_.state().pendingRewards.front().kind == ChessRewardKind::ForcedBan)
        {
            co_return;
        }
        const auto legal = session_.legalActions();
        const auto ban = std::ranges::find(legal, ChessActionType::AddBan, &ChessLegalActionDescriptor::type);
        if (ban != legal.end())
        {
            const bool selected = co_await chooseForcedBans(ui);
            if (!selected)
            {
                ChessAction skip;
                skip.type = ChessActionType::SkipForcedBans;
                const auto result = submitGuiAction(ui, skip);
                assert(result.accepted);
            }
            continue;
        }
        const auto choose = std::ranges::find(legal, ChessActionType::ChooseReward, &ChessLegalActionDescriptor::type);
        if (choose != legal.end())
        {
            co_await chooseReward(ui, *choose);
        }
        else
        {
            break;
        }
    }
}

UiTask<bool> ChessGuiSessionAdapter::openPreparationCommand(UiFlow& ui, ChessContextMenuAction command)
{
    switch (command)
    {
    case ChessContextMenuAction::EnterBattle:
        if (legalAction(session_, ChessActionType::PrepareBattle))
        {
            const auto result = submitGuiAction(ui, { ChessActionType::PrepareBattle });
            assert(result.accepted);
            co_await drainPreparedBattle(ui);
        }
        else
        {
            co_await showChessMessage(ui, ChessGameSession::errorDescription(session_.validateAction({ ChessActionType::PrepareBattle })));
        }
        break;
    case ChessContextMenuAction::ManageBans:
        co_await showBanManagement(ui);
        break;
    case ChessContextMenuAction::RerollBattleSeed:
        co_await showEnemyReroll(ui);
        break;
    case ChessContextMenuAction::BuyLegendaryEquipment:
    {
        ChessLegalActionDescriptor legendary{ChessActionType::BuyLegendaryEquipment};
        for (const auto& equipment : session_.content().equipment())
            if (equipment.tier == 4) legendary.candidateIds.push_back(equipment.itemId);
        co_await chooseLegendary(ui, legendary);
        break;
    }
    case ChessContextMenuAction::OpenEquipmentMenu:
        co_await showEquipmentMenu(ui);
        break;
    case ChessContextMenuAction::OpenOverviewMenu:
        co_await showOverviewMenu(ui);
        break;
    case ChessContextMenuAction::OpenOfflineBattle:
        co_await showOfflineBattle(ui);
        break;
    case ChessContextMenuAction::ViewCombos:
        co_await viewCombos(ui);
        break;
    case ChessContextMenuAction::ViewNeigong:
        co_await viewNeigong(ui);
        break;
    case ChessContextMenuAction::ShowExpeditionChallenge:
    {
        ChessLegalActionDescriptor descriptor{ChessActionType::StartChallenge};
        descriptor.candidateStableIds = chessChallengeBrowseNames(session_.content());
        if (!descriptor.candidateStableIds.empty())
        {
            co_await chooseChallenge(ui, descriptor);
        }
        break;
    }
    case ChessContextMenuAction::OpenSystemMenu:
        if (co_await runSystemMenu(ui))
        {
            co_return true;
        }
        break;
    case ChessContextMenuAction::LoadProgress:
        if (co_await runSaveSlotMenu(ui, UISave::Mode::Load) >= 0)
        {
            co_return true;
        }
        break;
    case ChessContextMenuAction::SaveProgress:
        co_await runSaveSlotMenu(ui, UISave::Mode::Save);
        break;
    default: std::unreachable();
    }
    co_return false;
}

UiTask<void> ChessGuiSessionAdapter::showContextMenu(UiFlow& ui)
{
    co_await drainRewards(ui);
    if (!preparation_)
    {
        preparation_ = std::make_unique<ChessPreparationScreen>(session_, *this);
    }
    auto& view = *preparation_;
    co_await ui.run(view);
}

} // namespace KysChess
