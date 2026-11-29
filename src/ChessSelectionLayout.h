#pragma once
#include "UiTypes.h"

namespace KysChess
{

enum class ChessSelectionLayout { Catalogue, ShortChoice, Talent, Overview, Tabbed, Command, Dialog };

inline constexpr UiRect chessTalentSelectionTableFrame{ 336, 256, 908, 368 };
inline constexpr int chessTalentSelectionTableFontSize = 20;

inline int chessSelectionColumns(ChessSelectionLayout layout)
{
    if (layout == ChessSelectionLayout::Talent || layout == ChessSelectionLayout::Overview || layout == ChessSelectionLayout::Tabbed) return 1;
    if (layout == ChessSelectionLayout::ShortChoice) return 3;
    if (layout == ChessSelectionLayout::Command || layout == ChessSelectionLayout::Dialog) return 2;
    return 4;
}

inline int chessSelectionPageSize(ChessSelectionLayout layout)
{
    if (layout == ChessSelectionLayout::Overview) return 9;
    if (layout == ChessSelectionLayout::Catalogue) return 12;
    if (layout == ChessSelectionLayout::Command) return 8;
    if (layout == ChessSelectionLayout::Talent) return 5;
    if (layout == ChessSelectionLayout::ShortChoice) return 3;
    return 6;
}

} // namespace KysChess
