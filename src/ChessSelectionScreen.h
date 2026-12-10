#ifndef KYS_SRC_CHESS_SELECTION_SCREEN_H
#define KYS_SRC_CHESS_SELECTION_SCREEN_H

#include "UIRenderer.h"
#include "UiControls.h"
#include "UiScreen.h"

#include "ChessCharacterPresentation.h"
#include "ChessRewardLineupModel.h"
#include "ChessSelectionLayout.h"
#include "ChessUiStyle.h"
#include "UiGestures.h"
#include "ChessGlossaryUi.h"
#include <array>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace KysChess
{

struct ChessSelectionImage
{
    std::string group;
    int id = -1;
};

inline ChessSelectionImage chessSelectionIcon(ChessUiStyle::Icon icon)
{
    return { "chess-preparation", ChessUiStyle::iconId(icon) };
}

struct ChessOverviewRow
{
    std::string text;
    Color color = ChessUiStyle::ink;
    bool heading{ };
    std::function<ChessCharacterPresentation()> inspect;
    std::function<std::vector<ChessCharacterEntry>()> synergies;
    std::optional<std::pair<std::string, Color>> prefix;
    std::vector<ChessTermSpan> terms;
    ChessAnnotatedText glossary;
};

struct ChessOverviewColumn
{
    int width{ };
    std::vector<ChessOverviewRow> rows;
};

class ChessGameContent;
struct ChessSessionState;

struct ChessSelectionItem
{
    std::string title;
    std::string subtitle;
    std::string badge;
    ChessSelectionImage image;
    Color accent = ChessUiStyle::gold;
    std::string category;
    std::vector<std::pair<std::string, std::string>> facts;
    std::string summary;
    std::string relatedTitle;
    std::vector<ChessSelectionImage> related;
    std::string description;
    std::optional<ChessCharacterPresentation> character;
    std::optional<ChessTalentPresentation> talent;
    std::vector<ChessOverviewColumn> overview;
    std::function<ChessComboBrowseData()> comboSource;
    std::vector<PanelTextSourceRow> effectRows;
    bool expandEffectRows{};
    bool actionEnabled = true;
    std::string actionLabel;
    std::string key;
    bool favorite{};
    std::function<bool()> toggleFavorite;
};

struct ChessSelectionControlKey
{
    enum Kind
    {
        Item, Tab, Category, Back, PreviousPage, NextPage, ExpandDetails, CollapseDetails,
        Confirm, CloseInspector, Inspector, InspectRow, Synergy, GlossaryTerm, Favorite,
        LineupUnit, LineupSynergy, LineupDrawer, HeaderTab
    };

    Kind kind{ };
    std::string name;
    std::array<int, 9> detail{ };

    bool operator==(const ChessSelectionControlKey&) const = default;
};

struct ChessSelectionFocus
{
    std::optional<ChessSelectionControlKey> control;
    bool details{ };
    bool keyboard{ };
    bool cards{};
};

struct ChessSelectionPosition
{
    std::string category;
    std::string selected;
    int page{ };
    float detailScroll{ };
    ChessSelectionFocus focus;
    bool controlNavigation{ };
    float cardScroll{};
};

struct ChessSelectionButtonOptions
{
    bool primary{ };
    std::optional<ChessUiStyle::Icon> icon;
    bool selected{ };
    bool action{ };
    bool enabled = true;
};

struct ChessSelectionLineupPanel
{
    ChessRewardLineupContext context;
    std::function<ChessCharacterPresentation(int instanceId)> inspectUnit;
    std::function<UiTask<void>(UiFlow, int defaultTab)> openDrawer;
    std::function<ChessComboBrowseData()> comboSource;
};

// Shared cards and inspector; selection only updates the preview, and only an explicit action commits.
class ChessSelectionScreen : public UiScreen<int>
{
public:
    ChessSelectionScreen(std::string title, std::vector<ChessSelectionItem> items);

    void setDoubleClickConfirms(bool value) { doubleClickConfirms_ = value; }

    void setShopMode(bool value) { shopMode_ = value; }

    void setBrowseOnly(bool value) { browseOnly_ = value; }

    void setCommandMode(bool value)
    {
        if (value)
        {
            layout_ = ChessSelectionLayout::Command;
        }
    }

    void setCompactChoices(bool value)
    {
        if (value)
        {
            layout_ = ChessSelectionLayout::Dialog;
        }
    }

    void setShortChoiceMode() { layout_ = ChessSelectionLayout::ShortChoice; }

    void setOverviewMode() { layout_ = ChessSelectionLayout::Overview; }

    void setTabbedMode()
    {
        layout_ = ChessSelectionLayout::Tabbed;
        browseOnly_ = true;
    }

    void setTalentMode() { layout_ = ChessSelectionLayout::Talent; }

    void setConfirmation(bool destructive = false)
    {
        dialogPrimary_ = 0;
        dialogDestructive_ = destructive ? 0 : -1;
    }

    void setActionLabel(std::string label) { actionLabel_ = std::move(label); }

    void setHeaderNote(std::string note) { headerNote_ = std::move(note); }

    void setHeaderTabs(std::vector<ChessSelectionHeaderTab> tabs) { headerTabs_ = std::move(tabs); }

    std::optional<int> selectedHeaderTab() const { return selectedHeaderTab_; }

    void setExitable(bool value) { exitable_ = value; }

    void setSelectedItem(int index);
    ChessSelectionPosition position() const;
    void restorePosition(const ChessSelectionPosition& position);


    void setDetailRenderer(std::function<void(int, UiRect)> renderer) { detailRenderer_ = std::move(renderer); }

    void setLineupContext(ChessSelectionLineupPanel lineup) { lineup_ = std::move(lineup); }

private:
    void layout() override;
    void draw() override;
    void drawTopmostOverlay() override;
    bool onNavigate(UiNavigation navigation) override;
    PointerResult onPointerEvent(const PointerEvent& event) override;

    UIRenderer::Drawing drawing_;
    void compose();

    struct Control : UiRegion
    {
        using Key = ChessSelectionControlKey;
        Control(Key key, ChessSelectionScreen& screen) : key(std::move(key)), screen(screen) { }

        PointerResult onPointerEvent(const PointerEvent& event) override;
        const Key key;
        ChessSelectionScreen& screen;
        std::string tooltip;
        std::optional<ChessInfoCardContent> infoCard;
        int itemIndex = -1;
    };

    class CardScrollArea final : public UiScrollArea
    {
    public:
        explicit CardScrollArea(ChessSelectionScreen& screen);
        void layoutCards(UiRect viewport, int columns, int rowStep, UiSize gap);
        UiRect cardFrame(int position) const;
        void reveal(int position);
        int firstVisible() const;
        int endVisible() const;

    private:
        bool onNavigate(UiNavigation) override { return false; }
        bool onTap(UiPoint start, UiPoint end, const PointerEvent& event) override;
        int cardAt(UiPoint point) const;

        ChessSelectionScreen& screen_;
        int columns_{1};
        int rowStep_{1};
        UiSize gap_{};
        int cardWidth_{};
    };

    using ControlKey = ChessSelectionControlKey;
    std::string title_;
    std::string headerNote_;
    std::vector<ChessSelectionHeaderTab> headerTabs_;
    std::optional<int> selectedHeaderTab_;
    std::vector<ChessSelectionItem> items_;
    std::vector<int> visible_;
    std::vector<std::string> categories_;
    ChessGlossaryScrollArea* details_;
    CardScrollArea* cards_;
    UiKeyedControls<Control> controls_;
    UiKeyedControls<Control> detailControls_;
    bool detailsUsed_{ };
    std::optional<float> restoredDetailScroll_;
    std::optional<ChessSelectionFocus> restoredFocus_;
    std::function<void(int, UiRect)> detailRenderer_;
    std::string actionLabel_ = "選擇";
    std::string category_;
    int selected_{ };
    int page_{ };
    std::optional<int> revealCard_;
    std::optional<float> restoredCardScroll_;
    float clickScrollOffset_{};
    std::optional<std::pair<int, int>> inspectedRow_;
    std::optional<ChessCharacterPresentation> inspection_;
    int inspectedLineupInstanceId_ = -1;
    std::optional<ChessSelectionLineupPanel> lineup_;
    ChessCharacterInspectorState characterInspector_;
    int dialogPrimary_ = -1;
    int dialogDestructive_ = -1;
    bool browseOnly_{ };
    bool shopMode_{ };
    bool doubleClickConfirms_{ };
    UiClickSequence clicks_;
    ChessSelectionLayout layout_ = ChessSelectionLayout::Catalogue;
    bool exitable_ = true;
    bool expanded_{ };
    bool controlNavigation_{ };
    std::vector<ChessTermTarget> glossaryTargets_;

    int pageSize() const { return chessSelectionPageSize(layout_); }

    int columns() const { return chessSelectionColumns(layout_); }
    bool hasScrollableCards() const { return chessSelectionHasScrollableCards(layout_); }

    void filter();
    void select(int index);
    void changePage(int step);
    bool navigateControls(UiNavigation navigation);
    void expand(bool value);
    UiTask<void> confirmSelection(UiFlow ui);
    UiTask<void> dismissSelection(UiFlow ui);
    UiTask<void> showCombo(UiFlow ui, int index, int comboId);
    ChessSelectionFocus selectionFocus() const;
    void restoreSelectionFocus(const ChessSelectionFocus& focus);
    Control& detailControl(ControlKey key, UiRect frame, UiAction activate);
    Control& itemControl(UiRect frame, int index);
    Control& button(ControlKey key, UiRect frame, const std::string& text, UiAction activate, ChessSelectionButtonOptions options = { });
    void inspector(UiRect frame);
    void addGlossary(std::span<const ChessTermMark> marks, bool inScroll = false);
    void resetDetails();
    void layoutDetails(UiRect viewport, int contentHeight);
    void layoutCards(UiRect viewport, int columns, int rowStep, UiSize gap);
    ChessUiStyle::ControlState cardInteraction(UiRect frame, int index) const;
    void favoriteControl(UiRect frame);
    void closeInspection();
    void characterInspector(const ChessCharacterPresentation& character, UiRect frame,
        std::optional<UiRect> navigationFrame = std::nullopt);
    void drawChoice();
    void drawTalent();
    void drawOverview();
    void drawTabbed();
    void drawOverviewBody(UiRect frame, int fontSize);
    void drawLineupStrip();
    std::string confirmationLabel() const;
};
}    // namespace KysChess

#endif // KYS_SRC_CHESS_SELECTION_SCREEN_H
