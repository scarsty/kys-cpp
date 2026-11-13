#pragma once
#include "UiScreen.h"
#include <variant>

#include "ChessCharacterPresentation.h"
#include "ChessContextMenu.h"
#include "ChessGameSession.h"
#include "ChessPreparationModel.h"
#include "ChessUiCommon.h"
#include "UIRenderer.h"
#include "UiControls.h"
#include "UiRegion.h"
#include <SDL3/SDL_rect.h>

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

struct ChessPreparationButtonOptions
{
    enum class Treatment
    {
        Quiet,
        Surface,
        Action,
        Primary
    };

    std::string tooltip;
    bool enabled = true;
    bool selected{ };
    Treatment treatment = Treatment::Quiet;
    Color color = ChessUiStyle::ink;
    std::optional<ChessUiStyle::Icon> icon;
};

class ChessPreparationScreen : public UiScreen<int>
{
public:
  explicit ChessPreparationScreen(const ChessGameSession &session, ChessGuiSessionAdapter &controller);

  using Decision = int;

    void refresh()
    {
        rebuild();
    }

    void applyActionResult(const PreparationAction& command, const ChessActionResult& result);

    void layout() override;
    void draw() override;
    void drawTopmostOverlay() override;
    bool onNavigate(UiNavigation navigation) override;
    PointerResult onPointerEvent(const PointerEvent& event) override;
    void onPointerInputReset() override;

    uint64_t controlLayoutRevision() const override { return layoutRevision_; }

private:
    UiTask<void> dismiss();
    using View = ChessPreparationView;
    using Icon = ChessUiStyle::Icon;
    using Treatment = ChessPreparationButtonOptions::Treatment;

    struct ButtonAppearance
    {
        std::string label;
        bool selected{ };
        Treatment treatment{ };
        Color color{ };
        std::optional<Icon> icon;
    };

    struct Control : UiRegion
    {
        explicit Control(ChessPreparationScreen& screen) : screen(screen) { }

        ChessPreparationScreen& screen;
        std::string key;
        std::string tooltip;
        bool touchConfirmation = false;
        UiAction shortcut;
        int equipmentId = -1;
        bool tooltipBelow{ };
        std::vector<PanelTextSourceRow> tooltipRows;
        std::string confirmationLabel;
        std::optional<ButtonAppearance> appearance;
        UIRenderer::Drawing content;
        std::optional<Color> attention;
        int attentionThickness = 3;

        PointerResult onPointerEvent(const PointerEvent& event) override;
        void draw() override;
        void bindPreview();
    };

    auto controls() const
    {
        return controls_->getChilds()
            | std::views::transform([](const auto& child) -> Control&
                {
                    return static_cast<Control&>(*child);
                });
    }

    Control& addControl(UiFocusGroup& parent, std::string key, SDL_Rect frame, std::string tooltip, UiAction action);
    Control* findControl(const std::string& key) const;
    UiFocusGroup* controls_{ };
    struct Cards;
    struct Guide;
    Guide* guide_{ };
    UIRenderer::Drawing content_;

    const ChessGameSession& session_;
    ChessGuiSessionAdapter &controller_;
    std::optional<std::pair<std::string, SDL_Rect>> purchaseOrigin_;
    ChessGameplayObservation observation_;
    ChessPreparationSelection selection_;
    ChessCharacterInspectorState characterInspector_;
    View view_ = View::Piece;
    ChessPreparationHistory history_;

    struct PieceCard
    {
        ChessSessionPiece piece;
        SDL_Rect frame{ };
        bool compact{ };
    };

    ChessPreparationRosterOrder rosterOrder_;
    std::vector<PieceCard> pieceCards_;
    std::map<int, ChessPreparationCardMotion> cardMotions_;
    struct EquipmentPopover;
    EquipmentPopover* equipmentPopover_{ };
    UiRegion* popoverShield_{ };
    int dismissedPopoverId_ = -1;
    SDL_Rect team_{ };
    SDL_Rect bench_{ };
    SDL_Rect shop_{ };
    SDL_Rect inspector_{ };
    SDL_Rect footer_{ };
    bool touchInput_{ };
    ChessPreparationConfirmation confirmation_;
    UiPressGesture press_;
    std::string touchHint_;
    std::string notice_;
    SDL_Rect noticeAnchor_{ };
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

    void rebuild(std::string focus = { });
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
    UiTask<void> activateControl(UiFlow ui, const std::string& key, const UiAction& action);
    void requestAction(UiFlow &ui, ChessAction action, std::string message);
    void buy(UiFlow &ui, int slot);
    void pickEquipment(int type);
    void ban(UiFlow &ui, int roleId);
    void deploy(UiFlow& ui);
    std::string focusKey();

    Control& button(std::string key, SDL_Rect frame, std::string text, UiAction action, ChessPreparationButtonOptions options = { });
    Control& button(UiFocusGroup& parent, std::string key, SDL_Rect frame, std::string text, UiAction action,
        ChessPreparationButtonOptions options = { });
    void panel(SDL_Rect frame);
    void text(std::string value, int x, int y, int size = 18,
        Color color = { 236, 232, 214, 255 }, int width = 0, int lines = 1);
    void image(std::string group, int id, SDL_Rect frame);
    void icon(Icon icon, SDL_Rect frame, Color color = { 221, 200, 141, 255 });
    void pieceCard(const ChessSessionPiece& piece, SDL_Rect frame, bool compact);
    void drawPieceCard(const PieceCard& card, SDL_Rect frame);
    std::vector<std::pair<int, SDL_Rect>> pieceEquipmentFrames(const PieceCard& card, SDL_Rect frame) const;
    std::map<int, SDL_Rect> cardFrames() const;
    void animateCardsFrom(const std::map<int, SDL_Rect>& previous);
    void prose(const std::vector<PanelTextSourceRow>& rows, SDL_Rect frame);
    UiTask<void> previewControl(UiFlow ui, std::string key, std::uint64_t revision);
    UiTask<void> clearPreview(UiFlow ui);
    void showTooltip(const Control& control);

    struct Tooltip
    {
        SDL_Rect frame;
        PanelTextLayout layout;
    };

    std::optional<Tooltip> tooltip_;
    void pinEquipment(int equipmentId);
    void drawActionFeedback();
    void dismissEquipmentPopover();
};
}    // namespace KysChess
