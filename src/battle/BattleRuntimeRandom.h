#ifndef KYS_SRC_BATTLE_BATTLE_RUNTIME_RANDOM_H
#define KYS_SRC_BATTLE_BATTLE_RUNTIME_RANDOM_H

#include <random>
#include <cstdint>

namespace KysChess::Battle
{

class BattleRuntimeRandom
{
public:
    explicit BattleRuntimeRandom(unsigned int seed = 1);

    unsigned int seed() const;
    std::uint64_t rawDrawCount() const;
    void restore(std::uint64_t rawDrawCount);
    double nextPercent();
    int nextInt(int upperBound);
    bool chance(double chancePct);
    bool combatChance(double chancePct, int luckChancePct);

    template <typename Result, typename Retry>
    Result combatChanceRetry(int luckChancePct, Result original, Retry retry)
    {
        return chance(luckChancePct) ? retry() : original;
    }

    template <typename Retry>
    bool combatChanceAfterRoll(bool succeeded, int luckChancePct, Retry retry)
    {
        return succeeded || combatChanceRetry(luckChancePct, false, retry);
    }

    int symmetricInt(int exclusiveBound);

private:
    unsigned int seed_ = 1;
    std::uint64_t rawDrawCount_ = 0;
    std::mt19937 rand_;
};

}  // namespace KysChess::Battle

#endif // KYS_SRC_BATTLE_BATTLE_RUNTIME_RANDOM_H
