#include "ChessSelectionLayout.h"
#include "UiFocus.h"
#include "UiGeometry.h"

#include <array>
#include <catch2/catch_test_macros.hpp>

using namespace KysChess;

TEST_CASE("Rectangle sections leave the body between header and reserved actions", "[ui][layout]")
{
    auto values = [](UiRect frame)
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
    const UiRect frame{ 10, 20, 102, 62 };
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

TEST_CASE("UI rectangles use half-open hit bounds and clip without SDL", "[ui][layout]")
{
    const UiRect frame{ 10, 20, 30, 40 };
    CHECK(frame.contains({ 10, 20 }));
    CHECK(frame.contains({ 39.5f, 59.5f }));
    CHECK_FALSE(frame.contains({ 40, 30 }));
    CHECK_FALSE(frame.contains({ 20, 60 }));
    const UiFloatRect thumb{ 10.5f, 20.5f, 30, 40 };
    CHECK_FALSE(thumb.contains({ 10, 21 }));
    CHECK(thumb.contains({ 10.5f, 20.5f }));
    CHECK(UiGeometry::intersection(frame, { 20, 10, 30, 30 }) == UiRect{ 20, 20, 20, 20 });
    CHECK_FALSE(UiGeometry::intersection(frame, { 40, 20, 20, 20 }));
    CHECK_FALSE(UiGeometry::intersection(frame, { 20, 30, 0, 10 }));
}

TEST_CASE("Table columns share boundaries across headings and variable-height rows", "[ui][layout]")
{
    constexpr UiGeometry::TableColumns<4> columns{ { 0, 90, 160, 320 } };
    const auto heading = columns.cell({ 12, 20, 320, 24 }, 1);
    const auto row = columns.cell({ 12, 80, 320, 58 }, 1);
    CHECK(heading == UiRect{ 102, 20, 70, 24 });
    CHECK(row == UiRect{ 102, 80, 70, 58 });
    CHECK(columns.cell({ 12, 80, 320, 58 }, 2).x == row.x + row.w);
}

TEST_CASE("Anchored panels prefer their side, flip when needed, and clamp to the canvas", "[ui][layout]")
{
    using namespace UiGeometry;
    const UiRect canvas{ 12, 12, 1256, 696 };
    const UiSize size{ 200, 100 };
    CHECK(placeNear({ 300, 300, 60, 40 }, size, canvas) == UiRect{ 300, 192, 200, 100 });
    CHECK(placeNear({ 300, 30, 60, 40 }, size, canvas) == UiRect{ 300, 78, 200, 100 });
    CHECK(placeNear({ 300, 650, 60, 40 }, size, canvas, Side::Below) == UiRect{ 300, 542, 200, 100 });
    CHECK(placeNear({ 1200, 300, 60, 40 }, size, canvas).x == 1068);
    CHECK(placeNear({ 300, 300, 60, 40 }, size, canvas, Side::Above, Alignment::Center).x == 230);
    CHECK(placeNear({ 300, 300, 60, 40 }, size, canvas, Side::Left, Alignment::Center) == UiRect{ 92, 270, 200, 100 });
    CHECK(placeNear({ 20, 300, 60, 40 }, size, canvas, Side::Left).x == 88);
    CHECK(placeNear({ 1200, 300, 60, 40 }, size, canvas, Side::Right).x == 992);
    // 兩側都放不下時仍保留量測尺寸，只限制原點；呼叫端負責內容捲動。
    CHECK(placeNear({ 20, 20, 20, 20 }, { 400, 200 }, { 12, 12, 300, 100 }) == UiRect{ 12, 12, 400, 200 });
}

TEST_CASE("ChessSelectionLayout_CatalogueUsesFixedCanvasCapacity", "[chess][ui]")
{
    CHECK(chessSelectionColumns(ChessSelectionLayout::Catalogue) == 4);
    CHECK(chessSelectionHasScrollableCards(ChessSelectionLayout::Catalogue));
    CHECK(chessSelectionHasScrollableCards(ChessSelectionLayout::Overview));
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

TEST_CASE("ChessSelectionLayout_HeaderNoteFollowsTitleAndRespectsBackButton", "[chess][ui]")
{
    const auto longTitleNoBack = chessSelectionHeaderNoteBounds(274, false);
    CHECK(longTitleNoBack.x == 298);
    CHECK(longTitleNoBack.x + longTitleNoBack.width == 1248);

    const auto shortTitleWithBack = chessSelectionHeaderNoteBounds(120, true);
    CHECK(shortTitleWithBack.x == 144);
    CHECK(shortTitleWithBack.x + shortTitleWithBack.width == 1064);

    const auto saturatedTitle = chessSelectionHeaderNoteBounds(1100, true);
    CHECK(saturatedTitle.width == 0);
}

TEST_CASE("ChessSelectionLayout_OverviewTitleFitsInsideOwningPanel", "[chess][ui]")
{
    // Middle panel in non-browse mode spans 304..840; title starts at 388.
    CHECK(388 + chessSelectionOverviewTitleWidth(false, false) <= 840 - 16);
    // Narrowed panel during browse inspection spans 304..580; title starts at 388.
    CHECK(388 + chessSelectionOverviewTitleWidth(true, true) <= 580 - 16);
    // Full browse panel spans 304..1264 with badge starting at 900.
    CHECK(388 + chessSelectionOverviewTitleWidth(true, false) < 900);
}
