#include "BattlefieldData.h"
#include "BiomeKit.h"
#include "ChessReplayHash.h"

#include <catch2/catch_test_macros.hpp>

using namespace KysChess;

namespace
{

constexpr int kGrid = BiomeKitScenePlan::kGridSize;
constexpr int kCells = BiomeKitScenePlan::kCellCount;

ChessBattlefieldDefinition makeEmptyBattlefield(int id)
{
    ChessBattlefieldDefinition def;
    def.id = id;
    def.layers.assign(static_cast<std::size_t>(kCells * 2), 0);
    return def;
}

void setEarth(ChessBattlefieldDefinition& def, int x, int y, int tile)
{
    def.layers[static_cast<std::size_t>(y * kGrid + x)] = static_cast<std::int16_t>(tile * 2);
}

void setBldg(ChessBattlefieldDefinition& def, int x, int y, int tile)
{
    def.layers[static_cast<std::size_t>(kCells + y * kGrid + x)] = static_cast<std::int16_t>(tile * 2);
}

}    // namespace

TEST_CASE("BiomeKit registry and full-map earth capability checks", "[chess][biome_kit]")
{
    CHECK(hasBiomeKitBattlefield(23));
    CHECK_FALSE(hasBiomeKitBattlefield(0));

    const auto packs = requiredBiomeKitPacksForBattlefield(23);
    REQUIRE(packs.size() == 2);
    CHECK(biomeKitTextureGroup(packs[0]) == "kit-palace-estate");
    CHECK(biomeKitTextureGroup(packs[1]) == "kit-shared-nature");
    CHECK(requiredBiomeKitPacksForBattlefield(0).empty());

    CHECK_FALSE(supportsFullMapEarthCanvas(4096, false));
    CHECK(supportsFullMapEarthCanvas(4608, false));
    CHECK(supportsFullMapEarthCanvas(8192, false));
    CHECK(supportsFullMapEarthCanvas(0, false));
    CHECK_FALSE(supportsFullMapEarthCanvas(8192, true));

    const auto nonKit = makeEmptyBattlefield(0);
    CHECK_FALSE(resolveBattlefieldBiomeKit(nonKit).has_value());
}

TEST_CASE("BiomeKit resolves ground transitions, carpet gold borders, and autotiled walls",
    "[chess][biome_kit]")
{
    auto bf = makeEmptyBattlefield(23);

    // 3x3 crimson carpet rectangle at x=10..12, y=10..12 surrounded by terrace pavers.
    for (int y = 8; y <= 14; ++y)
    {
        for (int x = 8; x <= 14; ++x)
        {
            setEarth(bf, x, y, 577);
        }
    }
    for (int y = 10; y <= 12; ++y)
    {
        for (int x = 10; x <= 12; ++x)
        {
            setEarth(bf, x, y, 587);
        }
    }

    // Grass bordering a dirt path cell to verify organic transition overlay.
    setEarth(bf, 20, 20, 35);
    setEarth(bf, 21, 20, 32);

    // Interior timber L-corner with a pillar and carved palace double door.
    setBldg(bf, 10, 8, 915);
    setBldg(bf, 11, 8, 1134);
    setBldg(bf, 12, 8, 979);
    setBldg(bf, 12, 9, 902);

    // Diagonal stone courtyard corner closure requires two perpendicular balustrade runs of length >= 2:
    // Top-right outer corner (30,10) meets W run (28..29,10) and S run (30,11..12); interior (29,11) stays open.
    setBldg(bf, 28, 10, 1420);
    setBldg(bf, 29, 10, 1421);
    setBldg(bf, 30, 11, 1418);
    setBldg(bf, 30, 12, 1417);
    setBldg(bf, 30, 13, 1416);

    // Mid-east outer corner (30,25) meets N run (30,23..24) and E run (31..32,25); exterior (31,24) stays open.
    setBldg(bf, 30, 23, 1416);
    setBldg(bf, 30, 24, 1417);
    setBldg(bf, 31, 25, 1420);
    setBldg(bf, 32, 25, 1421);

    const auto plan = resolveBattlefieldBiomeKit(bf);
    REQUIRE(plan.has_value());

    // Carpet center uses periodic interior; NW corner (10,10) exposes N(1)+W(8) = mask 9.
    const auto& center = plan->at(11, 11);
    CHECK(center.ground.pack == BiomeKitPack::PalaceEstate);
    CHECK(center.ground.spriteId == PalaceKitSprite::kGroundCarpetBase + (11 % 4) + (11 % 4) * 4);

    const auto& nwCorner = plan->at(10, 10);
    CHECK(nwCorner.ground.spriteId == PalaceKitSprite::kGroundCarpetBorderBase + (9 - 1));

    // Grass cell (20,20) sees dirt to the east (mask 2).
    const auto& grassEdge = plan->at(20, 20);
    CHECK(grassEdge.ground.pack == BiomeKitPack::SharedNature);
    CHECK(grassEdge.groundOverlay.pack == BiomeKitPack::SharedNature);
    CHECK(grassEdge.groundOverlay.spriteId == NatureKitSprite::kDirtTransitionBase + (2 - 1));

    // Interior wall + door + corner pillar bitmask checks.
    CHECK(plan->at(11, 8).foregroundPrimary.spriteId == PalaceKitSprite::kIntDoorEw);
    // Corner pillar at (12,8) connects to W(8) door and S(4) wall => bitmask 12 + secondary crimson pillar.
    CHECK(plan->at(12, 8).foregroundPrimary.spriteId == PalaceKitSprite::kIntWallBase + 12);
    CHECK(plan->at(12, 8).foregroundSecondary.spriteId == PalaceKitSprite::kPillar);

    // Closed outer balustrade corners at (30,10) [S+W = 12] and (30,25) [N+E = 3] are occupied,
    // while interior (29,11..13) and exterior (31,24) never cascade into phantom railings.
    CHECK(plan->at(30, 10).foregroundPrimary.spriteId == PalaceKitSprite::kBalustradeBase + 12);
    CHECK(plan->at(30, 10).occupied);
    CHECK(plan->at(30, 25).foregroundPrimary.spriteId == PalaceKitSprite::kBalustradeBase + 3);
    CHECK(plan->at(30, 25).occupied);
    for (int y = 11; y <= 13; ++y)
    {
        CHECK_FALSE(plan->at(29, y).foregroundPrimary.valid());
        CHECK_FALSE(plan->at(29, y).occupied);
    }
    CHECK_FALSE(plan->at(31, 24).foregroundPrimary.valid());
    CHECK_FALSE(plan->at(31, 24).occupied);

    // BattlefieldData walkability matches BiomeKit occupancy for closed outer corners and open interior cells.
    const BattlefieldData terrain(&bf);
    CHECK_FALSE(terrain.canWalk(30, 10));
    CHECK_FALSE(terrain.canWalk(30, 25));
    CHECK(terrain.canWalk(29, 11));
    CHECK(terrain.canWalk(29, 12));
    CHECK(terrain.canWalk(31, 24));
}

TEST_CASE("BiomeKit reserves complete multi-tile occupancy for uncut 2x2 and 1x2 hero prefabs",
    "[chess][biome_kit]")
{
    auto bf = makeEmptyBattlefield(23);

    // 2x2 Royal red banquet table anchored at frontmost cell (21, 41).
    setBldg(bf, 20, 40, 1382);
    setBldg(bf, 21, 40, 1381);
    setBldg(bf, 20, 41, 1379);
    setBldg(bf, 21, 41, 1380);

    // 2x2 Flipped canopy bed anchored at (6, 36).
    setBldg(bf, 5, 35, 1289);
    setBldg(bf, 6, 35, 1290);
    setBldg(bf, 5, 36, 1286);
    setBldg(bf, 6, 36, 1287);

    // 2x2 Marble dining table anchored at (6, 28) with raw building == 0 at (5, 27).
    setBldg(bf, 6, 27, 1344);
    setBldg(bf, 5, 28, 1342);
    setBldg(bf, 6, 28, 1343);

    // 2x2 Canopy bed anchored at (12, 41) with raw building == 0 at (12, 40).
    setBldg(bf, 11, 40, 1237);
    setBldg(bf, 11, 41, 1236);
    setBldg(bf, 12, 41, 1238);

    // 1x2 Stone Paifang gate archways flanking unpaired middle east-gate pieces around brazier (53,29).
    setBldg(bf, 53, 26, 1805);
    setBldg(bf, 53, 27, 1804);
    setBldg(bf, 53, 28, 1805);
    setBldg(bf, 53, 29, 1292);
    setBldg(bf, 53, 30, 1804);
    setBldg(bf, 53, 31, 1805);
    setBldg(bf, 53, 32, 1804);
    setBldg(bf, 54, 27, 1807);

    const auto plan = resolveBattlefieldBiomeKit(bf);
    REQUIRE(plan.has_value());
    const BattlefieldData terrain(&bf);

    // Banquet table draws once at (21,41), binds all 4 cells to kBanquet2x2 for atomic fallback, and occupies all 4 cells.
    CHECK(plan->at(21, 41).foregroundPrimary.spriteId == PalaceKitSprite::kBanquet2x2);
    CHECK_FALSE(plan->at(20, 40).foregroundPrimary.valid());
    CHECK_FALSE(plan->at(21, 40).foregroundPrimary.valid());
    CHECK_FALSE(plan->at(20, 41).foregroundPrimary.valid());
    for (int y = 40; y <= 41; ++y)
    {
        for (int x = 20; x <= 21; ++x)
        {
            CHECK(plan->at(x, y).occupied);
            CHECK(plan->at(x, y).classicReplacement.pack == BiomeKitPack::PalaceEstate);
            CHECK(plan->at(x, y).classicReplacement.spriteId == PalaceKitSprite::kBanquet2x2);
            CHECK_FALSE(terrain.canWalk(x, y));
        }
    }

    // Marble table and canopy bed block battle simulation on their empty-building 2x2 corners too.
    CHECK(plan->at(6, 28).foregroundPrimary.spriteId == PalaceKitSprite::kMarbleTable2x2);
    CHECK(plan->at(5, 27).occupied);
    CHECK_FALSE(terrain.canWalk(5, 27));
    CHECK(plan->at(12, 41).foregroundPrimary.spriteId == PalaceKitSprite::kCanopyBed2x2);
    CHECK(plan->at(12, 40).occupied);
    CHECK_FALSE(terrain.canWalk(12, 40));

    // Flipped canopy bed draws once at (6,36) and occupies all four cells (5..6, 35..36).
    CHECK(plan->at(6, 36).foregroundPrimary.spriteId == PalaceKitSprite::kCanopyBed2x2Flip);
    for (int y = 35; y <= 36; ++y)
    {
        for (int x = 5; x <= 6; ++x)
        {
            CHECK(plan->at(x, y).occupied);
            CHECK_FALSE(terrain.canWalk(x, y));
        }
    }

    // Paired paifangs slice cleanly; unpaired 1805/1804 flanking the central brazier render as gate columns (no invisible blockers).
    CHECK(plan->at(53, 26).foregroundPrimary.spriteId == PalaceKitSprite::kPaifangBack);
    CHECK(plan->at(53, 27).foregroundPrimary.spriteId == PalaceKitSprite::kPaifangFront);
    CHECK(plan->at(53, 28).foregroundPrimary.spriteId == PalaceKitSprite::kPillar);
    CHECK(plan->at(53, 29).foregroundPrimary.spriteId == PalaceKitSprite::kBrazier);
    CHECK(plan->at(53, 30).foregroundPrimary.spriteId == PalaceKitSprite::kPillar);
    CHECK(plan->at(53, 31).foregroundPrimary.spriteId == PalaceKitSprite::kPaifangBack);
    CHECK(plan->at(53, 32).foregroundPrimary.spriteId == PalaceKitSprite::kPaifangFront);
    for (int y = 26; y <= 32; ++y)
    {
        CHECK(plan->at(53, y).occupied);
        CHECK_FALSE(terrain.canWalk(53, y));
    }
    // Stairs at (54,27) render as ground overlay, tie classic suppression to kStairsE availability, and preserve occupancy.
    CHECK(plan->at(54, 27).groundOverlay.spriteId == PalaceKitSprite::kStairsE);
    CHECK(plan->at(54, 27).classicReplacement == plan->at(54, 27).groundOverlay);
    CHECK(plan->at(54, 27).occupied);
    CHECK_FALSE(terrain.canWalk(54, 27));

    // Odd raw building value 1 (1 / 2 == 0, raw > 0) stays occupied to match BattlefieldData and BattleSceneMapState.
    bf.layers[static_cast<std::size_t>(kCells + 15 * kGrid + 15)] = 1;
    const auto oddPlan = resolveBattlefieldBiomeKit(bf);
    REQUIRE(oddPlan.has_value());
    CHECK(oddPlan->at(15, 15).occupied);
    CHECK_FALSE(BattlefieldData(&bf).canWalk(15, 15));
}

TEST_CASE("ChessGameContent fingerprint includes effective BiomeKit occupancy for replay safety",
    "[chess][biome_kit]")
{
    auto rawV2Digest = [](const ChessGameContentData& data) {
        constexpr int kCombatRulesVersion = 2;
        const std::vector<std::pair<int, int>> emptyPairVec;
        const std::vector<std::tuple<int>> emptyTupleVec;
        return chessBeveSha256(
            "KYS_CHESS_CONTENT_V2",
            kCombatRulesVersion,
            data.difficulty,
            data.balance,
            data.attackTags,
            emptyPairVec,
            emptyPairVec,
            data.items,
            data.poolRoleIds,
            emptyTupleVec,
            emptyTupleVec,
            emptyTupleVec,
            data.neigongConfig,
            emptyTupleVec,
            emptyTupleVec,
            data.battleMaps,
            data.battlefields);
    };

    // Non-kit battlefield matches the un-folded V2 digest exactly.
    ChessGameContentData nonKitData;
    nonKitData.battlefields[22] = makeEmptyBattlefield(22);
    REQUIRE(ChessGameContent(nonKitData).contentFingerprint() == rawV2Digest(nonKitData));

    // BiomeKit battlefield 23 folds resolved occupancy into the digest so removing the fold fails this check.
    ChessGameContentData kitData;
    auto field23 = makeEmptyBattlefield(23);
    setBldg(field23, 6, 28, 1343);
    kitData.battlefields[23] = field23;
    const auto baseDigest = rawV2Digest(kitData);
    const auto actualDigest = ChessGameContent(kitData).contentFingerprint();
    CHECK(actualDigest != baseDigest);

    const auto plan = resolveBattlefieldBiomeKit(field23);
    REQUIRE(plan.has_value());
    std::vector<std::uint8_t> occupied(kCells, 0);
    for (int i = 0; i < kCells; ++i)
    {
        occupied[static_cast<std::size_t>(i)] = plan->cells[static_cast<std::size_t>(i)].occupied ? 1 : 0;
    }
    const std::vector<std::pair<int, std::vector<std::uint8_t>>> expectedOccupancies{ { 23, occupied } };
    CHECK(actualDigest == chessBeveSha256("KYS_CHESS_BIOME_KIT_OCCUPANCY", baseDigest, expectedOccupancies));
}
