#include "ChessGameSessionTestHelpers.h"
#include "ChessBattlePlanner.h"
#include "ChessRewardRules.h"
#include "ChessProgressionRules.h"
#include "ChessPreparationModel.h"
#include "ChessGameQueries.h"
#include "ChessReplayVerifier.h"
#include "ChessSessionCheckpoint.h"
#include "ChessPvp.h"
#include "ChessStandaloneBattle.h"
#include "ChessBattleResultModel.h"
#include "ChessPreparedBattleAnalysis.h"
#include "ChessJsonCodec.h"
#include "ChessCharacterPresentation.h"
#include "BattleSceneUnitStore.h"
#include "BattleSetupFactory.h"
#include "BattleStarStats.h"
#include "battle/BattleDamageSystem.h"

#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>

using namespace KysChess;

namespace
{
std::shared_ptr<const ChessGameContent> talentContent(int luckPerRefresh = 1, bool conversionFixture = false)
{
    ChessGameContentData data;
    data.difficulty = Difficulty::Hard;
    // 測試自有天賦數值，不讀取頂層設定檔。
    data.balance.initialMoney = 1000;
    data.balance.shopSlotCount = 6;
    data.balance.banBaseCount = 2;
    data.balance.legendaryShop = {.unlockFight = 5, .price = 40};
    data.balance.availableTalents.assign(
        kChessTalentIds.begin(),
        kChessTalentIds.end());
    data.balance.talents.insert_or_assign(
        ChessTalentId::DivineArms,
        ChessTalentDefinition{.description = "測試神兵", .legendaryShop = true});
    data.balance.talents.insert_or_assign(
        ChessTalentId::LateBloomer,
        ChessTalentDefinition{.description = "測試晚成", .evolutionWins = 30,
            .evolutionWarningBattles = 35, .evolutionStatusShields = {810, 410, 210, 0, 0}});
    data.balance.talents.insert_or_assign(
        ChessTalentId::Gambler,
        ChessTalentDefinition{
            .description = "測試賭徒",
            .openingBans = 3,
            .banMinTier = 1,
            .banMaxTier = 2,
            .luckLastFight = 20,
            .luckMinTier = 1,
            .luckMaxTier = 3,
            .luckPerRefresh = luckPerRefresh,
            .luckChancePerStack = 15,
            .luckStackCap = 5,
            .luckSurvivalHp = 30,
            .luckInvincibleFrames = 60,
        });
    data.balance.talents.insert_or_assign(
        ChessTalentId::Backbone,
        ChessTalentDefinition{
            .description = "測試中堅",
            .targetTier = 3,
            .backbonePowerOffsets = {{
                {7, 18},
                {3, 8},
                {0, 0},
                {-4, -15},
                {-11, -70},
            }},
            .mpPerExtraStar = 15,
            .strengtheningChargesPerExtraStar = 2,
            .strengtheningDamagePercent = 37,
            .extraStarCap = 2,
            .guaranteeStar = 2,
            .guaranteeCount = 1,
        });
    data.balance.playerEquipmentRewards = {{35, 2, 2, 4, 1}, {40, 3, 2, 4, 1}};
    data.balance.talentEquipmentRewards[ChessTalentId::DivineArms] = {{30, 4, 2, 4, 3}};
    data.balance.talents.emplace(ChessTalentId::Alliance, ChessTalentDefinition{
        .description = "測試合縱", .selectedComboBonus = 1,
        .reducedThresholdMinimum = 6, .thresholdReduction = 1});
    for (int tier = 1; tier <= 5; ++tier)
        for (int number = 0; number < 8; ++number)
        {
            ChessRoleDefinition role;
            role.ID = tier * 100 + number;
            role.Cost = tier;
            role.Name = std::to_string(role.ID);
            role.MaxHP = 200;
            role.MaxMP = 100;
            role.Attack = 40;
            Test::enableFastTestBattle(data, role);
            data.roles.emplace(role.ID, role);
            data.poolRoleIds.push_back(role.ID);
        }
    for (int tier = 1; tier <= 4; ++tier)
        for (int number = 0; number < 8; ++number)
            data.equipment.push_back({tier * 100 + number, tier, 0});
    for (int id = 0; id < 4; ++id)
    {
        ComboDef combo;
        combo.id = id;
        combo.name = std::format("結盟測試{}", id);
        combo.memberRoleIds = {100, 101, 102, 103, 104, 105, 106, 107};
        combo.isAntiCombo = id == 2;
        combo.isNpcOnly = id == 3;
        for (int count : {2, 4, 6, 8}) combo.thresholds.push_back({count, std::to_string(count)});
        if (id == 0)
        {
            EffectRule rule;
            rule.event = EffectEvent::BattleInitialized;
            ModifyAttributeAction effect;
            effect.attribute = BattleAttribute::Attack;
            effect.amount.flat = 17;
            effect.operation = AttributeOperation::FlatAdd;
            rule.actions.push_back({EffectActionValue{effect}});
            combo.thresholds.back().rules.push_back(std::move(rule));
        }
        data.combos.push_back(std::move(combo));
    }
    ChessBattleMapDefinition map;
    map.id = 6;
    map.battlefieldId = 7;
    map.teammateRoleIds = std::vector<int>(10, -1);
    map.enemyRoleIds = std::vector<int>(20, -1);
    for (int index = 0; index < 10; ++index)
    {
        map.teammateX.push_back(20 + index);
        map.teammateY.push_back(20);
    }
    for (int index = 0; index < 20; ++index)
    {
        map.enemyX.push_back(40 - index);
        map.enemyY.push_back(40);
    }
    data.battleMaps.emplace(map.id, std::move(map));
    if (conversionFixture)
    {
        data.poolRoleIds = {100, 101, 300, 400, 500};
        data.balance.minBattleSize = 3;
        data.balance.enemyTable = {{{5, 1}}};
        for (auto& weights : data.balance.shopWeights) weights = {1, 0, 40, 2, 40};
        Test::addCampaignTestMaps(data);
        data.battleMaps.emplace(ChessPvpMapLayout::BattleId, ChessBattleMapDefinition{
            .id = ChessPvpMapLayout::BattleId, .battlefieldId = ChessPvpMapLayout::BattlefieldId});
        ChessBattlefieldDefinition arena;
        arena.id = ChessPvpMapLayout::BattlefieldId;
        arena.layers.assign(2 * 64 * 64, 0);
        data.battlefields.emplace(arena.id, std::move(arena));
        auto secondMagic = data.magics.at(1);
        secondMagic.ID = 2;
        secondMagic.Name = "測試絕招";
        data.magics.emplace(secondMagic.ID, std::move(secondMagic));
        auto& sourcePeer = data.roles.at(101);
        sourcePeer.MaxHP = 203;
        sourcePeer.Attack = 51;
        sourcePeer.Defence = 8;
        sourcePeer.Speed = 119;
        auto& target = data.roles.at(300);
        target.MaxHP = 400;
        target.Attack = 100;
        target.Defence = 60;
        target.Speed = 80;
        data.roles.at(500).Defence = 20;
        for (int star = 1; star <= 3; ++star)
        {
            const int slot = RoleSave::getMagicSlotStart(star);
            data.roles.at(500).MagicPower[slot] = 59 + star;
            data.roles.at(500).MagicID[slot + 1] = 0;
            data.roles.at(100).MagicID[slot] = 2;
            data.roles.at(100).MagicPower[slot] = 88 + 2 * star;
            data.roles.at(100).MagicPower[slot + 1] = 39 + star;
        }
        EffectRule rule;
        rule.event = EffectEvent::BattleInitialized;
        ModifyAttributeAction effect;
        effect.attribute = BattleAttribute::Attack;
        effect.amount.flat = 17;
        effect.operation = AttributeOperation::FlatAdd;
        rule.actions.push_back({EffectActionValue{effect}});
        data.combos.push_back({.id = 4, .name = "獨行", .memberRoleIds = {400, 500},
            .thresholds = {{1, "獨行", {rule}, {BattleMapChoiceRule{}}}}, .isAntiCombo = true});
        BalanceConfig::ChallengeDef challenge;
        challenge.name = "測試中堅遠征";
        challenge.enemies = {{500, 1}};
        using RewardType = BalanceConfig::ChallengeRewardType;
        challenge.rewards = {{RewardType::GetPiece, 2}, {RewardType::GetPiece, 3},
            {RewardType::StarUp1to2, 2}, {RewardType::StarUp1to2, 3},
            {RewardType::StarUp2to3, 2}, {RewardType::StarUp2to3, 3}};
        data.balance.challenges.push_back(std::move(challenge));
    }
    return std::make_shared<const ChessGameContent>(std::move(data));
}

std::shared_ptr<const ChessGameContent> backboneConversionContent()
{
    return talentContent(1, true);
}

ChessAction chooseReward(std::string id)
{
    return {.type = ChessActionType::ChooseReward, .rewardId = std::move(id)};
}

ChessAction action(ChessActionType type) { return {.type = type}; }
int eventCount(const std::vector<ChessSemanticEvent>& events, ChessSemanticEventType type)
{
    return static_cast<int>(std::ranges::count(events, type, &ChessSemanticEvent::type));
}
}

TEST_CASE("alliance opening choice is mandatory free and survives checkpoint replay", "[chess][talent][alliance][replay]")
{
    const auto content = talentContent();
    ChessGameSession session(content, 51, {.talent = ChessTalentId::Alliance});
    ChessGameSession ordinary(content, 51);
    REQUIRE(session.state().phase == ChessSessionPhase::RewardChoice);
    REQUIRE(session.state().pendingRewards.front().kind == ChessRewardKind::Synergy);
    REQUIRE(session.state().pendingRewards.front().options.size() == 2);
    CHECK(session.state().shop == ordinary.state().shop);
    CHECK(session.random().state() == ordinary.random().state());
    const auto money = session.state().money;
    const auto legal = session.legalActions();
    REQUIRE(legal.size() == 1);
    CHECK(legal.front().type == ChessActionType::ChooseReward);
    CHECK_FALSE(session.submitAndDrain(Test::buySlot(0)).accepted);
    CHECK_FALSE(session.submitAndDrain({.type = ChessActionType::ChooseReward, .rewardId = "synergy:2"}).accepted);
    CHECK_FALSE(session.submitAndDrain({.type = ChessActionType::ChooseReward, .rewardId = "synergy:3"}).accepted);
    CHECK_FALSE(ProtocolDetail::inspectComboDto(session, "結盟測試3", ProtocolDetail::ComboInspectionDetail::Full));
    CHECK_FALSE(ProtocolDetail::inspectCatalogDto(session,
        {.combo_names = {"結盟測試3"}}, ProtocolDetail::CatalogDetail::Full));
    CHECK(std::ranges::none_of(session.observe().combos, [](const auto& combo) { return combo.comboId == 3; }));
    auto checkpoint = ChessSessionCheckpoint::capture(session, 1);
    ChessCheckpointError error;
    auto parsed = ChessSessionCheckpoint::parseJson(checkpoint.serializeJson(), error);
    REQUIRE(parsed);
    ChessGameSession restored(content, 52);
    REQUIRE(parsed->restore(restored) == ChessCheckpointError::None);
    const ChessAction choose{.type = ChessActionType::ChooseReward, .rewardId = "synergy:0"};
    const auto chosen = session.submitAndDrain(choose);
    REQUIRE(chosen.accepted);
    CHECK(eventCount(chosen.events, ChessSemanticEventType::TalentComboChosen) == 1);
    REQUIRE(restored.submitAndDrain(choose).accepted);
    CHECK(restored.state() == session.state());
    CHECK(session.state().phase == ChessSessionPhase::Management);
    CHECK(session.state().selectedTalentComboId == 0);
    CHECK(session.state().money == money);
    CHECK_FALSE(session.submitAndDrain(choose).accepted);
    const auto progress = evaluateChessComboProgress(session.state(), *content, content->combos()[0]);
    CHECK(progress.physicalCount == 0);
    CHECK(progress.effectiveCount == 1);
    CHECK(formatChessComboProgressCount(progress) == "0+1/2");
    CHECK(session.observe().combos[0].requiredCounts == std::vector<int>{2, 4, 5, 7});
    const auto dto = ProtocolDetail::observationDto(session.observe(), *content,
        ProtocolDetail::ObservationDetail::Full);
    REQUIRE(dto.talent_synergy);
    CHECK(dto.talent_synergy->id == 0);
    REQUIRE(dto.combos.size() == 1);
    CHECK(dto.combos.front().physical_count == 0);
    CHECK(dto.combos.front().effective_count == 1);
    const auto inspected = ProtocolDetail::inspectComboDto(session, "結盟測試0", ProtocolDetail::ComboInspectionDetail::Full);
    REQUIRE(inspected);
    CHECK(inspected->thresholds->back().required_count == 7);
    checkpoint = ChessSessionCheckpoint::capture(session, 2);
    parsed = ChessSessionCheckpoint::parseJson(checkpoint.serializeJson(), error);
    REQUIRE(parsed);
    REQUIRE(parsed->restore(restored) == ChessCheckpointError::None);
    CHECK(restored.state() == session.state());
    CHECK(ChessReplayVerifier::verify(content, *session.exportReplay()).valid);
    auto changed = session.state();
    changed.selectedTalentComboId = 1;
    CHECK(chessStateHash(changed, session.random()) != chessStateHash(session.state(), session.random()));
    checkpoint.state.selectedTalentComboId = 2;
    CHECK(checkpoint.restore(restored) == ChessCheckpointError::UnrepresentableSnapshot);
}

TEST_CASE("alliance lowers high thresholds for all synergies and stacks only the chosen bonus", "[chess][talent][alliance]")
{
    const auto content = talentContent();
    ChessSessionState state;
    state.talent = ChessTalentId::Alliance;
    state.selectedTalentComboId = 0;
    for (int count = 0; count <= 8; ++count)
    {
        if (count > 0) state.roster.emplace(count, ChessSessionPiece{count, 99 + count, 1, true});
        const auto all = evaluateChessComboProgresses(state, *content);
        for (int id : {0, 1})
        {
            const auto& progress = all[id];
            CHECK(progress.requiredCounts == std::vector<int>{2, 4, 5, 7});
            CHECK(progress.physicalCount == count);
            CHECK(progress.effectiveCount == count + (id == 0 ? 1 : 0));
            int expected = -1;
            for (int index = 0; index < 4; ++index)
                if (progress.effectiveCount >= progress.requiredCounts[index]) expected = index;
            CHECK(progress.activeThresholdIndex == expected);
            CHECK(evaluateChessComboProgress(state, *content, content->combos()[id]).activeThresholdIndex == expected);
        }
        CHECK(all[2].effectiveCount == (count > 0 ? 1 : 0));
        CHECK(all[2].requiredCounts == std::vector<int>{2, 4, 6, 8});
    }
    state.talent = ChessTalentId::DivineArms;
    const auto ordinary = evaluateChessComboProgresses(state, *content);
    CHECK(ordinary[0].effectiveCount == 8);
    CHECK(ordinary[0].requiredCounts == std::vector<int>{2, 4, 6, 8});
}

TEST_CASE("alliance configurable bonuses combine with equipment and stars without extra bodies", "[chess][talent][alliance]")
{
    const std::vector<ChessComboResolverUnit> units{{10, 2, 1, -1, -1, 1}, {20, 1, 2, 50, -1, 2},
        {20, 1, 2, 50, -1, 3}};
    const std::vector<ChessComboResolverEquipmentRule> equipment{{50, {}, {"測試"}}};
    const std::vector<ChessComboResolverDefinition> definitions{{0, "測試", {10}, {3, 5, 7}, false, true}};
    const auto resolved = resolveChessCombos(units, equipment, definitions, {0, 1, 5, 2});
    REQUIRE(resolved.size() == 1);
    CHECK(resolved[0].physicalMemberCount == 2);
    CHECK(resolved[0].effectiveMemberCount == 4);
    CHECK(resolved[0].requiredCounts == std::vector<int>{3, 3, 5});
    CHECK(resolved[0].activeThresholdIndex == 1);
    CHECK(resolved[0].contributions.size() == 2);
}

TEST_CASE("alliance campaign challenge and PvP battles preserve team scoped synergy rules", "[chess][talent][alliance][battle][pvp]")
{
    const auto content = talentContent();
    ChessGameSession session(content, 88, {.talent = ChessTalentId::Alliance});
    REQUIRE(session.submitAndDrain({.type = ChessActionType::ChooseReward, .rewardId = "synergy:0"}).accepted);
    auto checkpoint = ChessSessionCheckpoint::capture(session, 1);
    for (int id = 1; id <= 6; ++id)
        checkpoint.state.roster.emplace(id, ChessSessionPiece{id, 99 + id, 1, true});
    checkpoint.state.nextChessInstanceId = 7;
    ChessManagementRules::maintainFormation(checkpoint.state);
    REQUIRE(checkpoint.restore(session) == ChessCheckpointError::None);
    const auto& state = session.state();
    ChessRunRandom random(8);
    BalanceConfig::ChallengeDef challenge;
    challenge.name = "合縱測試";
    challenge.enemies = {{100, 1}, {101, 1}, {102, 1}, {103, 1}, {104, 1}, {105, 1}};
    for (const auto& battle : {ChessBattlePlanner::prepareCampaign(state, *content, random),
        ChessBattlePlanner::prepareChallenge(state, *content, random, challenge)})
    {
        CHECK(battle.comboModifiersByTeam[0] == (ChessComboModifiers{0, 1, 6, 1}));
        CHECK(battle.comboModifiersByTeam[1] == ChessComboModifiers{});
        const auto setup = BattleSetupFactory::build(battle, *content, kChessBattleFrameLimit).setup;
        const auto allies = Battle::resolveBattleSetupCombos(setup.allyRoster, setup);
        CHECK(allies[0].effectiveMemberCount == 7);
        CHECK(allies[0].activeThresholdIndex == 3);
        CHECK(allies[1].activeThresholdIndex == 2);
        const auto enemies = Battle::resolveBattleSetupCombos(setup.enemyRoster, setup);
        CHECK(enemies[0].requiredCounts == std::vector<int>{2, 4, 6, 8});
        const auto analysis = analyzePreparedChessBattle(battle, *content, kChessBattleFrameLimit);
        REQUIRE_FALSE(analysis.allySynergies.empty());
        CHECK(analysis.allySynergies[0].thresholds.back().requiredCount == 7);
        for (const auto& unit : analysis.units)
        {
            REQUIRE(unit.initializedStatDelta);
            CHECK(unit.initializedStatDelta->attack == (unit.team == 0 ? 17 : 0));
        }
    }
    const auto composition = extractChessPvpComposition(session);
    CHECK(composition.talent == session.state().talent);
    CHECK(composition.comboModifiers == (ChessComboModifiers{0, 1, 6, 1}));
    const auto team = chessStandaloneBattleTeam(composition);
    CHECK(team.comboModifiers == composition.comboModifiers);
    ChessStandaloneBattleRequest request;
    request.teams = {team, team};
    request.teams[1].comboModifiers.selectedComboId = 1;
    std::string error;
    const auto built = ChessStandaloneBattle::prepare(content, request, error);
    REQUIRE(built);
    const auto setup = BattleSetupFactory::build(built->preparedBattle, *content, kChessBattleFrameLimit).setup;
    CHECK(Battle::resolveBattleSetupCombos(setup.allyRoster, setup)[0].activeThresholdIndex == 3);
    CHECK(Battle::resolveBattleSetupCombos(setup.enemyRoster, setup)[0].activeThresholdIndex == 2);
    CHECK(Battle::resolveBattleSetupCombos(setup.enemyRoster, setup)[1].activeThresholdIndex == 3);
}

TEST_CASE("talent identity round trips checkpoints replay headers and hashes", "[chess][talent][replay]")
{
    const auto content = talentContent();
    for (auto talent : kChessTalentIds)
    {
        ChessGameSession session(content, 9, {.talent = talent});
        CHECK(session.state().talent == talent);
        CHECK(session.observe().talent == talent);
        const auto checkpoint = ChessSessionCheckpoint::capture(session, 1, "天賦");
        ChessCheckpointError error;
        const auto decoded = ChessSessionCheckpoint::parseJson(checkpoint.serializeJson(), error);
        REQUIRE(decoded);
        ChessGameSession restored(content, 10);
        REQUIRE(decoded->restore(restored) == ChessCheckpointError::None);
        CHECK(restored.state() == session.state());
        CHECK(restored.random().state() == session.random().state());
        const auto replay = session.exportReplay();
        REQUIRE(replay);
        CHECK(replay->header.talent == talent);
        CHECK(ChessReplayVerifier::verify(content, *replay).valid);
        auto changed = session.state();
        changed.shopGuarantees = {301, 302};
        const auto first = chessStateHash(changed, session.random());
        changed.shopGuarantees = {302, 301};
        CHECK(chessStateHash(changed, session.random()) != first);
        changed.roster.emplace(1, ChessSessionPiece{1, 100});
        const auto beforeLuck = chessStateHash(changed, session.random());
        changed.roster.at(1).luckStacks = 1;
        CHECK(chessStateHash(changed, session.random()) != beforeLuck);
    }
}

TEST_CASE("session rejects talents unavailable in its content", "[chess][talent]")
{
    const auto content = Test::managementContent(10, Difficulty::Easy);
    const ChessSessionOptions options{.talent = ChessTalentId::Gambler};
    REQUIRE_FALSE(content->balance().allowsTalent(*options.talent));
    CHECK_THROWS_AS(std::make_unique<ChessGameSession>(content, 1, options), std::invalid_argument);
}

TEST_CASE("opening bans preserve first shop until finished then refresh once", "[chess][talent][gambler]")
{
    const auto content = talentContent();
    ChessGameSession gambler(content, 21, {.talent = ChessTalentId::Gambler});
    ChessGameSession ordinary(content, 21);
    CHECK(gambler.state().shop == ordinary.state().shop);
    CHECK(gambler.random().streamState(ChessRngStream::Shop) == ordinary.random().streamState(ChessRngStream::Shop));
    CHECK(gambler.state().phase == ChessSessionPhase::RewardChoice);
    REQUIRE_FALSE(gambler.state().pendingRewards.empty());
    CHECK(gambler.state().pendingRewards.front().parameter == 3);
    CHECK_FALSE(gambler.submitAndDrain(Test::buySlot(0)).accepted);
    for (const auto& option : gambler.state().pendingRewards.front().options)
        CHECK(content->role(option.value)->Cost <= 2);
    const auto before = gambler.random().streamState(ChessRngStream::Shop);
    ChessAction ban{.type = ChessActionType::AddBan, .roleId = 100};
    REQUIRE(gambler.submitAndDrain(ban).accepted);
    CHECK(gambler.random().streamState(ChessRngStream::Shop) == before);
    const auto skipped = gambler.submitAndDrain(action(ChessActionType::SkipForcedBans));
    REQUIRE(skipped.accepted);
    CHECK(eventCount(skipped.events, ChessSemanticEventType::OpeningTalentShopRefreshed) == 1);
    CHECK(gambler.state().selectedForcedBanCount == 1);
    CHECK(gambler.observe().maximumBanCount == 3);
    CHECK(gambler.state().phase == ChessSessionPhase::Management);
    CHECK_FALSE(std::ranges::contains(gambler.state().shop, 100, &ChessSessionShopSlot::roleId));
    CHECK(gambler.random().streamState(ChessRngStream::TalentManagement).rawDrawCount == 0);
    ChessGameSession skippedAll(content, 21, {.talent = ChessTalentId::Gambler});
    REQUIRE(skippedAll.submitAndDrain(action(ChessActionType::SkipForcedBans)).accepted);
    CHECK(skippedAll.state().shop == ordinary.state().shop);
    CHECK(skippedAll.random().streamState(ChessRngStream::Shop) == before);
}

TEST_CASE("paid refresh luck cutoff eligibility inheritance and isolated RNG", "[chess][talent][gambler]")
{
    const auto content = talentContent();
    ChessSessionState state;
    state.talent = ChessTalentId::Gambler;
    state.money = 100;
    state.fight = content->balance().talent(state.talent).luckLastFight - 1;
    state.roster.emplace(1, ChessSessionPiece{1, 300, 1, true});
    state.roster.emplace(2, ChessSessionPiece{2, 300, 1, false});
    state.roster.emplace(3, ChessSessionPiece{3, 400, 1, false});
    state.nextChessInstanceId = 4;
    ChessRunRandom random(5), baseline(5);
    std::vector<ChessSemanticEvent> events;
    auto ordinary = state;
    ordinary.talent = ChessTalentId::DivineArms;
    ChessManagementRules::apply(state, *content, random, action(ChessActionType::RefreshShop), events);
    ChessManagementRules::apply(ordinary, *content, baseline, action(ChessActionType::RefreshShop), events);
    CHECK(state.roster.at(1).luckStacks == 1);
    CHECK(state.roster.at(2).luckStacks == 0);
    CHECK(state.roster.at(3).luckStacks == 0);
    CHECK(random.streamState(ChessRngStream::Shop) == baseline.streamState(ChessRngStream::Shop));
    const auto talentRng = random.streamState(ChessRngStream::TalentManagement);
    state.fight = content->balance().talent(state.talent).luckLastFight;
    ChessManagementRules::apply(state, *content, random, action(ChessActionType::RefreshShop), events);
    CHECK(random.streamState(ChessRngStream::TalentManagement) == talentRng);
    state.fight = content->balance().talent(state.talent).luckLastFight - 1;
    state.freeShopRefreshAvailable = true;
    ChessManagementRules::apply(state, *content, random, action(ChessActionType::RefreshShop), events);
    CHECK(random.streamState(ChessRngStream::TalentManagement) == talentRng);
    state.roster.at(1).luckStacks = 2;
    state.roster.at(2).luckStacks = 4;
    ChessManagementRules::grantPiece(state, *content, 300, events);
    const auto merged = std::ranges::find_if(state.roster, [](const auto& entry) { return entry.second.roleId == 300; });
    REQUIRE(merged != state.roster.end());
    CHECK(merged->second.star == 2);
    CHECK(merged->second.luckStacks == 5);
    ChessManagementRules::apply(state, *content, random,
        {.type = ChessActionType::SellChess, .chessInstanceId = merged->first}, events);
    CHECK(state.roster.size() == 1);
    CHECK(content->balance().talent(state.talent).luckChance(100) == 75);
}

TEST_CASE("paid refresh prioritizes deployed uncapped pieces and stops at the stack cap", "[chess][talent][gambler]")
{
    const auto content = talentContent(3);
    const auto& talent = content->balance().talent(ChessTalentId::Gambler);
    ChessSessionState state;
    state.talent = ChessTalentId::Gambler;
    state.money = 100;
    state.roster.emplace(1, ChessSessionPiece{1, 100, 1, true});
    state.roster.emplace(2, ChessSessionPiece{2, 200, 1, true});
    state.roster.emplace(3, ChessSessionPiece{3, 300, 1, false});
    state.roster.emplace(4, ChessSessionPiece{4, 400, 1, true});
    state.roster.at(1).luckStacks = talent.luckStackCap;
    state.roster.at(2).luckStacks = talent.luckStackCap - 1;
    ChessRunRandom random(5);
    std::vector<ChessSemanticEvent> events;
    const auto refresh = [&] {
        events.clear();
        ChessManagementRules::apply(state, *content, random, action(ChessActionType::RefreshShop), events);
    };
    refresh();
    CHECK(state.roster.at(1).luckStacks == talent.luckStackCap);
    CHECK(state.roster.at(2).luckStacks == talent.luckStackCap);
    CHECK(state.roster.at(3).luckStacks == 0);
    const auto granted = std::ranges::find(events, ChessSemanticEventType::LuckGranted, &ChessSemanticEvent::type);
    REQUIRE(granted != events.end());
    CHECK(granted->value == 1);
    refresh();
    CHECK(state.roster.at(3).luckStacks == 3);
    refresh();
    CHECK(state.roster.at(3).luckStacks == talent.luckStackCap);
    const auto talentRng = random.streamState(ChessRngStream::TalentManagement);
    refresh();
    CHECK(eventCount(events, ChessSemanticEventType::LuckGranted) == 0);
    CHECK(random.streamState(ChessRngStream::TalentManagement) == talentRng);
    CHECK(state.roster.at(4).luckStacks == 0);
}

TEST_CASE("gambler checkpoint preserves invested luck and deterministic continuation", "[chess][talent][replay]")
{
    const auto content = talentContent();
    ChessGameSession session(content, 19, {.talent = ChessTalentId::Gambler});
    REQUIRE(session.submitAndDrain({.type = ChessActionType::AddBan, .roleId = 100}).accepted);
    auto checkpoint = ChessSessionCheckpoint::capture(session, 1, "開局禁棋中");
    ChessCheckpointError error;
    auto parsed = ChessSessionCheckpoint::parseJson(checkpoint.serializeJson(), error);
    REQUIRE(parsed);
    ChessGameSession restored(content, 20, {.talent = ChessTalentId::Gambler});
    REQUIRE(parsed->restore(restored) == ChessCheckpointError::None);
    REQUIRE(session.submitAndDrain(action(ChessActionType::SkipForcedBans)).accepted);
    REQUIRE(restored.submitAndDrain(action(ChessActionType::SkipForcedBans)).accepted);
    CHECK(restored.state() == session.state());
    REQUIRE(session.submitAndDrain(Test::buySlot(0)).accepted);
    for (int i = 0; i < 4; ++i)
        REQUIRE(session.submitAndDrain(action(ChessActionType::RefreshShop)).accepted);
    REQUIRE(session.state().roster.size() == 1);
    CHECK(session.state().roster.begin()->second.luckStacks == 4);
    checkpoint = ChessSessionCheckpoint::capture(session, 2, "賭運累積後");
    parsed = ChessSessionCheckpoint::parseJson(checkpoint.serializeJson(), error);
    REQUIRE(parsed);
    REQUIRE(parsed->restore(restored) == ChessCheckpointError::None);
    REQUIRE(session.submitAndDrain(action(ChessActionType::RefreshShop)).accepted);
    REQUIRE(restored.submitAndDrain(action(ChessActionType::RefreshShop)).accepted);
    CHECK(restored.state() == session.state());
    CHECK(restored.random().state() == session.random().state());
    const auto replay = restored.exportReplay();
    REQUIRE(replay);
    CHECK(ChessReplayVerifier::verify(content, *replay).valid);
}

TEST_CASE("backbone grants follow star milestones and preserve six shop draws", "[chess][talent][backbone]")
{
    const auto content = talentContent();
    ChessSessionState state;
    state.talent = ChessTalentId::Backbone;
    state.money = 100;
    std::vector<ChessSemanticEvent> events;
    const int id = ChessManagementRules::grantPiece(state, *content, 300, events);
    ChessManagementRules::upgradePiece(state, *content, id, 2, events);
    REQUIRE(state.shopGuarantees == std::vector<int>{300});
    CHECK(state.shop.empty());
    for (int i = 1; i <= 7; ++i) ChessManagementRules::grantPiece(state, *content, 300 + i, events, 0, 2);
    CHECK(state.shopGuarantees.size() == 8);
    auto ordinary = state;
    ordinary.shopGuarantees.clear();
    ChessRunRandom random(8), baseline(8);
    ChessManagementRules::refreshShop(state, *content, random, &events);
    ChessManagementRules::refreshShop(ordinary, *content, baseline);
    REQUIRE(state.shop.size() == 6);
    for (int i = 0; i < 6; ++i) CHECK(state.shop[i].roleId == 300 + i);
    CHECK(state.shopGuarantees == std::vector<int>{306, 307});
    CHECK(random.streamState(ChessRngStream::Shop) == baseline.streamState(ChessRngStream::Shop));
    CHECK(ChessManagementRules::pieceValue(state, *content, state.shop[0].roleId, 1) == 3);
    ChessManagementRules::refreshShop(state, *content, random, &events);
    CHECK(state.shopGuarantees.empty());
    CHECK(state.shop[0].roleId == 306);
    CHECK(state.shop[1].roleId == 307);
}

TEST_CASE("backbone suppresses guarantees after full chain reaches three stars", "[chess][talent][backbone]")
{
    const auto content = talentContent();
    ChessSessionState state;
    state.talent = ChessTalentId::Backbone;
    std::vector<ChessSemanticEvent> events;
    for (int i = 0; i < 8; ++i) ChessManagementRules::grantPiece(state, *content, 300, events);
    REQUIRE(state.shopGuarantees.size() == 2);
    events.clear();
    ChessManagementRules::grantPiece(state, *content, 300, events);
    REQUIRE(state.roster.size() == 1);
    CHECK(state.roster.begin()->second.star == 3);
    CHECK(state.shopGuarantees.empty());
    CHECK(eventCount(events, ChessSemanticEventType::ShopGuaranteeQueued) == 0);
    CHECK(eventCount(events, ChessSemanticEventType::ShopGuaranteeCancelled) == 2);
}

TEST_CASE("backbone opening and refresh are deterministic through saves and replay", "[chess][talent][backbone][replay]")
{
    const auto content = backboneConversionContent();
    int convertedRoleId;
    SECTION("one to three") { convertedRoleId = 100; }
    SECTION("five to three") { convertedRoleId = 500; }
    SECTION("keep printed tiers") { convertedRoleId = -1; }
    CAPTURE(convertedRoleId);

    constexpr std::uint64_t seed = 0x9385;
    ChessGameSession session(content, seed, {.talent = ChessTalentId::Backbone});
    const ChessRunRandom untouched(seed);
    REQUIRE(session.state().phase == ChessSessionPhase::RewardChoice);
    REQUIRE(session.state().pendingRewards.size() == 1);
    CHECK(session.state().pendingRewards.front().kind == ChessRewardKind::BackboneConversion);
    CHECK(session.state().shop.empty());
    CHECK(session.random().streamState(ChessRngStream::Shop) == untouched.streamState(ChessRngStream::Shop));
    CHECK_FALSE(session.submitAndDrain(chooseReward("backbone:300")).accepted);
    CHECK_FALSE(session.submitAndDrain(chooseReward("backbone:501")).accepted);
    const auto pendingDto = ProtocolDetail::observationDto(session.observe(), *content,
        ProtocolDetail::ObservationDetail::Full);
    REQUIRE(pendingDto.pending_reward->options);
    const auto& options = *pendingDto.pending_reward->options;
    CHECK(options.front().label == "維持原棋池");
    const auto five = std::ranges::find(options, "backbone:500", &ProtocolDetail::RewardOptionDto::id);
    REQUIRE(five != options.end());
    CHECK(five->cost == 3);
    CHECK(five->printed_cost == 5);
    CHECK(pendingDto.role_metadata_scope == "complete");
    REQUIRE(pendingDto.relevant_roles);
    CHECK(std::ranges::equal(*pendingDto.relevant_roles, std::array{100, 101, 400, 500},
        {}, &ProtocolDetail::RoleDto::role_id));
    const auto fiveMetadata = std::ranges::find(*pendingDto.relevant_roles, 500, &ProtocolDetail::RoleDto::role_id);
    REQUIRE(fiveMetadata != pendingDto.relevant_roles->end());
    CHECK(fiveMetadata->cost == 5);
    CHECK(fiveMetadata->abilities.size() == 2);

    ChessGameSession restored(content, 1);
    const auto reload = [&](const ChessGameSession& source, int revision) {
        const auto checkpoint = ChessSessionCheckpoint::capture(source, revision);
        ChessCheckpointError error;
        const auto parsed = ChessSessionCheckpoint::parseJson(checkpoint.serializeJson(), error);
        REQUIRE(parsed);
        REQUIRE(parsed->restore(restored) == ChessCheckpointError::None);
        CHECK(restored.state() == source.state());
        CHECK(restored.random().state() == source.random().state());
    };
    reload(session, 1);
    auto invalid = ChessSessionCheckpoint::capture(session, 1);
    invalid.state.shop.push_back({100, 1});
    CHECK(invalid.restore(restored) == ChessCheckpointError::UnrepresentableSnapshot);
    invalid = ChessSessionCheckpoint::capture(session, 1);
    auto altered = untouched;
    altered.nextRaw(ChessRngStream::Shop);
    invalid.random = altered.state();
    CHECK(invalid.restore(restored) == ChessCheckpointError::UnrepresentableSnapshot);
    invalid = ChessSessionCheckpoint::capture(session, 1);
    invalid.state.pendingRewards.clear();
    invalid.state.phase = ChessSessionPhase::Management;
    CHECK(invalid.restore(restored) == ChessCheckpointError::UnrepresentableSnapshot);

    const auto choose = chooseReward(convertedRoleId < 0 ? "backbone:keep" : std::format("backbone:{}", convertedRoleId));
    REQUIRE(session.submitAndDrain(choose).accepted);
    REQUIRE(restored.submitAndDrain(choose).accepted);
    CHECK_FALSE(session.submitAndDrain(choose).accepted);
    CHECK(session.state().phase == ChessSessionPhase::Management);
    CHECK(session.state().pendingRewards.empty());
    CHECK(session.state().roster.empty());
    CHECK(session.state().backboneConvertedRoleId == convertedRoleId);
    CHECK(session.state().shop == restored.state().shop);
    CHECK(session.random().state() == restored.random().state());
    const auto settledDto = ProtocolDetail::observationDto(session.observe(), *content,
        ProtocolDetail::ObservationDetail::Compact);
    if (convertedRoleId >= 0)
    {
        REQUIRE(settledDto.backbone_conversion);
        CHECK(settledDto.backbone_conversion->id == convertedRoleId);
        CHECK(settledDto.backbone_conversion->cost == 3);
    }
    else
    {
        CHECK_FALSE(settledDto.backbone_conversion);
    }
    const auto firstReplay = ChessReplayVerifier::audit(content, *session.exportReplay());
    REQUIRE(firstReplay.verification.valid);
    CHECK(firstReplay.reconstructedSession->state().shop == session.state().shop);
    CHECK(firstReplay.reconstructedSession->random().state() == session.random().state());
    reload(session, 2);

    invalid = ChessSessionCheckpoint::capture(session, 2);
    invalid.state.backboneConvertedRoleId = 300;
    CHECK(invalid.restore(restored) == ChessCheckpointError::UnrepresentableSnapshot);
    invalid = ChessSessionCheckpoint::capture(session, 2);
    REQUIRE_FALSE(invalid.state.shop.empty());
    invalid.state.shop.front().tier = 0;
    CHECK(invalid.restore(restored) == ChessCheckpointError::UnrepresentableSnapshot);

    REQUIRE(session.submitAndDrain(action(ChessActionType::RefreshShop)).accepted);
    REQUIRE(restored.submitAndDrain(action(ChessActionType::RefreshShop)).accepted);
    CHECK(restored.state().shop == session.state().shop);
    CHECK(restored.random().state() == session.random().state());
    const auto replay = ChessReplayVerifier::audit(content, *restored.exportReplay());
    REQUIRE(replay.verification.valid);
    CHECK(replay.reconstructedSession->state() == session.state());
    CHECK(replay.reconstructedSession->random().state() == session.random().state());
}

TEST_CASE("backbone prepared saves validate each side against its own tier", "[chess][talent][backbone][save]")
{
    const auto content = backboneConversionContent();
    ChessGameSession session(content, 121, {.talent = ChessTalentId::Backbone});
    REQUIRE(session.submitAndDrain(chooseReward("backbone:500")).accepted);
    auto setup = ChessSessionCheckpoint::capture(session, 1);
    setup.state.roster.emplace(1, ChessSessionPiece{1, 500, 1, true});
    setup.state.nextChessInstanceId = 2;
    ChessManagementRules::maintainFormation(setup.state);
    REQUIRE(setup.restore(session) == ChessCheckpointError::None);
    SECTION("campaign")
    {
        REQUIRE(session.submitAndDrain(action(ChessActionType::PrepareBattle)).accepted);
    }
    SECTION("expedition")
    {
        REQUIRE(session.submitAndDrain({.type = ChessActionType::StartChallenge,
            .challengeName = content->balance().challenges.front().name}).accepted);
    }
    auto prepared = ChessSessionCheckpoint::capture(session, 2);
    REQUIRE(prepared.state.preparedBattle->units.size() == 2);
    const auto& ally = prepared.state.preparedBattle->units.front();
    auto& enemy = prepared.state.preparedBattle->units.back();
    CHECK(ally.roleId == 500);
    CHECK(ally.tier == 3);
    CHECK(enemy.roleId == 500);
    CHECK(enemy.tier == 5);
    ChessGameSession restored(content, 1);
    ChessCheckpointError error;
    const auto decoded = ChessSessionCheckpoint::parseJson(prepared.serializeJson(), error);
    REQUIRE(decoded);
    REQUIRE(decoded->restore(restored) == ChessCheckpointError::None);
    CHECK(restored.state() == session.state());
    enemy.tier = 3;
    CHECK(prepared.restore(restored) == ChessCheckpointError::UnrepresentableSnapshot);
}

TEST_CASE("backbone shop, bans and expedition tier limits agree", "[chess][talent][backbone][shop][reward]")
{
    int roleId;
    SECTION("one to three") { roleId = 100; }
    SECTION("five to three") { roleId = 500; }
    const auto content = backboneConversionContent();
    ChessGameSession session(content, 88, {.talent = ChessTalentId::Backbone});
    REQUIRE(session.submitAndDrain(chooseReward(std::format("backbone:{}", roleId))).accepted);
    const auto& state = session.state();
    const auto shopOdds = queryChessShopOdds(state, *content, state.level);
    for (const auto& tier : shopOdds.tiers)
        CHECK(std::ranges::contains(tier.availableRoleIds, roleId) == (tier.tier == 3));
    auto rejected = state;
    rejected.rejectedRoleIds.insert(roleId);
    CHECK_FALSE(std::ranges::contains(ChessManagementRules::shopCandidatesForTier(rejected, *content, 3), roleId));
    CHECK(ChessManagementRules::pieceValue(state, *content, roleId, 1) == 3);
    CHECK(ChessManagementRules::pieceValue(state, *content, roleId, 2) == 9);

    auto scratch = state;
    std::vector<ChessSemanticEvent> events;
    ChessRewardRules::enqueueForcedBan(scratch, *content, 1, 2, events);
    REQUIRE(scratch.pendingRewards.size() == 1);
    CHECK_FALSE(std::ranges::contains(scratch.pendingRewards.front().options, roleId, &ChessRewardOption::value));
    scratch = state;
    ChessRewardRules::enqueueForcedBan(scratch, *content, 1, 3, events, 3);
    REQUIRE(scratch.pendingRewards.size() == 1);
    CHECK(std::ranges::contains(scratch.pendingRewards.front().options, roleId, &ChessRewardOption::value));

    using RewardType = BalanceConfig::ChallengeRewardType;
    const auto& challenge = content->balance().challenges.front();
    const auto expectExpeditionChoice = [&](RewardType type, int maximumTier, int value, int star) {
        auto rewardState = state;
        if (star > 0)
            rewardState.roster.emplace(1, ChessSessionPiece{1, roleId, star});
        ChessRewardRules::enqueueChallengeReward(rewardState, *content, challenge, events);
        REQUIRE(rewardState.pendingRewards.size() == 1);
        const auto outer = std::ranges::find_if(rewardState.pendingRewards.front().options, [&](const auto& option) {
            return option.value == static_cast<int>(type) && option.value2 == maximumTier;
        });
        if (star > 0 && maximumTier < 3)
        {
            CHECK(outer == rewardState.pendingRewards.front().options.end());
            return;
        }
        REQUIRE(outer != rewardState.pendingRewards.front().options.end());
        ChessRunRandom random(1);
        const auto choose = chooseReward(outer->id);
        ChessRewardRules::apply(rewardState, *content, random, choose, events);
        REQUIRE(rewardState.pendingRewards.size() == 1);
        CHECK(std::ranges::contains(rewardState.pendingRewards.front().options, value, &ChessRewardOption::value)
            == (maximumTier == 3));
    };
    for (int maxTier : {2, 3})
    {
        expectExpeditionChoice(RewardType::GetPiece, maxTier, roleId, 0);
        expectExpeditionChoice(RewardType::StarUp1to2, maxTier, 1, 1);
        expectExpeditionChoice(RewardType::StarUp2to3, maxTier, 1, 2);
    }
}

TEST_CASE("banning a converted role cancels guarantees and permits a visible merge", "[chess][talent][backbone][ban]")
{
    const auto content = backboneConversionContent();
    ChessGameSession session(content, 17, {.talent = ChessTalentId::Backbone});
    REQUIRE(session.submitAndDrain(chooseReward("backbone:500")).accepted);
    auto checkpoint = ChessSessionCheckpoint::capture(session, 1);
    auto& state = checkpoint.state;
    state.shop = {{500, 3}};
    state.seenRoleIds.insert(500);
    state.roster.emplace(1, ChessSessionPiece{1, 500});
    state.roster.emplace(2, ChessSessionPiece{2, 500});
    state.nextChessInstanceId = 3;
    SECTION("ban cancels a queued copy")
    {
        std::vector<ChessSemanticEvent> events;
        const int upgraded = ChessManagementRules::grantPiece(state, *content, 500, events);
        CHECK(state.roster.at(upgraded).star == 2);
        REQUIRE(state.shopGuarantees == std::vector<int>{500});
        auto invalid = checkpoint;
        invalid.state.bannedRoleIds.insert(500);
        CHECK(invalid.restore(session) == ChessCheckpointError::UnrepresentableSnapshot);
        REQUIRE(checkpoint.restore(session) == ChessCheckpointError::None);
        const auto result = session.submitAndDrain({.type = ChessActionType::AddBan, .roleId = 500});
        REQUIRE(result.accepted);
        CHECK(eventCount(result.events, ChessSemanticEventType::ShopGuaranteeCancelled) == 1);
        CHECK(session.state().shopGuarantees.empty());
    }
    SECTION("visible copy completes a merge without queuing a guarantee")
    {
        REQUIRE(checkpoint.restore(session) == ChessCheckpointError::None);
        REQUIRE(session.submitAndDrain({.type = ChessActionType::AddBan, .roleId = 500}).accepted);
        REQUIRE(session.state().shopGuarantees.empty());
        CHECK(session.state().shop.front().roleId == 500);
        const int money = session.state().money;
        const auto purchase = session.submitAndDrain(Test::buySlot(0));
        REQUIRE(purchase.accepted);
        CHECK(session.state().money == money - 3);
        REQUIRE(session.state().roster.size() == 1);
        CHECK(session.state().roster.begin()->second.star == 2);
        CHECK(session.state().shopGuarantees.empty());
        CHECK(eventCount(purchase.events, ChessSemanticEventType::ShopGuaranteeQueued) == 0);
        const auto bans = queryChessBans(session.state(), *content, session.legalActions());
        REQUIRE(bans.currentBansByCost.size() == 1);
        CHECK(bans.currentBansByCost.front().cost == 3);
        const int id = session.state().roster.begin()->first;
        REQUIRE(session.submitAndDrain({.type = ChessActionType::SellChess, .chessInstanceId = id}).accepted);
        CHECK(session.state().money == money - 3 + 9);
    }
    REQUIRE(session.submitAndDrain(action(ChessActionType::RefreshShop)).accepted);
    CHECK_FALSE(std::ranges::contains(session.state().shop, 500, &ChessSessionShopSlot::roleId));
}

TEST_CASE("backbone previews and battle resolve the same stats and authored cast slots", "[chess][talent][backbone][battle]")
{
    const auto content = backboneConversionContent();
    int roleId, expectedHp, expectedAttack, expectedDefence, expectedSpeed, ultimateId, normalPower, ultimatePower;
    SECTION("one to three with distinct skills")
    {
        roleId = 100;
        expectedHp = 399;
        expectedAttack = 97;
        expectedDefence = 58;
        expectedSpeed = 75;
        ultimateId = 2;
        normalPower = 47;
        ultimatePower = 108;
    }
    SECTION("five to three with a single skill and floored ultimate power")
    {
        roleId = 500;
        expectedHp = 400;
        expectedAttack = 100;
        expectedDefence = 60;
        expectedSpeed = 80;
        ultimateId = 1;
        normalPower = 49;
        ultimatePower = 0;
    }
    ChessSessionState state;
    state.talent = ChessTalentId::Backbone;
    state.backboneConvertedRoleId = roleId;
    const auto shop = buildChessCharacterPresentation(*content, state, roleId, 1, -1, ChessCharacterContext::Shop);
    const auto opening = buildChessCharacterPresentation(*content, state, roleId, 1, -1, ChessCharacterContext::BackboneOpening);
    const auto synergyMember = buildChessCharacterPresentation(*content, state, roleId, 1, -1, ChessCharacterContext::RunPool);
    CHECK(shop.cost == 3);
    CHECK(shop.stats == opening.stats);
    CHECK(opening.cost == shop.cost);
    REQUIRE(opening.abilities.size() == 2);
    CHECK(opening.abilities.front().value == std::to_string(normalPower));
    CHECK(opening.abilities.back().value == std::to_string(ultimatePower));
    CHECK(synergyMember.cost == shop.cost);
    CHECK(synergyMember.stats == shop.stats);
    REQUIRE(synergyMember.abilities.size() == 2);
    CHECK(synergyMember.abilities.front().value == std::to_string(normalPower));
    CHECK(synergyMember.abilities.back().value == std::to_string(ultimatePower));
    CHECK(shop.stats.maxHp == expectedHp);
    CHECK(shop.stats.attack == expectedAttack);
    CHECK(shop.stats.defence == expectedDefence);
    CHECK(shop.stats.speed == expectedSpeed);
    const auto catalog = chessRoleMetadata(*content, roleId);
    CHECK(catalog.cost == content->role(roleId)->Cost);
    CHECK(catalog.baseStats.maxHp == 200);

    for (int star : {1, 2, 3})
    {
        CAPTURE(star);
        const int expectedNormalPower = normalPower + star - 1;
        const int expectedUltimatePower = ultimateId == 2 ? ultimatePower + 2 * (star - 1) : 0;
        state.roster[1] = {.instanceId = 1, .roleId = roleId, .star = star, .deployed = true, .fightsWon = 3};
        ChessManagementRules::maintainFormation(state);
        const auto prepared = ChessBattlePlanner::prepareRosterPreview(state, *content);
        const auto preview = analyzePreparedChessBattle(prepared, *content, 1);
        const auto owned = buildChessCharacterPresentation(*content, state, roleId, star, 1, ChessCharacterContext::Owned);
        const auto battle = BattleSetupFactory::build(prepared, *content, 1);
        const auto& seed = battle.units.front();
        CHECK(seed.cost == 3);
        CHECK(seed.vitals.maxHp == expectedHp);
        CHECK(seed.stats.attack == expectedAttack);
        CHECK(seed.stats.defence == expectedDefence);
        CHECK(seed.stats.speed == expectedSpeed);
        CHECK(preview.units.front().baselineStats == owned.stats);
        const auto& abilities = preview.units.front().abilities;
        REQUIRE(abilities.size() == 2);
        REQUIRE(seed.actionPlan);
        CHECK(abilities.front().magicId == 1);
        CHECK(abilities.back().magicId == ultimateId);
        CHECK(abilities.front().powerByStar.front().power == expectedNormalPower);
        CHECK(abilities.back().powerByStar.front().power == expectedUltimatePower);
        CHECK(seed.actionPlan->normalSkill.id == abilities.front().magicId);
        CHECK(seed.actionPlan->ultimateSkill.id == abilities.back().magicId);
        CHECK(seed.actionPlan->normalSkill.magicPower == expectedNormalPower);
        CHECK(seed.actionPlan->ultimateSkill.magicPower == expectedUltimatePower);
        CHECK(owned.abilities.front().value == std::to_string(expectedNormalPower));
        CHECK(owned.abilities.back().value == std::to_string(expectedUltimatePower));
    }
    const auto& role = *content->role(roleId);
    const auto threeStarSlots = content->roleCastSlots(role, 3, 3);
    const auto fourStarSlots = content->roleCastSlots(role, 4, 3);
    REQUIRE(threeStarSlots);
    REQUIRE(fourStarSlots);
    CHECK(fourStarSlots->normal == threeStarSlots->normal);
    CHECK(fourStarSlots->ultimate == threeStarSlots->ultimate);
}

TEST_CASE("verified PvP compositions keep each side's tier under local backbone options", "[chess][talent][backbone][pvp]")
{
    const auto content = backboneConversionContent();
    const auto import = [&](std::string rewardId, int cost) {
        ChessGameSession session(content, 88, {.talent = ChessTalentId::Backbone});
        REQUIRE(session.submitAndDrain(chooseReward(std::move(rewardId))).accepted);
        const auto offer = std::ranges::find(session.state().shop, 500, &ChessSessionShopSlot::roleId);
        REQUIRE(offer != session.state().shop.end());
        const auto index = static_cast<int>(offer - session.state().shop.begin());
        CHECK(offer->tier == cost);
        REQUIRE(session.submitAndDrain(Test::buySlot(index)).accepted);
        const auto verified = ChessPvpSaveVerifier::verify(content, ChessSessionCheckpoint::capture(session, 1).serializeJson());
        INFO(verified.message);
        REQUIRE(verified.valid);
        REQUIRE(verified.composition.pieces.size() == 1);
        CHECK(verified.composition.pieces.front().tier == cost);
        return chessStandaloneBattleTeam(verified.composition);
    };
    ChessStandaloneBattleRequest request;
    request.layout = PreparedChessBattleLayout::PvpArena;
    request.options.talent = ChessTalentId::Backbone;
    request.teams = {import("backbone:500", 3), import("backbone:keep", 5)};
    std::string error;
    auto built = ChessStandaloneBattle::prepare(content, request, error);
    INFO(error);
    REQUIRE(built);
    const auto session = std::move(*built).createSession();
    CHECK(session->state().phase == ChessSessionPhase::BattlePreparation);
    CHECK(session->state().pendingRewards.empty());
    CHECK(session->state().shop.empty());
    const auto& prepared = *session->state().preparedBattle;
    REQUIRE(prepared.units.size() == 2);
    CHECK(prepared.units.front().roleId == 500);
    CHECK(prepared.units.back().roleId == 500);
    CHECK(prepared.units.front().tier == 3);
    CHECK(prepared.units.back().tier == 5);
    const auto preview = analyzePreparedChessBattle(prepared, *content, 1);
    auto battle = BattleSetupFactory::build(prepared, *content, 1);
    CHECK(preview.units.front().tier == 3);
    CHECK(preview.units.back().tier == 5);
    CHECK(battle.units.front().cost == 3);
    CHECK(battle.units.back().cost == 5);
    CHECK(battle.units.front().actionPlan->ultimateSkill.magicPower == 0);
    CHECK(battle.units.back().actionPlan->ultimateSkill.magicPower == 60);

    const auto allyCard = buildChessBattleCharacterPresentation(*content, preview.units.front(), preview.allySynergies);
    const auto enemyCard = buildChessBattleCharacterPresentation(*content, preview.units.back(), preview.enemySynergies);
    CHECK(allyCard.cost == 3);
    CHECK(enemyCard.cost == 5);
    CHECK(allyCard.stats.maxHp == 400);
    CHECK(enemyCard.stats.maxHp == 200);
    REQUIRE(allyCard.abilities.size() == 2);
    REQUIRE(enemyCard.abilities.size() == 2);
    CHECK(allyCard.abilities[0].value == "49");
    CHECK(allyCard.abilities[1].value == "0");
    CHECK(enemyCard.abilities[0].value == "60");
    CHECK(enemyCard.abilities[1].value == "60");

    auto creation = Battle::BattleRuntimeSession::createInitialized(std::move(battle));
    BattleSceneUnitStore scene;
    scene.initialize(creation.session);
    const BattleReport report;
    const auto result = buildChessBattleResultTeams(scene.makePostBattleSummary(0), report, prepared, *content, {});
    REQUIRE(result[0].units.size() == 1);
    REQUIRE(result[1].units.size() == 1);
    CHECK(result[0].units.front().unit.tier == 3);
    CHECK(result[1].units.front().unit.tier == 5);
}

TEST_CASE("converted backbone recipients never donate their extra stars", "[chess][talent][backbone][battle]")
{
    const auto content = backboneConversionContent();
    ChessSessionState state;
    state.talent = ChessTalentId::Backbone;
    state.backboneConvertedRoleId = 500;
    state.roster.emplace(1, ChessSessionPiece{1, 500, 2, true});
    state.roster.emplace(2, ChessSessionPiece{2, 300, 1, true});
    int donors{};
    SECTION("only recipients") {}
    SECTION("one extra star from a non-three-cost donor")
    {
        state.roster.emplace(3, ChessSessionPiece{3, 100, 2, true});
        donors = 1;
    }
    ChessManagementRules::maintainFormation(state);
    const auto battle = ChessBattlePlanner::prepareRosterPreview(state, *content);
    const auto setup = BattleSetupFactory::build(battle, *content, 1);
    for (const auto& unit : setup.setup.allyRoster)
    {
        if (unit.realRoleId == 100) continue;
        CHECK(unit.cost == 3);
        CHECK(unit.openingMp == 15 * donors);
        CHECK(unit.openingStrengthening.attackCharges == 2 * donors);
        CHECK(unit.openingStrengthening.defenseCharges == 2 * donors);
    }
}

TEST_CASE("effective tiers select the same 獨行 recipient through battle initialization", "[chess][talent][backbone][combo]")
{
    const auto content = backboneConversionContent();
    ChessGameSession session(content, 88, {.talent = ChessTalentId::Backbone});
    REQUIRE(session.submitAndDrain(chooseReward("backbone:500")).accepted);
    auto checkpoint = ChessSessionCheckpoint::capture(session, 1);
    checkpoint.state.roster.emplace(1, ChessSessionPiece{1, 500, 1, true});
    checkpoint.state.roster.emplace(2, ChessSessionPiece{2, 400, 1, true});
    checkpoint.state.nextChessInstanceId = 3;
    ChessManagementRules::maintainFormation(checkpoint.state);
    REQUIRE(checkpoint.restore(session) == ChessCheckpointError::None);
    const auto& loner = content->combos().back();
    const auto management = evaluateChessComboProgress(session.state(), *content, loner);
    REQUIRE(management.contributions.size() == 1);
    CHECK(management.contributions.front().roleId == 400);

    REQUIRE(session.submitAndDrain(action(ChessActionType::PrepareBattle)).accepted);
    const auto& prepared = *session.state().preparedBattle;
    REQUIRE(prepared.chosenMapId < 0);
    const auto beforeMap = analyzePreparedChessBattle(prepared, *content, 1);
    const auto combo = std::ranges::find(beforeMap.allySynergies, loner.id, &ChessComboMetadata::comboId);
    REQUIRE(combo != beforeMap.allySynergies.end());
    REQUIRE(combo->contributions.size() == 1);
    CHECK(combo->contributions.front().roleId == 400);
    REQUIRE(session.submitAndDrain({.type = ChessActionType::ChooseMap, .mapId = prepared.mapCandidates.front()}).accepted);
    const auto initialized = analyzePreparedChessBattle(*session.state().preparedBattle, *content, 1);
    const auto battle = std::ranges::find(initialized.allySynergies, loner.id, &ChessComboMetadata::comboId);
    REQUIRE(battle != initialized.allySynergies.end());
    REQUIRE(battle->contributions.size() == 1);
    CHECK(battle->contributions.front().roleId == 400);
    for (const auto& unit : initialized.units)
    {
        if (unit.team != 0) continue;
        REQUIRE(unit.initializedStatDelta);
        CHECK(unit.initializedStatDelta->attack == (unit.roleId == 400 ? 17 : 0));
    }
}

TEST_CASE("growth amplification uses integer G S U for every stat", "[chess][talent][growth]")
{
    const BattleStarStatInputs base{101, 31, 17, 21, 11, 12, 13, 14, 15};
    BattleStarGrowthConfig config;
    config.hpPerWin = 1.7;
    config.attackPerWin = 0.6;
    config.defencePerWin = 0.5;
    config.speedPerWin = 0.5;
    config.weaponSkillPerWin = 0.5;
    for (int star = 1; star <= 3; ++star)
        for (int wins : {0, 1, 3, 17})
            for (int ratio : {0, 33, 50, 100, 120})
            {
                const auto result = computeStarBoostedStats(base, config, star, wins, 2, 3, 4, ratio);
                const auto expected = [&](int b, double growth, double mult, int flat) {
                    const int g = static_cast<int>(std::floor(wins * growth));
                    const int s = g * ratio / 100;
                    return static_cast<int>(std::floor((b + s) * (1 + mult * (star - 1)))) + flat * (star - 1) + g - s;
                };
                CHECK(result.hp == expected(101, 3.7, config.hpMultiplierPerStar, config.flatHpPerStar));
                CHECK(result.atk == expected(31, 3.6, config.attackMultiplierPerStar, config.flatAttackPerStar));
                CHECK(result.def == expected(17, 4.5, config.defenceMultiplierPerStar, config.flatDefencePerStar));
                CHECK(result.spd == expected(21, 0.5, config.speedMultiplierPerStar, 0));
                CHECK(result.fist == expected(11, 0.5, config.martialMultiplierPerStar, 15));
                CHECK(result.sword == expected(12, 0.5, config.martialMultiplierPerStar, 15));
                CHECK(result.knife == expected(13, 0.5, config.martialMultiplierPerStar, 15));
                CHECK(result.unusual == expected(14, 0.5, config.martialMultiplierPerStar, 15));
                CHECK(result.hidden == expected(15, 0.5, config.martialMultiplierPerStar, 15));
            }
}

TEST_CASE("lethal recovery precedes feigned death and consumes exactly one independent draw", "[chess][talent][damage]")
{
    Battle::BattleDamageUnitState unit;
    unit.id = 1;
    unit.vitals = {100, 100, 23, 100};
    unit.feignedDeath = Battle::BattleFeignedDeath{.config = {30, 40, 4, 50}};
    unit.lethalRecovery = Battle::BattleLethalRecovery{100, 1, 120};
    Battle::BattleRuntimeRandom random(17);
    Battle::BattleDamageSystem system;
    auto first = system.applyDamageTaken(unit, 100, true, &random);
    CHECK(first.recoveryTested);
    CHECK(first.recoverySucceeded);
    CHECK_FALSE(first.feignedDeathStarted);
    CHECK_FALSE(first.defender.feignedDeath->used);
    CHECK(first.defender.feignedDeathFrames == 0);
    CHECK(first.defender.lethalRecovery->used);
    CHECK(first.defender.alive);
    CHECK(first.defender.vitals.hp == 1);
    CHECK(first.defender.vitals.mp == unit.vitals.mp);
    CHECK(first.defender.invincible == 120);
    CHECK(random.rawDrawCount() == 1);
    first.defender.invincible = 0;
    auto second = system.applyDamageTaken(first.defender, 100, true, &random);
    CHECK_FALSE(second.recoveryTested);
    CHECK(second.feignedDeathStarted);
    CHECK(second.defender.feignedDeath->used);
    CHECK(second.defender.feignedDeathFrames == 30);
    CHECK_FALSE(second.died);
    CHECK(random.rawDrawCount() == 1);
    second.defender.alive = true;
    second.defender.feignedDeathFrames = 0;
    second.defender.vitals.hp = 40;
    auto third = system.applyDamageTaken(second.defender, 100, true, &random);
    CHECK(third.died);
    CHECK_FALSE(third.recoveryTested);
    CHECK(random.rawDrawCount() == 1);
}

TEST_CASE("failed lethal recovery falls through to feigned death on the same hit", "[chess][talent][damage]")
{
    Battle::BattleDamageUnitState unit;
    unit.id = 1;
    unit.vitals = {100, 100, 23, 100};
    unit.feignedDeath = Battle::BattleFeignedDeath{.config = {30, 40, 4, 50}};
    unit.lethalRecovery = Battle::BattleLethalRecovery{0, 1, 120};
    Battle::BattleRuntimeRandom random(17);
    Battle::BattleDamageSystem system;
    auto failed = system.applyDamageTaken(unit, 100, true, &random);
    CHECK(failed.recoveryTested);
    CHECK_FALSE(failed.recoverySucceeded);
    CHECK(failed.defender.lethalRecovery->used);
    CHECK(failed.feignedDeathStarted);
    CHECK(failed.defender.feignedDeath->used);
    CHECK(failed.defender.feignedDeathFrames == 30);
    CHECK_FALSE(failed.died);
    CHECK(random.rawDrawCount() == 1);
    failed.defender.alive = true;
    failed.defender.feignedDeathFrames = 0;
    failed.defender.vitals.hp = 40;
    const auto finalDeath = system.applyDamageTaken(failed.defender, 100, true, &random);
    CHECK(finalDeath.died);
    CHECK_FALSE(finalDeath.recoveryTested);
    CHECK_FALSE(finalDeath.feignedDeathStarted);
    CHECK(random.rawDrawCount() == 1);
}

TEST_CASE("campaign and challenge lower talents from their deployed lineup", "[chess][talent][battle]")
{
    const auto content = talentContent();
    ChessSessionState state;
    state.talent = ChessTalentId::Backbone;
    state.roster.emplace(1, ChessSessionPiece{1, 300, 3, true});
    state.roster.emplace(2, ChessSessionPiece{2, 301, 2, true});
    state.roster.emplace(3, ChessSessionPiece{3, 100, 3, true});
    state.roster.emplace(4, ChessSessionPiece{4, 101, 3, false});
    ChessManagementRules::maintainFormation(state);
    ChessRunRandom random(3);
    BalanceConfig::ChallengeDef challenge;
    challenge.name = "天賦測試";
    challenge.enemies = {{200, 1}};
    for (const auto& battle : {ChessBattlePlanner::prepareCampaign(state, *content, random),
        ChessBattlePlanner::prepareChallenge(state, *content, random, challenge)})
    {
        CHECK(battle.units[0].openingMp == 30);
        CHECK(battle.units[0].amplifiedGrowthPercent == 0);
        CHECK(battle.units[1].amplifiedGrowthPercent == 0);
        CHECK(battle.units[2].amplifiedGrowthPercent == 0);
        CHECK(battle.units[3].amplifiedGrowthPercent == 0);
        CHECK(battle.units[1].openingMp == 30);
        CHECK(battle.units[2].openingMp == 0);
        CHECK(battle.units[3].openingMp == 0);
        CHECK(battle.units[0].openingStrengthening == (Battle::BattleStrengthening{4, 4, 37}));
        CHECK(battle.units[1].openingStrengthening == (Battle::BattleStrengthening{4, 4, 37}));
        CHECK(battle.units[2].openingStrengthening == Battle::BattleStrengthening{});
        CHECK(battle.units[3].openingStrengthening == Battle::BattleStrengthening{});
    }
    state.talent = ChessTalentId::LateBloomer;
    auto battle = ChessBattlePlanner::prepareChallenge(state, *content, random, challenge);
    CHECK(battle.units[0].amplifiedGrowthPercent == 0);
    CHECK(battle.units.back().amplifiedGrowthPercent == 0);
    CHECK(battle.units[0].openingStrengthening == Battle::BattleStrengthening{});
    state.talent = ChessTalentId::Gambler;
    state.roster.at(1).luckStacks = 5;
    battle = ChessBattlePlanner::prepareChallenge(state, *content, random, challenge);
    REQUIRE(battle.units[0].lethalRecovery);
    CHECK(battle.units[0].lethalRecovery->chancePercent == 75);
    CHECK_FALSE(battle.units.back().lethalRecovery);
}

TEST_CASE("backbone counts only deployed extra stars and caps both opening benefits", "[chess][talent][backbone]")
{
    const auto content = talentContent();
    ChessSessionState state;
    state.talent = ChessTalentId::Backbone;
    state.roster.emplace(1, ChessSessionPiece{1, 300, 3, true});
    state.roster.emplace(2, ChessSessionPiece{2, 100, 1, true});
    state.roster.emplace(3, ChessSessionPiece{3, 200, 1, true});
    state.roster.emplace(4, ChessSessionPiece{4, 400, 3, false});
    ChessManagementRules::maintainFormation(state);

    SECTION("one-star supporters and bench pieces provide no charges") {}
    SECTION("each extra star contributes") { state.roster.at(2).star = 2; }
    SECTION("contributions from different costs are summed")
    {
        state.roster.at(2).star = 2;
        state.roster.at(3).star = 2;
    }
    SECTION("the extra-star cap applies to MP and charges together")
    {
        state.roster.at(2).star = 3;
        state.roster.at(3).star = 3;
    }
    const int stars = std::min(2, state.roster.at(2).star + state.roster.at(3).star - 2);
    PreparedChessBattle battle;
    for (const int id : {1, 2, 3})
    {
        const auto& piece = state.roster.at(id);
        battle.units.push_back({.chessInstanceId = id, .roleId = piece.roleId,
            .team = 0, .star = piece.star});
    }
    battle.units.push_back({.roleId = 300, .team = 1, .star = 3});
    ChessBattlePlanner::applyPlayerTalents(battle, state, *content);

    CHECK(battle.units[0].openingMp == stars * 15);
    CHECK(battle.units[0].openingStrengthening == (Battle::BattleStrengthening{stars * 2, stars * 2, 37}));
    for (const int index : {1, 2, 3})
    {
        CHECK(battle.units[index].openingMp == 0);
        CHECK(battle.units[index].openingStrengthening == Battle::BattleStrengthening{});
    }
}

TEST_CASE("PvP extraction preserves backbone opening strengthening", "[chess][talent][backbone][pvp]")
{
    const auto content = talentContent();
    ChessGameSession session(content, 88, {.talent = ChessTalentId::Backbone});
    REQUIRE(session.submitAndDrain({.type = ChessActionType::ChooseReward, .rewardId = "backbone:keep"}).accepted);
    auto checkpoint = ChessSessionCheckpoint::capture(session, 1);
    checkpoint.state.roster.emplace(1, ChessSessionPiece{1, 300, 2, true});
    checkpoint.state.roster.emplace(2, ChessSessionPiece{2, 100, 3, true});
    checkpoint.state.nextChessInstanceId = 3;
    ChessManagementRules::maintainFormation(checkpoint.state);
    REQUIRE(checkpoint.restore(session) == ChessCheckpointError::None);

    const auto composition = extractChessPvpComposition(session);
    CHECK(composition.talent == session.state().talent);
    REQUIRE(composition.pieces.size() == 2);
    const auto team = chessStandaloneBattleTeam(composition);
    REQUIRE(team.pieces.size() == 2);
    const auto target = std::ranges::find(composition.pieces, 300, &ChessPvpPiece::roleId);
    REQUIRE(target != composition.pieces.end());
    CHECK(target->openingMp == 30);
    CHECK(target->openingStrengthening == (Battle::BattleStrengthening{4, 4, 37}));
    const auto transferred = std::ranges::find(team.pieces, 300, &ChessStandaloneBattlePiece::roleId);
    REQUIRE(transferred != team.pieces.end());
    CHECK(transferred->openingStrengthening == target->openingStrengthening);
}

TEST_CASE("equipment rewards respect both tier bounds and talent shop capability", "[chess][talent][reward]")
{
    const auto content = talentContent();
    for (auto talent : kChessTalentIds)
    {
        ChessSessionState state;
        state.talent = talent;
        state.fight = 31;
        state.money = 100;
        const ChessAction buy{.type = ChessActionType::BuyLegendaryEquipment, .itemId = 400};
        CHECK((ChessManagementRules::validate(state, *content, buy) == ChessRuleErrorCode::None)
            == (talent == ChessTalentId::DivineArms));
        ChessRunRandom random(3);
        std::vector<ChessSemanticEvent> events;
        ChessRewardRules::enqueueCampaignRewards(state, *content, random, 30, events);
        CHECK(state.pendingRewards.size() == (talent == ChessTalentId::DivineArms ? 1 : 0));
        for (const auto& pending : state.pendingRewards)
        {
            std::set<int> chosen;
            for (const auto& option : pending.options)
            {
                CHECK(option.value / 100 >= 3);
                CHECK(option.value / 100 <= 4);
                CHECK(chosen.insert(option.value).second);
            }
        }
    }
}

TEST_CASE("Divine Arms adds one free basic equipment candidate and keeps its configured extra reward", "[chess][talent][reward]")
{
    ChessGameContentData data;
    data.balance.playerEquipmentRewards = {{1, 2, 5, 6}};
    data.balance.talentEquipmentRewards[ChessTalentId::DivineArms] = {{1, 2, 6, 6}};
    for (int id = 1; id <= 40; ++id)
    {
        data.equipment.push_back({.itemId = id, .tier = 2});
    }
    const ChessGameContent content(std::move(data));
    bool sawFivePaid = false;
    for (int seed = 1; seed <= 16; ++seed)
    {
        ChessSessionState state;
        state.talent = ChessTalentId::DivineArms;
        ChessRunRandom random(seed);
        std::vector<ChessSemanticEvent> events;
        ChessRewardRules::enqueueCampaignRewards(state, content, random, 1, events);
        REQUIRE(state.pendingRewards.size() == 2);
        const auto& basic = state.pendingRewards.front().options;
        const auto& bonus = state.pendingRewards.back().options;
        CHECK(std::ranges::count(basic, 0, &ChessRewardOption::goldCost) == 6);
        CHECK(std::ranges::count(basic, 6, &ChessRewardOption::goldCost) <= 5);
        CHECK(std::ranges::count(bonus, 0, &ChessRewardOption::goldCost) == 6);
        const auto paid = std::ranges::count(bonus, 6, &ChessRewardOption::goldCost);
        CHECK(paid <= 5);
        sawFivePaid |= paid == 5;
    }
    CHECK(sawFivePaid);

    ChessSessionState state;
    state.talent = ChessTalentId::Gambler;
    ChessRunRandom random(1);
    std::vector<ChessSemanticEvent> events;
    ChessRewardRules::enqueueCampaignRewards(state, content, random, 1, events);
    REQUIRE(state.pendingRewards.size() == 1);
    CHECK(std::ranges::count(state.pendingRewards.front().options, 0, &ChessRewardOption::goldCost) == 5);
}

TEST_CASE("late bloomer chooses one owned instance at any tier or star and preserves existing wins", "[chess][talent][late-bloomer]")
{
    const auto content = talentContent();
    for (int tier = 1; tier <= 5; ++tier)
        for (int star = 1; star <= 3; ++star)
        {
            ChessSessionState state;
            state.talent = ChessTalentId::LateBloomer;
            state.roster.emplace(1, ChessSessionPiece{.instanceId = 1, .roleId = tier * 100,
                .star = star, .fightsWon = 30});
            state.roster.emplace(2, ChessSessionPiece{.instanceId = 2, .roleId = tier * 100,
                .star = star, .deployed = true, .fightsWon = 40});
            ChessRunRandom random(1);
            std::vector<ChessSemanticEvent> events;
            const ChessAction choose{.type = ChessActionType::ChooseLateBloomer, .chessInstanceId = 1};
            REQUIRE(ChessManagementRules::validate(state, *content, choose) == ChessRuleErrorCode::None);
            ChessManagementRules::apply(state, *content, random, choose, events);
            CHECK(state.lateBloomerSelectionUsed);
            CHECK(state.roster.at(1).lateBloomerChosen);
            CHECK(state.roster.at(1).fightsWon == 30);
            CHECK(state.roster.at(1).star == (star == 3 ? 4 : star));
            CHECK_FALSE(state.roster.at(2).lateBloomerChosen);
            CHECK(state.roster.at(2).star == star);
            CHECK(ChessManagementRules::validate(state, *content,
                {.type = ChessActionType::ChooseLateBloomer, .chessInstanceId = 2}) == ChessRuleErrorCode::TalentSelectionUnavailable);
            ChessManagementRules::apply(state, *content, random,
                {.type = ChessActionType::SellChess, .chessInstanceId = 1}, events);
            CHECK(ChessManagementRules::validate(state, *content,
                {.type = ChessActionType::ChooseLateBloomer, .chessInstanceId = 2}) == ChessRuleErrorCode::TalentSelectionUnavailable);
        }
    ChessSessionState state;
    state.talent = ChessTalentId::LateBloomer;
    CHECK(ChessManagementRules::validate(state, *content,
        {.type = ChessActionType::ChooseLateBloomer, .chessInstanceId = 99}) == ChessRuleErrorCode::UnknownChessInstance);
}

TEST_CASE("late bloomer follows recursive merges and reward upgrades without spreading to a second copy", "[chess][talent][late-bloomer]")
{
    const auto content = talentContent();
    ChessSessionState state;
    state.talent = ChessTalentId::LateBloomer;
    state.lateBloomerSelectionUsed = true;
    state.nextChessInstanceId = 10;
    state.roster.emplace(1, ChessSessionPiece{.instanceId = 1, .roleId = 100, .fightsWon = 35});
    state.roster.emplace(2, ChessSessionPiece{.instanceId = 2, .roleId = 100, .deployed = true,
        .fightsWon = 12, .lateBloomerChosen = true});
    state.roster.emplace(3, ChessSessionPiece{.instanceId = 3, .roleId = 100, .star = 2});
    state.roster.emplace(4, ChessSessionPiece{.instanceId = 4, .roleId = 100, .star = 2});
    state.roster.emplace(5, ChessSessionPiece{.instanceId = 5, .roleId = 100, .star = 3, .fightsWon = 50});
    std::vector<ChessSemanticEvent> events;
    ChessManagementRules::grantPiece(state, *content, 100, events);
    REQUIRE(state.roster.size() == 2);
    const auto chosen = std::ranges::find_if(state.roster, [](const auto& entry) { return entry.second.lateBloomerChosen; });
    REQUIRE(chosen != state.roster.end());
    CHECK(chosen->second.star == 4);
    CHECK(chosen->second.fightsWon == 35);
    CHECK(chosen->second.deployed);
    CHECK(state.roster.at(5).star == 3);
    CHECK(eventCount(events, ChessSemanticEventType::LateBloomerEvolved) == 1);
    const auto copies = queryChessRoleCopies(state, 100);
    CHECK(copies.copiesByStar == std::array{0, 0, 1, 1});
    CHECK(copies.ownedCopies == 18);
    CHECK(ChessManagementRules::pieceValue(state, *content, 100, 4) == ChessManagementRules::pieceValue(state, *content, 100, 3));

    auto& piece = state.roster.at(chosen->first);
    piece.star = 2;
    events.clear();
    ChessManagementRules::upgradePiece(state, *content, piece.instanceId, 3, events);
    CHECK(piece.star == 4);
    CHECK(eventCount(events, ChessSemanticEventType::LateBloomerEvolved) == 1);
}

TEST_CASE("late bloomer selection round trips action protocol checkpoint and replay", "[chess][talent][late-bloomer][replay]")
{
    const auto content = talentContent();
    ChessGameSession session(content, 24, {.talent = ChessTalentId::LateBloomer});
    REQUIRE(session.submitAndDrain(Test::buySlot(0)).accepted);
    const int id = session.state().roster.begin()->first;
    const ChessAction choose{.type = ChessActionType::ChooseLateBloomer, .chessInstanceId = id};
    REQUIRE(parseChessActionJson(serializeChessActionJson(choose)) == choose);
    CHECK(std::ranges::any_of(session.legalActions(), [](const auto& action) {
        return action.type == ChessActionType::ChooseLateBloomer;
    }));
    const auto before = session.observe().stateHash;
    REQUIRE(session.submitAndDrain(choose).accepted);
    CHECK(session.observe().stateHash != before);
    CHECK(session.observe().lateBloomerSelectionUsed);
    CHECK_FALSE(session.submitAndDrain(choose).accepted);
    CHECK(ChessReplayVerifier::verify(content, *session.exportReplay()).valid);
    const auto checkpoint = ChessSessionCheckpoint::capture(session, 1);
    ChessCheckpointError error;
    const auto parsed = ChessSessionCheckpoint::parseJson(checkpoint.serializeJson(), error);
    REQUIRE(parsed);
    ChessGameSession restored(content, 25);
    REQUIRE(parsed->restore(restored) == ChessCheckpointError::None);
    CHECK(restored.state() == session.state());
    auto invalid = checkpoint;
    invalid.state.roster.emplace(99, ChessSessionPiece{.instanceId = 99, .roleId = 100, .lateBloomerChosen = true});
    CHECK(invalid.restore(restored) == ChessCheckpointError::UnrepresentableSnapshot);
}

TEST_CASE("late bloomer four-star opening shields survive PvP and standalone conversion", "[chess][talent][late-bloomer][pvp]")
{
    const auto content = talentContent();
    for (int tier = 1; tier <= 5; ++tier)
    {
        ChessGameSession session(content, 88, {.talent = ChessTalentId::LateBloomer});
        auto checkpoint = ChessSessionCheckpoint::capture(session, 1);
        checkpoint.state.lateBloomerSelectionUsed = true;
        checkpoint.state.roster.emplace(1, ChessSessionPiece{.instanceId = 1, .roleId = tier * 100, .star = 4,
            .deployed = true, .fightsWon = 30, .lateBloomerChosen = true});
        checkpoint.state.roster.emplace(2, ChessSessionPiece{.instanceId = 2, .roleId = tier * 100,
            .star = 3, .deployed = true, .fightsWon = 40});
        checkpoint.state.nextChessInstanceId = 3;
        ChessManagementRules::maintainFormation(checkpoint.state);
        REQUIRE(checkpoint.restore(session) == ChessCheckpointError::None);
        const auto composition = extractChessPvpComposition(session);
        const auto team = chessStandaloneBattleTeam(composition);
        const auto preview = ChessBattlePlanner::prepareRosterPreview(session.state(), *content);
        const auto shield = content->balance().talent(ChessTalentId::LateBloomer).evolutionStatusShields[tier - 1];
        CHECK(preview.units[0].openingStatusShield == shield);
        CHECK(preview.units[1].openingStatusShield == 0);
        CHECK(composition.pieces[0].star == 4);
        CHECK(composition.pieces[0].openingStatusShield == shield);
        CHECK(team.pieces[0].openingStatusShield == shield);
        CHECK(team.pieces[1].openingStatusShield == 0);
        CHECK(chessRoleMagicsForStar(*content, *content->role(tier * 100), 4)
            == chessRoleMagicsForStar(*content, *content->role(tier * 100), 3));
    }
}

TEST_CASE("death protection precedes lethal recovery and feigned death", "[chess][talent][damage]")
{
    Battle::BattleDamageUnitState unit;
    unit.id = 1;
    unit.vitals = {100, 100, 23, 100};
    unit.deathPrevention = true;
    unit.deathPreventionFrames = 30;
    unit.feignedDeath = Battle::BattleFeignedDeath{.config = {30, 40, 4, 50}};
    unit.lethalRecovery = Battle::BattleLethalRecovery{100, 1, 120};
    Battle::BattleRuntimeRandom random(17);
    Battle::BattleDamageSystem system;
    auto first = system.applyDamageTaken(unit, 100, true, &random);
    CHECK(first.deathPrevented);
    CHECK_FALSE(first.recoveryTested);
    CHECK_FALSE(first.feignedDeathStarted);
    CHECK_FALSE(first.defender.feignedDeath->used);
    CHECK(first.defender.feignedDeathFrames == 0);
    CHECK(first.defender.lethalRecovery->used == false);
    CHECK(random.rawDrawCount() == 0);
    first.defender.invincible = 0;
    auto second = system.applyDamageTaken(first.defender, 100, true, &random);
    CHECK(second.recoverySucceeded);
    CHECK_FALSE(second.deathPrevented);
    CHECK_FALSE(second.feignedDeathStarted);
    CHECK_FALSE(second.defender.feignedDeath->used);
    CHECK(second.defender.vitals.hp == 1);
    CHECK(second.defender.vitals.mp == unit.vitals.mp);
    CHECK(second.defender.invincible == 120);
    CHECK(random.rawDrawCount() == 1);
    second.defender.invincible = 0;
    auto third = system.applyDamageTaken(second.defender, 100, true, &random);
    CHECK(third.feignedDeathStarted);
    CHECK_FALSE(third.died);
    CHECK_FALSE(third.recoveryTested);
    CHECK(random.rawDrawCount() == 1);
    third.defender.alive = true;
    third.defender.feignedDeathFrames = 0;
    third.defender.vitals.hp = 40;
    const auto finalDeath = system.applyDamageTaken(third.defender, 100, true, &random);
    CHECK(finalDeath.died);
    CHECK_FALSE(finalDeath.deathPrevented);
    CHECK_FALSE(finalDeath.recoveryTested);
    CHECK_FALSE(finalDeath.feignedDeathStarted);
    CHECK(random.rawDrawCount() == 1);
}
