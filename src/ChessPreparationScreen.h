#pragma once
#include "UiOutput.h"
#include <variant>

#include "ChessCharacterPresentation.h"
#include "ChessContextMenu.h"
#include "ChessGameSession.h"
#include "ChessPreparationModel.h"
#include "ChessScreenLayout.h"
#include "ChessUiCommon.h"
#include "UiRegion.h"

#include <functional>
#include <ranges>
#include <string>

namespace KysChess
{

struct ChessCharacterEntry;

struct PreparationAction
{
    ChessAction action;
    std::string message;
};

class ChessGuiSessionAdapter;

class ChessPreparationScreen : public Widget
{
public:
  explicit ChessPreparationScreen(const ChessGameSession &session, ChessGuiSessionAdapter &controller);

  using Decision = int;

  UiOutput<int> &decisions()
  {
      return decisions_;
  }

    void prepare();

    void refresh()
    {
        rebuild();
    }

    void applyActionResult(const PreparationAction& command, const ChessActionResult& result);

    void draw() override;
    void layout() override;
    UiBackground backgroundPolicy() const override
    {
        return UiBackground::SceneOnly;
    }
    void drawTopmostOverlay() override;
    bool onNavigate(UiNavigation navigation) override;
    PointerResult onPointerEvent(const PointerEvent& event) override;
    void onPointerInputReset() override;
    bool onConfirm() override;
    bool onCancel() override;
    bool onContextMenu() override;

    uint64_t controlLayoutRevision() const override { return layoutRevision_; }

private:
    using View = ChessPreparationView;
    using Icon = ChessUiStyle::Icon;
    enum class Treatment
    {
        Quiet,
        Surface,
        Action,
        Primary
    };

    struct Control : UiRegion
    {
        std::string key;
        std::string tooltip;
        UiAction activate;
        bool touchConfirmation = false;
        UiAction preview;
        UiAction shortcut;
        int equipmentId = -1;
        bool tooltipBelow{ };
        std::vector<PanelTextSourceRow> tooltipRows;
        std::string confirmationLabel;

        PanelFrame frame() const
        {
            return {x_, y_, w_, h_};
        }

        // 點擊、長按及裝備浮窗由整備畫面的手勢處理。
        PointerResult onPointerEvent(const PointerEvent&) override
        {
            return PointerResult::Ignored;
        }
    };

    auto controls() const
    {
        return getChilds() |
               std::views::transform([](const auto& child) -> Control& { return static_cast<Control&>(*child); });
    }
    Control& addControl(std::string key, PanelFrame frame, std::string tooltip, UiAction action);
    Control* findControl(const std::string& key) const;

    const ChessGameSession& session_;
    UiOutput<int> decisions_;
    ChessGuiSessionAdapter &controller_;
    std::optional<std::pair<std::string, PanelFrame>> purchaseOrigin_;
    ChessGameplayObservation observation_;
    ChessPreparationSelection selection_;
    ChessCharacterInspectorState characterInspector_;
    View view_ = View::Piece;
    ChessPreparationHistory history_;
    std::vector<std::function<void()>> drawings_;
    std::size_t guideDrawingStart_{ };

    struct PieceCard
    {
        ChessSessionPiece piece;
        PanelFrame frame{ };
        bool compact{ };
    };

    ChessPreparationRosterOrder rosterOrder_;
    std::vector<PieceCard> pieceCards_;
    std::map<int, ChessPreparationCardMotion> cardMotions_;
    ChessPreparationEquipmentPopover equipmentPopover_;
    PanelFrame popoverFrame_{ };
    PanelFrame popoverClose_{ };
    int popoverScrollMax_{ };
    bool popoverDragging_{ };
    int dismissedPopoverId_ = -1;
    PanelFrame team_{ };
    PanelFrame bench_{ };
    PanelFrame shop_{ };
    PanelFrame inspector_{ };
    PanelFrame footer_{ };
    std::string focusKey_;
    std::string pressedKey_;
    std::string previewOrigin_;
    std::optional<double> previewLeaveSince_;
    bool keyboardFocus_ = false;
    bool touchInput_{ };
    ChessPreparationConfirmation confirmation_;
    UiPressGesture press_;
    std::string touchHint_;
    std::string notice_;
    PanelFrame noticeAnchor_{ };
    double noticeUntil_{ };
    std::vector<int> arrivalIds_;
    double arrivalUntil_{ };
    bool arrivalMerged_{ };

    struct LuckFeedback
    {
        int instanceId{ };
        int stacks{ };
        double until{ };
    };

    std::vector<LuckFeedback> luckFeedback_;
    bool singleClickMovement_{ };
    int guideStep_ = -1;
    bool benchNames_ = false;
    int benchPage_{ };
    int replacementIncomingId_ = -1;
    int replacementTargetId_ = -1;
    int replacementPreviewId_ = -1;
    int shopPage_{ };
    int listPage_{ };
    int textPage_{ };
    int equipmentId_ = -1;
    int equipmentType_{ };
    int neigongId_ = -1;
    std::string information_;
    uint64_t layoutRevision_{ };

    void rebuild();
    void header();
    void roster();
    void shop();
    void inspector();
    void pieceInspector();
    void equipmentInspector();
    void informationInspector();
    void neigongInspector();
    void footer();
    void guide();
    void finishGuide();
    bool guideAllows(const std::string& key) const;
    void navigate(View view, int detailId = -1, std::string information = { });
    void back();
    void selectPiece(int id);
    void selectShop(int slot);
    UiTask<void> openMenu(UiFlow ui, ChessContextMenuAction command);
    UiTask<void> train(UiFlow ui, int instanceId);
    UiTask<void> activateControl(UiFlow ui, std::string key, bool touch);
    void requestAction(UiFlow &ui, ChessAction action, std::string message);
    void buy(UiFlow &ui, int slot);
    void pickEquipment(int type);
    void ban(UiFlow &ui, int roleId);
    void deploy(UiFlow &ui);
    void activate(std::string key, bool touch = false);
    Control* hit(SDL_FPoint point);
    Widget* focusedChild() override;
    Widget* hoverTarget(SDL_FPoint point) override;
    void moveFocus(int dx, int dy);

    Control& button(std::string key, PanelFrame frame, std::string text, UiAction action, std::string tooltip = {},
                    bool enabled = true, bool selected = false, Treatment treatment = Treatment::Quiet,
                    Color color = {236, 232, 214, 255}, bool touchConfirmation = false, UiAction preview = {});
    void panel(PanelFrame frame);
    void text(std::string value, int x, int y, int size = 18,
        Color color = { 236, 232, 214, 255 }, int width = 0, int lines = 1);
    void image(std::string group, int id, PanelFrame frame);
    void icon(Icon icon, PanelFrame frame, Color color = { 221, 200, 141, 255 });
    void drawIcon(Icon icon, PanelFrame frame, Color color);
    void synergyIcon(int iconId, PanelFrame frame, Color color);
    Control& iconButton(std::string key, PanelFrame frame, Icon icon, std::string label, UiAction action,
                        std::string tooltip = {}, bool enabled = true, bool selected = false,
                        Color color = ChessUiStyle::ink, Treatment treatment = Treatment::Quiet);
    void pieceCard(const ChessSessionPiece& piece, PanelFrame frame, bool compact);
    void drawPieceCard(const PieceCard& card, PanelFrame frame);
    std::vector<std::pair<int, PanelFrame>> pieceEquipmentFrames(const PieceCard& card, PanelFrame frame) const;
    std::map<int, PanelFrame> cardFrames() const;
    void animateCardsFrom(const std::map<int, PanelFrame>& previous);
    void prose(const std::vector<PanelTextSourceRow>& rows, PanelFrame frame);
    UiTask<void> previewControl(UiFlow ui, std::string key, std::uint64_t revision);
    void showTooltip(const Control& control);

    struct Tooltip
    {
        PanelFrame frame;
        PanelTextLayout layout;
    };

    std::optional<Tooltip> tooltip_;
    void drawEquipmentPopover();
    void drawActionFeedback();
    void dismissEquipmentPopover();
};

}    // namespace KysChess
