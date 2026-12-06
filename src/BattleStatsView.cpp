#include "BattleStatsView.h"
#include "ChessBattleTerms.h"
#include "BattleLogView.h"
#include "UIRenderer.h"
#include "UiFlow.h"
#include "UiFocus.h"
#include "UiGeometry.h"

#include "BattleLogPresenter.h"
#include "ChessPresentationHelpers.h"
#include "ChessUiStyle.h"

#include <algorithm>
#include <cassert>
#include <format>

using namespace KysChess;
using namespace KysChess::ChessUiStyle;

namespace
{
// Shared column boundaries on the fixed 1280x720 canvas; both teams use the same single-row table layout.
constexpr UiGeometry::TableColumns<12> columns{ { 0, 112, 140, 204, 252, 316, 352, 416, 514, 730, 853, 976 } };
constexpr int teamHeaderHeight = 20;
constexpr int summaryWidth = 240;

UiRect resultsFooter(int width, int height)
{
    return {Spacing::gutter, height - 68, width - Spacing::gutter * 2, 60};
}

int textWidth(const std::string &text, int size)
{
    return Font::getTextDrawSize(text) * size / 2;
}

void fittedText(const std::string &text, int size, int x, int y, int width, Color color, bool rightAligned = false)
{
    const int units = Font::getTextDrawSize(text);
    if (units == 0)
        return;
    size = std::min(size, width * 2 / units);
    Font::getInstance()->draw(text, size, rightAligned ? x + width - textWidth(text, size) : x, y, color);
}

std::string synergyProgress(const ChessComboMetadata &combo)
{
    assert(!combo.thresholds.empty());
    const int threshold =
        combo.nextThresholdIndex >= 0 ? combo.nextThresholdIndex : static_cast<int>(combo.thresholds.size()) - 1;
    return std::format("{}/{}", combo.effectiveCount, combo.thresholds[threshold].requiredCount);
}
} // namespace

BattleStatsView::BattleStatsView(BattlePostBattleSummary summary, const BattleReport& report,
    const ChessGameContent& content, const PreparedChessBattle& prepared,
    const std::array<std::optional<ChessTalentId>, 2>& talents, std::string context) :
    summary_(std::move(summary)),
    report_(report),
    content_(content),
    teams_(buildChessBattleResultTeams(summary_, report, prepared, content, talents)),
    context_(std::move(context)),
    background_(Engine::getInstance()->cloneTexture(Engine::getInstance()->getMainTexture()))
{
    setBackgroundPolicy(UiBackground::None);
    actions_ = addChild<UiFocusGroup>();
    focusChild(0);
    for (int i = 0; i < buttons_.size(); ++i)
    {
        buttons_[i] = actions_->addChild<UiRegion>();
        buttons_[i]->onClick([this, i](UiFlow ui) { return selectAction(std::move(ui), i); });
    }
    actions_->focusChild(0);
}

void BattleStatsView::layout()
{
    for (int i = 0; i < buttons_.size(); ++i)
        buttons_[i]->setFrame(actionRect(i));
}

void BattleStatsView::drawBackground()
{
    auto *engine = Engine::getInstance();
    if (background_)
        engine->renderTexture(background_, 0, 0, engine->getUIWidth(), engine->getUIHeight());
}

BattleStatsView::~BattleStatsView()
{
    if (background_)
        Engine::destroyTexture(background_);
}

UiRect BattleStatsView::actionRect(int action) const
{
    auto *engine = Engine::getInstance();
    const auto footer = resultsFooter(engine->getUIWidth(), engine->getUIHeight());
    constexpr int buttonWidth = 100, buttonHeight = 34;
    const int startX = footer.x + footer.w - Spacing::gutter - buttonWidth * 2 - Spacing::gap;
    return {startX + action * (buttonWidth + Spacing::gap), footer.y + (footer.h - buttonHeight) / 2, buttonWidth,
            buttonHeight};
}

void BattleStatsView::drawTeam(int side, UiRect frame)
{
    auto *font = Font::getInstance();
    const auto &team = teams_[side];
    const int x = frame.x + 10, width = frame.w - 20;
    const Color sideColor = side == 0 ? positive : negative;
    panel(frame.x, frame.y, frame.w, frame.h);
    font->draw(side == 0 ? "我方" : "敵方", 18, x, frame.y + 1, sideColor);
    const auto totals = std::format("存活 {}/{}   總輸出 {}", team.survivors, team.units.size(), team.damageDealt);
    const int totalsX = width - textWidth(totals, 14);
    font->draw(totals, 14, x + totalsX, frame.y + 3, ink);
    const int count = static_cast<int>(team.units.size());
    int skillDamageWidth{};
    for (const auto &resultTeam : teams_)
        for (const auto &entry : resultTeam.units)
            for (int damage : entry.skillDamage)
                skillDamageWidth = std::max(skillDamageWidth, textWidth(std::to_string(damage), 14));
    const int rowHeight = count == 0 ? 20 : std::min(28, (frame.h - teamHeaderHeight - 6) / count);
    int y = frame.y + teamHeaderHeight;
    int row{};
    for (const auto &entry : team.units)
    {
        const auto &unit = entry.unit;
        if (row++ % 2 == 0)
            UIRenderer::getInstance()->fillColor(quietFill, x, y, width, rowHeight - 1);
        UIRenderer::getInstance()->fillColor(line, x, y + rowHeight - 1, width, 1);
        const int textY = y + (rowHeight - 16) / 2;
        const int smallTextY = y + (rowHeight - 14) / 2;
        asset("head", unit.identity.headId, {x, y + (rowHeight - 18) / 2, 18, 18}, false,
              unit.dead ? Color{160, 160, 160, 255} : Color{255, 255, 255, 255});
        const UiRect rowFrame{ x, textY, width, rowHeight };
        const auto name = columns.cell(rowFrame, 0);
        fittedText(unit.identity.name, 16, name.x + 22, textY, name.w - 30, chessPieceTierColor(unit.tier));
        font->draw(std::format("{}★", unit.star), 14, columns.cell(rowFrame, 1).x, smallTextY, gold);
        const std::array values{entry.damageDealt, entry.dps, entry.damageTaken, entry.kills, entry.healingDone};
        const std::array colors{gold, ink, context, sideColor, positive};
        for (std::size_t col = 0; col < values.size(); ++col)
        {
            const auto cell = columns.cell(rowFrame, col + 2);
            fittedText(std::to_string(values[col]), 16, cell.x, cell.y, cell.w - 10, colors[col], true);
        }
        // Right-align current and max HP independently so the slash does not shift between 3- and 4-digit values.
        const auto hp = columns.cell(rowFrame, 7);
        const int hpHalfWidth = (hp.w - 20) / 2;
        fittedText(unit.dead ? "退場" : std::to_string(unit.hpRemaining), 16, hp.x, textY, hpHalfWidth,
            unit.dead ? muted : positive, true);
        if (!unit.dead)
        {
            font->draw("/", 16, hp.x + hpHalfWidth + 2, textY, muted);
            fittedText(std::to_string(unit.maxHpRemaining), 16, hp.x + hpHalfWidth + 10, textY, hpHalfWidth,
                muted, true);
        }

        // Reserve six CJK characters per equipment item; align martial-art damage columns for row-by-row comparison.
        const auto equipment = columns.cell(rowFrame, 8);
        const int equipmentWidth = equipment.w / 2;
        for (int slot = 0; slot < 2; ++slot)
        {
            const int itemId = slot == 0 ? unit.weaponId : unit.armorId;
            const int itemX = equipment.x + slot * equipmentWidth;
            if (itemId < 0)
            {
                font->draw("—", 14, itemX, smallTextY, muted);
                continue;
            }
            asset("item", itemId, {itemX, smallTextY, 14, 14});
            fittedText(slot == 0 ? entry.weaponName : entry.armorName, 14, itemX + 18, smallTextY, equipmentWidth - 24,
                       slot == 0 ? gold : context);
        }
        for (int skill = 0; skill < 2; ++skill)
        {
            if (entry.skillNames[skill].empty())
                continue;
            const auto cell = columns.cell(rowFrame, 9 + skill);
            const auto damage = std::to_string(entry.skillDamage[skill]);
            const int nameWidth = cell.w - skillDamageWidth - 14;
            const int nameSize = std::min(14, nameWidth * 2 / Font::getTextDrawSize(entry.skillNames[skill]));
            font->draw(entry.skillNames[skill], nameSize, cell.x, smallTextY, muted);
            fittedText(damage, 14, cell.x + nameWidth + 6, smallTextY, skillDamageWidth, ink, true);
        }
        y += rowHeight;
    }
}

void BattleStatsView::drawTeamSummary(int side, UiRect frame)
{
    auto *font = Font::getInstance();
    const auto &team = teams_[side];
    const int x = frame.x + 12, width = frame.w - 24;
    panel(frame.x, frame.y, frame.w, frame.h);
    font->draw("天賦", 14, x, frame.y + 10, muted);
    font->draw(team.talent ? chessTalentName(*team.talent) : "無", 18, x + 42, frame.y + 7, team.talent ? gold : muted);
    font->draw("內功", 14, x, frame.y + 36, muted);
    int y = frame.y + 54;
    for (const auto &row : wrapLines(team.neigongNames.empty() ? "無" : team.neigongNames, width * 2 / 14))
    {
        font->draw(row, 14, x, y, context);
        y += 18;
    }
    y += 8;
    font->draw("羈絆", 14, x, y, muted);
    y += 20;
    if (team.synergies.empty())
    {
        font->draw("無", 14, x, y, muted);
        return;
    }

    // Switch to multi-column icons and thresholds when many combos are active so all fit on one screen.
    const int count = static_cast<int>(team.synergies.size());
    const int availableRows = (frame.y + frame.h - 8 - y) / 20;
    assert(availableRows > 0);
    const int columnCount = (count + availableRows - 1) / availableRows;
    const int rowsPerColumn = (count + columnCount - 1) / columnCount;
    const int columnWidth = width / columnCount;
    for (int index = 0; index < count; ++index)
    {
        const auto &combo = team.synergies[index];
        const int sx = x + index / rowsPerColumn * columnWidth;
        const int sy = y + index % rowsPerColumn * 20;
        const auto def = std::ranges::find(content_.combos(), combo.comboId, &ComboDef::id);
        assert(def != content_.combos().end());
        asset("chess-synergies", def->iconId, {sx, sy, 16, 16}, false, gold);
        const auto progress = synergyProgress(combo);
        if (columnCount == 1)
        {
            fittedText(combo.name, 14, sx + 24, sy, columnWidth - textWidth(progress, 14) - 36, gold);
            font->draw(progress, 14, sx + columnWidth - textWidth(progress, 14), sy, gold);
        }
        else
            font->draw(progress, 14, sx + 24, sy, gold);
    }
}

void BattleStatsView::draw()
{
    auto *engine = Engine::getInstance();
    auto *font = Font::getInstance();
    const int width = engine->getUIWidth(), height = engine->getUIHeight();
    UIRenderer::getInstance()->fillColor(canvasScrim, 0, 0, width, height);
    panel(16, 8, width - 32, 32);
    const bool timeout = summary_.outcome == Battle::BattleOutcome::Timeout;
    const auto title = timeout ? "戰鬥超時 · 我方判負" : summary_.battleResult == 0 ? "戰鬥勝利" : "戰鬥失敗";
    font->draw(title, 22, 28, 12, summary_.battleResult == 0 ? positive : negative);
    fittedText(context_, 16, timeout ? 290 : 176, 16, width - (timeout ? 480 : 366), muted);
    const auto durationText = KysChess::BattleTerms::formatBattleSeconds(report_.battleEndFrame());
    font->draw(durationText, 16, width - 28 - textWidth(durationText, 16), 16, gold);
    const int tableWidth = width - 44 - summaryWidth;
    const int summaryX = width - 16 - summaryWidth;
    panel(16, 42, tableWidth, 18);
    panel(summaryX, 42, summaryWidth, 18);
    font->draw("隊伍概覽", 14, summaryX + 12, 44, muted);
    const std::array<std::string, 11> headings{
        "棋子", "星", "輸出", "DPS", "承傷", "擊殺", "治療", "剩餘生命", "裝備", "武學 · 傷害", "武學 · 傷害"};
    for (std::size_t col = 0; col < headings.size(); ++col)
    {
        const auto cell = columns.cell({ 26, 44, tableWidth, 18 }, col);
        fittedText(headings[col], 14, cell.x, cell.y, cell.w - 10, muted, col >= 2 && col <= 7);
    }
    const auto footer = resultsFooter(width, height);
    constexpr int teamsTop = 62, teamGap = 6;
    const int teamHeight = (footer.y - Spacing::gap - teamsTop - teamGap) / 2;
    for (int side = 0; side < 2; ++side)
    {
        const int y = teamsTop + side * (teamHeight + teamGap);
        drawTeam(side, {16, y, tableWidth, teamHeight});
        drawTeamSummary(side, {summaryX, y, summaryWidth, teamHeight});
    }
    panel(footer.x, footer.y, footer.w, footer.h);
    font->draw("戰後總覽", 18, 96, footer.y + (footer.h - 18) / 2, gold);
    font->draw("依輸出排序 · 羈絆為開戰陣容", 14, 200, footer.y + (footer.h - 14) / 2, muted);
    for (int action = 0; action < 2; ++action)
    {
        const auto rect = actionRect(action);
        auto state = buttons_[action]->interaction();
        state.primary = action == 1;
        controlSurface(rect, state);
        asset("chess-preparation", iconId(action == 0 ? Icon::Book : Icon::Right),
              {rect.x + 12, rect.y + (rect.h - 20) / 2, 20, 20}, false, controlText(state));
        font->draw(action == 0 ? "日誌" : "繼續", 18, rect.x + 40, rect.y + (rect.h - 18) / 2, controlText(state));
    }
}

UiTask<void> BattleStatsView::selectAction(UiFlow ui, int action)
{
    if (action == 0)
    {
        BattleLogView log(BattleLogPresenter().present(summary_, report_));
        co_await ui.run(log);
    }
    else
    {
        co_await complete(0);
    }
}
