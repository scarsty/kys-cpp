#include "battle/BattleRuntimeRandom.h"

#include <catch2/catch_test_macros.hpp>

using namespace KysChess::Battle;

TEST_CASE("battle runtime RNG matches mt19937 modulo version one", "[battle][determinism][rng]")
{
    BattleRuntimeRandom random(1);

    CHECK(random.seed() == 1);
    CHECK(random.nextInt(100) == 45);
    CHECK_FALSE(random.chance(50));
    CHECK(random.symmetricInt(10) == -4);
    CHECK(random.rawDrawCount() == 4);
}

TEST_CASE("battle runtime RNG percentage and boundary chances are fixed", "[battle][determinism][rng]")
{
    BattleRuntimeRandom random(5489);

    CHECK(random.nextPercent() == 16.12);
    CHECK_FALSE(random.chance(0));
    CHECK(random.chance(100));
    CHECK(random.rawDrawCount() == 1);
}

TEST_CASE("battle runtime RNG restores by raw draw counter", "[battle][determinism][rng]")
{
    BattleRuntimeRandom random(1);
    CHECK(random.nextInt(100) == 45);
    const int expected = random.nextInt(10000);

    random.restore(1);

    CHECK(random.nextInt(10000) == expected);
    CHECK(expected == 6139);
    CHECK(random.rawDrawCount() == 2);
}

TEST_CASE("BattleRuntimeRandom_ReplaysFromSeed", "[battle][random]")
{
    BattleRuntimeRandom first(1234u);
    const int firstA = first.nextInt(1000);
    const int firstB = first.nextInt(1000);
    const double firstC = first.nextPercent();

    BattleRuntimeRandom second(1234u);
    CHECK(second.nextInt(1000) == firstA);
    CHECK(second.nextInt(1000) == firstB);
    CHECK(second.nextPercent() == firstC);

    BattleRuntimeRandom different(1235u);
    CHECK(different.nextInt(1000) != firstA);
}

TEST_CASE("BattleRuntimeRandom_ChanceHandlesGuaranteedOutcomes", "[battle][random]")
{
    BattleRuntimeRandom random(99u);

    CHECK_FALSE(random.chance(0));
    CHECK(random.chance(100));

    BattleRuntimeRandom first(99u);
    BattleRuntimeRandom second(99u);
    CHECK(first.chance(50) == second.chance(50));
}

TEST_CASE("combat chance retries one original failure using the owner's luck", "[battle][random][gambler]")
{
    BattleRuntimeRandom random(1);
    SECTION("first success and certain outcomes spend no extra draws")
    {
        CHECK(random.combatChance(70, 100));
        CHECK_FALSE(random.combatChance(0, 100));
        CHECK(random.combatChance(100, 100));
        CHECK(random.rawDrawCount() == 1);
    }
    SECTION("zero luck preserves the raw decision and stream")
    {
        BattleRuntimeRandom original(1);
        for (int i = 0; i < 10; ++i)
        {
            CHECK(random.combatChance(30, 0) == original.chance(30));
        }
        CHECK(random.rawDrawCount() == original.rawDrawCount());
        CHECK(random.nextPercent() == original.nextPercent());
    }
    SECTION("partial luck can deny or grant a retry")
    {
        CHECK_FALSE(random.combatChance(30, 20));
        CHECK(random.rawDrawCount() == 2);
        random.restore(0);
        CHECK(random.combatChance(30, 70));
        CHECK(random.rawDrawCount() == 3);
    }
    SECTION("a failed retry ends the decision")
    {
        CHECK_FALSE(random.combatChance(30, 100));
        CHECK(random.rawDrawCount() == 2);
        CHECK(random.nextPercent() == 1.24);
    }
    SECTION("consecutive original failures can both get a retry")
    {
        random.restore(1);
        CHECK(random.combatChance(30, 100));
        CHECK(random.combatChance(30, 100));
        CHECK(random.rawDrawCount() == 5);
    }
}
