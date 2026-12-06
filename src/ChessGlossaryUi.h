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

struct ChessInfoCardContent
{
    std::string title;
    std::string description;
    Color titleColor = ChessUiStyle::context;
};

std::vector<ChessTermMark> drawChessTermLine(const PanelTextPhysicalLine& line, int x, int y, Color color);
bool drawChessTermPreview(std::span<const ChessTermTarget> targets, const Widget* target);
void drawChessTermFocus(const UiRegion& control);
UiAction chessInfoPopoverAction(const Widget& owner, UiRect anchor, ChessInfoCardContent content);
UiAction chessGlossaryAction(const Widget& owner, UiRect anchor, ChessTerm term);

class ChessGlossaryScrollArea : public UiScrollArea
{
public:
    using UiScrollArea::UiScrollArea;

    void clearTerms() { targets_.clear(); }
    void invalidateContentGesture() { invalidateInteractions(); }
    void addTerm(UiRegion& control, UiAction action);

protected:
    bool onNavigate(UiNavigation navigation) override;
    bool onTap(UiPoint start, UiPoint end, const PointerEvent& event) override;

private:
    struct Target
    {
        UiRegion* control;
        UiAction action;
    };
    std::vector<Target> targets_;
};
}
