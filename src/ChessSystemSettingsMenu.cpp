#include "ChessSystemSettingsMenu.h"
#include "UIRenderer.h"

#include "BattleScenePauseControl.h"
#include "Button.h"
#include "ChessUiStyle.h"
#include "UiFlow.h"
#include <format>

namespace KysChess
{
namespace
{
using namespace ChessUiStyle;

constexpr UiRect panelFrame{ 260, 24, 760, 672 };
constexpr int rowX = panelFrame.x + 36;
constexpr int rowWidth = panelFrame.w - 72;
constexpr int rowHeight = 36;
constexpr int rowGap = 4;
constexpr int trackInset = 250;
constexpr int trackWidth = rowWidth - 340;
constexpr Color trackBackground{ 59, 54, 45, 230 };

constexpr int displayHeaderY = panelFrame.y + 62;
constexpr int displayRowsY = displayHeaderY + 24;
constexpr int audioHeaderY = displayRowsY + 5 * (rowHeight + rowGap) + 12;
constexpr int audioRowsY = audioHeaderY + 24;
constexpr int systemHeaderY = audioRowsY + 2 * (rowHeight + rowGap) + 12;
constexpr int systemRowsY = systemHeaderY + 24;

UiRect sectionRowFrame(int baseY, int index)
{
    return { rowX, baseY + index * (rowHeight + rowGap), rowWidth, rowHeight };
}

ActionFooter footer()
{
    return actionFooter({ rowX - 16, panelFrame.y, rowWidth + 32, panelFrame.h - 20 }, (rowWidth - 24) / 2, 40);
}

int textY(UiRect frame)
{
    return frame.y + (frame.h - Type::body) / 2;
}

void drawRow(const UiRegion& control, const std::string& title)
{
    const auto frame = control.bounds();
    auto state = control.interaction();
    state.quiet = true;
    if (state.hovered || state.focused)
    {
        controlSurface(frame, state);
    }
    Font::getInstance()->draw(title, Type::body, frame.x + 14, textY(frame), ink);
}

void drawToggle(const UiRegion& control, const std::string& title, bool enabled)
{
    drawRow(control, title);
    const auto frame = control.bounds();
    const int switchX = frame.x + frame.w - 68;
    const int switchY = frame.y + (frame.h - 26) / 2;
    UIRenderer::getInstance()->fillRoundedRect(enabled ? actionHoverFill : trackBackground, switchX, switchY, 56, 26, 13);
    UIRenderer::getInstance()->fillRoundedRect(enabled ? gold : muted, switchX + (enabled ? 32 : 3), switchY + 3, 20, 20, 10);
}

void drawVolume(const UiSlider& control, const std::string& title)
{
    drawRow(control, title);
    const auto frame = control.bounds();
    const int trackX = frame.x + trackInset;
    const int trackY = frame.y + frame.h / 2 - 4;
    const int fillWidth = trackWidth * control.value() / 100;
    UIRenderer::getInstance()->fillRoundedRect(trackBackground, trackX, trackY, trackWidth, 8, 4);
    UIRenderer::getInstance()->fillRoundedRect(gold, trackX, trackY, fillWidth, 8, 4);
    UIRenderer::getInstance()->fillRoundedRect(ink, trackX + fillWidth - 10, trackY - 6, 20, 20, 10);
    Font::getInstance()->draw(std::format("{}%", control.value()), Type::body, frame.x + frame.w - 64, textY(frame), muted);
}

template <std::size_t N>
void drawSegmented(UiRect row, const std::string& title, const std::array<UiRegion*, N>& buttons,
    const std::array<std::string, N>& labels, int selected)
{
    Font::getInstance()->draw(title, Type::body, row.x + 14, textY(row), ink);
    for (std::size_t i = 0; i < N; ++i)
    {
        auto state = buttons[i]->interaction();
        state.selected = static_cast<int>(i) == selected;
        controlButton(buttons[i]->bounds(), labels[i], Type::metadata, state);
    }
}
class SegmentedChoiceGroup final : public UiFocusGroup
{
public:
    SegmentedChoiceGroup(int count, int initial, std::function<void(int)> onSelect)
        : UiFocusGroup(UiFocusDirection::Horizontal), count_(count), index_(initial), onSelect_(std::move(onSelect))
    {
    }

    void selectIndex(int index)
    {
        index_ = index;
        if (index_ >= 0 && index_ < getChildCount())
        {
            getChild(index_)->focus();
        }
        onSelect_(index_);
    }

private:
    bool onNavigate(UiNavigation navigation) override
    {
        if (navigation.dx())
        {
            selectIndex((index_ + count_ + navigation.step()) % count_);
            return true;
        }
        return false;
    }

    int count_{};
    int index_{};
    std::function<void(int)> onSelect_;
};
}    // namespace

ChessSystemSettingsMenu::ChessSystemSettingsMenu(SystemSettingsData settings) :
    UiScreen(UiFocusDirection::Vertical), settings_(settings)
{
    const auto preview = [this]
    {
        SystemSettings::getInstance()->update(this->settings(), false);
    };
    for (int i = 0; i < static_cast<int>(toggles_.size()); ++i)
    {
        auto& toggle = toggles_[i];
        toggle.control = addChild<UiToggle>(settings.*toggle.field);
        toggle.control->onChange([preview](bool) { preview(); });
        toggle.control->setFrame(sectionRowFrame(displayRowsY, i));
    }
    for (int i = 0; i < static_cast<int>(volumes_.size()); ++i)
    {
        auto& volume = volumes_[i];
        volume.control = addChild<UiSlider>(settings.*volume.field);
        volume.control->onChange([preview](int) { preview(); });
        volume.control->layoutTrack(sectionRowFrame(audioRowsY, i), rowX + trackInset, trackWidth);
    }
    speedIndex_ = 2 - settings.battleSpeed;
    const auto speedRow = sectionRowFrame(systemRowsY, 0);
    constexpr int segmentWidth = 84;
    constexpr int segmentGap = 6;
    auto* speedGroup = addChild<SegmentedChoiceGroup>(3, speedIndex_, [this, preview](int i)
        {
            speedIndex_ = i;
            preview();
        });
    for (int i = 0; i < 3; ++i)
    {
        const int sx = speedRow.x + speedRow.w - 12 - (3 - i) * segmentWidth - (2 - i) * segmentGap;
        speedButtons_[i] = speedGroup->addChild<UiRegion>(UiRect{ sx, speedRow.y + 3, segmentWidth, speedRow.h - 6 });
        speedButtons_[i]->onClick([speedGroup, i]
            {
                speedGroup->selectIndex(i);
            });
    }
    speedGroup->focusChild(speedIndex_);

    languageIndex_ = settings.simplifiedChinese ? 1 : 0;
    const auto languageRow = sectionRowFrame(systemRowsY, 1);
    auto* languageGroup = addChild<SegmentedChoiceGroup>(2, languageIndex_, [this, preview](int i)
        {
            languageIndex_ = i;
            preview();
        });
    for (int i = 0; i < 2; ++i)
    {
        const int sx = languageRow.x + languageRow.w - 12 - (2 - i) * segmentWidth - (1 - i) * segmentGap;
        languageButtons_[i] = languageGroup->addChild<UiRegion>(UiRect{ sx, languageRow.y + 3, segmentWidth, languageRow.h - 6 });
        languageButtons_[i]->onClick([languageGroup, i]
            {
                languageGroup->selectIndex(i);
            });
    }
    languageGroup->focusChild(languageIndex_);
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
    fullscreen_ = addChild<UiRegion>(sectionRowFrame(systemRowsY, 2));
    fullscreen_->onClick([]
        {
            auto* settings = SystemSettings::getInstance();
            settings->setBorderlessFullscreen(!settings->data().borderlessFullscreen);
        });
#endif
    const auto actions = footer();
    for (const bool done : { true, false })
    {
        const auto frame = done ? actions.trailing : actions.leading;
        const std::string label = done ? "完成" : "取消";
        auto* button = addChild<Button>();
        button->setText(label)
            .setFontSize(ChessUiStyle::Type::sectionTitle)
            .setFlatStyle(frame.w, frame.h)
            .setPosition(frame.x, frame.y)
            .setFlatPrimary(done);
        button->onClick([this, done]
            {
                return complete(done ? std::optional(this->settings()) : std::nullopt);
            });
    }
    onBack(resultAction(std::nullopt));
}

SystemSettingsData ChessSystemSettingsMenu::settings() const
{
    auto value = settings_;
    for (const auto& toggle : toggles_)
    {
        value.*toggle.field = toggle.control->value();
    }
    for (const auto& volume : volumes_)
    {
        value.*volume.field = volume.control->value();
    }
    value.battleSpeed = 2 - speedIndex_;
    value.simplifiedChinese = languageIndex_ == 1;
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
    value.borderlessFullscreen = SystemSettings::getInstance()->data().borderlessFullscreen;
#endif
    return value;
}

void ChessSystemSettingsMenu::draw()
{
    using namespace ChessUiStyle;
    UIRenderer::getInstance()->fillColor(canvasScrim, 0, 0, 1280, 720);
    modalShell(panelFrame, "系統設定");
    UIRenderer::getInstance()->fillRoundedRect(line, rowX, footer().leading.y - 16, rowWidth, 1, 0);
    Font::getInstance()->draw("戰場顯示", Type::metadata, rowX + 14, displayHeaderY, muted);
    for (const auto& toggle : toggles_)
    {
        drawToggle(*toggle.control, toggle.label, toggle.control->value());
    }
    Font::getInstance()->draw("音訊", Type::metadata, rowX + 14, audioHeaderY, muted);
    for (const auto& volume : volumes_)
    {
        drawVolume(*volume.control, volume.label);
    }
    Font::getInstance()->draw("系統", Type::metadata, rowX + 14, systemHeaderY, muted);
    drawSegmented(sectionRowFrame(systemRowsY, 0), "戰鬥速度", speedButtons_,
        std::array<std::string, 3>{ std::string(battleSpeedDisplayText(2)), std::string(battleSpeedDisplayText(1)), std::string(battleSpeedDisplayText(0)) },
        speedIndex_);
    drawSegmented(sectionRowFrame(systemRowsY, 1), "文字", languageButtons_,
        std::array<std::string, 2>{ "繁體", "簡體" }, languageIndex_);
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
    drawToggle(*fullscreen_, "無邊框全螢幕 (F10)", SystemSettings::getInstance()->data().borderlessFullscreen);
#endif
}
class SegmentedChoiceGroup final : public UiFocusGroup
{
public:
    SegmentedChoiceGroup(int count, int initial, std::function<void(int)> onSelect)
        : UiFocusGroup(UiFocusDirection::Horizontal), count_(count), index_(initial), onSelect_(std::move(onSelect))
    {
    }

    void selectIndex(int index)
    {
        index_ = index;
        if (index_ >= 0 && index_ < getChildCount())
        {
            getChild(index_)->focus();
        }
        onSelect_(index_);
    }

private:
    bool onNavigate(UiNavigation navigation) override
    {
        if (navigation.dx())
        {
            selectIndex((index_ + count_ + navigation.step()) % count_);
            return true;
        }
        return false;
    }

    int count_{};
    int index_{};
    std::function<void(int)> onSelect_;
};
}    // namespace KysChess
