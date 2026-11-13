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
