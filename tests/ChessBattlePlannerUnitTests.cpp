#include "BattleSetupFactory.h"
#include "BattleSceneUnitStore.h"
#include "ChessBattleMapCatalog.h"
#include "ChessBattlePlanner.h"
#include "ChessCombo.h"
#include "ChessGameSessionTestHelpers.h"
#include "HeadlessBattleRunner.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <format>
#include <set>
#include <tuple>

using namespace KysChess;

namespace
{

std::shared_ptr<const ChessGameContent> battleContent()
{
    ChessGameContentData data;
    data.difficulty = Difficulty::Normal;
    data.balance.minBattleSize = 1;
    data.balance.enemyTable = {{{1, 1}}};
    ChessRoleDefinition ally;
    ally.ID = 10;
    ally.Name = "我方";
    ally.Cost = 1;
    ally.MaxHP = 100;
    ally.Attack = 10;
    ally.Defence = 5;
    data.roles.emplace(ally.ID, ally);
    ChessRoleDefinition enemy = ally;
    enemy.ID = 20;
    enemy.Name = "敵方";
    data.roles.emplace(enemy.ID, enemy);
    data.poolRoleIds = {20};

    ChessBattleMapDefinition map;
    map.id = 6;
    map.battlefieldId = 3;
    map.teammateRoleIds = std::vector<int>(10, 0);
    map.enemyRoleIds = std::vector<int>(20, 0);
    for (int index = 0; index < 10; ++index)
    {
        map.teammateX.push_back(20 + index);
        map.teammateY.push_back(20);
    }
    for (int index = 0; index < 20; ++index)
    {
        map.enemyX.push_back(50 - index);
        map.enemyY.push_back(59);
    }
    data.battleMaps.emplace(map.id, map);
    ChessBattlefieldDefinition field;
    field.id = 3;
    field.layers.assign(2 * 64 * 64, 0);
    data.battlefields.emplace(field.id, std::move(field));
    return std::make_shared<const ChessGameContent>(std::move(data));
}

ChessSessionState deployedState()
{
    ChessSessionState state;
    ChessSessionPiece piece;
    piece.instanceId = 1;
    piece.roleId = 10;
    piece.deployed = true;
    state.roster.emplace(piece.instanceId, piece);
    state.formationSlots[0] = piece.instanceId;
    state.nextChessInstanceId = 2;
    return state;
}

void addPlannerRole(ChessGameContentData& data, int roleId, int tier, std::string name)
{
    ChessRoleDefinition role;
    role.ID = roleId;
    role.Name = std::move(name);
    role.Cost = tier;
    role.MaxHP = 100;
    role.Attack = 10;
    role.Defence = 5;
    data.roles.emplace(role.ID, std::move(role));
}

void addPlannerMap(ChessGameContentData& data)
{
    ChessBattleMapDefinition map;
    map.id = 6;
    map.battlefieldId = 3;
    map.teammateRoleIds = std::vector<int>(10, -1);
    map.enemyRoleIds = std::vector<int>(20, -1);
    for (int index = 0; index < 10; ++index)
    {
        map.teammateX.push_back(20 + index);
        map.teammateY.push_back(20);
    }
    for (int index = 0; index < 20; ++index)
    {
        map.enemyX.push_back(50 - index);
        map.enemyY.push_back(59);
    }
    data.battleMaps.emplace(map.id, std::move(map));
    ChessBattlefieldDefinition field;
    field.id = 3;
    field.layers.assign(2 * 64 * 64, 0);
    data.battlefields.emplace(field.id, std::move(field));
}

std::shared_ptr<const ChessGameContent> enemySynergyContent(
    Difficulty difficulty,
    bool noSynergyFight,
    bool reversePool = false)
{
    ChessGameContentData data;
    data.difficulty = difficulty;
    data.balance.minBattleSize = 1;
    data.balance.enemyTable = {{
        {1, 1},
        {1, 1},
        {2, 1},
        {2, 1},
    }};
    if (noSynergyFight)
    {
        data.balance.noSynergyFights = {1};
    }
    addPlannerRole(data, 10, 1, "我方");
    for (const auto [roleId, tier] : std::vector<std::pair<int, int>>{
             {101, 1}, {102, 1}, {111, 1}, {112, 1},
             {201, 2}, {202, 2}, {211, 2}, {212, 2},
         })
    {
        addPlannerRole(data, roleId, tier, std::format("敵方{}", roleId));
        data.poolRoleIds.push_back(roleId);
    }
    if (reversePool)
    {
        std::ranges::reverse(data.poolRoleIds);
    }

    ComboDef combo;
    combo.id = 0;
    combo.name = "敵方組合";
    combo.memberRoleIds = {101, 102, 201, 202};
    combo.thresholds.push_back({3, "成形"});
    data.combos.push_back(std::move(combo));
    addPlannerMap(data);
    return std::make_shared<const ChessGameContent>(std::move(data));
}

std::shared_ptr<const ChessGameContent> enemyEquipmentContent(bool equipBoth)
{
    ChessGameContentData data;
    data.difficulty = Difficulty::Easy;
    data.balance.minBattleSize = 1;
    data.balance.enemyTable = {{{1, 3}, {1, 3}, {1, 2}}};
    data.balance.enemyEquipmentLevels.push_back({1, 4, 1, equipBoth});
    addPlannerRole(data, 10, 1, "我方");
    for (const int roleId : {101, 102, 103, 104})
    {
        addPlannerRole(data, roleId, 1, std::format("敵方{}", roleId));
        data.poolRoleIds.push_back(roleId);
    }
    data.equipment.push_back({501, 1, 0});
    data.equipment.push_back({502, 1, 1});
    addPlannerMap(data);
    return std::make_shared<const ChessGameContent>(std::move(data));
}

std::vector<const PreparedChessBattleUnit*> enemyUnits(const PreparedChessBattle& prepared)
{
    std::vector<const PreparedChessBattleUnit*> result;
    for (const auto& unit : prepared.units)
    {
        if (unit.team == 1)
        {
            result.push_back(&unit);
        }
    }
    return result;
}

bool enemyComboActive(const PreparedChessBattle& prepared, const ChessGameContent& content)
{
    ChessSessionState state;
    int instanceId = 1;
    for (const auto* unit : enemyUnits(prepared))
    {
        ChessSessionPiece piece;
        piece.instanceId = instanceId++;
        piece.roleId = unit->roleId;
        piece.star = unit->star;
        piece.deployed = true;
        state.roster.emplace(piece.instanceId, piece);
    }
    return evaluateChessComboProgress(state, content, content.combos().front()).active;
}

}

TEST_CASE("battle planning captures the complete pre-draw checkpoint", "[chess][planner][determinism]")
{
    const auto content = battleContent();
    const auto state = deployedState();
    ChessRunRandom random(123);
    const auto checkpoint = random.checkpointPreparation();

    const auto prepared = ChessBattlePlanner::prepareCampaign(state, *content, random);

    CHECK(prepared.preparationCheckpoint == checkpoint);
    REQUIRE(prepared.units.size() == 2);
    CHECK(prepared.units[0].unitId == 1);
    CHECK(prepared.units[1].unitId == 2);
    CHECK(prepared.units[0].x == ChessBattleMapCatalog::find(6)->teammatePositions[0].x);
    CHECK(prepared.units[0].y == ChessBattleMapCatalog::find(6)->teammatePositions[prepared.units[0].formationSlot].y);
    CHECK(prepared.units[1].x == 50);
    CHECK(prepared.units[1].y == 59);
    CHECK(prepared.mapCandidates == std::vector<int>{6});
    CHECK(prepared.chosenMapId == 6);
    CHECK(random.streamState(ChessRngStream::EnemyLineup).rawDrawCount > 0);
    CHECK(random.streamState(ChessRngStream::MapSelection).rawDrawCount == 1);
    CHECK(random.streamState(ChessRngStream::BattleSeed).rawDrawCount > 0);
}

TEST_CASE("campaign battle planning preserves persistent empty formation slots", "[chess][planner][formation]")
{
    const auto content = battleContent();
    auto state = deployedState();
    state.formationSlots[0] = -1;
    state.formationSlots[9] = 1;
    ChessRunRandom random(123);

    const auto prepared = ChessBattlePlanner::prepareCampaign(state, *content, random);

    REQUIRE(prepared.units.size() == 2);
    CHECK(prepared.units[0].formationSlot == 9);
    CHECK(prepared.units[0].x == ChessBattleMapCatalog::find(6)->teammatePositions[9].x);
    CHECK(prepared.units[0].y == ChessBattleMapCatalog::find(6)->teammatePositions[prepared.units[0].formationSlot].y);
}

TEST_CASE("configured map choice effect controls whether preparation requires a decision", "[chess][planner][map][config]")
{
    const auto content = Test::configuredMapChoiceContent();

    SECTION("inactive configured threshold selects a fitting map automatically")
    {
        ChessSessionState state;
        state.roster.emplace(1, ChessSessionPiece{1, 10, 1, true});
        state.formationSlots[0] = 1;
        ChessRunRandom random(100);

        const auto prepared = ChessBattlePlanner::prepareCampaign(state, *content, random);

        CHECK(prepared.mapCandidates == std::vector<int>{6, 17});
        CHECK(std::ranges::contains(prepared.mapCandidates, prepared.chosenMapId));
        CHECK(random.streamState(ChessRngStream::MapSelection).rawDrawCount == 1);
    }

    SECTION("active configured threshold leaves the explicit decision pending")
    {
        ChessSessionState state;
        state.roster.emplace(1, ChessSessionPiece{1, 10, 2, true});
        state.formationSlots[0] = 1;
        ChessRunRandom random(100);

        const auto prepared = ChessBattlePlanner::prepareCampaign(state, *content, random);

        CHECK(prepared.mapCandidates == std::vector<int>{6, 17});
        CHECK(prepared.chosenMapId == -1);
        CHECK(random.streamState(ChessRngStream::MapSelection).rawDrawCount == 0);
    }

    SECTION("configured equipment substitution contributes to the threshold")
    {
        ChessSessionState state;
        state.roster.emplace(1, ChessSessionPiece{1, 10, 1, true});
        ChessSessionPiece proxy{2, 30, 1, true};
        proxy.weaponInstanceId = 1;
        state.roster.emplace(proxy.instanceId, proxy);
        state.formationSlots[0] = 1;
        state.formationSlots[1] = 2;
        state.equipmentInventory.emplace(1, ChessEquipmentInstance{1, 500, proxy.instanceId});

        CHECK(chessRosterHasActiveManagementRule(
            state,
            *content,
            ChessNonBattleRuleKind::BattleMapChoice));

        ChessRunRandom random(100);
        const auto prepared = ChessBattlePlanner::prepareCampaign(state, *content, random);

        CHECK(prepared.mapCandidates == std::vector<int>{6, 17});
        CHECK(prepared.chosenMapId == -1);
        CHECK(random.streamState(ChessRngStream::MapSelection).rawDrawCount == 0);
    }
}

TEST_CASE("reroll rekeys every preparation result deterministically", "[chess][planner][determinism]")
{
    const auto content = battleContent();
    const auto state = deployedState();
    ChessRunRandom first(456);
    ChessRunRandom second(456);
    first.rerollEnemySeed();
    second.rerollEnemySeed();

    const auto a = ChessBattlePlanner::prepareCampaign(state, *content, first);
    const auto b = ChessBattlePlanner::prepareCampaign(state, *content, second);

    CHECK(a == b);
    CHECK(first.enemyPlanKey() == second.enemyPlanKey());
}

TEST_CASE("normal and hard enemy planning restores synergy bias and configured anti-synergy fights", "[chess][planner][enemy][synergy]")
{
    for (const auto difficulty : {Difficulty::Normal, Difficulty::Hard})
    {
        const auto regular = enemySynergyContent(difficulty, false);
        const auto antiSynergy = enemySynergyContent(difficulty, true);
        int regularActive = 0;
        int antiSynergyActive = 0;
        for (std::uint64_t seed = 1; seed <= 64; ++seed)
        {
            ChessRunRandom regularRandom(seed);
            ChessRunRandom antiRandom(seed);
            const auto regularPrepared = ChessBattlePlanner::prepareCampaign(
                deployedState(),
                *regular,
                regularRandom);
            const auto antiPrepared = ChessBattlePlanner::prepareCampaign(
                deployedState(),
                *antiSynergy,
                antiRandom);
            regularActive += enemyComboActive(regularPrepared, *regular) ? 1 : 0;
            antiSynergyActive += enemyComboActive(antiPrepared, *antiSynergy) ? 1 : 0;

            const auto enemies = enemyUnits(regularPrepared);
            std::set<int> uniqueRoleIds;
            for (const auto* enemy : enemies)
            {
                uniqueRoleIds.insert(enemy->roleId);
            }
            CHECK(uniqueRoleIds.size() == enemies.size());
        }
        CHECK(regularActive > antiSynergyActive);
    }
}

TEST_CASE("easy enemy planning ignores no-synergy tuning while configured pool ordering stays canonical", "[chess][planner][enemy][determinism]")
{
    const auto easy = enemySynergyContent(Difficulty::Easy, false);
    const auto easyNoSynergy = enemySynergyContent(Difficulty::Easy, true);
    const auto reversedPool = enemySynergyContent(Difficulty::Easy, false, true);
    ChessRunRandom first(314159);
    ChessRunRandom second(314159);
    ChessRunRandom third(314159);

    const auto normalOrder = ChessBattlePlanner::prepareCampaign(deployedState(), *easy, first);
    const auto ignoredTuning = ChessBattlePlanner::prepareCampaign(deployedState(), *easyNoSynergy, second);
    const auto reversed = ChessBattlePlanner::prepareCampaign(deployedState(), *reversedPool, third);

    const auto roleIds = [](const PreparedChessBattle& prepared) {
        std::vector<int> result;
        for (const auto* unit : enemyUnits(prepared))
        {
            result.push_back(unit->roleId);
        }
        return result;
    };
    CHECK(roleIds(normalOrder) == roleIds(ignoredTuning));
    CHECK(roleIds(normalOrder) == roleIds(reversed));
}

TEST_CASE("enemy equipment restores single-slot type sampling and source-order targeting", "[chess][planner][enemy][equipment]")
{
    const auto content = enemyEquipmentContent(false);
    bool sawWeapon = false;
    bool sawArmor = false;
    for (std::uint64_t seed = 1; seed <= 64; ++seed)
    {
        ChessRunRandom random(seed);
        const auto prepared = ChessBattlePlanner::prepareCampaign(deployedState(), *content, random);
        const auto enemies = enemyUnits(prepared);
        REQUIRE(enemies.size() == 3);

        int equippedCount = 0;
        for (const auto* enemy : enemies)
        {
            const int itemCount = (enemy->weaponItemId >= 0 ? 1 : 0)
                + (enemy->armorItemId >= 0 ? 1 : 0);
            CHECK(itemCount <= 1);
            equippedCount += itemCount;
        }
        CHECK(equippedCount == 1);
        CHECK(enemies[0]->unitId < enemies[1]->unitId);
        CHECK((enemies[0]->weaponItemId >= 0) != (enemies[0]->armorItemId >= 0));
        CHECK(enemies[1]->weaponItemId == -1);
        CHECK(enemies[1]->armorItemId == -1);
        sawWeapon = sawWeapon || enemies[0]->weaponItemId == 501;
        sawArmor = sawArmor || enemies[0]->armorItemId == 502;
    }
    CHECK(sawWeapon);
    CHECK(sawArmor);
}

TEST_CASE("enemy dual-equipment levels equip both slots on the highest-priority enemy", "[chess][planner][enemy][equipment]")
{
    const auto content = enemyEquipmentContent(true);
    ChessRunRandom random(7);
    const auto prepared = ChessBattlePlanner::prepareCampaign(deployedState(), *content, random);
    const auto enemies = enemyUnits(prepared);

    REQUIRE(enemies.size() == 3);
    CHECK(enemies[0]->weaponItemId == 501);
    CHECK(enemies[0]->armorItemId == 502);
    CHECK(enemies[1]->weaponItemId == -1);
    CHECK(enemies[1]->armorItemId == -1);
}

TEST_CASE("setup factory applies formation before runtime initialization", "[chess][planner][battle][determinism]")
{
    const auto content = battleContent();
    ChessRunRandom random(789);
    auto prepared = ChessBattlePlanner::prepareCampaign(deployedState(), *content, random);
    prepared.formationSwaps.emplace_back(1, 1);
    prepared.formationSwaps.clear();

    const auto first = BattleSetupFactory::build(prepared, *content, 1);
    const auto second = BattleSetupFactory::build(prepared, *content, 1);

    REQUIRE(first.units.size() == second.units.size());
    CHECK(first.units[0].unitId == second.units[0].unitId);
    CHECK(first.units[0].gridX == second.units[0].gridX);
    CHECK(first.units[1].gridY == second.units[1].gridY);
    CHECK(first.units[0].faceTowards == Towards_LeftDown);
    CHECK(first.units[0].motion.facing.x == -1);
    CHECK(first.units[0].motion.facing.y == 1);
    CHECK(first.units[1].faceTowards == Towards_RightUp);
    CHECK(first.units[1].motion.facing.x == 1);
    CHECK(first.units[1].motion.facing.y == -1);
    const auto firstResult = HeadlessBattleRunner::run(first);
    const auto secondResult = HeadlessBattleRunner::run(second);
    CHECK(firstResult.digest == secondResult.digest);
    CHECK(firstResult.summary.outcome == Battle::BattleOutcome::Timeout);
}
TEST_CASE("normal map selection never falls back to raw map data", "[chess][planner][battle][map]")
{
    ChessGameContentData data;
    for (const auto [id, allyCapacity, enemyCapacity] : std::vector<std::tuple<int, int, int>>{
             {701, 2, 3},
             {702, 4, 5},
             {703, 3, 4},
         })
    {
        ChessBattleMapDefinition map;
        map.id = id;
        map.teammateX.resize(allyCapacity);
        map.teammateY.resize(allyCapacity);
        map.enemyX.resize(enemyCapacity);
        map.enemyY.resize(enemyCapacity);
        data.battleMaps.emplace(id, std::move(map));
    }
    const ChessGameContent content(std::move(data));

    CHECK(ChessBattleMapCatalog::fittingMapIds(content, 8, 8).empty());
    CHECK(ChessBattleMapCatalog::fittingMapIds(content, 1, 1).empty());
}TEST_CASE("eleven piece maps retain existing clone candidates before authored supplemental cells", "[chess][planner][map][clone]")
{
    ChessGameContentData data;
    Test::addCampaignTestMaps(data);
    ChessBattleMapDefinition pvp;
    pvp.id = ChessPvpMapLayout::BattleId;
    pvp.battlefieldId = ChessPvpMapLayout::BattlefieldId;
    data.battleMaps.emplace(pvp.id, pvp);
    ChessBattlefieldDefinition field;
    field.id = ChessPvpMapLayout::BattlefieldId;
    field.layers.assign(2 * 64 * 64, 0);
    data.battlefields.emplace(field.id, std::move(field));
    ChessRoleDefinition role;
    role.ID = 10;
    role.Cost = 1;
    role.MaxHP = 100;
    data.roles.emplace(role.ID, role);
    ComboDef combo;
    combo.id = 0;
    combo.memberRoleIds = {10};
    EffectRule clones;
    clones.id = EffectRuleId{1};
    clones.event = EffectEvent::BattleInitialized;
    clones.actions.push_back({StateMachineAction{GenerateClonesAction{3}}});
    combo.thresholds.push_back({.count = 1, .rules = {clones}});
    data.combos.push_back(std::move(combo));
    const ChessGameContent content(std::move(data));
    for (bool arena : {false, true})
    {
        PreparedChessBattle battle;
        battle.kind = PreparedChessBattleKind::Standalone;
        battle.layout = arena ? PreparedChessBattleLayout::PvpArena : PreparedChessBattleLayout::Standard;
        battle.chosenMapId = arena ? ChessPvpMapLayout::BattleId : 6;
        for (int team = 0; team < 2; ++team)
            for (int i = 0; i < (arena || team == 0 ? 11 : 10); ++i)
                battle.units.push_back({.unitId = static_cast<int>(battle.units.size()) + 1,
                    .roleId = 10, .team = team, .formationSlot = i, .tier = 1});
        auto input = BattleSetupFactory::build(battle, content, 1);
        if (!arena)
        {
            const auto& supplemental = ChessBattleMapCatalog::find(6)->enemyClonePositions;
            std::vector<std::pair<int, int>> enemyCells;
            for (const auto& cell : input.setup.cloneCells)
                if (cell.team == 1) enemyCells.emplace_back(cell.x, cell.y);
            REQUIRE(enemyCells.size() == 3);
            for (int i = 0; i < 3; ++i) CHECK(enemyCells[i] == std::pair{supplemental[i].x, supplemental[i].y});
        }
        const auto result = HeadlessBattleRunner::run(std::move(input));
        CHECK(std::ranges::count(result.finalRuntime.units.cores(), 0, [](const auto& unit) { return unit.team; }) == 14);
        CHECK(std::ranges::count(result.finalRuntime.units.cores(), 1, [](const auto& unit) { return unit.team; }) == (arena ? 14 : 13));
    }
    PreparedChessBattle fewerEnemies;
    fewerEnemies.kind = PreparedChessBattleKind::Standalone;
    fewerEnemies.chosenMapId = 6;
    fewerEnemies.units = {{.unitId = 1, .roleId = 10, .team = 0, .tier = 1},
        {.unitId = 2, .roleId = 10, .team = 1, .tier = 1}};
    const auto input = BattleSetupFactory::build(fewerEnemies, content, 1);
    const auto firstEnemyCell = std::ranges::find(input.setup.cloneCells, 1, [](const auto& cell) { return cell.team; });
    REQUIRE(firstEnemyCell != input.setup.cloneCells.end());
    CHECK(firstEnemyCell->x == content.battleMaps().at(6).enemyX[1]);
    CHECK(firstEnemyCell->y == content.battleMaps().at(6).enemyY[1]);
}
