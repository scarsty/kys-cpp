#include "ChessObservationText.h"

#include "ChessActionText.h"
#include "ChessCliCommands.h"

#include <algorithm>
#include <cassert>
#include <format>

namespace KysChess
{
namespace
{

std::string phaseText(ChessSessionPhase phase)
{
    switch (phase)
    {
    case ChessSessionPhase::Management: return "整備";
    case ChessSessionPhase::BattlePreparation: return "戰前佈陣";
    case ChessSessionPhase::BattleResolution: return "戰鬥結算";
    case ChessSessionPhase::RewardChoice: return "選擇獎勵";
    case ChessSessionPhase::Complete: return "本局完成";
    }
    std::unreachable();
}

std::string roleName(const ChessGameContent& content, int roleId)
{
    const auto* role = content.role(roleId);
    return role ? role->Name : "未知角色";
}

std::string activeComboManagementRuleSourceText(
    const ChessGameplayObservation& observation,
    const ChessGameContent& content,
    ChessNonBattleRuleKind kind)
{
    std::string result;
    for (const auto& observed : observation.combos)
    {
        if (observed.activeThresholdIndex < 0)
        {
            continue;
        }
        const auto combo = std::ranges::find(content.combos(), observed.comboId, &ComboDef::id);
        assert(combo != content.combos().end());
        assert(observed.activeThresholdIndex < static_cast<int>(combo->thresholds.size()));
        const auto& rules = combo->thresholds[observed.activeThresholdIndex].managementRules;
        if (!std::ranges::any_of(rules, [&](const ChessNonBattleRule& rule) {
                return chessNonBattleRuleKind(rule) == kind;
            }))
        {
            continue;
        }
        if (!result.empty())
        {
            result += "、";
        }
        result += combo->name;
    }
    return result.empty() ? "羈絆效果" : result;
}

}

std::string ChessObservationText::formatLegalActions(
    const std::vector<ChessLegalActionDescriptor>& legalActions)
{
    std::string text = "可用操作：\n";
    for (const auto& action : legalActions)
    {
        const auto* command = chessCliActionCommand(action.type);
        assert(command);
        text += std::format(
            "  {} — {}",
            chessCliActionSyntax(*command),
            chessActionDescription(action.type));
        if (!action.candidateIds.empty())
        {
            text += "（可選：";
            for (int index = 0; index < static_cast<int>(action.candidateIds.size()); ++index)
            {
                if (index > 0)
                {
                    text += "、";
                }
                text += std::to_string(action.candidateIds[index]);
            }
            text += "）";
        }
        if (!action.candidateStableIds.empty())
        {
            text += "（可選：";
            for (int index = 0; index < static_cast<int>(action.candidateStableIds.size()); ++index)
            {
                if (index > 0)
                {
                    text += "、";
                }
                text += action.candidateStableIds[index];
            }
            text += "）";
        }
        text += '\n';
    }
    return text;
}

std::string ChessObservationText::format(
    const ChessGameplayObservation& observation,
    const ChessGameContent& content,
    const std::vector<ChessLegalActionDescriptor>& legalActions)
{
    std::string text = std::format(
        "難度：{}  階段：{}  第{}戰  等級{}  經驗{}/{}  金幣${}\n",
        ChessBalance::difficultyDisplayNameTraditional(observation.difficulty),
        phaseText(observation.phase),
        observation.fight + 1,
        observation.level + 1,
        observation.experience,
        observation.experienceForNextLevel,
        observation.money);
    if (observation.campaignComplete)
    {
        text += "主線已通關；仍可整備或挑戰遠征，完成後可用 finish 結束本局。\n";
    }
    if (observation.freeShopRefreshAvailable)
    {
        text += std::format(
            "{}：下一次刷新商店免費。\n",
            activeComboManagementRuleSourceText(
                observation,
                content,
                ChessNonBattleRuleKind::FreeShopRefresh));
    }
    if (!observation.combos.empty())
    {
        text += "羈絆：\n";
        for (const auto& observed : observation.combos)
        {
            const auto found = std::ranges::find(
                content.combos(),
                observed.comboId,
                &ComboDef::id);
            if (found != content.combos().end() && observed.activeThresholdIndex >= 0)
            {
                text += std::format(
                    "  {} {}/{}\n",
                    found->name,
                    observed.effectiveCount,
                    observed.requiredCounts.empty() ? found->thresholds[observed.activeThresholdIndex].count
                        : observed.requiredCounts[observed.activeThresholdIndex]);
            }
        }
    }
    if (!observation.obtainedNeigongIds.empty())
    {
        text += "內功：\n";
        for (const int magicId : observation.obtainedNeigongIds)
        {
            const auto found = std::ranges::find(content.neigong(), magicId, &NeigongDef::magicId);
            text += std::format(
                "  {} magic={}\n",
                found == content.neigong().end() ? "未知內功" : found->name,
                magicId);
        }
    }
    if (!observation.completedChallengeNames.empty())
    {
        text += "已完成遠征：";
        for (const auto& challengeName : observation.completedChallengeNames)
        {
            text += " " + challengeName;
        }
        text += "\n";
    }
    text += std::format("天賦：{}\n{}\n", observation.talentName, observation.talentDescription);
    if (observation.backboneConvertedRoleId >= 0)
    {
        const int id = observation.backboneConvertedRoleId;
        const auto* role = content.role(id);
        text += std::format("中堅轉換：{}（{} → {}費）\n", role->Name, role->Cost, content.effectiveTier(id, id));
    }
    if (observation.talent == ChessTalentId::LateBloomer)
    {
        text += std::format("尚餘{}場可累積勝場的主線與遠征\n", observation.remainingVictoryBattles);
        if (!observation.lateBloomerReminder.empty()) text += observation.lateBloomerReminder + "\n";
    }
    if (!observation.shopGuarantees.empty())
    {
        text += "下次刷新保證：";
        for (int roleId : observation.shopGuarantees) text += roleName(content, roleId) + " ";
        text += "\n";
    }
    if (!observation.shop.empty())
    {
        text += "商店：\n";
        for (int slot = 0; slot < static_cast<int>(observation.shop.size()); ++slot)
        {
            const auto& entry = observation.shop[slot];
            text += entry.roleId < 0
                ? std::format("  [{}] 已售出\n", slot)
                : std::format(
                    "  [{}] {} role={} 階級={} 價格=${}\n",
                    slot,
                    roleName(content, entry.roleId),
                    entry.roleId,
                    entry.tier,
                    content.balance().tierPrices[entry.tier - 1]);
        }
    }
    text += std::format("棋子（出戰{}/{}，等級{} + 羈絆{}，超出{}）：\n", observation.deployedCount,
        observation.maximumDeployment, observation.baseDeployment, observation.deploymentBonus, observation.deploymentOverflow);
    if (!observation.deploymentReadinessReason.empty()) text += observation.deploymentReadinessReason + "\n";
    for (const auto& piece : observation.roster)
    {
        text += std::format(
            "  #{} {} role={} {}費 ★{} {} 勝場={} 武器={} 防具={}\n",
            piece.instanceId,
            roleName(content, piece.roleId),
            piece.roleId,
            content.effectiveTier(piece.roleId, observation.backboneConvertedRoleId),
            piece.star,
            piece.deployed ? "出戰" : "備戰",
            piece.fightsWon,
            piece.weaponInstanceId,
            piece.armorInstanceId);
        if (piece.luckStacks > 0) text += std::format("    賭運 {} 層（{}%）\n", piece.luckStacks, content.balance().talent(observation.talent).luckChance(piece.luckStacks));
        if (piece.lateBloomerChosen)
            text += piece.star == 4 ? "    晚成：已突破四星\n"
                : std::format("    晚成培養：{}/{}勝；需三星\n", piece.fightsWon, observation.evolutionWins);
    }
    text += "陣形：";
    for (const int id : observation.formationSlots)
    {
        text += std::format(" {}", id);
    }
    text += "\n";
    if (!observation.equipmentInventory.empty())
    {
        text += "裝備：\n";
        for (const auto& equipment : observation.equipmentInventory)
        {
            const auto* item = content.item(equipment.itemId);
            text += std::format(
                "  裝備#{} {} item={} 指派={}\n",
                equipment.instanceId,
                item ? item->name : "未知裝備",
                equipment.itemId,
                equipment.assignedChessInstanceId);
        }
    }
    if (observation.pendingReward)
    {
        text += std::format("待選獎勵 {}：\n", observation.pendingReward->id);
        for (const auto& option : observation.pendingReward->options)
        {
            if (option.kind == ChessRewardKind::BackboneConversion)
            {
                if (option.value < 0) text += std::format("  {} 維持原棋池\n", option.id);
                else
                {
                    const auto* role = content.role(option.value);
                    text += std::format("  {} {}（{} → {}費）\n", option.id, role->Name, role->Cost, option.value2);
                }
                continue;
            }
            if (option.goldCost <= observation.money)
            {
                text += option.goldCost > 0
                    ? std::format("  {} +${}\n", option.id, option.goldCost)
                    : std::format("  {}\n", option.id);
            }
        }
    }
    text += formatLegalActions(legalActions);
    return text;
}

}
