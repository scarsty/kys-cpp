#include "ChessManagementRules.h"

#include "ChessRewardRules.h"
#include "ChessCombo.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <utility>

namespace KysChess
{
namespace
{

int deployedCount(const ChessSessionState& state)
{
    return static_cast<int>(std::ranges::count_if(state.roster, [](const auto& entry) {
        return entry.second.deployed;
    }));
}

int benchCount(const ChessSessionState& state)
{
    return static_cast<int>(state.roster.size()) - deployedCount(state);
}

std::set<int> deployedIds(const ChessSessionState& state)
{
    std::set<int> result;
    for (const auto& [id, piece] : state.roster)
    {
        if (piece.deployed)
        {
            result.insert(id);
        }
    }
    return result;
}

void setDeployment(ChessSessionState& state, const std::vector<int>& ids)
{
    const std::set<int> selected(ids.begin(), ids.end());
    std::vector<int> incoming;
    for (const int id : ids)
        if (!state.roster.at(id).deployed) incoming.push_back(id);
    auto next = incoming.begin();
    for (int& id : state.formationSlots)
        if (id >= 0 && !selected.contains(id))
            id = next == incoming.end() ? -1 : *next++;
    for (auto& [id, piece] : state.roster) piece.deployed = selected.contains(id);
    ChessManagementRules::maintainFormation(state);
}

const EquipmentDef* equipmentDefinition(const ChessGameContent& content, int itemId)
{
    const auto found = std::ranges::find(content.equipment(), itemId, &EquipmentDef::itemId);
    return found == content.equipment().end() ? nullptr : &*found;
}

int matchingCount(const ChessSessionState& state, int roleId, int star)
{
    return static_cast<int>(std::ranges::count_if(state.roster, [&](const auto& entry) {
        return entry.second.roleId == roleId && entry.second.star == star;
    }));
}

struct StarMilestone { int roleId{}; int oldStar{}; int newStar{}; };

void cancelShopGuarantees(ChessSessionState& state, auto shouldCancel, std::vector<ChessSemanticEvent>& events)
{
    std::erase_if(state.shopGuarantees, [&](int roleId) {
        if (!shouldCancel(roleId)) return false;
        events.push_back({ChessSemanticEventType::ShopGuaranteeCancelled, roleId});
        return true;
    });
}

void resolveStarMilestones(ChessSessionState& state, const ChessGameContent& content,
    const std::vector<StarMilestone>& milestones, std::vector<ChessSemanticEvent>& events)
{
    if (state.talent != ChessTalentId::Backbone) return;
    const auto& talent = content.balance().talent(state.talent);
    const auto hasThreeStar = [&](int roleId) {
        return std::ranges::any_of(state.roster, [&](const auto& entry) {
            return entry.second.roleId == roleId && entry.second.star == 3;
        });
    };
    cancelShopGuarantees(state, hasThreeStar, events);
    for (const auto& milestone : milestones)
    {
        if (content.effectiveTier(milestone.roleId, state.backboneConvertedRoleId) != talent.targetTier
            || state.bannedRoleIds.contains(milestone.roleId)
            || milestone.oldStar >= talent.guaranteeStar || milestone.newStar < talent.guaranteeStar
            || hasThreeStar(milestone.roleId)) continue;
        for (int i = 0; i < talent.guaranteeCount; ++i)
        {
            state.shopGuarantees.push_back(milestone.roleId);
            events.push_back({ChessSemanticEventType::ShopGuaranteeQueued, milestone.roleId});
        }
    }
}

void mergeAvailablePieces(
    ChessSessionState& state,
    const ChessGameContent& content,
    int roleId,
    std::vector<StarMilestone>& milestones,
    std::vector<ChessSemanticEvent>& events)
{
    for (int star = 1; star <= 2; ++star)
    {
        while (matchingCount(state, roleId, star) >= 3)
        {
            std::vector<int> consumed;
            bool deployed = false;
            std::vector<int> weapons;
            std::vector<int> armor;
            int fightsWon = 0;
            int luckStacks = 0;
            bool lateBloomerChosen = false;
            for (const auto& [id, piece] : state.roster)
            {
                if (piece.roleId == roleId && piece.star == star)
                {
                    consumed.push_back(id);
                    deployed = deployed || piece.deployed;
                    fightsWon = std::max(fightsWon, piece.fightsWon);
                    luckStacks += piece.luckStacks;
                    lateBloomerChosen = lateBloomerChosen || piece.lateBloomerChosen;
                    if (piece.weaponInstanceId >= 0) weapons.push_back(piece.weaponInstanceId);
                    if (piece.armorInstanceId >= 0) armor.push_back(piece.armorInstanceId);
                    if (consumed.size() == 3)
                    {
                        break;
                    }
                }
            }
            for (const int id : consumed)
            {
                state.roster.erase(id);
            }
            ChessSessionPiece upgraded;
            upgraded.instanceId = state.nextChessInstanceId++;
            upgraded.roleId = roleId;
            upgraded.star = star + 1;
            upgraded.deployed = deployed;
            upgraded.fightsWon = fightsWon;
            upgraded.lateBloomerChosen = lateBloomerChosen;
            upgraded.luckStacks = std::min(luckStacks, content.balance().talent(state.talent).luckStackCap);
            milestones.push_back({roleId, star, star + 1});
            if (luckStacks > 0) events.push_back({ChessSemanticEventType::LuckMerged, upgraded.instanceId, roleId, upgraded.luckStacks});
            const auto equipmentOrder = [&](int lhs, int rhs) {
                const auto* lhsDefinition = equipmentDefinition(
                    content,
                    state.equipmentInventory.at(lhs).itemId);
                const auto* rhsDefinition = equipmentDefinition(
                    content,
                    state.equipmentInventory.at(rhs).itemId);
                assert(lhsDefinition && rhsDefinition);
                if (lhsDefinition->tier != rhsDefinition->tier)
                {
                    return lhsDefinition->tier > rhsDefinition->tier;
                }
                return false;
            };
            std::stable_sort(weapons.begin(), weapons.end(), equipmentOrder);
            std::stable_sort(armor.begin(), armor.end(), equipmentOrder);
            upgraded.weaponInstanceId = weapons.empty() ? -1 : weapons.front();
            upgraded.armorInstanceId = armor.empty() ? -1 : armor.front();
            state.roster.emplace(upgraded.instanceId, upgraded);
            for (const int equipmentId : weapons)
            {
                state.equipmentInventory.at(equipmentId).assignedChessInstanceId =
                    equipmentId == upgraded.weaponInstanceId ? upgraded.instanceId : -1;
            }
            for (const int equipmentId : armor)
            {
                state.equipmentInventory.at(equipmentId).assignedChessInstanceId =
                    equipmentId == upgraded.armorInstanceId ? upgraded.instanceId : -1;
            }
            for (auto& event : events)
            {
                if (event.merge && std::ranges::contains(consumed, event.primaryId))
                {
                    event.merge->recursiveMergeFollowed = true;
                }
            }
            ChessSemanticEvent event{
                ChessSemanticEventType::ChessMerged,
                upgraded.instanceId,
                roleId,
                upgraded.star,
            };
            ChessMergeEventDetail detail;
            detail.consumedInstanceIds = std::move(consumed);
            detail.inheritedFightsWon = fightsWon;
            detail.deployed = deployed;
            if (upgraded.weaponInstanceId >= 0)
            {
                detail.transferredEquipmentInstanceIds.push_back(upgraded.weaponInstanceId);
            }
            if (upgraded.armorInstanceId >= 0)
            {
                detail.transferredEquipmentInstanceIds.push_back(upgraded.armorInstanceId);
            }
            event.merge = std::move(detail);
            events.push_back(std::move(event));
        }
    }
}

std::vector<int> candidatesForTier(
    const ChessSessionState& state,
    const ChessGameContent& content,
    int tier)
{
    std::vector<int> preferred;
    for (const int roleId : content.poolRoleIds())
    {
        const auto* role = content.role(roleId);
        if (!role || content.effectiveTier(roleId, state.backboneConvertedRoleId) != tier
            || state.bannedRoleIds.contains(roleId))
        {
            continue;
        }
        if (tier <= 4 && state.rejectedRoleIds.contains(roleId))
        {
            continue;
        }
        preferred.push_back(roleId);
    }
    std::ranges::sort(preferred);
    return preferred;
}

void generateShop(ChessSessionState& state, const ChessGameContent& content, ChessRunRandom& random)
{
    const auto& balance = content.balance();
    state.shop.clear();
    state.shop.reserve(balance.shopSlotCount);
    for (int slot = 0; slot < balance.shopSlotCount; ++slot)
    {
        std::array<std::vector<int>, 5> candidates;
        int totalWeight = 0;
        for (int tier = 1; tier <= 5; ++tier)
        {
            candidates[tier - 1] = candidatesForTier(state, content, tier);
            if (!candidates[tier - 1].empty())
            {
                totalWeight += balance.shopWeights[state.level][tier - 1];
            }
        }
        if (totalWeight == 0)
        {
            break;
        }
        const int roll = random.nextInt(ChessRngStream::Shop, totalWeight);
        int cumulative = 0;
        int selectedTier = 1;
        for (int tier = 1; tier <= 5; ++tier)
        {
            if (!candidates[tier - 1].empty())
            {
                cumulative += balance.shopWeights[state.level][tier - 1];
                if (roll < cumulative)
                {
                    selectedTier = tier;
                    break;
                }
            }
        }
        const auto& tierCandidates = candidates[selectedTier - 1];
        const int roleId = tierCandidates[random.nextInt(ChessRngStream::Shop, static_cast<int>(tierCandidates.size()))];
        state.shop.push_back({roleId, selectedTier});
        state.seenRoleIds.insert(roleId);
    }
}

}

void ChessManagementRules::initializeShop(
    ChessSessionState& state,
    const ChessGameContent& content,
    ChessRunRandom& random)
{
    generateShop(state, content, random);
}

void ChessManagementRules::refreshShop(
    ChessSessionState& state,
    const ChessGameContent& content,
    ChessRunRandom& random,
    std::vector<ChessSemanticEvent>* events)
{
    state.rejectedRoleIds.clear();
    for (const auto& slot : state.shop)
    {
        if (slot.roleId >= 0)
        {
            state.rejectedRoleIds.insert(slot.roleId);
        }
    }
    generateShop(state, content, random);
    const auto count = std::min(state.shopGuarantees.size(), static_cast<std::size_t>(content.balance().shopSlotCount));
    for (std::size_t i = 0; i < count; ++i)
    {
        const int roleId = state.shopGuarantees[i];
        if (i == state.shop.size()) state.shop.push_back({});
        state.shop[i] = {roleId, content.effectiveTier(roleId, state.backboneConvertedRoleId)};
        state.seenRoleIds.insert(roleId);
        if (events) events->push_back({ChessSemanticEventType::ShopGuaranteeInjected, roleId, static_cast<int>(i)});
    }
    state.shopGuarantees.erase(state.shopGuarantees.begin(), state.shopGuarantees.begin() + count);
    state.shopLocked = false;
}

int ChessManagementRules::maximumDeployment(const ChessSessionState& state, const ChessGameContent& content)
{
    return maximumDeploymentAtLevel(content, state.level)
        + (chessRosterHasActiveManagementRule(state, content, ChessNonBattleRuleKind::DeploymentCapacity) ? 1 : 0);
}

std::vector<std::string> ChessManagementRules::deploymentBonusSources(
    const ChessSessionState& state, const ChessGameContent& content)
{
    std::vector<std::string> result;
    for (const auto& combo : content.combos())
    {
        const auto progress = evaluateChessComboProgress(state, content, combo);
        if (progress.activeThresholdIndex < 0) continue;
        const auto& rules = combo.thresholds[progress.activeThresholdIndex].managementRules;
        if (std::ranges::any_of(rules, [](const auto& rule) { return std::holds_alternative<DeploymentCapacityRule>(rule); }))
            result.push_back(combo.name);
    }
    return result;
}

ChessRuleErrorCode ChessManagementRules::deploymentReadiness(
    const ChessSessionState& state, const ChessGameContent& content)
{
    const int count = deployedCount(state);
    if (count == 0) return ChessRuleErrorCode::DeploymentRequired;
    return count > maximumDeployment(state, content)
        ? ChessRuleErrorCode::DeploymentLimitExceeded : ChessRuleErrorCode::None;
}

int ChessManagementRules::maximumDeploymentAtLevel(const ChessGameContent& content, int level)
{
    return std::min(
        kChessMaximumBaseDeployment,
        std::max(level + 1, content.balance().minBattleSize));
}

int ChessManagementRules::experienceForNextLevel(const ChessSessionState& state, const ChessGameContent& content)
{
    const auto& balance = content.balance();
    return state.level < balance.maxLevel && state.level < static_cast<int>(balance.expTable.size())
        ? balance.expTable[state.level]
        : state.experience;
}

bool ChessManagementRules::gainExperience(
    ChessSessionState& state,
    const ChessGameContent& content,
    int amount)
{
    const int oldLevel = state.level;
    state.experience += amount;
    if (state.level < content.balance().maxLevel
        && state.level < static_cast<int>(content.balance().expTable.size())
        && state.experience >= content.balance().expTable[state.level])
    {
        state.experience -= content.balance().expTable[state.level];
        ++state.level;
    }
    return state.level != oldLevel;
}

bool ChessManagementRules::legendaryShopUnlocked(const ChessSessionState& state, const ChessGameContent& content)
{
    const auto& balance = content.balance();
    return balance.talent(state.talent).legendaryShop
        && balance.legendaryShop.unlockFight > 0
        && state.fight >= balance.legendaryShop.unlockFight;
}

int ChessManagementRules::maximumBanCount(const ChessSessionState& state, const ChessGameContent& content)
{
    const auto& balance = content.balance();
    int count = std::max(
        0,
        balance.banBaseCount
            + state.level * balance.banCountPerLevel
            + state.selectedForcedBanCount);
    if (state.phase == ChessSessionPhase::RewardChoice
        && !state.pendingRewards.empty()
        && state.pendingRewards.front().kind == ChessRewardKind::ForcedBan)
    {
        count += state.pendingRewards.front().parameter;
    }
    return count;
}

std::vector<int> ChessManagementRules::shopCandidatesForTier(
    const ChessSessionState& state,
    const ChessGameContent& content,
    int tier)
{
    assert(tier >= 1 && tier <= 5);
    return candidatesForTier(state, content, tier);
}

int ChessManagementRules::pieceValue(
    const ChessSessionState& state, const ChessGameContent& content, int roleId, int star)
{
    const auto& balance = content.balance();
    int starMultiplier = 1;
    for (int level = 1; level < std::min(star, 3); ++level)
    {
        starMultiplier *= balance.starCostMult;
    }
    return balance.tierPrices[content.effectiveTier(roleId, state.backboneConvertedRoleId) - 1] * starMultiplier;
}

bool ChessManagementRules::formationIsValid(
    const ChessSessionState& state,
    const std::vector<int>& formationSlots)
{
    if (formationSlots.size() != kChessFormationSlotCount)
    {
        return false;
    }
    std::set<int> placed;
    for (const int id : formationSlots)
    {
        if (id < 0)
        {
            if (id != -1)
            {
                return false;
            }
            continue;
        }
        const auto found = state.roster.find(id);
        if (found == state.roster.end()
            || !found->second.deployed
            || !placed.insert(id).second)
        {
            return false;
        }
    }
    return placed == deployedIds(state);
}

void ChessManagementRules::maintainFormation(ChessSessionState& state)
{
    assert(deployedCount(state) <= kChessFormationSlotCount);
    assert(state.formationSlots.size() == kChessFormationSlotCount);

    std::set<int> placed;
    for (int& id : state.formationSlots)
    {
        const auto found = state.roster.find(id);
        if (id < 0
            || found == state.roster.end()
            || !found->second.deployed
            || !placed.insert(id).second)
        {
            id = -1;
        }
    }
    for (const auto& [id, piece] : state.roster)
    {
        if (!piece.deployed || placed.contains(id))
        {
            continue;
        }
        const auto empty = std::ranges::find(state.formationSlots, -1);
        assert(empty != state.formationSlots.end());
        *empty = id;
        placed.insert(id);
    }
    assert(formationIsValid(state, state.formationSlots));
}

ChessRuleErrorCode ChessManagementRules::validate(
    const ChessSessionState& state,
    const ChessGameContent& content,
    const ChessAction& action)
{
    const bool forcedBan = state.phase == ChessSessionPhase::RewardChoice
        && !state.pendingRewards.empty()
        && state.pendingRewards.front().kind == ChessRewardKind::ForcedBan;
    if (state.phase != ChessSessionPhase::Management && !forcedBan)
    {
        return ChessRuleErrorCode::WrongPhase;
    }
    if (forcedBan
        && action.type != ChessActionType::AddBan
        && action.type != ChessActionType::SkipForcedBans)
    {
        return ChessRuleErrorCode::WrongPhase;
    }
    const auto& balance = content.balance();
    switch (action.type)
    {
    case ChessActionType::ChooseLateBloomer:
        if (state.talent != ChessTalentId::LateBloomer || state.lateBloomerSelectionUsed)
            return ChessRuleErrorCode::TalentSelectionUnavailable;
        return state.roster.contains(action.chessInstanceId)
            ? ChessRuleErrorCode::None : ChessRuleErrorCode::UnknownChessInstance;
    case ChessActionType::RefreshShop:
    {
        const int cost = state.freeShopRefreshAvailable ? 0 : balance.refreshCost;
        return state.money < cost ? ChessRuleErrorCode::InsufficientGold : ChessRuleErrorCode::None;
    }
    case ChessActionType::SetShopLocked:
        return ChessRuleErrorCode::None;
    case ChessActionType::BuyShopSlot:
    {
        auto projected = state;
        std::vector<ChessSemanticEvent> events;
        return resolvePurchase(projected, content, action.shopSlot, events, nullptr, action.purchaseDestination);
    }
    case ChessActionType::SellChess:
        return state.roster.contains(action.chessInstanceId)
            ? ChessRuleErrorCode::None
            : ChessRuleErrorCode::UnknownChessInstance;
    case ChessActionType::BuyExp:
        if (state.level >= balance.maxLevel)
        {
            return ChessRuleErrorCode::MaximumLevel;
        }
        return state.money < balance.buyExpCost ? ChessRuleErrorCode::InsufficientGold : ChessRuleErrorCode::None;
    case ChessActionType::SetDeployment:
    {
        auto ids = action.chessInstanceIds;
        std::ranges::sort(ids);
        if (std::ranges::adjacent_find(ids) != ids.end())
        {
            return ChessRuleErrorCode::DuplicateIdentifier;
        }
        if (ids.size() > kChessFormationSlotCount)
        {
            return ChessRuleErrorCode::DeploymentLimitExceeded;
        }
        for (const int id : ids)
        {
            if (!state.roster.contains(id))
            {
                return ChessRuleErrorCode::UnknownChessInstance;
            }
        }
        auto projected = state;
        setDeployment(projected, action.chessInstanceIds);
        if (ids.size() > static_cast<std::size_t>(deployedCount(state))
            && ids.size() > static_cast<std::size_t>(maximumDeployment(projected, content)))
            return ChessRuleErrorCode::DeploymentLimitExceeded;
        if (state.roster.size() - ids.size() > static_cast<std::size_t>(balance.benchSize))
        {
            return ChessRuleErrorCode::BenchFull;
        }
        return ChessRuleErrorCode::None;
    }
    case ChessActionType::SetFormation:
        return formationIsValid(state, action.chessInstanceIds)
            ? ChessRuleErrorCode::None
            : ChessRuleErrorCode::InvalidFormation;
    case ChessActionType::AddBan:
        if (!content.role(action.roleId))
        {
            return ChessRuleErrorCode::InvalidRole;
        }
        if (state.bannedRoleIds.contains(action.roleId))
        {
            return ChessRuleErrorCode::RoleAlreadyBanned;
        }
        if (forcedBan)
        {
            const auto& options = state.pendingRewards.front().options;
            return std::ranges::contains(options, action.roleId, &ChessRewardOption::value)
                ? ChessRuleErrorCode::None
                : ChessRuleErrorCode::InvalidRole;
        }
        if (!state.seenRoleIds.contains(action.roleId))
        {
            return ChessRuleErrorCode::RoleNotSeen;
        }
        return state.bannedRoleIds.size() >= static_cast<std::size_t>(maximumBanCount(state, content))
            ? ChessRuleErrorCode::BanLimitReached
            : ChessRuleErrorCode::None;
    case ChessActionType::SkipForcedBans:
        return forcedBan ? ChessRuleErrorCode::None : ChessRuleErrorCode::WrongPhase;
    case ChessActionType::Equip:
    {
        const auto equipment = state.equipmentInventory.find(action.equipmentInstanceId);
        if (equipment == state.equipmentInventory.end())
        {
            return ChessRuleErrorCode::UnknownEquipmentInstance;
        }
        if (!state.roster.contains(action.targetChessInstanceId))
        {
            return ChessRuleErrorCode::UnknownChessInstance;
        }
        return equipmentDefinition(content, equipment->second.itemId)
            ? ChessRuleErrorCode::None
            : ChessRuleErrorCode::InvalidEquipment;
    }
    case ChessActionType::BuyLegendaryEquipment:
    {
        if (!legendaryShopUnlocked(state, content))
        {
            return ChessRuleErrorCode::LegendaryShopLocked;
        }
        const auto* equipment = equipmentDefinition(content, action.itemId);
        if (!equipment || equipment->tier != 4)
        {
            return ChessRuleErrorCode::InvalidEquipment;
        }
        return state.money < balance.legendaryShop.price
            ? ChessRuleErrorCode::InsufficientGold
            : ChessRuleErrorCode::None;
    }
    case ChessActionType::SetPositionSwapEnabled:
        return ChessRuleErrorCode::None;
    case ChessActionType::RerollEnemySeed:
        return state.money < balance.enemyRerollCost
            ? ChessRuleErrorCode::InsufficientGold
            : ChessRuleErrorCode::None;
    default:
        return ChessRuleErrorCode::UnsupportedAction;
    }
}

void ChessManagementRules::apply(
    ChessSessionState& state,
    const ChessGameContent& content,
    ChessRunRandom& random,
    const ChessAction& action,
    std::vector<ChessSemanticEvent>& events)
{
    assert(validate(state, content, action) == ChessRuleErrorCode::None);
    const bool forcedBan = state.phase == ChessSessionPhase::RewardChoice
        && !state.pendingRewards.empty()
        && state.pendingRewards.front().kind == ChessRewardKind::ForcedBan;
    const auto& balance = content.balance();
    const auto completeBans = [&] {
        const auto pending = state.pendingRewards.front();
        ChessRewardRules::completePendingReward(state, events);
        if (state.talent == ChessTalentId::Gambler && state.fight == 0
            && pending.parameter < pending.choiceCount)
        {
            refreshShop(state, content, random, &events);
            events.push_back({ChessSemanticEventType::OpeningTalentShopRefreshed});
        }
    };
    switch (action.type)
    {
    case ChessActionType::ChooseLateBloomer:
    {
        auto& piece = state.roster.at(action.chessInstanceId);
        piece.lateBloomerChosen = true;
        state.lateBloomerSelectionUsed = true;
        events.push_back({ChessSemanticEventType::LateBloomerChosen, piece.instanceId, piece.roleId});
        resolveLateBloomerEvolution(state, content, events);
        return;
    }
    case ChessActionType::RefreshShop:
    {
        const bool free = state.freeShopRefreshAvailable;
        const int cost = free ? 0 : balance.refreshCost;
        state.money -= cost;
        if (free)
        {
            state.freeShopRefreshAvailable = false;
            state.freeShopRefreshGrantedFight = -1;
            events.push_back({ChessSemanticEventType::FreeShopRefreshConsumed});
        }
        refreshShop(state, content, random, &events);
        const auto& talent = balance.talent(state.talent);
        if (state.talent == ChessTalentId::Gambler && cost > 0 && state.fight + 1 <= talent.luckLastFight)
        {
            std::vector<int> candidates;
            std::vector<int> deployedCandidates;
            for (const auto& [id, piece] : state.roster)
            {
                const int tier = content.effectiveTier(piece.roleId, state.backboneConvertedRoleId);
                if (tier >= talent.luckMinTier && tier <= talent.luckMaxTier
                    && piece.luckStacks < talent.luckStackCap)
                {
                    candidates.push_back(id);
                    if (piece.deployed) deployedCandidates.push_back(id);
                }
            }
            if (!deployedCandidates.empty()) candidates = std::move(deployedCandidates);
            if (!candidates.empty())
            {
                auto& piece = state.roster.at(candidates[random.nextInt(ChessRngStream::TalentManagement,
                    static_cast<int>(candidates.size()))]);
                const int granted = std::min(talent.luckPerRefresh, talent.luckStackCap - piece.luckStacks);
                piece.luckStacks += granted;
                events.push_back({ChessSemanticEventType::LuckGranted, piece.instanceId, piece.roleId, granted});
            }
        }
        events.push_back({ChessSemanticEventType::ShopRefreshed, {}, {}, cost, {}});
        return;
    }
    case ChessActionType::SetShopLocked:
        state.shopLocked = action.value;
        events.push_back({ChessSemanticEventType::ShopLockChanged, {}, {}, action.value ? 1 : 0, {}});
        return;
    case ChessActionType::BuyShopSlot:
    {
        const auto error = resolvePurchase(state, content, action.shopSlot, events, nullptr, action.purchaseDestination);
        assert(error == ChessRuleErrorCode::None);
        return;
    }
    case ChessActionType::SellChess:
    {
        const auto piece = state.roster.at(action.chessInstanceId);
        const int price = pieceValue(state, content, piece.roleId, piece.star);
        state.roster.erase(action.chessInstanceId);
        if (piece.weaponInstanceId >= 0)
        {
            state.equipmentInventory.at(piece.weaponInstanceId).assignedChessInstanceId = -1;
        }
        if (piece.armorInstanceId >= 0)
        {
            state.equipmentInventory.at(piece.armorInstanceId).assignedChessInstanceId = -1;
        }
        state.money += price;
        maintainFormation(state);
        events.push_back({ChessSemanticEventType::ChessSold, action.chessInstanceId, piece.roleId, price, {}});
        return;
    }
    case ChessActionType::BuyExp:
    {
        state.money -= balance.buyExpCost;
        const bool leveled = gainExperience(state, content, balance.buyExpAmount);
        events.push_back({ChessSemanticEventType::ExperiencePurchased, {}, {}, balance.buyExpAmount, {}});
        if (leveled)
        {
            events.push_back({ChessSemanticEventType::LevelChanged, {}, {}, state.level, {}});
        }
        return;
    }
    case ChessActionType::SetDeployment:
    {
        setDeployment(state, action.chessInstanceIds);
        events.push_back({ChessSemanticEventType::DeploymentChanged, {}, {}, static_cast<int>(action.chessInstanceIds.size()), {}});
        return;
    }
    case ChessActionType::SetFormation:
        state.formationSlots = action.chessInstanceIds;
        events.push_back({ChessSemanticEventType::FormationChanged});
        return;
    case ChessActionType::AddBan:
        state.bannedRoleIds.insert(action.roleId);
        events.push_back({ChessSemanticEventType::RoleBanned, action.roleId, {}, {}, {}});
        cancelShopGuarantees(state, [&](int roleId) { return roleId == action.roleId; }, events);
        if (forcedBan)
        {
            ++state.selectedForcedBanCount;
            auto& pending = state.pendingRewards.front();
            --pending.parameter;
            const bool candidateRemaining = std::ranges::any_of(
                pending.options,
                [&](const ChessRewardOption& option) {
                    return !state.bannedRoleIds.contains(option.value);
                });
            if (pending.parameter == 0 || !candidateRemaining)
            {
                completeBans();
            }
        }
        return;
    case ChessActionType::SkipForcedBans:
    {
        const int forfeitedCount = state.pendingRewards.front().parameter;
        completeBans();
        events.push_back({ChessSemanticEventType::ForcedBansSkipped, {}, {}, forfeitedCount});
        return;
    }
    case ChessActionType::Equip:
    {
        auto& equipment = state.equipmentInventory.at(action.equipmentInstanceId);
        const auto* definition = equipmentDefinition(content, equipment.itemId);
        assert(definition);
        if (equipment.assignedChessInstanceId >= 0)
        {
            auto& oldPiece = state.roster.at(equipment.assignedChessInstanceId);
            auto& oldSlot = definition->equipType == 0
                ? oldPiece.weaponInstanceId
                : oldPiece.armorInstanceId;
            oldSlot = -1;
        }
        auto& target = state.roster.at(action.targetChessInstanceId);
        auto& targetSlot = definition->equipType == 0
            ? target.weaponInstanceId
            : target.armorInstanceId;
        if (targetSlot >= 0)
        {
            state.equipmentInventory.at(targetSlot).assignedChessInstanceId = -1;
        }
        targetSlot = equipment.instanceId;
        equipment.assignedChessInstanceId = target.instanceId;
        events.push_back({
            ChessSemanticEventType::EquipmentAssigned,
            equipment.instanceId,
            target.instanceId,
            equipment.itemId,
        });
        return;
    }
    case ChessActionType::BuyLegendaryEquipment:
    {
        state.money -= balance.legendaryShop.price;
        const int instanceId = grantEquipment(state, action.itemId, events);
        events.push_back({
            ChessSemanticEventType::LegendaryEquipmentPurchased,
            instanceId,
            action.itemId,
            balance.legendaryShop.price,
        });
        return;
    }
    case ChessActionType::SetPositionSwapEnabled:
        state.options.positionSwapEnabled = action.value;
        events.push_back({ChessSemanticEventType::PositionSwapOptionChanged, {}, {}, action.value ? 1 : 0, {}});
        return;
    case ChessActionType::RerollEnemySeed:
    {
        const auto previousEnemyPlanKey = random.enemyPlanIdentity();
        state.money -= balance.enemyRerollCost;
        random.rerollEnemySeed();
        ChessSemanticEvent event{
            ChessSemanticEventType::EnemyPlanRerolled,
            {},
            {},
            balance.enemyRerollCost,
        };
        event.enemyPlanReroll = ChessEnemyPlanRerollEventDetail{
            balance.enemyRerollCost,
            previousEnemyPlanKey,
            random.enemyPlanIdentity(),
        };
        events.push_back(std::move(event));
        return;
    }
    default:
        std::unreachable();
    }
}

int ChessManagementRules::grantPiece(
    ChessSessionState& state,
    const ChessGameContent& content,
    int roleId,
    std::vector<ChessSemanticEvent>& events,
    int eventValue,
    int star)
{
    assert(content.role(roleId));
    ChessSessionPiece piece;
    piece.instanceId = state.nextChessInstanceId++;
    piece.roleId = roleId;
    piece.star = star;
    state.roster.emplace(piece.instanceId, piece);
    const auto eventStart = events.size();
    events.push_back({ChessSemanticEventType::ChessPurchased, piece.instanceId, roleId, eventValue});
    std::vector<StarMilestone> milestones{{roleId, 0, star}};
    mergeAvailablePieces(state, content, roleId, milestones, events);
    resolveStarMilestones(state, content, milestones, events);
    resolveLateBloomerEvolution(state, content, events);
    maintainFormation(state);
    int result = piece.instanceId;
    for (std::size_t i = eventStart; i < events.size(); ++i)
        if (events[i].merge && std::ranges::contains(events[i].merge->consumedInstanceIds, result))
            result = events[i].primaryId;
    assert(state.roster.contains(result));
    return result;
}

ChessRuleErrorCode ChessManagementRules::resolvePurchase(
    ChessSessionState& state, const ChessGameContent& content, int shopSlot,
    std::vector<ChessSemanticEvent>& events, int* resultingInstanceId, ChessPurchaseDestination destination)
{
    if (shopSlot < 0 || shopSlot >= static_cast<int>(state.shop.size())) return ChessRuleErrorCode::InvalidShopSlot;
    const int roleId = state.shop[shopSlot].roleId;
    if (roleId < 0) return ChessRuleErrorCode::EmptyShopSlot;
    if (!content.role(roleId)) return ChessRuleErrorCode::InvalidRole;
    const int cost = pieceValue(state, content, roleId, 1);
    if (state.money < cost) return ChessRuleErrorCode::InsufficientGold;
    auto projected = state;
    std::vector<ChessSemanticEvent> projectedEvents;
    const int id = grantPiece(projected, content, roleId, projectedEvents, cost);
    auto& piece = projected.roster.at(id);
    const bool inheritedDeployment = piece.deployed;
    if (destination == ChessPurchaseDestination::Bench)
    {
        piece.deployed = false;
    }
    else if (!piece.deployed)
    {
        piece.deployed = true;
        if (deployedCount(projected) > maximumDeployment(projected, content))
        {
            if (destination == ChessPurchaseDestination::Lineup) return ChessRuleErrorCode::DeploymentLimitExceeded;
            piece.deployed = false;
        }
    }
    if (piece.deployed != inheritedDeployment)
    {
        projectedEvents.push_back({ChessSemanticEventType::DeploymentChanged, {}, {}, deployedCount(projected)});
    }
    if (benchCount(projected) > content.balance().benchSize) return ChessRuleErrorCode::BenchFull;
    maintainFormation(projected);
    projected.money -= cost;
    projected.shop[shopSlot].roleId = -1;
    state = std::move(projected);
    events.insert(events.end(), projectedEvents.begin(), projectedEvents.end());
    if (resultingInstanceId) *resultingInstanceId = id;
    return ChessRuleErrorCode::None;
}

bool ChessManagementRules::canGrantPiece(
    const ChessSessionState& state,
    const ChessGameContent& content,
    int roleId)
{
    assert(content.role(roleId));
    return benchCount(state) < content.balance().benchSize
        || wouldGrantPieceMerge(state, roleId);
}

bool ChessManagementRules::wouldGrantPieceMerge(const ChessSessionState& state, int roleId)
{
    return matchingCount(state, roleId, 1) >= 2;
}

int ChessManagementRules::grantEquipment(
    ChessSessionState& state,
    int itemId,
    std::vector<ChessSemanticEvent>& events)
{
    ChessEquipmentInstance equipment;
    equipment.instanceId = state.nextEquipmentInstanceId++;
    equipment.itemId = itemId;
    state.equipmentInventory.emplace(equipment.instanceId, equipment);
    events.push_back({ChessSemanticEventType::EquipmentAcquired, equipment.instanceId, itemId});
    return equipment.instanceId;
}

void ChessManagementRules::upgradePiece(
    ChessSessionState& state,
    const ChessGameContent& content,
    int chessInstanceId,
    int newStar,
    std::vector<ChessSemanticEvent>& events)
{
    auto& piece = state.roster.at(chessInstanceId);
    const int roleId = piece.roleId;
    std::vector<StarMilestone> milestones{{roleId, piece.star, newStar}};
    piece.star = newStar;
    ChessSemanticEvent event{ChessSemanticEventType::ChessMerged, chessInstanceId, piece.roleId, newStar};
    ChessMergeEventDetail detail;
    detail.consumedInstanceIds = {chessInstanceId};
    detail.inheritedFightsWon = piece.fightsWon;
    detail.deployed = piece.deployed;
    if (piece.weaponInstanceId >= 0) detail.transferredEquipmentInstanceIds.push_back(piece.weaponInstanceId);
    if (piece.armorInstanceId >= 0) detail.transferredEquipmentInstanceIds.push_back(piece.armorInstanceId);
    event.merge = std::move(detail);
    events.push_back(std::move(event));
    mergeAvailablePieces(state, content, roleId, milestones, events);
    resolveStarMilestones(state, content, milestones, events);
    resolveLateBloomerEvolution(state, content, events);
    maintainFormation(state);
}

void ChessManagementRules::resolveLateBloomerEvolution(
    ChessSessionState& state, const ChessGameContent& content, std::vector<ChessSemanticEvent>& events)
{
    if (state.talent != ChessTalentId::LateBloomer) return;
    const int requiredWins = content.balance().talent(state.talent).evolutionWins;
    for (auto& [id, piece] : state.roster)
    {
        if (piece.lateBloomerChosen && piece.star == 3 && piece.fightsWon >= requiredWins)
        {
            piece.star = 4;
            events.push_back({ChessSemanticEventType::LateBloomerEvolved, id, piece.roleId, 4});
        }
    }
}

}
