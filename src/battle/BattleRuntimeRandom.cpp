#include "BattleRuntimeRandom.h"

#include <cassert>
#include <cstdint>

namespace KysChess::Battle
{

BattleRuntimeRandom::BattleRuntimeRandom(unsigned int seed)
    : seed_(seed), rand_(seed)
{
}

unsigned int BattleRuntimeRandom::seed() const
{
    return seed_;
}

std::uint64_t BattleRuntimeRandom::rawDrawCount() const
{
    return rawDrawCount_;
}

void BattleRuntimeRandom::restore(std::uint64_t rawDrawCount)
{
    rand_.seed(seed_);
    rand_.discard(rawDrawCount);
    rawDrawCount_ = rawDrawCount;
}

double BattleRuntimeRandom::nextPercent()
{
    ++rawDrawCount_;
    return static_cast<double>(rand_() % 10000u) / 100.0;
}

int BattleRuntimeRandom::nextInt(int upperBound)
{
    assert(upperBound > 0);
    ++rawDrawCount_;
    return static_cast<int>(rand_() % static_cast<std::uint32_t>(upperBound));
}

bool BattleRuntimeRandom::chance(int chancePct)
{
    assert(chancePct >= 0);
    assert(chancePct <= 100);
    if (chancePct <= 0)
    {
        return false;
    }
    if (chancePct >= 100)
    {
        return true;
    }
    return nextPercent() < static_cast<double>(chancePct);
}

bool BattleRuntimeRandom::combatChance(int chancePct, int luckChancePct)
{
    if (chancePct <= 0 || chancePct >= 100)
    {
        return chancePct >= 100;
    }
    return combatChanceAfterRoll(chance(chancePct), luckChancePct, [&]
    {
        return chance(chancePct);
    });
}

int BattleRuntimeRandom::symmetricInt(int exclusiveBound)
{
    assert(exclusiveBound > 0);
    return nextInt(exclusiveBound) - nextInt(exclusiveBound);
}

}  // namespace KysChess::Battle
