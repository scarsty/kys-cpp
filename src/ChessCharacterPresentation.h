#ifndef KYS_SRC_CHESS_CHARACTER_PRESENTATION_H
#define KYS_SRC_CHESS_CHARACTER_PRESENTATION_H

#include "ChessBattleTerms.h"
#include "ChessGameSession.h"
#include "ChessMenuFormatting.h"
#include "ChessPreparedBattleAnalysis.h"
#include "ChessPresentationHelpers.h"
#include "ChessUiCommon.h"

#include <array>
#include <format>
#include <string_view>

namespace KysChess
{
enum class ChessCharacterContext
{
    Catalogue,
    Shop,
    Owned,
    RunPool,
    BackboneOpening,
};

struct ChessCharacterEntry
{
    int id = -1;
    std::string title;
    std::string value;
    std::string imageGroup;
    int imageId = -1;
    bool ultimate{ };
    bool active{ };
    int magicType{ };
    std::optional<Battle::BattleAttackForm> attackForm;
    std::optional<double> attackReachPixels;
    std::optional<double> attackSpeed;
    ChessAnnotatedText attackGeometry;
    std::vector<PanelTextSourceRow> attackSpeedDetails;
    std::string tooltip;
    std::vector<PanelTextSourceRow> details;
};

inline std::string chessComboCountWithoutStatus(const ChessComboMetadata& synergy)
{
    return synergy.progressCount.substr(0, synergy.progressCount.find(" ✓"));
}

struct ChessCharacterInspectorState
{
    bool expanded{ };
    int section{ };
    int page{ };
    int entry = -1;

    void showSection(int value, int selectedEntry = -1)
    {
        expanded = true;
        section = value;
        page = 0;
        entry = selectedEntry;
    }
};

struct ChessCharacterGrowth
{
    int fightsWon{ };
    int luckStacks{ };
    int luckChance{ };
    ChessCalculatedStats stats;
    bool showLuck{ };
};

struct ChessCharacterPresentation
{
    int roleId{ };
    int headId{ };
    int cost{ };
    int printedCost{ };
    int star{ };
    bool showCost = true;
    bool showTierNameColor{ };
    bool equipmentEditable{ };
    bool banned{ };
    std::string name;
    std::string context;
    std::string statsNote;
    std::optional<ChessCharacterGrowth> growthSummary;
    ChessCalculatedStats stats;
    std::array<bool, 5> activeMagicTypes{ };
    std::vector<ChessCharacterEntry> abilities;
    std::array<ChessCharacterEntry, 2> equipment;
    std::vector<ChessCharacterEntry> synergies;
};

inline std::string chessPieceCostLabel(int printedCost, int cost)
{
    return printedCost == cost ? std::format("{}費", cost)
        : std::format("{} → {}費", printedCost, cost);
}

inline std::array<std::pair<std::string, int>, 10> chessCharacterStats(const ChessCalculatedStats& stats)
{
    return { { { "生命", stats.maxHp }, { "攻擊", stats.attack }, { "防禦", stats.defence },
        { "輕功", stats.speed }, { "拳掌", stats.fist }, { "御劍", stats.sword },
        { "耍刀", stats.knife }, { "奇門", stats.unusual }, { "內力", stats.maxMp }, { "暗器", stats.hiddenWeapon } } };
}

inline ChessCharacterEntry chessCharacterSynergyEntry(const ComboDef& combo, const ChessComboMetadata& metadata)
{
    ChessCharacterEntry entry{ .id = combo.id, .title = combo.name, .value = chessComboCountWithoutStatus(metadata), .imageGroup = "chess-synergies", .imageId = combo.iconId, .active = metadata.active };
    if (!metadata.thresholds.empty())
    {
        const auto& threshold = metadata.thresholds[metadata.active ? metadata.activeThresholdIndex : 0];
        entry.details.push_back({ .text = std::format("{}點 · {} {}", threshold.requiredCount, threshold.name,
                                      metadata.active ? "已啟動" : "未啟動"),
            .spacingAfter = 8,
            .tone = metadata.active ? PanelTextTone::Effect : PanelTextTone::Inactive });
        auto effects = panelTextRowsForEffectDescription(threshold.effects);
        if (!metadata.active)
        {
            for (auto& row : effects)
            {
                row.tone = PanelTextTone::Inactive;
            }
        }
        entry.details.insert(entry.details.end(), effects.begin(), effects.end());
    }
    entry.tooltip = entry.title + " · " + entry.value;
    for (const auto& row : entry.details)
    {
        entry.tooltip += "\n" + row.text;
    }
    return entry;
}

inline std::vector<PanelTextSourceRow> chessAbilityAttackSpeedDetails(
    const ChessAbilityMetadata& ability, const ChessCalculatedStats& stats)
{
    const bool melee = Battle::battleSkillOperation(ability.form) == Battle::BattleOperationType::Melee;
    const double baseRate = melee ? 0.40 : 0.30;
    const double speedBonus = std::max(0, ability.attackSpeedEffectiveSpeed) * 0.004;
    const double profBonus = std::max(0, chessWeaponProficiency(stats, ability.magicType)) * 0.004;
    ChessAnnotatedText interval{.text = "間隔 "};
    appendChessDuration(interval, ability.attackIntervalFrames, true);
    std::vector<PanelTextSourceRow> rows{
        {.text = std::move(interval.text), .spacingAfter = 6, .terms = std::move(interval.terms)},
        {.text = std::format("基礎攻速 {:.2f}", baseRate), .spacingAfter = 5},
        {.text = std::format("輕功 +{:.2f}", speedBonus), .spacingAfter = 5, .tone = PanelTextTone::Effect},
    };
    if (ability.magicType >= 1 && ability.magicType <= 4)
        rows.back().text += std::format(" · {} +{:.2f}", chessMagicTypeLabel(ability.magicType), profBonus);
    if (ability.attackSpeedBonusPct != 0)
        rows.push_back({.text = std::format("加成 {:+}%", ability.attackSpeedBonusPct), .spacingAfter = 5,
            .tone = ability.attackSpeedBonusPct > 0 ? PanelTextTone::Effect : PanelTextTone::Inactive});
    if (ability.dashAttackSpeed)
        rows.push_back({.text = std::format("衝刺 {:.2f}攻擊/s", *ability.dashAttackSpeed), .tone = PanelTextTone::Context});
    return rows;
}

inline ChessCharacterPresentation buildChessCharacterContent(const ChessGameContent& content,
    int roleId, int star, const std::array<int, 2>& equipmentItemIds,
    std::span<const ChessAbilityMetadata> abilities, const ChessCalculatedStats& stats)
{
    const auto* role = content.role(roleId);
    assert(role);
    ChessCharacterPresentation result{
        .roleId = roleId,
        .headId = role->HeadID,
        .cost = role->Cost,
        .printedCost = role->Cost,
        .star = star,
        .name = role->Name,
        .stats = stats,
    };
    for (const auto& ability : abilities)
    {
        if (ability.magicType >= 0 && ability.magicType < static_cast<int>(result.activeMagicTypes.size()))
            result.activeMagicTypes[ability.magicType] = true;
        ChessCharacterEntry entry{ .id = ability.magicId, .title = ability.name,
            .value = std::to_string(ability.powerByStar.front().power), .ultimate = ability.ultimate,
            .magicType = ability.magicType,
            .attackForm = ability.form,
            .attackReachPixels = ability.attackReachPixels,
            .attackSpeed = ability.attackSpeed,
            .attackGeometry = ability.geometry,
            .attackSpeedDetails = chessAbilityAttackSpeedDetails(ability, stats),
            .tooltip = std::format("{} · {} · {:.2f}攻擊/s",
                chessAttackFormLabel(ability.form), chessMagicTypeLabel(ability.magicType), ability.attackSpeed),
            .details = panelTextRowsForEffectDescription(ability.effects, 0, 6) };
        result.abilities.push_back(std::move(entry));
    }
    for (int slot = 0; slot < 2; ++slot)
    {
        auto& entry = result.equipment[slot];
        entry.value = slot == 0 ? "武器" : "防具";
        entry.id = equipmentItemIds[slot];
        if (entry.id < 0)
        {
            entry.title = entry.value;
            entry.value.clear();
            continue;
        }
        const auto* item = content.item(entry.id);
        assert(item);
        entry.title = item->name;
        entry.imageGroup = "item";
        entry.imageId = item->id;
        const auto metadata = chessEquipmentMetadata(content, item->id);
        const auto effects = panelTextRowsForEquipment(metadata, roleId);
        entry.details.insert(entry.details.end(), effects.begin(), effects.end());
    }
    return result;
}

inline ChessCharacterPresentation buildChessCharacterPresentation(const ChessGameContent& content,
    const ChessSessionState& state, int roleId, int star = 1, int instanceId = -1,
    ChessCharacterContext context = ChessCharacterContext::Catalogue)
{
    const auto* role = content.role(roleId);
    assert(role);
    const auto* piece = rosterPiece(state, instanceId);
    assert(instanceId < 0 || (piece && piece->roleId == roleId));
    auto preview = piece ? *piece : ChessSessionPiece{ };
    preview.star = star;
    const int tier = context == ChessCharacterContext::BackboneOpening
        ? content.effectiveTier(roleId, roleId)
        : piece || context != ChessCharacterContext::Catalogue
            ? content.effectiveTier(roleId, state.backboneConvertedRoleId) : role->Cost;
    ChessAbilityLoadout loadout;
    if (piece)
    {
        for (int slot = 0; slot < 2; ++slot)
        {
            if (const auto* equipment = equipmentInstance(state, slot == 0 ? piece->weaponInstanceId : piece->armorInstanceId))
            {
                loadout.equipmentItemIds[slot] = equipment->itemId;
            }
        }
    }
    if (piece) loadout.neigongIds = &state.obtainedNeigongIds;
    std::vector<ChessCharacterEntry> synergies;
    const auto progressByCombo = evaluateChessComboProgresses(state, content);
    for (std::size_t i = 0; i < content.combos().size(); ++i)
    {
        const auto& combo = content.combos()[i];
        const auto& progress = progressByCombo[i];
        const bool contributes = piece && std::ranges::any_of(progress.contributions, [&](const auto& contribution)
            {
                return std::ranges::contains(contribution.unitIds, piece->instanceId);
            });
        if (contributes && progress.active)
            loadout.activeComboRules.push_back(combo.thresholds[progress.activeThresholdIndex].rules);
        if (combo.isNpcOnly || (!contributes && !std::ranges::contains(combo.memberRoleIds, roleId)))
            continue;
        const auto metadata = chessComboMetadata(content, combo, progress.physicalCount, progress.effectiveCount,
            progress.activeThresholdIndex, progress.nextThresholdIndex, progress.contributions,
            EffectDescriptionStyle::Compact, progress.requiredCounts);
        synergies.push_back(chessCharacterSynergyEntry(combo, metadata));
    }
    ChessCalculatedStats stats;
    std::optional<ChessCharacterGrowth> growthSummary;
    if (piece)
    {
        const auto breakdown = chessPieceStatBreakdown(content, state, preview);
        growthSummary = { piece->fightsWon, piece->luckStacks,
            content.balance().talent(state.talent).luckChance(piece->luckStacks), breakdown.fightWinGrowth,
            state.talent == ChessTalentId::Gambler };
        stats = breakdown.total;
    }
    else
    {
        stats = chessRoleStats(*role, content, star, 0, 0, {}, tier);
    }
    loadout.stats = stats;
    const auto abilities = chessAbilitiesForRoleStar(content, *role, star, EffectDescriptionStyle::Compact, loadout, tier);
    auto result = buildChessCharacterContent(content, roleId, star, loadout.equipmentItemIds, abilities, stats);
    result.cost = tier;
    result.synergies = std::move(synergies);
    result.equipmentEditable = piece && context == ChessCharacterContext::Owned;
    result.banned = state.bannedRoleIds.contains(roleId);
    result.context = piece                     ? (piece->star != star ? "升星預覽" : piece->deployed ? "出戰中" :
                                                                                                       "候補") :
        context == ChessCharacterContext::BackboneOpening ? "中堅轉換預覽" :
        context == ChessCharacterContext::Shop ? "商店預覽" :
                                                 "圖鑑預覽";
    result.growthSummary = std::move(growthSummary);

    return result;
}

// Battle units reuse management/compendium martial-art and equipment data, while stats and combos come from their lineup.
inline ChessCharacterPresentation buildChessBattleCharacterPresentation(const ChessGameContent& content,
    const ChessPreparedBattleUnitAnalysis& unit, std::span<const ChessComboMetadata> synergies)
{
    assert(unit.initializedCombatStats);
    auto result = buildChessCharacterContent(content, unit.roleId, unit.star,
        {unit.weaponItemId, unit.armorItemId}, unit.abilities, *unit.initializedCombatStats);
    result.cost = unit.tier;
    result.showCost = false;
    result.context = unit.team == 0 ? "我方陣容" : "敵方陣容";
    result.statsNote = "開戰屬性，含星級、裝備與陣容加成";
    for (const auto& synergy : synergies)
    {
        const auto combo = std::ranges::find(content.combos(), synergy.comboId, &ComboDef::id);
        assert(combo != content.combos().end());
        const bool contributes = std::ranges::any_of(synergy.contributions, [&](const auto& contribution)
            {
                return std::ranges::contains(contribution.unitIds, unit.unitId);
            });
        if (!contributes && !std::ranges::contains(combo->memberRoleIds, unit.roleId))
        {
            continue;
        }
        result.synergies.push_back(chessCharacterSynergyEntry(*combo, synergy));
    }
    return result;
}
}    // namespace KysChess

#endif // KYS_SRC_CHESS_CHARACTER_PRESENTATION_H
