#pragma once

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
