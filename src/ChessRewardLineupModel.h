#pragma once

#include "ChessCatalogQueries.h"
#include "ChessCombo.h"
#include "ChessGameContent.h"
#include "ChessManagementRules.h"
#include "ChessPreparationModel.h"
#include "ChessSessionTypes.h"

#include <algorithm>
#include <cassert>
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

struct ChessRewardLineupContext
{
    int deployedCount{};
    int deployedLimit{};
    std::vector<ChessRewardLineupUnit> deployed;
    std::vector<ChessRewardLineupUnit> bench;
    std::vector<ChessRewardLineupSynergy> synergies;
    int obtainedNeigongCount{};
    int unequippedEquipmentCount{};
    int defaultDrawerTab{};
};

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

} // namespace KysChess
