#ifndef KYS_SRC_CHESS_BATTLE_OVERVIEW_LAYOUT_H
#define KYS_SRC_CHESS_BATTLE_OVERVIEW_LAYOUT_H

#include "UiGeometry.h"
#include <cassert>

namespace KysChess::ChessBattleOverviewLayout
{
inline constexpr int maximumUnits = 13;
inline constexpr int rowHeight = 26;
inline constexpr int rowsTop = 136;
inline constexpr int synergyTop = rowsTop + maximumUnits * rowHeight + 8;
inline constexpr int synergiesPerPage = 16;
inline constexpr UiGeometry::TableColumns<9> columns{ { 0, 32, 170, 218, 302, 376, 450, 524, 592 } };
inline constexpr UiRect details{ 16, 550, 1248, 96 };
inline constexpr UiRect proceed{ 1000, 658, 248, 46 };

inline int synergyTopFor(int rowCount)
{
    assert(rowCount >= 1 && rowCount <= maximumUnits);
    return rowsTop + rowCount * rowHeight + 8;
}

inline UiRect team(int side, int rowCount = maximumUnits)
{
    return { 16 + side * 632, 80, 616, synergyTopFor(rowCount) - 80 + 60 };
}

inline UiRect detailsFor(int rowCount)
{
    const int top = 80 + team(0, rowCount).h + 8;
    return { 16, top, 1248, 646 - top };
}

inline UiRect row(int side, int index)
{
    assert(side >= 0 && side < 2 && index >= 0 && index < maximumUnits);
    return { 28 + side * 632, rowsTop + index * rowHeight, 592, rowHeight };
}

inline UiRect equipment(int side, int index, int slot)
{
    const auto cell = columns.cell(row(side, index), 7);
    return { cell.x + slot * 32, cell.y + 1, 24, 24 };
}

inline UiRect synergy(int side, int index, int rowCount = maximumUnits)
{
    assert(index >= 0 && index < synergiesPerPage);
    return { 28 + side * 632 + index % 8 * 70, synergyTopFor(rowCount) + index / 8 * 26, 68, 24 };
}
}    //namespace KysChess::ChessBattleOverviewLayout

#endif // KYS_SRC_CHESS_BATTLE_OVERVIEW_LAYOUT_H
