#include "BiomeKit.h"
#include "ChessProgressionPlan.h"
#include "ChessSubSceneCatalog.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <set>

using namespace KysChess;

namespace
{

ChessGameContent syntheticProgressionContent(int totalFights)
{
    ChessGameContentData data;
    data.balance.totalFights = totalFights;
    data.balance.bossInterval = 4;
    data.balance.rewardBase = 5;
    data.balance.rewardGrowth = 10;
    data.balance.bossRewardBonus = 6;
    data.balance.battleExp = 2;
    data.balance.bossBattleExp = 6;
    data.balance.noSynergyFights = { 1, 5 };
    data.balance.banUnlocks = {
        { .afterFight = 4, .slots = 4, .maxTier = 2 },
        { .afterFight = 8, .slots = 4, .maxTier = 3 },
    };
    data.balance.legendaryShop = { .unlockFight = totalFights - 1, .price = 30 };
    data.balance.enemyEquipmentLevels = {
        { .fight = 16, .maxTier = 2, .count = 1, .equipBoth = false },
        { .fight = 28, .maxTier = 4, .count = 6, .equipBoth = true },
    };
    data.balance.playerEquipmentRewards = {
        { .fight = 3, .maxTier = 1, .choices = 5, .additionalOptionCost = 6, .minTier = 1 },
        { .fight = 11, .maxTier = 2, .choices = 5, .additionalOptionCost = 6, .minTier = 1 },
    };
    data.balance.talentEquipmentRewards[ChessTalentId::DivineArms] = {
        { .fight = 7, .maxTier = 2, .choices = 6, .additionalOptionCost = 6, .minTier = 1 },
    };
    data.neigongConfig.choiceCount = 3;
    data.neigongConfig.additionalOptionCost = 5;
    data.neigongConfig.tiersByBoss = {
        { 0, { 1 } },
        { 1, { 1, 2 } },
        { 3, { 2, 3 } },
    };
    data.balance.enemyTable.resize(static_cast<std::size_t>(totalFights));
    for (int i = 0; i < totalFights; ++i)
    {
        data.balance.enemyTable[static_cast<std::size_t>(i)] = {
            { .tier = 1 + (i % 3), .star = 1 + (i / 10) },
            { .tier = 2, .star = 1 + (i / 8) },
        };
    }
    return ChessGameContent(std::move(data));
}

ChessBattlefieldDefinition syntheticOutdoorBattlefield()
{
    constexpr int grid = 64;
    constexpr int cells = grid * grid;
    ChessBattlefieldDefinition field;
    field.id = 24;
    field.layers.assign(static_cast<std::size_t>(cells * 2), 0);
    for (int y = 10; y < 50; ++y)
    {
        for (int x = 10; x < 50; ++x)
        {
            field.layers[static_cast<std::size_t>(x + y * grid)] = 35 * 2;    // grass
        }
    }
    // Add trees and boulders on the building layer.
    field.layers[static_cast<std::size_t>(cells + 15 + 15 * grid)] = 1400 * 2;
    field.layers[static_cast<std::size_t>(cells + 20 + 20 * grid)] = 1404 * 2;
    field.layers[static_cast<std::size_t>(cells + 25 + 25 * grid)] = 1160 * 2;
    return field;
}

}    // namespace

TEST_CASE("progression roadmap builds linear DAG with rewards, milestones, and themes", "[chess][progression][plan]")
{
    const auto content = syntheticProgressionContent(28);
    ChessSessionState state;
    state.fight = 2;
    state.talent = ChessTalentId::DivineArms;

    const auto roadmap = buildChessProgressionRoadmap(state, content);
    REQUIRE(roadmap.nodes.size() == 28);
    REQUIRE(roadmap.acts.size() == 7);
    REQUIRE(roadmap.currentNodeId == 2);
    REQUIRE_FALSE(roadmap.campaignComplete);

    // Verify linear DAG edges and act grouping.
    for (int i = 0; i < 28; ++i)
    {
        const auto& node = roadmap.nodes[static_cast<std::size_t>(i)];
        REQUIRE(node.id == i);
        REQUIRE(node.fightNumber == i + 1);
        REQUIRE(node.actIndex == i / 4);
        if (i < 27)
        {
            REQUIRE(node.nextNodeIds == std::vector<int>{ i + 1 });
        }
        else
        {
            REQUIRE(node.nextNodeIds.empty());
            REQUIRE(node.isFinal);
        }
    }

    // Fight 3 has base equipment reward.
    const auto* fight3 = roadmap.node(2);
    REQUIRE(fight3 != nullptr);
    REQUIRE(std::ranges::any_of(fight3->rewards, [](const auto& r) {
        return r.kind == ChessProgressionRewardKind::Equipment && r.minTier == 1 && r.maxTier == 1;
    }));

    // Fight 4 is milestone with Neigong + ForcedBan.
    const auto* fight4 = roadmap.node(3);
    REQUIRE(fight4 != nullptr);
    REQUIRE(fight4->isMilestone);
    REQUIRE(std::ranges::any_of(fight4->rewards, [](const auto& r) {
        return r.kind == ChessProgressionRewardKind::Neigong;
    }));
    REQUIRE(std::ranges::any_of(fight4->rewards, [](const auto& r) {
        return r.kind == ChessProgressionRewardKind::ForcedBan && r.count == 4;
    }));

    // Fight 7 has DivineArms talent equipment reward.
    const auto* fight7 = roadmap.node(6);
    REQUIRE(fight7 != nullptr);
    REQUIRE(std::ranges::any_of(fight7->rewards, [](const auto& r) {
        return r.kind == ChessProgressionRewardKind::TalentEquipment;
    }));

    // Enemy equipment schedule is cumulative threshold (fight 18 inherits fight 16's schedule).
    REQUIRE(roadmap.node(14)->enemyEquipmentCount == 0);
    REQUIRE(roadmap.node(15)->enemyEquipmentCount == 1);
    REQUIRE(roadmap.node(17)->enemyEquipmentCount == 1);
    REQUIRE(roadmap.node(27)->enemyEquipmentCount == 6);
    REQUIRE(roadmap.node(27)->enemyDualEquipment);

    // Fight 27 unlocks DivineWeaponShop for DivineArms.
    REQUIRE(std::ranges::any_of(roadmap.node(26)->rewards, [](const auto& r) {
        return r.kind == ChessProgressionRewardKind::DivineWeaponShop;
    }));
}

TEST_CASE("32-fight hard roadmap uses SanctumGauntlet for final act", "[chess][progression][plan]")
{
    const auto content = syntheticProgressionContent(32);
    ChessSessionState state;
    state.fight = 29;
    const auto roadmap = buildChessProgressionRoadmap(state, content);
    REQUIRE(roadmap.acts.size() == 8);
    REQUIRE(roadmap.acts[0].theme == ChessStageThemeId::LeiguSpring);
    REQUIRE(roadmap.acts[6].theme == ChessStageThemeId::PalaceFinale);
    REQUIRE(roadmap.acts[7].theme == ChessStageThemeId::SanctumGauntlet);
    REQUIRE(roadmap.currentAct()->theme == ChessStageThemeId::SanctumGauntlet);
}

TEST_CASE("The garden and observatory replace repeated acts without changing the finales", "[chess][progression][plan]")
{
    for (const int fights : {24, 28, 32})
    {
        const auto content = syntheticProgressionContent(fights);
        const auto roadmap = buildChessProgressionRoadmap({}, content);
        CHECK(roadmap.acts[2].theme == ChessStageThemeId::PeachValley);
        CHECK(roadmap.acts[4].theme == ChessStageThemeId::StarTerrace);
        CHECK(roadmap.acts.back().theme == (fights == 32 ? ChessStageThemeId::SanctumGauntlet : ChessStageThemeId::PalaceFinale));
        std::set<int> hubs;
        for (const auto& act : roadmap.acts)
        {
            const auto& info = chessStageThemeInfo(act.theme);
            REQUIRE(hubs.insert(info.hubSubMapId).second);
            const auto* layout = findChessHubScene(info.hubSubMapId);
            REQUIRE(layout);
            CHECK(layout->name == info.venueName);
            CHECK(layout->theme == act.theme);
            for (int id : act.nodeIds) CHECK(chessStageThemeForFight(id, content.balance()) == act.theme);
        }
    }
}

TEST_CASE("battlefield biome theme overrides preserve occupancy while reskinning ground and trees", "[chess][biome][theme]")
{
    const auto field = syntheticOutdoorBattlefield();
    const auto basePlan = resolveBattlefieldBiomeKit(field, BiomeThemeOverride::None).value();

    constexpr std::array<BiomeThemeOverride, 8> themes{
        BiomeThemeOverride::PeachValley,
        BiomeThemeOverride::StarTerrace,
        BiomeThemeOverride::SpringBamboo,
        BiomeThemeOverride::JiangnanRiverside,
        BiomeThemeOverride::SongshanAutumn,
        BiomeThemeOverride::SnowPeak,
        BiomeThemeOverride::PalaceFinale,
        BiomeThemeOverride::SanctumGauntlet,
    };

    for (const auto theme : themes)
    {
        const auto themed = resolveBattlefieldBiomeKit(field, theme).value();
        REQUIRE(themed.cells.size() == basePlan.cells.size());
        for (std::size_t i = 0; i < basePlan.cells.size(); ++i)
        {
            REQUIRE(themed.cells[i].occupied == basePlan.cells[i].occupied);
        }
    }

    const auto snowPlan = resolveBattlefieldBiomeKit(field, BiomeThemeOverride::SnowPeak).value();
    REQUIRE(std::ranges::contains(snowPlan.requiredPacks, BiomeKitPack::SnowMountain));
    REQUIRE(snowPlan.at(12, 12).ground.pack == BiomeKitPack::SnowMountain);
    REQUIRE(snowPlan.at(15, 15).foregroundPrimary.pack == BiomeKitPack::SnowMountain);

    const auto autumnPlan = resolveBattlefieldBiomeKit(field, BiomeThemeOverride::SongshanAutumn).value();
    const auto autumnTree = autumnPlan.at(15, 15).foregroundPrimary;
    REQUIRE((autumnTree.pack == BiomeKitPack::MountainSect || autumnTree.pack == BiomeKitPack::SharedNature));
    for (auto theme : {BiomeThemeOverride::PeachValley, BiomeThemeOverride::StarTerrace})
    {
        const auto plan = resolveBattlefieldBiomeKit(field, theme).value();
        CHECK(std::ranges::contains(plan.requiredPacks, BiomeKitPack::ChessHubs));
        CHECK(plan.at(15, 15).foregroundPrimary.pack == BiomeKitPack::ChessHubs);
        CHECK(plan.at(12, 12).ground == basePlan.at(12, 12).ground);
        CHECK(plan.at(25, 25).foregroundPrimary == basePlan.at(25, 25).foregroundPrimary);
        CHECK_FALSE(isLuminousKitProp(plan.at(20, 20).foregroundPrimary));
    }
}

TEST_CASE("custom thematic hub subscenes build valid plans and apply dynamic overlays", "[chess][subscene][catalog]")
{
    REQUIRE(isBiomeKitTextureGroup("kit-chess-hubs"));
    REQUIRE(biomeKitTextureGroup(BiomeKitPack::ChessHubs) == "kit-chess-hubs");

    for (const int hubId : { 1001, 1002, 1003, 1004, 1005, 1006, 1007 })
    {
        REQUIRE(isChessHubSubMap(hubId));
        REQUIRE(isCustomChessHubSubMap(hubId));
        const auto* layout = findChessHubScene(hubId);
        REQUIRE(layout != nullptr);

        auto plan = buildCustomChessHubPlan(hubId);
        REQUIRE(plan.cells.size() == BiomeKitScenePlan::kCellCount);
        REQUIRE_FALSE(plan.requiredPacks.empty());
        // Spawn is inside walkable bounds, grounded, and unobstructed.
        REQUIRE(layout->spawnPos.x >= layout->walkableMin.x);
        REQUIRE(layout->spawnPos.x <= layout->walkableMax.x);
        REQUIRE(layout->spawnPos.y >= layout->walkableMin.y);
        REQUIRE(layout->spawnPos.y <= layout->walkableMax.y);
        REQUIRE(plan.at(layout->spawnPos.x, layout->spawnPos.y).ground.valid());
        REQUIRE_FALSE(plan.at(layout->spawnPos.x, layout->spawnPos.y).occupied);
        for (const auto pt : {layout->rewardAnchor, layout->milestoneLeftAnchor, layout->milestoneRightAnchor})
            CHECK_FALSE(plan.at(pt.x, pt.y).occupied);
        if (layout->theme == ChessStageThemeId::StarTerrace)
        {
            for (int y : {26, 27})
                for (int x : {27, 28}) CHECK(plan.at(x, y).occupied);
            for (int y = 0; y < 8; ++y)
                for (int x = 0; x < 8; ++x)
                    CHECK(plan.at(28+x, 28+y).ground.spriteId == ChessHubKitSprite::kStarChart + 8*y + x);
        }
        // Su Xinghe sits at hostPos with the uncut Go table anchored at (hostPos.x - 1, hostPos.y + 1)
        // and guest stools at (hostPos.x, hostPos.y + 1) and (hostPos.x - 1, hostPos.y), matching SubMap 53.
        REQUIRE(plan.at(layout->hostPos.x, layout->hostPos.y).foregroundPrimary
            == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kSuXinghe });
        REQUIRE(plan.at(layout->hostPos.x - 1, layout->hostPos.y + 1).foregroundPrimary
            == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kStoneGoTable });
        REQUIRE(plan.at(layout->hostPos.x, layout->hostPos.y + 1).foregroundPrimary
            == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kStoneStool });
        REQUIRE(plan.at(layout->hostPos.x - 1, layout->hostPos.y).foregroundPrimary
            == BiomeKitSpriteRef{ BiomeKitPack::MountainSect, SectKitSprite::kStoneStool });

        CHECK(std::ranges::contains(plan.requiredPacks, BiomeKitPack::PalaceEstate));
        CHECK(std::ranges::contains(plan.requiredPacks, BiomeKitPack::ChessHubs));
        // Milestone markers are independent of the reward station.
        ChessProgressionNode milestoneNode;
        milestoneNode.isMilestone = true;
        milestoneNode.rewards.push_back({ .kind = ChessProgressionRewardKind::Neigong });
        applyChessHubOverlays(plan, hubId, &milestoneNode, false);
        REQUIRE(plan.at(layout->rewardAnchor.x, layout->rewardAnchor.y).foregroundPrimary
            == BiomeKitSpriteRef{ BiomeKitPack::ChessHubs, ChessHubKitSprite::kNeigongStele });
        REQUIRE(plan.at(layout->milestoneLeftAnchor.x, layout->milestoneLeftAnchor.y).foregroundPrimary
            == BiomeKitSpriteRef{ BiomeKitPack::ChessHubs, ChessHubKitSprite::kMilestoneDrumStand });
    }
}

TEST_CASE("Every hub leaves a clear guest position opposite Su Xinghe", "[chess][subscene][catalog]")
{
    for (const int id : {53, 1001, 1002, 1003, 1004, 1005, 1006, 1007})
    {
        const auto& hub = *findChessHubScene(id);
        const auto guest = hub.goGuestPos();
        const auto table = hub.goTablePos();
        CHECK(hub.isGoTarget(hub.hostPos));
        CHECK(hub.isGoTarget(table));
        CHECK_FALSE(hub.isGoTarget(guest));
        // Two grid steps give the player a clear sightline across the 80px-wide table.
        CHECK(guest.x == table.x);
        CHECK(guest.y == table.y + 2);
        CHECK(guest.x - guest.y >= hub.milestoneLeftAnchor.x - hub.milestoneLeftAnchor.y + 2);
        if (id == 53)
        {
            CHECK(guest.x == 15);
            CHECK(guest.y == 31);
            continue;
        }
        auto plan = buildCustomChessHubPlan(id);
        ChessProgressionNode node;
        node.isMilestone = true;
        applyChessHubOverlays(plan, id, &node, false);
        CHECK(plan.at(guest.x, guest.y).ground.valid());
        CHECK_FALSE(plan.at(guest.x, guest.y).occupied);
        CHECK(guest.x == hub.spawnPos.x);
        CHECK(guest.y == hub.spawnPos.y);
    }
}

TEST_CASE("Equipment rewards use a chest clear of the Go table in every hub", "[chess][subscene][catalog]")
{
    using enum ChessProgressionRewardKind;
    for (const int id : {53, 1001, 1002, 1003, 1004, 1005, 1006, 1007})
    {
        const auto& layout = *findChessHubScene(id);
        const auto p = layout.rewardAnchor;
        const auto h = layout.hostPos;
        CHECK(p.x - p.y >= h.x - h.y + 3);
        BiomeKitScenePlan base;
        if (isCustomChessHubSubMap(id)) base = buildCustomChessHubPlan(id);
        else base.cells.resize(base.kCellCount);
        for (const auto kind : {Equipment, TalentEquipment, DivineWeaponShop})
        {
            auto plan = base;
            ChessProgressionNode node;
            node.rewards.push_back({.kind = kind});
            if (kind == DivineWeaponShop) node.rewards.push_back({.kind = Equipment});
            applyChessHubOverlays(plan, id, &node, false);
            const auto expected = kind == DivineWeaponShop
                ? BiomeKitSpriteRef{BiomeKitPack::ChessHubs, ChessHubKitSprite::kDivineStall}
                : BiomeKitSpriteRef{BiomeKitPack::PalaceEstate, PalaceKitSprite::kChest};
            CHECK(plan.at(p.x, p.y).foregroundPrimary == expected);
            CHECK(plan.at(p.x, p.y).occupied);
            CHECK(std::ranges::contains(plan.requiredPacks, expected.pack));
        }
    }
}
