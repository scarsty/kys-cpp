#ifndef KYS_SRC_CHESS_GLOSSARY_UI_H
#define KYS_SRC_CHESS_GLOSSARY_UI_H

#include "ChessUiCommon.h"
#include "UiRegion.h"
#include "UiScrollArea.h"

namespace KysChess
{
struct ChessTermMark
{
    ChessGlossaryTopic topic;
    UiRect frame;
    int sourceRow{};
    int sourceOffset{};
    int sourceColumn{};
};

struct ChessTermTarget
{
    ChessGlossaryTopic topic;
    UiRegion* control;
};

struct ChessInfoCardContent
{
    std::string title;
    std::string description;
    Color titleColor = ChessUiStyle::context;
    std::vector<PanelTextSourceRow> rows;
};

std::vector<ChessTermMark> drawChessTermLine(const PanelTextPhysicalLine& line, int x, int y, Color color);
bool drawChessTermPreview(std::span<const ChessTermTarget> targets, const Widget* target);
void drawChessGlossaryPreview(ChessGlossaryTopic topic, UiRect anchor);
void drawChessInfoPreview(const ChessInfoCardContent& content, UiRect anchor);
void drawChessTermFocus(const UiRegion& control);
UiAction chessInfoPopoverAction(const Widget& owner, UiRect anchor, ChessInfoCardContent content);
UiAction chessGlossaryAction(const Widget& owner, UiRect anchor, ChessGlossaryTopic topic);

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

#endif // KYS_SRC_CHESS_GLOSSARY_UI_H
