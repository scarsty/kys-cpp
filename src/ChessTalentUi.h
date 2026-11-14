#pragma once
#include "UIRenderer.h"
#include "UiGeometry.h"

#include "ChessBalance.h"
#include "ChessUiCommon.h"
#include "ChessUiStyle.h"
#include "DisplayText.h"
#include "Engine.h"
#include "Font.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <string>
#include <utility>
#include <vector>

namespace KysChess
{

struct ChessTalentFactTableMetrics
{
    int fontSize{ };
    int height{ };
    int headerHeight{ };
    UiGeometry::TableColumns<4> columns{ };
};

inline Color chessTalentFactAccent(ChessTalentFactKind kind)
{
    switch (kind)
    {
    case ChessTalentFactKind::Equipment:
        return ChessUiStyle::gold;
    case ChessTalentFactKind::TalentEquipment:
        return { 210, 182, 229, 255 };
    case ChessTalentFactKind::Shop:
        return ChessUiStyle::context;
    case ChessTalentFactKind::Mechanic:
        return ChessUiStyle::positive;
    }
    std::unreachable();
}

inline bool chessTalentPresentationUsesEquipmentTable(
    const ChessTalentPresentation& presentation)
{
    return std::any_of(
        presentation.facts.begin(),
        presentation.facts.end(),
        [](const auto& fact)
        {
            return fact.kind != ChessTalentFactKind::Mechanic;
        });
}

inline UiGeometry::TableColumns<4> chessTalentFactColumns(int width)
{
    assert(width >= 320);
    const int category = width * (width >= 800 ? 18 : 27) / 100;
    const int label = width * (width >= 800 ? 22 : 27) / 100;
    return { { 0, category, category + label, width } };
}

inline int chessTalentFactLineCount(
    const std::string& text,
    int pixelWidth,
    int fontSize)
{
    const int units = displayTextUnitsForPixelWidth(fontSize, pixelWidth - 16);
    return std::max(1, static_cast<int>(wrapDisplayText(text, units).size()));
}

inline int chessTalentFactRowHeight(const ChessTalentFactRow& fact, int fontSize,
    const UiGeometry::TableColumns<4>& columns)
{
    const int lineCount = std::max({
        chessTalentFactLineCount(fact.category, columns.width(0), fontSize),
        chessTalentFactLineCount(fact.label, columns.width(1), fontSize),
        chessTalentFactLineCount(fact.value, columns.width(2), fontSize),
    });
    return lineCount * (fontSize + 4) + 8;
}

inline ChessTalentFactTableMetrics measureChessTalentFactTable(
    const ChessTalentPresentation& presentation,
    int pixelWidth,
    int pixelHeight,
    int preferredFontSize = 16,
    int minimumFontSize = 12)
{
    assert(!presentation.facts.empty());
    assert(pixelWidth >= 320);
    assert(pixelHeight > 0);
    assert(preferredFontSize >= minimumFontSize);
    const auto columns = chessTalentFactColumns(pixelWidth);

    for (int fontSize = preferredFontSize; fontSize >= minimumFontSize; --fontSize)
    {
        const int headerHeight = fontSize + 14;
        int height = headerHeight + 2;
        for (const auto& fact : presentation.facts)
        {
            height += chessTalentFactRowHeight(
                fact,
                fontSize,
                columns);
            height += 1;
        }
        if (height <= pixelHeight)
        {
            return {
                fontSize,
                height,
                headerHeight,
                columns,
            };
        }
    }

    assert(false && "棋手天賦事實表無法在最小字級容納");
    const int fontSize = minimumFontSize;
    const int headerHeight = fontSize + 14;
    int height = headerHeight + 2;
    for (const auto& fact : presentation.facts)
    {
        height += chessTalentFactRowHeight(
                      fact,
                      fontSize,
                      columns)
            + 1;
    }
    return {
        fontSize,
        height,
        headerHeight,
        columns,
    };
}

// 固定可讀字級，按完整資料列分頁；過長的單列按文字行延續。
inline std::vector<ChessTalentPresentation> paginateChessTalentFacts(
    const ChessTalentPresentation& presentation, int width, int height, int fontSize)
{
    const auto columns = chessTalentFactColumns(width);
    const int header = fontSize + 16;
    const int available = height - header;
    const int maxLines = std::max(1, (available - 9) / (fontSize + 4));
    std::vector<ChessTalentPresentation> pages(1, presentation);
    pages.back().facts.clear();
    int used{ };
    for (const auto& fact : presentation.facts)
    {
        const std::array cells{ fact.category, fact.label, fact.value };
        std::array<std::vector<std::string>, 3> lines;
        int count = 1;
        for (int c = 0; c < 3; ++c)
        {
            lines[c] = wrapDisplayText(cells[c], displayTextUnitsForPixelWidth(fontSize, columns.width(c) - 16));
            count = std::max(count, static_cast<int>(lines[c].size()));
        }
        for (int start = 0; start < count; start += maxLines)
        {
            auto part = fact;
            std::array<std::string*, 3> values{ &part.category, &part.label, &part.value };
            for (int c = 0; c < 3; ++c)
            {
                values[c]->clear();
                for (int i = start; i < std::min(start + maxLines, static_cast<int>(lines[c].size())); ++i)
                {
                    *values[c] += lines[c][i];
                }
            }
            const int rowHeight = chessTalentFactRowHeight(part, fontSize, columns) + 1;
            if (used + rowHeight > available && !pages.back().facts.empty())
            {
                pages.push_back(presentation);
                pages.back().facts.clear();
                used = 0;
            }
            pages.back().facts.push_back(std::move(part));
            used += rowHeight;
        }
    }
    return pages;
}

inline void drawChessTalentFactTable(
    const ChessTalentPresentation& presentation,
    int x,
    int y,
    int pixelWidth,
    int pixelHeight,
    int preferredFontSize = 16,
    int minimumFontSize = 12)
{
    const auto metrics = measureChessTalentFactTable(
        presentation,
        pixelWidth,
        pixelHeight,
        preferredFontSize,
        minimumFontSize);
    auto* font = Font::getInstance();
    const bool equipmentTable = chessTalentPresentationUsesEquipmentTable(presentation);

    UIRenderer::getInstance()->fillRoundedRect(ChessUiStyle::quietFill, x, y, pixelWidth, metrics.height, 8);
    UIRenderer::getInstance()->fillColor(ChessUiStyle::activeFill, x + 1, y + 1, pixelWidth - 2, metrics.headerHeight);

    constexpr int padding = 8;
    const std::array<const char*, 3> headings = equipmentTable ? std::array{ "來源", "關卡", "獎勵內容" } : std::array{ "機制", "條件", "效果" };
    std::array<Color, 3> headerColors{ Color{ 175, 235, 215, 255 }, Color{ 225, 215, 175, 255 }, Color{ 175, 215, 245, 255 } };
    if (equipmentTable)
    {
        headerColors[0] = { 175, 215, 235, 255 };
        headerColors[2] = { 215, 190, 245, 255 };
    }
    const auto& columns = metrics.columns;
    for (int column = 0; column < 3; ++column)
    {
        const auto cell = columns.cell({ x, y + 5, pixelWidth, metrics.headerHeight }, column);
        font->draw(headings[column], metrics.fontSize, cell.x + padding, cell.y, headerColors[column]);
    }

    int rowY = y + metrics.headerHeight + 2;
    for (std::size_t index = 0; index < presentation.facts.size(); ++index)
    {
        const auto& fact = presentation.facts[index];
        const int rowHeight = chessTalentFactRowHeight(fact, metrics.fontSize, columns);
        const auto accent = chessTalentFactAccent(fact.kind);
        const Color rowFill = index % 2 == 0 ? Color{ 115, 98, 67, 24 } : Color{ 115, 98, 67, 8 };
        UIRenderer::getInstance()->fillColor(rowFill, x + 1, rowY, pixelWidth - 2, rowHeight);
        UIRenderer::getInstance()->fillColor(accent, x + 1, rowY, 5, rowHeight);

        const std::array cells{ fact.category, fact.label, fact.value };
        const std::array colors{ accent, Color{ 225, 225, 215, 255 }, accent };
        for (int column = 0; column < 3; ++column)
        {
            const auto cell = columns.cell({ x, rowY, pixelWidth, rowHeight }, column);
            const auto lines = wrapDisplayText(cells[column], displayTextUnitsForPixelWidth(metrics.fontSize, cell.w - 16));
            int lineY = cell.y + 4;
            for (const auto& line : lines)
            {
                font->draw(line, metrics.fontSize, cell.x + padding, lineY, colors[column]);
                lineY += metrics.fontSize + 4;
            }
        }
        UIRenderer::getInstance()->fillColor(ChessUiStyle::line, x + 1, rowY + rowHeight - 1, pixelWidth - 2, 1);
        rowY += rowHeight + 1;
    }
}

}    // namespace KysChess
