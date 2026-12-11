#include "BattleSetupFactory.h"
#include "ChessProgressionRules.h"
#include "ChessRuntimeConstants.h"
#include "ChessStandaloneBattle.h"

#include <catch2/catch_test_macros.hpp>

#include <format>
#include <memory>

using namespace KysChess;

namespace
{

EffectRule attributeRule(BattleAttribute attribute, int amount)
{
    EffectRule rule;
    rule.event = EffectEvent::BattleInitialized;
    ModifyAttributeAction action;
    action.attribute = attribute;
    action.amount.flat = amount;
    action.operation = AttributeOperation::FlatAdd;
    rule.actions.push_back({ EffectActionValue{ action } });
    return rule;
}

std::shared_ptr<const ChessGameContent> standaloneContent(int battlefieldId = 4)
{
    ChessGameContentData data;
    data.difficulty = Difficulty::Normal;
    data.balance.initialMoney = 20;
    data.balance.shopSlotCount = 1;
    data.balance.totalFights = 5;
    data.balance.minBattleSize = 1;
    data.balance.shopWeights[0] = {100, 0, 0, 0, 0};

    ChessRoleDefinition ally;
    ally.ID = 10;
    ally.Name = "獨立戰鬥我方";
    ally.Cost = 1;
    ally.MaxHP = 900;
    ally.MaxMP = 100;
    ally.Attack = 120;
    ally.Defence = 50;
    ally.Speed = 60;
    ally.MagicID[0] = 101;
    ally.MagicPower[0] = 100;
    data.roles.emplace(ally.ID, ally);

    ChessRoleDefinition enemy = ally;
    enemy.ID = 20;
    enemy.Name = "獨立戰鬥敵方";
    enemy.MaxHP = 300;
    enemy.Attack = 20;
    data.roles.emplace(enemy.ID, enemy);
    data.poolRoleIds = {ally.ID};

    for (const auto [id, power] : {std::pair{0, 0}, {101, 100}, {102, 300}, {103, 200}})
    {
        ChessMagicDefinition magic;
        magic.ID = id;
        magic.Name = std::format("測試武學{}", id);
        magic.MagicType = 1;
        magic.AttackForm = Battle::BattleAttackForm::Melee;
        magic.SelectDistance = 4;
        data.magics.emplace(id, std::move(magic));
    }

    data.items.emplace(501, ChessItemDefinition{501, -1, 0, 1, "測試武器"});
    data.items.emplace(502, ChessItemDefinition{502, -1, 1, 1, "測試防具"});
    data.equipment.push_back({501, 1, 0});
    data.equipment.push_back({502, 2, 1});
    data.neigong.push_back({
        701,
        -1,
        1,
        "我方內功",
        { attributeRule(BattleAttribute::Attack, 11) },
    });
    data.neigong.push_back({
        702,
        -1,
        1,
        "敵方內功",
        { attributeRule(BattleAttribute::Attack, 23) },
    });

    ComboDef combo;
    combo.id = 1;
    combo.name = "不應套用的羈絆";
    combo.memberRoleIds = {10};
    combo.thresholds.push_back({
        1,
        "啟用",
        { attributeRule(BattleAttribute::Attack, 999) },
    });
    data.combos.push_back(std::move(combo));

    ChessBattleMapDefinition map;
    map.id = 7;
    map.battlefieldId = battlefieldId;
    map.musicId = 12;
    for (int index = 0; index < 10; ++index)
    {
        map.teammateRoleIds.push_back(-1);
        map.teammateX.push_back(20 + index);
        map.teammateY.push_back(20);
    }
    for (int index = 0; index < 20; ++index)
    {
        map.enemyRoleIds.push_back(-1);
        map.enemyX.push_back(40 - index);
        map.enemyY.push_back(40);
    }
    data.battleMaps.emplace(map.id, std::move(map));
    ChessBattlefieldDefinition battlefield;
    battlefield.id = battlefieldId;
    battlefield.layers.assign(2 * 64 * 64, 0);
    data.battlefields.emplace(battlefield.id, std::move(battlefield));
    return std::make_shared<const ChessGameContent>(std::move(data));
}

ChessStandaloneBattleRequest basicRequest()
{
    ChessStandaloneBattleRequest request;
    request.rootSeed = 77;
    request.mapId = 7;
    request.battleSeed = 99;
    request.teams[0].pieces.push_back({10});
    request.teams[1].pieces.push_back({20});
    return request;
}

}

TEST_CASE("standalone battle rejects a map backed by non-kit terrain", "[chess][standalone]")
{
    std::string error;
    CHECK_FALSE(ChessStandaloneBattle::prepare(standaloneContent(7), basicRequest(), error));
    CHECK(error == "戰場 ID 7 缺少場景模組或無法容納雙方陣容");
}

TEST_CASE("standalone setup preserves the opening strengthening of both teams", "[chess][standalone][talent][backbone]")
{
    auto request = basicRequest();
    request.teams[0].pieces[0].openingStrengthening = {3, 1, 50};
    request.teams[1].pieces[0].openingStrengthening = {2, 4, 37};
    std::string error;
    auto built = ChessStandaloneBattle::prepare(standaloneContent(), request, error);
    REQUIRE(built);
    CHECK(built->preparedBattle.units[0].openingStrengthening == (Battle::BattleStrengthening{3, 1, 50}));
    CHECK(built->preparedBattle.units[1].openingStrengthening == (Battle::BattleStrengthening{2, 4, 37}));
    const auto input = BattleSetupFactory::build(built->preparedBattle, *built->content, kChessBattleFrameLimit);
    REQUIRE(input.setup.allyRoster.size() == 1);
    REQUIRE(input.setup.enemyRoster.size() == 1);
    CHECK(input.setup.allyRoster[0].openingStrengthening == (Battle::BattleStrengthening{3, 1, 50}));
    CHECK(input.setup.enemyRoster[0].openingStrengthening == (Battle::BattleStrengthening{2, 4, 37}));
}

TEST_CASE("ChessStandaloneBattle_EmptySkillSlotDoesNotEquipMagicZero", "[chess][standalone]")
{
    std::string error;
    auto built = ChessStandaloneBattle::prepare(standaloneContent(), basicRequest(), error);
    REQUIRE(built);
    REQUIRE(built->content->magic(0));

    const auto input = BattleSetupFactory::build(
        built->preparedBattle,
        *built->content,
        kChessBattleFrameLimit);
    REQUIRE(input.units.size() == 2);
    for (const auto& unit : input.units)
    {
        CHECK(unit.skillNames == "測試武學101");
        REQUIRE(unit.actionPlan);
        CHECK(unit.actionPlan->hasEquippedSkill);
        CHECK(unit.actionPlan->normalSkill.id == 101);
        CHECK(unit.actionPlan->ultimateSkill.id == 101);
    }
}

TEST_CASE("ChessStandaloneBattle_SessionIsEphemeralAndHasNoCampaignProgression", "[chess][standalone]")
{
    std::string error;
    auto built = ChessStandaloneBattle::prepare(standaloneContent(), basicRequest(), error);
    REQUIRE(built);
    auto session = std::move(*built).createSession();
    CHECK(session->state().phase == ChessSessionPhase::BattlePreparation);
    CHECK(session->state().preparedBattle->kind == PreparedChessBattleKind::Standalone);
    CHECK_FALSE(session->exportReplay());

    ChessSessionState state;
    state.money = 44;
    state.fight = 3;
    state.phase = ChessSessionPhase::BattleResolution;
    state.preparedBattle = session->state().preparedBattle;
    HeadlessBattleResult battle;
    battle.summary.outcome = Battle::BattleOutcome::PlayerVictory;
    battle.summary.endFrame = 10;
    ChessRunRandom random(77);
    std::vector<ChessSemanticEvent> events;
    ChessProgressionRules::applyBattleResult(
        state,
        session->content(),
        random,
        battle,
        events);
    CHECK(state.phase == ChessSessionPhase::Management);
    CHECK_FALSE(state.preparedBattle);
    CHECK(state.money == 44);
    CHECK(state.fight == 3);
    REQUIRE(events.size() == 1);
    CHECK(events.front().type == ChessSemanticEventType::BattleEnded);
}

TEST_CASE("standalone battle surrender completes immediately as defeat", "[chess][standalone][surrender]")
{
    std::string error;
    auto built = ChessStandaloneBattle::prepare(standaloneContent(), basicRequest(), error);
    REQUIRE(built);
    auto session = std::move(*built).createSession();
    const auto before = session->state();
    ChessAction start;
    start.type = ChessActionType::StartBattle;
    REQUIRE(session->beginAction(start).transitionPending);
    REQUIRE(session->advanceAutomatic(1).framesAdvanced == 1);
    const auto surrendered = session->surrenderBattle();
    REQUIRE(surrendered.completedAction);
    CHECK(session->state().phase == ChessSessionPhase::Management);
    CHECK(session->state().lastBattleOutcome == Battle::BattleOutcome::PlayerDefeat);
    CHECK(session->state().lastBattleEndFrame == 1);
    CHECK(session->state().money == before.money);
    CHECK(session->state().fight == before.fight);
    CHECK_FALSE(session->exportReplay());
}

TEST_CASE("standalone battle allows enemy counts supported by battle map", "[chess][standalone]")
{
    auto request = basicRequest();
    request.mapId = 7;
    request.teams[1].pieces.assign(12, ChessStandaloneBattlePiece{20});

    std::string error;
    auto built = ChessStandaloneBattle::prepare(standaloneContent(), request, error);

    REQUIRE(built);
    CHECK(error.empty());
    CHECK(built->preparedBattle.chosenMapId == 7);
    CHECK(BattleSetupFactory::requiredFormationSlots(built->preparedBattle, 1) == 12);
    REQUIRE(built->preparedBattle.units.size() == 13);
    CHECK(built->preparedBattle.units.back().x == 29);
}

TEST_CASE("standalone battle keeps both teams' pieces and inner powers independent", "[chess][standalone][pvp]")
{
    auto request = basicRequest();
    request.teams[0].pieces.front() = {10, 2, 501, 502, 101, 4};
    request.teams[1].pieces.front() = {20, 3, -1, -1, 202, 8};
    auto baselineRequest = request;
    request.teams[0].obtainedNeigongIds.insert(701);
    request.teams[1].obtainedNeigongIds.insert(702);

    std::string error;
    auto baselineBuild = ChessStandaloneBattle::prepare(
        standaloneContent(),
        baselineRequest,
        error);
    REQUIRE(baselineBuild);
    auto baselineInput = BattleSetupFactory::build(
        baselineBuild->preparedBattle,
        *baselineBuild->content,
        kChessBattleFrameLimit);
    auto baselineCreation = Battle::BattleRuntimeSession::createInitialized(
        std::move(baselineInput));

    auto built = ChessStandaloneBattle::prepare(standaloneContent(), request, error);
    REQUIRE(built);
    auto input = BattleSetupFactory::build(
        built->preparedBattle,
        *built->content,
        kChessBattleFrameLimit);
    REQUIRE(input.units.size() == 2);
    CHECK(input.units[0].star == 2);
    CHECK(input.units[0].weaponId == 501);
    CHECK(input.units[0].armorId == 502);
    CHECK(input.units[0].fightsWon == 4);
    CHECK(input.units[1].star == 3);
    CHECK(input.units[1].fightsWon == 8);
    CHECK(input.setup.obtainedNeigongMagicIdsByTeam[0] == std::vector<int>{701});
    CHECK(input.setup.obtainedNeigongMagicIdsByTeam[1] == std::vector<int>{702});

    auto creation = Battle::BattleRuntimeSession::createInitialized(std::move(input));
    const auto baselineAlly = std::ranges::find(
        baselineCreation.initialization.roleDeltas,
        1,
        &Battle::BattleInitializationRoleDelta::unitId);
    const auto baselineEnemy = std::ranges::find(
        baselineCreation.initialization.roleDeltas,
        2,
        &Battle::BattleInitializationRoleDelta::unitId);
    const auto ally = std::ranges::find(
        creation.initialization.roleDeltas,
        1,
        &Battle::BattleInitializationRoleDelta::unitId);
    const auto enemy = std::ranges::find(
        creation.initialization.roleDeltas,
        2,
        &Battle::BattleInitializationRoleDelta::unitId);
    REQUIRE(baselineAlly != baselineCreation.initialization.roleDeltas.end());
    REQUIRE(baselineEnemy != baselineCreation.initialization.roleDeltas.end());
    REQUIRE(ally != creation.initialization.roleDeltas.end());
    REQUIRE(enemy != creation.initialization.roleDeltas.end());
    CHECK(ally->stats.attack == baselineAlly->stats.attack + 11);
    CHECK(enemy->stats.attack == baselineEnemy->stats.attack + 23);
}
