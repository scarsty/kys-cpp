#pragma once

#include "ChessCatalogQueries.h"
#include "ChessCombo.h"
#include "ChessEquipment.h"
#include "ChessGameContent.h"
#include "ChessManagementRules.h"
#include "ChessPreparationModel.h"
#include "ChessSessionTypes.h"

#include <algorithm>
#include <cassert>
#include <format>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace KysChess
{

struct ChessRewardLineupUnit
{
    int instanceId = -1;
    int roleId = -1;
    int headId = -1;
    std::string name;
    int cost{};
    int star = 1;
    bool deployed = false;
    bool hasWeapon = false;
    bool hasArmor = false;
    std::string weaponName;
    std::string armorName;
};

struct ChessRewardLineupSynergy
{
    int comboId = -1;
    int iconId = -1;
    std::string name;
    int count{};
    int targetCount{};
    bool active = false;
    bool antiCombo = false;
};

enum class ChessRewardUnitHighlight
{
    None,
    Merge,
    Exclusive,
    EmptySlot,
    Target,
};

enum class ChessRewardSynergyDelta
{
    None,
    Advances,
    Activates,
    Warning,
};

enum class ChessRewardBadgeTone
{
    Info,
    Gold,
    Positive,
    Exclusive,
    Negative,
};

struct ChessRewardItemImpact
{
    std::string cardBadge;
    ChessRewardBadgeTone cardBadgeTone = ChessRewardBadgeTone::Info;
    std::string inspectorNote;
    std::map<int, ChessRewardUnitHighlight> unitHighlights;
    std::map<int, std::string> unitFloatTags;
    int highlightEquipType = -1;
    std::map<int, ChessRewardSynergyDelta> synergyDeltas;
    std::map<int, std::string> synergyDeltaLabels;
};

struct ChessRewardLineupContext
{
    int deployedCount{};
    int deployedLimit{};
    std::vector<ChessRewardLineupUnit> deployed;
    std::vector<ChessRewardLineupUnit> bench;
    std::vector<ChessRewardLineupSynergy> synergies;
    int obtainedNeigongCount{};
    int unequippedEquipmentCount{};
    std::vector<ChessRewardItemImpact> itemImpacts;
    int defaultDrawerTab{};
};

inline void collectChessProjectedSynergyDeltas(
    const ChessSessionState& projected,
    const ChessGameContent& content,
    const std::vector<ChessPreparationCombo>& baselineCombos,
    ChessRewardItemImpact& impact,
    const char* verbPrefix)
{
    const auto afterProgresses = evaluateChessComboProgresses(projected, content);
    std::map<int, const ChessComboProgress*> afterById;
    for (std::size_t i = 0; i < content.combos().size(); ++i)
    {
        afterById[content.combos()[i].id] = &afterProgresses[i];
    }

    std::string activatedSummary;
    std::string advancedSummary;
    std::string degradedSummary;
    std::string reducedSummary;
    for (const auto& entry : baselineCombos)
    {
        const auto& combo = *entry.definition;
        if (combo.isAntiCombo || combo.isNpcOnly) continue;
        const auto found = afterById.find(combo.id);
        if (found == afterById.end()) continue;
        const auto& before = entry.progress;
        const auto& after = *found->second;

        if (after.activeThresholdIndex < before.activeThresholdIndex)
        {
            impact.synergyDeltas[combo.id] = ChessRewardSynergyDelta::Warning;
            impact.synergyDeltaLabels[combo.id] = std::format("{}→{}/{}", before.effectiveCount, after.effectiveCount, after.displayTargetCount);
            if (!degradedSummary.empty()) degradedSummary += "、";
            degradedSummary += std::format("「{} {}→{}」", combo.name, before.effectiveCount, after.effectiveCount);
        }
        else if (before.active && after.effectiveCount < before.effectiveCount)
        {
            impact.synergyDeltas[combo.id] = ChessRewardSynergyDelta::Warning;
            impact.synergyDeltaLabels[combo.id] = std::format("{}→{}/{}", before.effectiveCount, after.effectiveCount, after.displayTargetCount);
            if (!reducedSummary.empty()) reducedSummary += "、";
            reducedSummary += std::format("「{} {}→{}」", combo.name, before.effectiveCount, after.effectiveCount);
        }
        else if (after.activeThresholdIndex > before.activeThresholdIndex)
        {
            const int req = after.activeThresholdIndex < static_cast<int>(after.requiredCounts.size())
                ? after.requiredCounts[after.activeThresholdIndex]
                : after.displayTargetCount;
            impact.synergyDeltas[combo.id] = ChessRewardSynergyDelta::Activates;
            impact.synergyDeltaLabels[combo.id] = std::format("{}→{}/{} ✓", before.effectiveCount, after.effectiveCount, req);
            if (impact.cardBadge.empty())
            {
                impact.cardBadge = std::format("{} {}→{}", combo.name, before.effectiveCount, after.effectiveCount);
                impact.cardBadgeTone = ChessRewardBadgeTone::Positive;
            }
            if (!activatedSummary.empty()) activatedSummary += "、";
            activatedSummary += std::format("「{} {}/{}」", combo.name, after.effectiveCount, req);
        }
        else if (after.effectiveCount > before.effectiveCount && after.effectiveCount > 0)
        {
            impact.synergyDeltas[combo.id] = ChessRewardSynergyDelta::Advances;
            impact.synergyDeltaLabels[combo.id] = std::format("{}→{}/{}", before.effectiveCount, after.effectiveCount, after.displayTargetCount);
            if (impact.cardBadge.empty())
            {
                impact.cardBadge = std::format("{} {}→{}", combo.name, before.effectiveCount, after.effectiveCount);
                impact.cardBadgeTone = ChessRewardBadgeTone::Info;
            }
            if (!advancedSummary.empty()) advancedSummary += "、";
            advancedSummary += std::format("「{} {}→{}」", combo.name, before.effectiveCount, after.effectiveCount);
        }
    }

    if (!degradedSummary.empty())
    {
        if (!impact.inspectorNote.empty()) impact.inspectorNote += "\n";
        impact.inspectorNote += std::format("注意：{}將使{}降階或失效", verbPrefix, degradedSummary);
    }
    if (!reducedSummary.empty())
    {
        if (!impact.inspectorNote.empty()) impact.inspectorNote += "\n";
        impact.inspectorNote += std::format("注意：{}將使{}點數減少", verbPrefix, reducedSummary);
    }
    if (!activatedSummary.empty())
    {
        if (!impact.inspectorNote.empty()) impact.inspectorNote += "\n";
        impact.inspectorNote += std::format("{}可啟動：{}", verbPrefix, activatedSummary);
    }
    else if (!advancedSummary.empty())
    {
        if (!impact.inspectorNote.empty()) impact.inspectorNote += "\n";
        impact.inspectorNote += std::format("{}可推進：{}", verbPrefix, advancedSummary);
    }
}

inline ChessRewardItemImpact evaluateChessPieceRewardImpact(
    const ChessSessionState& state,
    const ChessGameContent& content,
    const std::vector<ChessPreparationCombo>& combos,
    int roleId)
{
    ChessRewardItemImpact impact;
    const auto* role = content.role(roleId);
    assert(role);

    int oneStarOwned = 0;
    for (const auto& [instanceId, piece] : state.roster)
    {
        if (piece.roleId == roleId && piece.star == 1) ++oneStarOwned;
    }

    ChessSessionState projected = state;
    std::vector<ChessSemanticEvent> events;
    const int grantedId = ChessManagementRules::grantPiece(projected, content, roleId, events);
    const bool merged = std::ranges::contains(events, ChessSemanticEventType::ChessMerged, &ChessSemanticEvent::type);
    const bool evolved = std::ranges::contains(events, ChessSemanticEventType::LateBloomerEvolved, &ChessSemanticEvent::type);
    const int resultStar = projected.roster.contains(grantedId) ? projected.roster.at(grantedId).star : 1;

    if (evolved || merged)
    {
        const std::string tag = evolved ? "破4★" : std::format("合{}★", resultStar);
        impact.cardBadge = evolved ? "突破 4★" : std::format("可合 {}★", resultStar);
        impact.cardBadgeTone = ChessRewardBadgeTone::Gold;
        impact.inspectorNote = evolved
            ? "領取後合成並觸發突破，直達 4★"
            : std::format("陣容已有同角，領取後立即合成 {}★", resultStar);
        for (const auto& [instanceId, piece] : state.roster)
        {
            if (piece.roleId != roleId) continue;
            const auto after = projected.roster.find(instanceId);
            if (after == projected.roster.end() || after->second.star > piece.star)
            {
                impact.unitHighlights[instanceId] = ChessRewardUnitHighlight::Merge;
                impact.unitFloatTags[instanceId] = tag;
            }
        }
    }
    else if (oneStarOwned == 1)
    {
        impact.inspectorNote = "陣容已有 1 枚 1★（再 1 枚可合成 2★）";
    }

    if (projected.roster.contains(grantedId) && !projected.roster.at(grantedId).deployed)
    {
        // Check immediate claim effects (e.g., merge into a deployed unit) separately from optional deployment.
        collectChessProjectedSynergyDeltas(projected, content, combos, impact, "領取後");
        ChessSessionState deployedCopy = projected;
        deployedCopy.roster.at(grantedId).deployed = true;
        const int deployedCountAfter = static_cast<int>(std::ranges::count_if(
            deployedCopy.roster, [](const auto& entry) { return entry.second.deployed; }));
        // Evaluate maximumDeployment AFTER adding the candidate so DeploymentCapacityRule combos (e.g. 智將) are respected.
        if (deployedCountAfter <= ChessManagementRules::maximumDeployment(deployedCopy, content))
        {
            const auto postClaimCombos = chessPreparationCombos(projected, content);
            collectChessProjectedSynergyDeltas(deployedCopy, content, postClaimCombos, impact, "若上場");
        }
    }
    else
    {
        collectChessProjectedSynergyDeltas(projected, content, combos, impact, "領取後");
    }

    return impact;
}

inline ChessRewardItemImpact evaluateChessEquipmentRewardImpact(
    const ChessSessionState& state,
    const ChessGameContent& content,
    const EquipmentDef& equipment)
{
    ChessRewardItemImpact impact;
    impact.highlightEquipType = equipment.equipType;

    std::set<int> exclusiveRoles;
    for (const auto& synergy : content.equipmentSynergies())
    {
        if (synergy.equipmentId == equipment.itemId)
        {
            exclusiveRoles.insert(synergy.roleIds.begin(), synergy.roleIds.end());
        }
    }

    std::vector<std::string> exclusiveHolders;
    std::set<int> seenExclusiveRoles;
    int emptySlotCount = 0;
    for (const auto& [instanceId, piece] : state.roster)
    {
        const bool isExclusive = exclusiveRoles.contains(piece.roleId);
        const bool slotEmpty = equipment.equipType == 0
            ? piece.weaponInstanceId < 0
            : piece.armorInstanceId < 0;
        if (isExclusive)
        {
            impact.unitHighlights[instanceId] = ChessRewardUnitHighlight::Exclusive;
            impact.unitFloatTags[instanceId] = "專屬";
            if (seenExclusiveRoles.insert(piece.roleId).second)
            {
                if (const auto* role = content.role(piece.roleId))
                    exclusiveHolders.push_back(role->Name);
            }
        }
        else if (slotEmpty)
        {
            impact.unitHighlights[instanceId] = ChessRewardUnitHighlight::EmptySlot;
        }
        if (slotEmpty) ++emptySlotCount;
    }

    if (!exclusiveHolders.empty())
    {
        impact.cardBadge = std::format("{}專屬", exclusiveHolders.front());
        impact.cardBadgeTone = ChessRewardBadgeTone::Exclusive;
        std::string names;
        for (const auto& name : exclusiveHolders)
        {
            if (!names.empty()) names += "、";
            names += name;
        }
        impact.inspectorNote = std::format("陣容持有專屬角色：{}", names);
    }
    else if (emptySlotCount > 0)
    {
        impact.cardBadge = std::format("{}人空{}", emptySlotCount, chessEquipmentTypeName(equipment.equipType));
        impact.cardBadgeTone = ChessRewardBadgeTone::Info;
    }

    if (emptySlotCount > 0)
    {
        if (!impact.inspectorNote.empty()) impact.inspectorNote += "\n";
        impact.inspectorNote += std::format("目前有 {} 枚棋子的{}槽位為空", emptySlotCount, chessEquipmentTypeName(equipment.equipType));
    }
    else if (!state.roster.empty())
    {
        if (!impact.inspectorNote.empty()) impact.inspectorNote += "\n";
        impact.inspectorNote += std::format("目前全隊{}槽位皆已裝備，領取後將存入行囊", chessEquipmentTypeName(equipment.equipType));
    }

    return impact;
}

inline ChessRewardItemImpact evaluateChessSynergyRewardImpact(
    const ChessSessionState& state,
    const ChessGameContent& content,
    const std::vector<ChessPreparationCombo>& combos,
    int comboId)
{
    ChessRewardItemImpact impact;
    const auto found = std::ranges::find_if(combos, [comboId](const auto& entry) {
        return entry.definition->id == comboId;
    });
    if (found == combos.end()) return impact;

    ChessSessionState projected = state;
    projected.selectedTalentComboId = comboId;
    const auto& combo = *found->definition;
    const auto& before = found->progress;
    const auto after = evaluateChessComboProgress(projected, content, combo);

    if (after.activeThresholdIndex > before.activeThresholdIndex)
    {
        const int req = after.activeThresholdIndex < static_cast<int>(after.requiredCounts.size())
            ? after.requiredCounts[after.activeThresholdIndex]
            : after.displayTargetCount;
        impact.synergyDeltas[combo.id] = ChessRewardSynergyDelta::Activates;
        impact.synergyDeltaLabels[combo.id] = std::format("{}→{}/{} ✓", before.effectiveCount, after.effectiveCount, req);
        impact.cardBadge = std::format("啟動 {}/{}", after.effectiveCount, req);
        impact.cardBadgeTone = ChessRewardBadgeTone::Positive;
        impact.inspectorNote = std::format("加點後「{}」達 {}/{}，立即啟動新階段", combo.name, after.effectiveCount, req);
    }
    else if (after.effectiveCount > before.effectiveCount)
    {
        impact.synergyDeltas[combo.id] = ChessRewardSynergyDelta::Advances;
        impact.synergyDeltaLabels[combo.id] = std::format("{}→{}/{}", before.effectiveCount, after.effectiveCount, after.displayTargetCount);
        impact.inspectorNote = std::format("加點後「{}」為 {}/{}", combo.name, after.effectiveCount, after.displayTargetCount);
    }
    return impact;
}

inline ChessRewardItemImpact evaluateChessStarUpgradeRewardImpact(
    const ChessSessionState& state,
    const ChessGameContent& content,
    const std::vector<ChessPreparationCombo>& combos,
    int instanceId,
    int targetStar)
{
    ChessRewardItemImpact impact;
    const auto found = state.roster.find(instanceId);
    if (found == state.roster.end()) return impact;
    const int roleId = found->second.roleId;
    const bool deployed = found->second.deployed;

    ChessSessionState projected = state;
    std::vector<ChessSemanticEvent> events;
    ChessManagementRules::upgradePiece(projected, content, instanceId, targetStar, events);
    const bool evolved = std::ranges::contains(events, ChessSemanticEventType::LateBloomerEvolved, &ChessSemanticEvent::type);
    int resultStar = targetStar;
    for (const auto& [id, piece] : projected.roster)
    {
        if (piece.roleId != roleId) continue;
        const auto before = state.roster.find(id);
        if (before == state.roster.end() || piece.star > before->second.star)
            resultStar = std::max(resultStar, piece.star);
    }

    if (evolved)
    {
        impact.cardBadge = "突破 4★";
        impact.cardBadgeTone = ChessRewardBadgeTone::Gold;
        impact.inspectorNote = std::format("目前位於{}，升星後將突破至 4★", deployed ? "出戰陣容" : "替補席");
    }
    else if (resultStar > targetStar)
    {
        impact.cardBadge = std::format("連合 {}★", resultStar);
        impact.cardBadgeTone = ChessRewardBadgeTone::Gold;
        impact.inspectorNote = std::format("目前位於{}，升星後將連鎖合成 {}★", deployed ? "出戰陣容" : "替補席", resultStar);
    }
    else
    {
        impact.inspectorNote = std::format("目前位於{}，領取後升至 {}★", deployed ? "出戰陣容" : "替補席", targetStar);
    }

    const std::string tag = evolved ? "破4★"
        : resultStar > targetStar ? std::format("合{}★", resultStar)
                                  : std::format("升{}★", targetStar);
    const auto highlightKind = (evolved || resultStar > targetStar)
        ? ChessRewardUnitHighlight::Merge
        : ChessRewardUnitHighlight::Target;
    for (const auto& [id, piece] : state.roster)
    {
        if (piece.roleId != roleId) continue;
        const auto after = projected.roster.find(id);
        if (id == instanceId || after == projected.roster.end() || after->second.star > piece.star)
        {
            impact.unitHighlights[id] = highlightKind;
            impact.unitFloatTags[id] = tag;
        }
    }

    collectChessProjectedSynergyDeltas(projected, content, combos, impact, "升星後");
    return impact;
}

inline ChessRewardItemImpact evaluateChessForcedBanImpact(
    const ChessSessionState& state,
    const std::vector<ChessPreparationCombo>& combos,
    int roleId)
{
    ChessRewardItemImpact impact;
    bool owned = false;
    for (const auto& [instanceId, piece] : state.roster)
    {
        if (piece.roleId == roleId)
        {
            owned = true;
            impact.unitHighlights[instanceId] = ChessRewardUnitHighlight::Target;
            impact.unitFloatTags[instanceId] = "已持有";
        }
    }

    std::string sharedCombos;
    for (const auto& entry : combos)
    {
        const auto& combo = *entry.definition;
        if (combo.isAntiCombo || combo.isNpcOnly) continue;
        if (entry.progress.effectiveCount <= 0) continue;
        if (!std::ranges::contains(combo.memberRoleIds, roleId)) continue;
        impact.synergyDeltas[combo.id] = ChessRewardSynergyDelta::Warning;
        if (!sharedCombos.empty()) sharedCombos += "、";
        sharedCombos += combo.name;
    }

    if (owned)
    {
        impact.cardBadge = "陣容持有";
        impact.cardBadgeTone = ChessRewardBadgeTone::Negative;
        impact.inspectorNote = "陣容中已有此棋子，封禁後將無法再於商店刷出";
    }
    if (!sharedCombos.empty())
    {
        if (impact.cardBadge.empty())
        {
            impact.cardBadge = "共用羈絆";
            impact.cardBadgeTone = ChessRewardBadgeTone::Negative;
        }
        if (!impact.inspectorNote.empty()) impact.inspectorNote += "\n";
        impact.inspectorNote += std::format("與目前陣容共用羈絆：{}", sharedCombos);
    }
    return impact;
}

inline ChessRewardLineupContext buildChessRewardLineupContext(
    const ChessSessionState& state,
    const ChessGameContent& content)
{
    ChessRewardLineupContext context;
    context.deployedLimit = ChessManagementRules::maximumDeployment(state, content);
    context.obtainedNeigongCount = static_cast<int>(state.obtainedNeigongIds.size());
    for (const auto& [id, equipment] : state.equipmentInventory)
    {
        if (equipment.assignedChessInstanceId < 0) ++context.unequippedEquipmentCount;
    }

    const auto makeUnit = [&](const ChessSessionPiece& piece)
    {
        const auto* role = content.role(piece.roleId);
        assert(role);
        ChessRewardLineupUnit unit{
            .instanceId = piece.instanceId,
            .roleId = piece.roleId,
            .headId = role->HeadID,
            .name = role->Name,
            .cost = content.effectiveTier(piece.roleId, state.backboneConvertedRoleId),
            .star = piece.star,
            .deployed = piece.deployed,
            .hasWeapon = piece.weaponInstanceId >= 0,
            .hasArmor = piece.armorInstanceId >= 0,
        };
        const auto findEquipName = [&](int equipmentInstanceId) -> std::string
        {
            if (equipmentInstanceId < 0) return {};
            const auto found = state.equipmentInventory.find(equipmentInstanceId);
            if (found == state.equipmentInventory.end()) return {};
            return chessItemDisplayName(content, found->second.itemId);
        };
        unit.weaponName = findEquipName(piece.weaponInstanceId);
        unit.armorName = findEquipName(piece.armorInstanceId);
        return unit;
    };

    std::set<int> addedDeployed;
    for (const int instanceId : state.formationSlots)
    {
        if (instanceId < 0) continue;
        const auto found = state.roster.find(instanceId);
        if (found == state.roster.end() || !found->second.deployed) continue;
        if (addedDeployed.insert(instanceId).second)
            context.deployed.push_back(makeUnit(found->second));
    }
    for (const auto& [instanceId, piece] : state.roster)
    {
        if (piece.deployed)
        {
            if (addedDeployed.insert(instanceId).second)
                context.deployed.push_back(makeUnit(piece));
        }
        else
        {
            context.bench.push_back(makeUnit(piece));
        }
    }
    std::ranges::sort(context.bench, [](const auto& left, const auto& right)
    {
        if (left.star != right.star) return left.star > right.star;
        if (left.cost != right.cost) return left.cost > right.cost;
        return left.instanceId < right.instanceId;
    });
    context.deployedCount = static_cast<int>(context.deployed.size());

    for (const auto& entry : chessPreparationCombos(state, content))
    {
        if (entry.progress.effectiveCount <= 0 && !entry.progress.active) continue;
        context.synergies.push_back({
            .comboId = entry.definition->id,
            .iconId = entry.definition->iconId,
            .name = entry.definition->name,
            .count = entry.progress.effectiveCount,
            .targetCount = entry.progress.displayTargetCount,
            .active = entry.progress.active,
            .antiCombo = entry.definition->isAntiCombo,
        });
    }
    return context;
}

inline std::vector<const ChessRewardLineupSynergy*> selectChessRewardStripSynergies(
    const ChessRewardLineupContext& context,
    const ChessRewardItemImpact* impact,
    int maxCount = 3)
{
    std::vector<const ChessRewardLineupSynergy*> result;
    std::set<int> added;
    if (impact)
    {
        for (const auto& synergy : context.synergies)
        {
            if (static_cast<int>(result.size()) >= maxCount) break;
            const auto found = impact->synergyDeltas.find(synergy.comboId);
            if (found != impact->synergyDeltas.end() && found->second != ChessRewardSynergyDelta::None)
            {
                result.push_back(&synergy);
                added.insert(synergy.comboId);
            }
        }
    }
    for (const auto& synergy : context.synergies)
    {
        if (static_cast<int>(result.size()) >= maxCount) break;
        if (added.insert(synergy.comboId).second)
            result.push_back(&synergy);
    }
    return result;
}

} // namespace KysChess
