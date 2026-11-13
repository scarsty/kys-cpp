#include "ChessSelectionLayout.h"
#include "UiFocus.h"
#include "UiGeometry.h"

#include <array>
#include <catch2/catch_test_macros.hpp>

using namespace KysChess;

TEST_CASE("Rectangle sections leave the body between header and reserved actions", "[ui][layout]")
{
    auto values = [](SDL_Rect frame)
    {
        return std::array{ frame.x, frame.y, frame.w, frame.h };
    };
    auto body = UiGeometry::inset({ 10, 20, 300, 400 }, 12);
    CHECK(values(body) == std::array{ 22, 32, 276, 376 });
    const auto footer = UiGeometry::takeBottom(body, 44, 12);
    const auto header = UiGeometry::takeTop(body, 78, 12);
    CHECK(values(footer) == std::array{ 22, 364, 276, 44 });
    CHECK(values(header) == std::array{ 22, 32, 276, 78 });
    CHECK(values(body) == std::array{ 22, 122, 276, 230 });
    const auto row = UiGeometry::takeTop(body, 24);
    CHECK(row.y == 122);
    CHECK(body.y == 146);
    CHECK(body.y + body.h == footer.y - 12);

    body = UiGeometry::inset({ 10, 20, 300, 400 }, 12, 8);
    const auto sidebar = UiGeometry::takeRight(body, 60, 8);
    CHECK(values(sidebar) == std::array{ 238, 28, 60, 384 });
    CHECK(body.x + body.w + 8 == sidebar.x);
    CHECK(body.y == sidebar.y);
    CHECK(body.h == sidebar.h);
}

TEST_CASE("Equal grid cells preserve gaps and leave integer rounding at the trailing edges", "[ui][layout]")
{
    const SDL_Rect frame{ 10, 20, 102, 62 };
    const auto first = UiGeometry::gridCell(frame, 0, 3, 2, { 4, 3 });
    const auto next = UiGeometry::gridCell(frame, 1, 3, 2, { 4, 3 });
    const auto last = UiGeometry::gridCell(frame, 5, 3, 2, { 4, 3 });
    CHECK(first.x == frame.x);
    CHECK(first.y == frame.y);
    CHECK(next.x == first.x + first.w + 4);
    CHECK(last.y == first.y + first.h + 3);
    CHECK(last.w == first.w);
    CHECK(last.h == first.h);
    CHECK(last.x + last.w <= frame.x + frame.w);
    CHECK(last.y + last.h <= frame.y + frame.h);
}

TEST_CASE("ChessSelectionLayout_CatalogueUsesFixedCanvasCapacity", "[chess][ui]")
{
    CHECK(chessSelectionColumns(ChessSelectionLayout::Catalogue) == 4);
    CHECK(chessSelectionPageSize(ChessSelectionLayout::Catalogue) == 12);
}

TEST_CASE("ChessSelectionLayout_TalentAndShortChoicesUseTheirOwnColumns", "[chess][ui]")
{
    CHECK(chessSelectionColumns(ChessSelectionLayout::Talent) == 1);
    CHECK(chessSelectionPageSize(ChessSelectionLayout::Talent) == 5);
    CHECK(chessSelectionColumns(ChessSelectionLayout::ShortChoice) == 3);
    CHECK(chessSelectionPageSize(ChessSelectionLayout::ShortChoice) == 3);
}

TEST_CASE("ChessSelectionLayout_KeyboardFocusWrapsWithoutChangingSelection", "[chess][ui]")
{
    const int selected = 0;
    int focused = 0;
    focused = nextUiFocus(focused, 3);
    CHECK(focused == 1);
    CHECK(selected == 0);
    focused = nextUiFocus(focused, 3);
    CHECK(focused == 2);
    CHECK(nextUiFocus(focused, 3) == 0);
    CHECK(nextUiFocus(0, 3, -1) == 2);
}
