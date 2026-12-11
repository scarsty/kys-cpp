#ifndef KYS_SRC_CHESS_BATTLE_OVERVIEW_LAYOUT_H
#define KYS_SRC_CHESS_BATTLE_OVERVIEW_LAYOUT_H

#include "UiGeometry.h"
#include <cassert>

namespace KysChess::ChessBattleOverviewLayout
{
inline constexpr int maximumUnits = 13;
inline constexpr int rowHeight = 26;
inline constexpr int rowsTop = 136;
inline constexpr int synergiesPerRow = 8;
inline constexpr int synergiesPerPage = 2 * synergiesPerRow;
inline constexpr int synergyRowHeight = 26;
inline constexpr UiGeometry::TableColumns<10> columns{ { 0, 32, 170, 218, 302, 376, 450, 524, 532, 592 } };
inline constexpr UiRect proceed{ 1000, 658, 248, 46 };
inline constexpr int statColumnStart = 3;
inline constexpr int statColumnEnd = 7;
inline constexpr int equipmentColumn = 8;

inline int synergyTopFor(int rowCount)
{
    assert(rowCount >= 1 && rowCount <= maximumUnits);
    return rowsTop + rowCount * rowHeight + 8;
}

inline UiRect team(int side, int rowCount, int synergyRows)
{
    assert(synergyRows >= 1 && synergyRows <= 2);
    return { 16 + side * 632, 80, 616, synergyTopFor(rowCount) - 80 + 8 + synergyRows * synergyRowHeight };
}

inline UiRect detailsFor(int rowCount, int synergyRows)
{
    const auto teamFrame = team(0, rowCount, synergyRows);
    const int bottom = proceed.y - 12;
    const int height = std::min(bottom - (teamFrame.y + teamFrame.h + 8), 164);
    return { 16, bottom - height, 1248, height };
}

inline UiRect detailIdentity(UiRect frame)
{
    return { frame.x + 16, frame.y + 10, 208, frame.h - 20 };
}

inline UiRect detailBody(UiRect frame)
{
    return { frame.x + 240, frame.y + 8, frame.w - 256, frame.h - 16 };
}

inline UiRect abilityCard(UiRect body, int index)
{
    return UiGeometry::gridCell(body, index, 2, 1, { 12, 0 });
}

inline UiRect detailPageButton(UiRect identity, int index)
{
    return { identity.x + 96 + index * 76, identity.y + 46, 32, 30 };
}

inline UiRect row(int side, int index)
{
    assert(side >= 0 && side < 2 && index >= 0 && index < maximumUnits);
    return { 28 + side * 632, rowsTop + index * rowHeight, 592, rowHeight };
}

inline UiRect equipment(int side, int index, int slot)
{
    const auto cell = columns.cell(row(side, index), equipmentColumn);
    return { cell.x + slot * 32, cell.y + 1, 24, 24 };
}

inline UiRect synergy(int side, int index, int rowCount)
{
    assert(index >= 0 && index < synergiesPerPage);
    return { 28 + side * 632 + index % synergiesPerRow * 70,
        synergyTopFor(rowCount) + index / synergiesPerRow * synergyRowHeight, 68, 24 };
}

inline UiRect synergyPager(int side, int rowCount)
{
    const auto last = synergy(side, synergiesPerRow - 1, rowCount);
    return { last.x + last.w + 4, last.y, 30, 48 };
}
}    //namespace KysChess::ChessBattleOverviewLayout

#endif // KYS_SRC_CHESS_BATTLE_OVERVIEW_LAYOUT_H
