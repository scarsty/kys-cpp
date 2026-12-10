#ifndef KYS_SRC_BATTLE_BATTLE_VARIANT_UTIL_H
#define KYS_SRC_BATTLE_BATTLE_VARIANT_UTIL_H

namespace KysChess::Battle
{

template <class... Visitors>
struct Overloaded : Visitors...
{
    using Visitors::operator()...;
};

template <class... Visitors>
Overloaded(Visitors...) -> Overloaded<Visitors...>;

}  // namespace KysChess::Battle

#endif // KYS_SRC_BATTLE_BATTLE_VARIANT_UTIL_H
