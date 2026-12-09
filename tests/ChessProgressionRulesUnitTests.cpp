#include "ChessProgressionRules.h"
#include "ChessRewardRules.h"
#include "ChessRuntimeConstants.h"
#include "ChessSaveStore.h"
#include "ChessGameSessionTestHelpers.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <format>

using namespace KysChess;
using namespace KysChess::Test;

namespace
{
ChessGameContent lateBloomerProgressionContent()
{
    ChessGameContentData data;
    data.balance.totalFights = 40;
    data.balance.shopSlotCount = 0;
    data.balance.battleExp = 0;
    data.balance.bossBattleExp = 0;
    data.balance.talents.emplace(ChessTalentId::LateBloomer,
        ChessTalentDefinition{.evolutionWins = 30, .evolutionWarningBattles = 35});
    for (const auto name : {"甲", "乙"})
    {
        BalanceConfig::ChallengeDef challenge;
        challenge.name = name;
        challenge.rewards = {{BalanceConfig::ChallengeRewardType::Gold, 1}};
        data.balance.challenges.push_back(challenge);
    }
    ChessRoleDefinition role;
    role.ID = 100;
    role.Cost = 1;
    role.Name = "培養棋子";
    data.roles.emplace(role.ID, role);
    return ChessGameContent(std::move(data));
}
}

TEST_CASE("late bloomer uses normal deployed campaign and first challenge wins", "[chess][progression][late-bloomer]")
{
    const auto content = lateBloomerProgressionContent();
    ChessSessionState state;
    state.talent = ChessTalentId::LateBloomer;
    state.lateBloomerSelectionUsed = true;
    state.roster.emplace(1, ChessSessionPiece{.instanceId = 1, .roleId = 100, .star = 3,
        .deployed = true, .fightsWon = 28, .lateBloomerChosen = true});
    state.roster.emplace(2, ChessSessionPiece{.instanceId = 2, .roleId = 100, .star = 3,
        .deployed = true, .fightsWon = 50});
    ChessManagementRules::maintainFormation(state);
    ChessRunRandom random(1);
    std::vector<ChessSemanticEvent> events;
    const auto resolve = [&](PreparedChessBattleKind kind, Battle::BattleOutcome outcome, std::string name = {}) {
        state.preparedBattle = PreparedChessBattle{.kind = kind, .stableBattleId = std::move(name)};
        HeadlessBattleResult battle;
        battle.summary.outcome = outcome;
        events.clear();
        ChessProgressionRules::applyBattleResult(state, content, random, battle, events);
    };
    resolve(PreparedChessBattleKind::Campaign, Battle::BattleOutcome::PlayerVictory);
    CHECK(state.roster.at(1).fightsWon == 29);
    CHECK(state.roster.at(1).star == 3);
    resolve(PreparedChessBattleKind::Campaign, Battle::BattleOutcome::PlayerDefeat);
    CHECK(state.roster.at(1).fightsWon == 29);
    state.roster.at(1).deployed = false;
    resolve(PreparedChessBattleKind::Campaign, Battle::BattleOutcome::PlayerVictory);
    CHECK(state.roster.at(1).fightsWon == 29);
    state.roster.at(1).deployed = true;
    resolve(PreparedChessBattleKind::Challenge, Battle::BattleOutcome::PlayerVictory, "甲");
    CHECK(state.roster.at(1).fightsWon == 30);
    CHECK(state.roster.at(1).star == 4);
    CHECK(state.roster.at(2).star == 3);
    CHECK(std::ranges::count(events, ChessSemanticEventType::LateBloomerEvolved, &ChessSemanticEvent::type) == 1);
    const int remaining = ChessProgressionRules::remainingVictoryBattles(state, content);
    ChessRewardRules::apply(state, content, random,
        {.type = ChessActionType::ChooseReward, .rewardId = "獲取1金幣"}, events);
    CHECK(ChessProgressionRules::remainingVictoryBattles(state, content) == remaining);
    resolve(PreparedChessBattleKind::Challenge, Battle::BattleOutcome::PlayerVictory, "甲");
    CHECK(state.roster.at(1).fightsWon == 30);
    CHECK(std::ranges::none_of(events, [](const auto& event) { return event.type == ChessSemanticEventType::LateBloomerEvolved; }));
    resolve(PreparedChessBattleKind::Standalone, Battle::BattleOutcome::PlayerVictory);
    CHECK(state.roster.at(1).fightsWon == 30);
}

TEST_CASE("late bloomer reminders count remaining victories and distinguish selection deployment and completion", "[chess][progression][late-bloomer]")
{
    const auto content = lateBloomerProgressionContent();
    ChessSessionState state;
    state.talent = ChessTalentId::LateBloomer;
    state.fight = 7;
    CHECK(ChessProgressionRules::remainingVictoryBattles(state, content) == 35);
    CHECK(ChessProgressionRules::lateBloomerReminder(state, content).empty());
    state.completedChallengeNames.insert("甲");
    CHECK(ChessProgressionRules::remainingVictoryBattles(state, content) == 34);
    CHECK(ChessProgressionRules::lateBloomerReminder(state, content).contains("選定培養對象"));
    state.lateBloomerSelectionUsed = true;
    state.roster.emplace(1, ChessSessionPiece{.instanceId = 1, .roleId = 100, .star = 3,
        .fightsWon = 12, .lateBloomerChosen = true});
    CHECK(ChessProgressionRules::lateBloomerReminder(state, content).contains("請將培養棋子上陣"));
    state.roster.at(1).deployed = true;
    CHECK(ChessProgressionRules::lateBloomerReminder(state, content).empty());
    state.fight = 30;
    CHECK(ChessProgressionRules::lateBloomerReminder(state, content).contains("已不足"));
    state.roster.at(1).fightsWon = 30;
    state.roster.at(1).star = 2;
    CHECK(ChessProgressionRules::lateBloomerReminder(state, content).contains("合成至三星"));
    state.roster.at(1).star = 4;
    CHECK(ChessProgressionRules::lateBloomerReminder(state, content).empty());
    state.talent = ChessTalentId::DivineArms;
    CHECK(ChessProgressionRules::lateBloomerReminder(state, content).empty());
}

TEST_CASE("campaign victory increments every deployed piece and leaves benched pieces unchanged",
          "[chess][progression]")
{
    auto contentData = ChessGameContentData{};
    contentData.balance.totalFights = 1;
    contentData.balance.rewardBase = 3;
    contentData.balance.rewardGrowth = 0;
    contentData.balance.interestPercent = 10;
    contentData.balance.interestMax = 3;
    contentData.balance.battleExp = 4;
    ChessGameContent content(std::move(contentData));
    ChessSessionState state;
    state.money = 20;
    state.roster.emplace(1, ChessSessionPiece{1, 10, 1, true});
    state.roster.emplace(2, ChessSessionPiece{2, 20, 1, true});
    state.roster.emplace(3, ChessSessionPiece{3, 30, 1, false});
    PreparedChessBattle prepared;
    prepared.kind = PreparedChessBattleKind::Campaign;
    prepared.stableBattleId = "campaign:1";
    state.preparedBattle = prepared;
    ChessRunRandom random(1);
    HeadlessBattleResult battle;
    battle.summary.outcome = Battle::BattleOutcome::PlayerVictory;
    battle.summary.endFrame = 12;
    battle.summary.survivors.push_back({1, 1, 10, 0, 20, 0});
    battle.digest[0] = 9;
    std::vector<ChessSemanticEvent> events;

    CHECK(ChessProgressionRules::interestGold(state, content) == 2);
    CHECK(ChessProgressionRules::nextInterestThreshold(state, content) == 30);
    CHECK(ChessProgressionRules::baseVictoryGold(state, content) == 3);
    CHECK(ChessProgressionRules::projectedVictoryIncome(state, content) == 5);

    ChessProgressionRules::applyBattleResult(state, content, random, battle, events);

    CHECK(state.fight == 1);
    CHECK(state.campaignComplete);
    CHECK(state.money == 25);
    CHECK(state.roster.at(1).fightsWon == 1);
    CHECK(state.roster.at(2).fightsWon == 1);
    CHECK(state.roster.at(3).fightsWon == 0);
    CHECK(state.lastBattleDigest == battle.digest);
    CHECK(state.phase == ChessSessionPhase::Management);
}

TEST_CASE("first challenge clear increments every deployed piece exactly once",
          "[chess][progression][challenge]")
{
    ChessGameContentData data;
    BalanceConfig::ChallengeDef challenge;
    challenge.name = "首次通關";
    challenge.rewards = {{BalanceConfig::ChallengeRewardType::Gold, 5}};
    data.balance.challenges.push_back(challenge);
    ChessGameContent content(std::move(data));

    ChessSessionState state;
    state.roster.emplace(1, ChessSessionPiece{1, 10, 1, true, -1, -1, 4});
    state.roster.emplace(2, ChessSessionPiece{2, 20, 1, true, -1, -1, 7});
    state.roster.emplace(3, ChessSessionPiece{3, 30, 1, false, -1, -1, 9});
    PreparedChessBattle prepared;
    prepared.kind = PreparedChessBattleKind::Challenge;
    prepared.stableBattleId = challenge.name;
    state.preparedBattle = prepared;
    ChessRunRandom random(2);
    HeadlessBattleResult battle;
    battle.summary.outcome = Battle::BattleOutcome::PlayerVictory;
    battle.summary.survivors.push_back({1, 1, 10, 0, 20, 0});
    std::vector<ChessSemanticEvent> events;

    ChessProgressionRules::applyBattleResult(state, content, random, battle, events);

    CHECK(state.roster.at(1).fightsWon == 5);
    CHECK(state.roster.at(2).fightsWon == 8);
    CHECK(state.roster.at(3).fightsWon == 9);
    REQUIRE(state.pendingRewards.size() == 1);

    ChessAction choose;
    choose.type = ChessActionType::ChooseReward;
    choose.rewardId = "獲取5金幣";
    ChessRewardRules::apply(state, content, random, choose, events);
    REQUIRE(state.completedChallengeNames.contains(challenge.name));

    state.preparedBattle = prepared;
    ChessProgressionRules::applyBattleResult(state, content, random, battle, events);

    CHECK(state.roster.at(1).fightsWon == 5);
    CHECK(state.roster.at(2).fightsWon == 8);
    CHECK(state.roster.at(3).fightsWon == 9);
}

TEST_CASE("configured victory economy grants combo gold and one persisted free refresh",
          "[chess][progression][combo][shop]")
{
    ChessGameContentData data;
    data.balance.totalFights = 2;
    data.balance.rewardBase = 3;
    data.balance.rewardGrowth = 0;
    data.balance.interestPercent = 0;
    data.balance.battleExp = 0;
    data.balance.shopSlotCount = 0;
    ChessRoleDefinition comboMember;
    comboMember.ID = 10;
    comboMember.Name = "羈絆成員";
    comboMember.Cost = 1;
    data.roles.emplace(comboMember.ID, comboMember);
    ChessRoleDefinition outsider = comboMember;
    outsider.ID = 20;
    outsider.Name = "高星生還者";
    data.roles.emplace(outsider.ID, outsider);
    ComboDef combo;
    combo.id = 7;
    combo.name = "配置經濟羈絆";
    combo.memberRoleIds = {comboMember.ID};
    combo.thresholds.push_back({
        1,
        "配置門檻",
        {},
        {VictoryGoldRule{2}, FreeShopRefreshRule{}},
    });
    data.combos.push_back(std::move(combo));
    ChessGameContent content(std::move(data));

    ChessSessionState state;
    state.roster.emplace(1, ChessSessionPiece{1, comboMember.ID, 1, true});
    state.roster.emplace(2, ChessSessionPiece{2, outsider.ID, 3, true});
    PreparedChessBattle prepared;
    prepared.kind = PreparedChessBattleKind::Campaign;
    prepared.stableBattleId = "campaign:1";
    state.preparedBattle = prepared;
    ChessRunRandom random(77);
    HeadlessBattleResult battle;
    battle.summary.outcome = Battle::BattleOutcome::PlayerVictory;
    battle.summary.survivors = {
        {1, 1, comboMember.ID, 0, 10, 0},
        {2, 2, outsider.ID, 0, 10, 0},
    };
    std::vector<ChessSemanticEvent> events;

    ChessProgressionRules::applyBattleResult(state, content, random, battle, events);

    CHECK(state.money == 5);
    CHECK(state.freeShopRefreshAvailable);
    CHECK(state.freeShopRefreshGrantedFight == 1);
    const auto gold = std::ranges::find(events, ChessSemanticEventType::GoldAwarded, &ChessSemanticEvent::type);
    REQUIRE(gold != events.end());
    CHECK(gold->primaryId == 3);
    CHECK(gold->secondaryId == 0);
    CHECK(gold->value == 5);
    CHECK(gold->stableId == "combo:7");

    state.money = 0;
    ChessAction refresh;
    refresh.type = ChessActionType::RefreshShop;
    REQUIRE(ChessManagementRules::validate(state, content, refresh) == ChessRuleErrorCode::None);
    std::vector<ChessSemanticEvent> refreshEvents;
    ChessManagementRules::apply(state, content, random, refresh, refreshEvents);
    CHECK(state.money == 0);
    CHECK_FALSE(state.freeShopRefreshAvailable);
    CHECK(state.freeShopRefreshGrantedFight == -1);
    REQUIRE(refreshEvents.size() == 2);
    CHECK(refreshEvents.front().type == ChessSemanticEventType::FreeShopRefreshConsumed);
    CHECK(refreshEvents.back().type == ChessSemanticEventType::ShopRefreshed);
    CHECK(refreshEvents.back().value == 0);
}

TEST_CASE("experience gain uses one shared legacy level step", "[chess][progression][experience]")
{
    auto data = ChessGameContentData{};
    data.balance.expTable = {4, 4, 4};
    data.balance.maxLevel = 3;
    ChessGameContent content(std::move(data));
    ChessSessionState state;

    CHECK(ChessManagementRules::gainExperience(state, content, 12));
    CHECK(state.level == 1);
    CHECK(state.experience == 8);

    CHECK(ChessManagementRules::gainExperience(state, content, 0));
    CHECK(state.level == 2);
    CHECK(state.experience == 4);
}

TEST_CASE("reward choices include deterministic free and paid options", "[chess][reward][determinism]")
{
    auto data = ChessGameContentData{};
    data.balance.playerEquipmentRewards.push_back({1, 4, 2, 1});
    data.equipment.push_back({101, 1, 0});
    data.equipment.push_back({102, 2, 1});
    data.equipment.push_back({103, 3, 0});
    ChessGameContent content(std::move(data));
    ChessSessionState state;
    state.talent = ChessTalentId::Gambler;
    state.money = 10;
    ChessRunRandom random(7);
    std::vector<ChessSemanticEvent> events;
    ChessRewardRules::enqueueCampaignRewards(state, content, random, 1, events);
    REQUIRE(state.phase == ChessSessionPhase::RewardChoice);
    REQUIRE(state.pendingRewards.size() == 1);
    const auto& options = state.pendingRewards.front().options;
    REQUIRE(std::ranges::count_if(options, [](const auto& option) {
        return option.goldCost == 0;
    }) == 2);
    REQUIRE(std::ranges::any_of(options, [](const auto& option) {
        return option.goldCost == 1;
    }));
    for (const auto& option : options)
    {
        CHECK((option.goldCost == 0 || option.goldCost == 1));
    }

    ChessAction choose;
    choose.type = ChessActionType::ChooseReward;
    choose.rewardId = std::ranges::find_if(options, [](const auto& option) {
        return option.goldCost == 0;
    })->id;
    ChessRewardRules::apply(state, content, random, choose, events);
    CHECK(state.money == 10);
    CHECK(state.phase == ChessSessionPhase::Management);
    REQUIRE(state.equipmentInventory.size() == 1);
}

TEST_CASE("additional reward choices charge only when selected", "[chess][reward][economy]")
{
    ChessGameContentData data;
    data.equipment = {
        {101, 1, 0},
        {102, 1, 1},
    };
    ChessGameContent content(std::move(data));
    ChessSessionState state;
    state.money = 4;
    state.phase = ChessSessionPhase::RewardChoice;
    ChessPendingReward pending;
    pending.id = "測試裝備獎勵";
    pending.kind = ChessRewardKind::Equipment;
    pending.options = {
        {"equipment:101", ChessRewardKind::Equipment, 101},
        {"equipment:102", ChessRewardKind::Equipment, 102, {}, 4},
    };
    state.pendingRewards.push_back(std::move(pending));
    ChessRunRandom random(9);
    std::vector<ChessSemanticEvent> events;

    const auto paid = std::ranges::find(
        state.pendingRewards.front().options,
        102,
        &ChessRewardOption::value);
    REQUIRE(paid != state.pendingRewards.front().options.end());
    CHECK(paid->goldCost == 4);

    ChessAction choose;
    choose.type = ChessActionType::ChooseReward;
    choose.rewardId = paid->id;
    state.money = 3;
    CHECK(ChessRewardRules::validate(state, content, choose) == ChessRuleErrorCode::InsufficientGold);
    state.money = 4;
    ChessRewardRules::apply(state, content, random, choose, events);
    CHECK(state.money == 0);
    CHECK(state.phase == ChessSessionPhase::Management);
}

TEST_CASE("boss internal-skill rewards use the exact configured boss tier set", "[chess][reward][config]")
{
    ChessGameContentData data;
    data.balance.bossInterval = 4;
    data.neigongConfig.choiceCount = 5;
    data.neigongConfig.tiersByBoss = {
        {0, {2}},
        {1, {3}},
    };
    data.neigong = {
        {101, 1, 1, "一階"},
        {102, 2, 2, "二階"},
        {103, 3, 3, "三階"},
    };
    ChessGameContent content(std::move(data));
    ChessSessionState state;
    ChessRunRandom random(100);
    std::vector<ChessSemanticEvent> events;

    ChessRewardRules::enqueueCampaignRewards(state, content, random, 4, events);

    REQUIRE(state.pendingRewards.size() == 1);
    CHECK(state.pendingRewards.front().eligibleTiers == std::vector<int>{2});
    REQUIRE(state.pendingRewards.front().options.size() == 1);
    CHECK(state.pendingRewards.front().options.front().value == 102);
}

TEST_CASE("forced bans use configured pool candidates and reject direct overrides", "[chess][reward][ban][config]")
{
    ChessGameContentData data;
    for (const auto [roleId, cost] : std::vector<std::pair<int, int>>{{10, 1}, {20, 2}, {30, 3}})
    {
        ChessRoleDefinition role;
        role.ID = roleId;
        role.Name = std::format("角色{}", roleId);
        role.Cost = cost;
        data.roles.emplace(roleId, role);
        data.poolRoleIds.push_back(roleId);
    }
    ChessGameContent content(std::move(data));
    ChessSessionState state;
    state.fight = 1;
    state.seenRoleIds = {10};
    std::vector<ChessSemanticEvent> events;
    ChessRewardRules::enqueueForcedBan(state, content, 1, 2, events);
    REQUIRE(state.phase == ChessSessionPhase::RewardChoice);

    ChessAction unseenConfigured;
    unseenConfigured.type = ChessActionType::AddBan;
    unseenConfigured.roleId = 20;
    CHECK(ChessManagementRules::validate(state, content, unseenConfigured) == ChessRuleErrorCode::None);

    ChessAction illegalTier = unseenConfigured;
    illegalTier.roleId = 30;
    CHECK(ChessManagementRules::validate(state, content, illegalTier) == ChessRuleErrorCode::InvalidRole);

    ChessAction buyDuringForcedBan;
    buyDuringForcedBan.type = ChessActionType::BuyShopSlot;
    buyDuringForcedBan.shopSlot = 0;
    CHECK(ChessManagementRules::validate(state, content, buyDuringForcedBan)
        == ChessRuleErrorCode::WrongPhase);

    ChessRunRandom random(2);
    ChessManagementRules::apply(state, content, random, unseenConfigured, events);
    CHECK(state.bannedRoleIds == std::set<int>{20});
    CHECK(state.selectedForcedBanCount == 1);
    CHECK(ChessManagementRules::maximumBanCount(state, content) == 1);
    CHECK(state.phase == ChessSessionPhase::Management);
}

TEST_CASE("skipped forced bans are forfeited instead of banked", "[chess][reward][ban][config]")
{
    ChessGameContentData data;
    for (const auto [roleId, cost] : std::vector<std::pair<int, int>>{{10, 1}, {20, 2}, {30, 3}})
    {
        ChessRoleDefinition role;
        role.ID = roleId;
        role.Name = std::format("角色{}", roleId);
        role.Cost = cost;
        data.roles.emplace(roleId, role);
        data.poolRoleIds.push_back(roleId);
    }
    ChessGameContent content(std::move(data));
    ChessRunRandom random(3);

    SECTION("skipping the full reward leaves no capacity")
    {
        ChessSessionState state;
        state.fight = 8;
        state.seenRoleIds = {30};
        std::vector<ChessSemanticEvent> events;
        ChessRewardRules::enqueueForcedBan(state, content, 2, 2, events);
        CHECK(ChessManagementRules::maximumBanCount(state, content) == 2);

        ChessAction skip;
        skip.type = ChessActionType::SkipForcedBans;
        ChessManagementRules::apply(state, content, random, skip, events);

        CHECK(state.phase == ChessSessionPhase::Management);
        CHECK(state.selectedForcedBanCount == 0);
        CHECK(ChessManagementRules::maximumBanCount(state, content) == 0);
        REQUIRE(events.back().type == ChessSemanticEventType::ForcedBansSkipped);
        CHECK(events.back().value == 2);

        ChessAction delayedBan;
        delayedBan.type = ChessActionType::AddBan;
        delayedBan.roleId = 30;
        CHECK(ChessManagementRules::validate(state, content, delayedBan)
            == ChessRuleErrorCode::BanLimitReached);
    }

    SECTION("skipping a partial reward keeps only selected bans")
    {
        ChessSessionState state;
        state.fight = 8;
        state.seenRoleIds = {30};
        std::vector<ChessSemanticEvent> events;
        ChessRewardRules::enqueueForcedBan(state, content, 2, 2, events);

        ChessAction select;
        select.type = ChessActionType::AddBan;
        select.roleId = 10;
        ChessManagementRules::apply(state, content, random, select, events);
        CHECK(state.selectedForcedBanCount == 1);
        CHECK(ChessManagementRules::maximumBanCount(state, content) == 2);

        ChessAction skip;
        skip.type = ChessActionType::SkipForcedBans;
        ChessManagementRules::apply(state, content, random, skip, events);

        CHECK(state.bannedRoleIds == std::set<int>{10});
        CHECK(state.selectedForcedBanCount == 1);
        CHECK(ChessManagementRules::maximumBanCount(state, content) == 1);
        REQUIRE(events.back().type == ChessSemanticEventType::ForcedBansSkipped);
        CHECK(events.back().value == 1);

        ChessAction delayedBan;
        delayedBan.type = ChessActionType::AddBan;
        delayedBan.roleId = 30;
        CHECK(ChessManagementRules::validate(state, content, delayedBan)
            == ChessRuleErrorCode::BanLimitReached);
    }
}

TEST_CASE("challenge rewards filter unavailable choices and complete only after a real grant",
          "[chess][reward][challenge]")
{
    ChessGameContentData data;
    data.balance.benchSize = 1;
    ChessRoleDefinition role;
    role.ID = 10;
    role.Name = "獎勵棋子";
    role.Cost = 1;
    data.roles.emplace(role.ID, role);
    data.poolRoleIds = {role.ID};
    BalanceConfig::ChallengeDef challenge;
    challenge.name = "可用性";
    challenge.rewards = {
        {BalanceConfig::ChallengeRewardType::GetPiece, 1},
        {BalanceConfig::ChallengeRewardType::GetNeigong, 1},
        {BalanceConfig::ChallengeRewardType::StarUp1to2, 1},
        {BalanceConfig::ChallengeRewardType::Gold, 5},
    };
    ChessGameContent content(std::move(data));
    ChessSessionState state;
    state.roster.emplace(1, ChessSessionPiece{1, role.ID, 3, false});
    std::vector<ChessSemanticEvent> events;

    ChessRewardRules::enqueueChallengeReward(state, content, challenge, events);

    REQUIRE(state.pendingRewards.size() == 1);
    REQUIRE(state.pendingRewards.front().options.size() == 1);
    CHECK(state.pendingRewards.front().options.front().id == "獲取5金幣");
    CHECK_FALSE(state.completedChallengeNames.contains(challenge.name));

    ChessAction choose;
    choose.type = ChessActionType::ChooseReward;
    choose.rewardId = "獲取5金幣";
    ChessRunRandom random(3);
    ChessRewardRules::apply(state, content, random, choose, events);
    CHECK(state.money == 5);
    CHECK(state.completedChallengeNames.contains(challenge.name));
}

TEST_CASE("challenge star rewards reuse cascading merge rules", "[chess][reward][challenge][merge]")
{
    ChessGameContentData data;
    ChessRoleDefinition role;
    role.ID = 10;
    role.Name = "升星棋子";
    role.Cost = 1;
    data.roles.emplace(role.ID, role);
    BalanceConfig::ChallengeDef challenge;
    challenge.name = "連鎖升星";
    challenge.rewards = {{BalanceConfig::ChallengeRewardType::StarUp1to2, 1}};
    ChessGameContent content(std::move(data));
    ChessSessionState state;
    state.nextChessInstanceId = 4;
    state.roster.emplace(1, ChessSessionPiece{1, role.ID, 1});
    state.roster.emplace(2, ChessSessionPiece{2, role.ID, 2});
    state.roster.emplace(3, ChessSessionPiece{3, role.ID, 2});
    std::vector<ChessSemanticEvent> events;
    ChessRewardRules::enqueueChallengeReward(state, content, challenge, events);
    ChessRunRandom random(4);

    ChessAction outer;
    outer.type = ChessActionType::ChooseReward;
    outer.rewardId = "升星★→★★(最高1費)";
    ChessRewardRules::apply(state, content, random, outer, events);
    REQUIRE(state.pendingRewards.front().kind == ChessRewardKind::StarUpgrade);
    ChessAction inner;
    inner.type = ChessActionType::ChooseReward;
    inner.rewardId = "star:1";
    ChessRewardRules::apply(state, content, random, inner, events);

    REQUIRE(state.roster.size() == 1);
    CHECK(state.roster.begin()->second.star == 3);
    CHECK(state.completedChallengeNames.contains(challenge.name));
}

TEST_CASE("timeout progression rolls preparation streams back transactionally", "[chess][progression][battle][determinism]")
{
    const auto content = managementContent();
    ChessSessionState state;
    ChessRunRandom random(99);
    PreparedChessBattle prepared;
    prepared.kind = PreparedChessBattleKind::Campaign;
    prepared.stableBattleId = "campaign:1";
    prepared.preparationCheckpoint = random.checkpointPreparation();
    state.preparedBattle = prepared;
    state.phase = ChessSessionPhase::BattleResolution;
    random.nextRaw(ChessRngStream::EnemyLineup);
    random.nextRaw(ChessRngStream::EnemyEquipment);
    random.nextRaw(ChessRngStream::MapSelection);
    random.nextRaw(ChessRngStream::BattleSeed);
    HeadlessBattleResult battle;
    battle.summary.outcome = Battle::BattleOutcome::Timeout;
    battle.summary.endFrame = kChessBattleFrameLimit;
    std::vector<ChessSemanticEvent> events;

    ChessProgressionRules::applyBattleResult(state, *content, random, battle, events);

    CHECK(state.phase == ChessSessionPhase::Management);
    CHECK(state.fight == 0);
    CHECK(state.lastBattleOutcome == Battle::BattleOutcome::Timeout);
    CHECK(random.checkpointPreparation() == prepared.preparationCheckpoint);
}

TEST_CASE("battle transition advances incrementally and journals only at the boundary", "[chess][session][battle][incremental]")
{
    ChessGameSession session(managementContent(), 101);
    REQUIRE(session.submitAndDrain(buySlot(0)).accepted);
    REQUIRE(session.submitAndDrain(buySlot(1)).accepted);
    ChessAction deploy;
    deploy.type = ChessActionType::SetDeployment;
    for (const auto& [id, piece] : session.state().roster)
    {
        deploy.chessInstanceIds.push_back(id);
    }
    REQUIRE(session.submitAndDrain(deploy).accepted);
    ChessAction prepare;
    prepare.type = ChessActionType::PrepareBattle;
    REQUIRE(session.submitAndDrain(prepare).accepted);
    const auto journalSizeBeforeBattle = session.journal().decisions().size();
    ChessSaveStore saves;
    REQUIRE(saves.save("prepared", session) == ChessCheckpointError::None);

    ChessAction start;
    start.type = ChessActionType::StartBattle;
    const auto begun = session.beginAction(start);

    REQUIRE(begun.accepted);
    CHECK(begun.transitionPending);
    CHECK(session.transitionPending());
    CHECK(session.state().phase == ChessSessionPhase::BattleResolution);
    CHECK(session.journal().decisions().size() == journalSizeBeforeBattle);
    REQUIRE(session.pendingBattleInitialization());
    REQUIRE(session.pendingBattleRuntime());
    CHECK_FALSE(session.exportReplay());
    CHECK(saves.save("pending", session) == ChessCheckpointError::UnstableBoundary);
    ChessTimelineReplacement replacement;
    CHECK(saves.load("prepared", session, replacement) == ChessCheckpointError::UnstableBoundary);
    CHECK(session.transitionPending());
    CHECK(session.journal().decisions().size() == journalSizeBeforeBattle);

    ChessAction lock;
    lock.type = ChessActionType::SetShopLocked;
    const auto rejected = session.beginAction(lock);
    CHECK_FALSE(rejected.accepted);
    CHECK(rejected.error == ChessRuleErrorCode::TransitionPending);
    CHECK(session.journal().decisions().size() == journalSizeBeforeBattle);

    const auto firstFrame = session.advanceAutomatic(1);
    CHECK(firstFrame.framesAdvanced == 1);
    REQUIRE(firstFrame.frames.size() == 1);
    CHECK_FALSE(firstFrame.completedAction.has_value());
    CHECK(session.transitionPending());

    std::optional<ChessActionResult> completed;
    while (!completed)
    {
        completed = session.advanceAutomatic(1).completedAction;
    }
    REQUIRE(completed->accepted);
    CHECK_FALSE(completed->transitionPending);
    CHECK_FALSE(session.transitionPending());
    CHECK(session.journal().decisions().size() == journalSizeBeforeBattle + 1);
    CHECK(completed->replaySequence == session.journal().decisions().size());
}
