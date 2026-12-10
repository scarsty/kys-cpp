#include "BattlePositionSwap.h"

#include "Button.h"
#include "ChessGameSession.h"
#include "ChessGuiBattleFlow.h"
#include "ChessSelectionScreen.h"
#include "ChessUiStyle.h"
#include "Font.h"
#include "PointerInput.h"
#include "UiScreen.h"

#include <algorithm>
#include <cassert>
#include <format>
#include <string>
#include <utility>
#include <vector>

namespace
{
class PositionSwapNode final : public UiScreen<bool>
{
public:
    PositionSwapNode(
        const BattleSceneUnitStore& units,
        std::span<const int> allies,
        BattlePositionSwap::HitTargetsProvider hitTargets,
        BattlePositionSwap::SwapHandler onSwap)
        : units_(units), allies_(allies), hitTargets_(std::move(hitTargets)), onSwap_(std::move(onSwap))
    {
        namespace Ui = KysChess::ChessUiStyle;
        setBackgroundPolicy(UiBackground::PreviousScreen);
        auto* back = addChild<Button>();
        back->setText("返回佈陣選單")
            .setFontSize(Ui::Type::body)
            .setFlatStyle(208, 48)
            .setFlatIcon(Ui::Icon::Left)
            .setPosition(guideFrame_.x + guideFrame_.w - 216, guideFrame_.y + 8);
        auto close = resultAction(true);
        back->onClick(close);
        onBack(std::move(close));
        back->focus();
    }

    void draw() override
    {
        namespace Ui = KysChess::ChessUiStyle;
        if (allies_.size() >= 2)
        {
            targets_.clear();
            for (const auto& target : hitTargets_())
            {
                if (std::ranges::find(allies_, target.unitId) != allies_.end())
                    targets_.push_back(target);
            }
            const auto& pointer = PointerInput::instance();
            const int hovered = pointer.hasMouseHover() ? pieceAt(pointer.logicalPointerUiPosition()) : -1;
            auto* renderer = UIRenderer::getInstance();
            for (const auto& target : targets_)
            {
                const bool selected = target.unitId == selectedUnitId_;
                const auto color = selected ? Ui::gold : Ui::context;
                const auto [x, y, w, h] = markerFrame(target.frame);
                renderer->fillRoundedRect(Ui::darkLabel, x, y, w, h, 3);
                renderer->fillRoundedRect(color, x + 2, y + 2, w - 4, h - 4, 1);
                if (selected || target.unitId == hovered)
                    drawBattleScenePieceOutline(target.frame, color);
            }
        }

        const auto [x, y, w, h] = guideFrame_;
        Ui::panel(x, y, w, h);
        Ui::asset("chess-preparation", Ui::iconId(Ui::Icon::Formation), {x + 12, y + 12, 24, 24});
        Ui::label("地圖佈陣", Ui::Type::sectionTitle, x + 44, y + 8, Ui::ink, 180);
        std::string prompt = "點選有藍色標記的我方棋子，再點另一枚交換位置";
        Color promptColor = Ui::context;
        if (allies_.size() < 2)
        {
            prompt = "至少需要兩枚我方棋子才能交換位置";
            promptColor = Ui::muted;
        }
        else if (selectedUnitId_ >= 0)
        {
            prompt = std::format("已選 {}　點另一枚我方棋子交換，或再點已選棋子取消", pieceName(selectedUnitId_));
            promptColor = Ui::gold;
        }
        else if (!lastSwap_.empty())
        {
            prompt = lastSwap_;
            promptColor = Ui::positive;
        }
        Ui::label(prompt, Ui::Type::body, x + 44, y + 36, promptColor, w - 272);
    }

    PointerResult onPointerEvent(const PointerEvent& event) override
    {
        const int unitId = event.insidePresent ? pieceAt(event.uiPosition) : -1;
        const UiPressTarget target{.key = unitId >= 0 ? std::to_string(unitId) : std::string{}};
        if (event.phase == PointerPhase::Motion && press_.pressed() != target.key)
        {
            press_.cancelPress();
        }
        const auto gesture = press_.process(event, target, static_cast<double>(event.timestamp));
        if (gesture.action == UiPressResult::Pressed && unitId >= 0)
        {
            return PointerResult::Captured;
        }
        if (gesture.action == UiPressResult::Click)
        {
            selectPiece(unitId);
            return PointerResult::Handled;
        }
        return PointerResult::Ignored;
    }

private:
    static UiRect markerFrame(UiFloatRect frame)
    {
        return {int(frame.x + frame.w / 2) - 11, int(frame.y + frame.h) - 7, 22, 7};
    }

    int pieceAt(UiPoint point) const
    {
        if (guideFrame_.contains(point)) return -1;
        // A marker sits at its piece's feet and can overlap a different piece's body.
        const auto marker = std::ranges::find_if(targets_, [point](const BattleScenePieceHitTarget& target) {
            return markerFrame(target.frame).contains(point);
        });
        if (marker != targets_.end()) return marker->unitId;
        return battleScenePieceAtPoint(targets_, point);
    }

    const std::string& pieceName(int unitId) const
    {
        return units_.requireRuntimeUnit(unitId).name;
    }

    void selectPiece(int unitId)
    {
        if (unitId == selectedUnitId_)
        {
            selectedUnitId_ = -1;
        }
        else if (selectedUnitId_ < 0)
        {
            selectedUnitId_ = unitId;
            lastSwap_.clear();
        }
        else
        {
            activate([this, first = selectedUnitId_, second = unitId]() -> UiTask<void> {
                onSwap_(first, second);
                targets_.clear();
                lastSwap_ = std::format("已交換 {} 與 {} 的位置　可繼續點選棋子", pieceName(first), pieceName(second));
                selectedUnitId_ = -1;
                co_return;
            });
        }
    }

    static constexpr UiRect guideFrame_{16, 16, 1248, 64};
    const BattleSceneUnitStore& units_;
    std::span<const int> allies_;
    BattlePositionSwap::HitTargetsProvider hitTargets_;
    BattlePositionSwap::SwapHandler onSwap_;
    std::vector<BattleScenePieceHitTarget> targets_;
    int selectedUnitId_ = -1;
    std::string lastSwap_;
    UiPressGesture press_;
};

UiTask<void> runMapBasedSwap(
    UiFlow& ui,
    const BattleSceneUnitStore& units,
    std::span<const int> allies,
    const BattlePositionSwap::HitTargetsProvider& hitTargets,
    const BattlePositionSwap::SwapHandler& onSwap)
{
    PositionSwapNode node(units, allies, hitTargets, onSwap);
    co_await ui.run(node);
}

UiTask<void> runListBasedSwap(
    UiFlow& ui,
    const BattleSceneUnitStore& units,
    std::span<const int> allies,
    const BattlePositionSwap::SwapHandler& onSwap)
{
    if (allies.size() < 2)
    {
        co_return;
    }

    const auto buildNames = [&](int highlight = -1) {
        int maximumNameWidth = 0;
        int maximumCoordinateWidth = 0;
        for (const int unitId : allies)
        {
            const auto& unit = units.requireRuntimeUnit(unitId);
            maximumNameWidth = std::max(maximumNameWidth, Font::getTextDrawSize(unit.name));
            maximumCoordinateWidth = std::max(
                maximumCoordinateWidth,
                Font::getTextDrawSize(std::format("({},{})", unit.grid.x, unit.grid.y)));
        }

        std::vector<std::string> names;
        for (int index = 0; index < static_cast<int>(allies.size()); ++index)
        {
            const auto& unit = units.requireRuntimeUnit(allies[index]);
            const auto coordinate = std::format("({},{})", unit.grid.x, unit.grid.y);
            const int gap = maximumNameWidth - Font::getTextDrawSize(unit.name)
                + maximumCoordinateWidth - Font::getTextDrawSize(coordinate)
                + 2;
            names.push_back(std::format("{}{}{}", unit.name, std::string(gap, ' '), coordinate));
            if (index == highlight) names.back() += "  已選";
        }
        return names;
    };

    KysChess::ChessSelectionPosition firstPosition, secondPosition;
    for (;;)
    {
        const int first = co_await KysChess::runChessChoiceMenu(ui, "列表佈陣 · 選擇第一個陣位", buildNames(),
                                                                KysChess::ChessChoiceStyle::Options, &firstPosition);
        if (first < 0) break;

        const int second = co_await KysChess::runChessChoiceMenu(ui, "選擇要交換的陣位", buildNames(first),
                                                                 KysChess::ChessChoiceStyle::Options, &secondPosition);
        if (second < 0 || second == first)
        {
            continue;
        }

        onSwap(allies[first], allies[second]);
    }
}
}    // namespace

namespace BattlePositionSwap
{
UiTask<void> runIfEnabled(
    UiFlow& ui,
    const KysChess::ChessGameSession& session,
    const BattleSceneUnitStore& units,
    const HitTargetsProvider& hitTargets,
    const SwapHandler& onSwap)
{
    if (!session.state().options.positionSwapEnabled)
    {
        co_return;
    }

    using namespace KysChess;
    const auto legalActions = session.legalActions();
    const auto swap = std::ranges::find(legalActions, ChessActionType::SwapPositions, &ChessLegalActionDescriptor::type);
    assert(swap != legalActions.end());
    using ChessUiStyle::Icon;
    ChessSelectionScreen menu("戰前佈陣",
                              std::vector<ChessSelectionItem>{
                                  { .title = "地圖佈陣", .image = chessSelectionIcon(Icon::Map) },
                                  { .title = "列表佈陣", .image = chessSelectionIcon(Icon::List) },
                                  { .title = "開始戰鬥", .image = chessSelectionIcon(Icon::Play) },
                              });
    menu.setCommandMode(true);
    menu.setExitable(false);
    for (;;)
    {
        const int choice = co_await ui.run(menu);
        if (choice == 2)
        {
            co_return;
        }
        if (choice == 0)
        {
            co_await runMapBasedSwap(ui, units, swap->candidateIds, hitTargets, onSwap);
        }
        else if (choice == 1)
        {
            co_await runListBasedSwap(ui, units, swap->candidateIds, onSwap);
        }
    }
}
}    // namespace BattlePositionSwap
