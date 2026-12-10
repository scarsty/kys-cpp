#ifndef KYS_SRC_CHESS_SELECTION_LAYOUT_H
#define KYS_SRC_CHESS_SELECTION_LAYOUT_H

#include "UiTypes.h"

#include <algorithm>

namespace KysChess
{

enum class ChessSelectionLayout { Catalogue, ShortChoice, Talent, Overview, Tabbed, Command, Dialog };

inline constexpr UiRect chessTalentSelectionTableFrame{ 336, 256, 908, 382 };
inline constexpr int chessTalentSelectionTableFontSize = 20;

struct ChessSelectionHeaderNoteBounds
{
    int x{ };
    int width{ };
};

inline ChessSelectionHeaderNoteBounds chessSelectionHeaderNoteBounds(int titleRight, bool exitable, int canvasWidth = 1280)
{
    constexpr int gap = 24;
    constexpr int backLeft = 1080;
    constexpr int margin = 16;
    const int x = titleRight + gap;
    const int right = exitable ? backLeft - margin : canvasWidth - margin * 2;
    return { x, std::max(0, right - x) };
}

inline int chessSelectionOverviewTitleWidth(bool browseOnly, bool inspecting)
{
    if (!browseOnly) return 436;
    return inspecting ? 176 : 480;
}

inline int chessSelectionColumns(ChessSelectionLayout layout)
{
    if (layout == ChessSelectionLayout::Talent || layout == ChessSelectionLayout::Overview || layout == ChessSelectionLayout::Tabbed) return 1;
    if (layout == ChessSelectionLayout::ShortChoice) return 3;
    if (layout == ChessSelectionLayout::Command || layout == ChessSelectionLayout::Dialog) return 2;
    return 4;
}

inline constexpr bool chessSelectionHasScrollableCards(ChessSelectionLayout layout)
{
    return layout == ChessSelectionLayout::Catalogue || layout == ChessSelectionLayout::Overview;
}

inline int chessSelectionPageSize(ChessSelectionLayout layout)
{
    if (layout == ChessSelectionLayout::Command) return 8;
    if (layout == ChessSelectionLayout::Talent) return 5;
    if (layout == ChessSelectionLayout::ShortChoice) return 3;
    return 6;
}

} // namespace KysChess

#endif // KYS_SRC_CHESS_SELECTION_LAYOUT_H
