#pragma once

#include "ChessUiCommon.h"
#include "UiRegion.h"
#include "UiScrollArea.h"

namespace KysChess
{
struct ChessTermMark
{
    ChessTerm term;
    UiRect frame;
};

struct ChessTermTarget
{
    ChessTerm term;
    UiRegion* control;
};

struct ChessGlossaryCard
{
    UiRect frame{};
    UiRect button{};
    std::vector<ChessTerm> terms;
    std::vector<ChessTermMark> marks;
};

std::vector<ChessTermMark> drawChessTermLine(const PanelTextPhysicalLine& line, int x, int y, Color color);
bool drawChessTermPreview(std::span<const ChessTermTarget> targets, const Widget* target);
void drawChessTermFocus(const UiRegion& control);
UiAction chessGlossaryAction(const Widget& owner, UiRect frame, std::vector<ChessTerm> terms,
    std::optional<ChessTerm> selected = std::nullopt);

class ChessGlossaryScrollArea : public UiScrollArea
{
public:
    using UiScrollArea::UiScrollArea;

    void clearTerms() { targets_.clear(); }
    void invalidateContentGesture() { invalidateInteractions(); }
    void addTerm(UiRegion& control, UiAction action);

protected:
    bool onNavigate(UiNavigation navigation) override;
    bool onTap(UiPoint start, UiPoint end) override;

private:
    struct Target
    {
        UiRegion* control;
        UiAction action;
    };
    std::vector<Target> targets_;
};
}
