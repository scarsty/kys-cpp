#include "ChessSystemSettingsMenu.h"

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

constexpr SDL_Rect panelFrame{ 260, 30, 760, 660 };
constexpr int rowX = panelFrame.x + 36;
constexpr int rowWidth = panelFrame.w - 72;
constexpr int rowHeight = 44;
constexpr int rowGap = 8;
constexpr int trackInset = 270;
constexpr int trackWidth = rowWidth - 430;
constexpr Color trackBackground{ 59, 54, 45, 230 };

SDL_Rect rowFrame(int index)
{
    return { rowX, panelFrame.y + 82 + index * (rowHeight + rowGap), rowWidth, rowHeight };
}

ActionFooter footer()
{
    return actionFooter({ rowX - 16, panelFrame.y, rowWidth + 32, panelFrame.h - 32 }, (rowWidth - 24) / 2, rowHeight);
}

int textY(SDL_Rect frame)
{
    return frame.y + (frame.h - Type::sectionTitle) / 2;
}

void drawRow(const UiRegion& control, const std::string& title)
{
    const auto frame = control.bounds();
    controlSurface(frame, control.interaction());
    Font::getInstance()->draw(title, Type::sectionTitle, frame.x + 18, textY(frame), ink);
}

void drawToggle(const UiRegion& control, const std::string& title, bool enabled)
{
    drawRow(control, title);
    const auto frame = control.bounds();
    const int valueX = frame.x + frame.w - 148;
    const int switchX = frame.x + frame.w - 68;
    const int switchY = frame.y + (frame.h - 28) / 2;
    auto* engine = Engine::getInstance();
    engine->fillRoundedRect(enabled ? actionHoverFill : trackBackground, switchX, switchY, 56, 28, 14);
    engine->fillRoundedRect(enabled ? gold : muted, switchX + (enabled ? 31 : 3), switchY + 3, 22, 22, 11);
    Font::getInstance()->draw(enabled ? "開" : "關", Type::sectionTitle, valueX + 4, textY(frame), enabled ? positive : negative);
}

void drawVolume(const UiSlider& control, const std::string& title)
{
    drawRow(control, title);
    const auto frame = control.bounds();
    const int trackX = frame.x + trackInset;
    const int trackY = frame.y + frame.h / 2 - 4;
    const int fillWidth = trackWidth * control.value() / 100;
    auto* engine = Engine::getInstance();
    engine->fillRoundedRect(trackBackground, trackX, trackY, trackWidth, 8, 4);
    engine->fillRoundedRect(gold, trackX, trackY, fillWidth, 8, 4);
    engine->fillRoundedRect(ink, trackX + fillWidth - 11, trackY - 7, 22, 22, 11);
    Font::getInstance()->draw(std::format("{}%", control.value()), Type::sectionTitle, frame.x + frame.w - 150, textY(frame), muted);
}

void drawChoice(const UiChoice& control, const std::string& title, const std::string& value)
{
    drawRow(control, title);
    const auto frame = control.bounds();
    const int valueX = frame.x + frame.w - 148;
    controlSurface({ valueX, frame.y + 4, 136, frame.h - 8 }, { });
    asset("chess-preparation", iconId(Icon::Refresh), { valueX + 108, frame.y + (frame.h - 20) / 2, 20, 20 });
    Font::getInstance()->draw(value, Type::sectionTitle, valueX + 10, textY(frame), ink);
}
}    // namespace

ChessSystemSettingsMenu::ChessSystemSettingsMenu(SystemSettingsData settings) :
    UiScreen(UiFocusDirection::Vertical), settings_(settings)
{
    int row{ };
    for (auto& toggle : toggles_)
    {
        toggle.control = addChild<UiToggle>(settings.*toggle.field);
        toggle.control->setFrame(rowFrame(row++));
    }
    for (auto& volume : volumes_)
    {
        volume.control = addChild<UiSlider>(settings.*volume.field);
        volume.control->layoutTrack(rowFrame(row++), rowX + trackInset, trackWidth);
    }
    speed_ = addChild<UiChoice>(3, 2 - settings.battleSpeed);
    speed_->setFrame(rowFrame(row++));
    language_ = addChild<UiChoice>(2, settings.simplifiedChinese ? 1 : 0);
    language_->setFrame(rowFrame(row++));
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
    fullscreen_ = addChild<UiRegion>(rowFrame(row++));
    onClick(*fullscreen_, [](const UiFlow&) -> UiTask<void>
        {
            auto* settings = SystemSettings::getInstance();
            settings->setBorderlessFullscreen(!settings->data().borderlessFullscreen);
            return boost::cobalt::noop{ };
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
            .setTextPosition((frame.w - Font::getTextDrawSize(label) * ChessUiStyle::Type::sectionTitle / 2) / 2, 0)
            .setPosition(frame.x, frame.y)
            .setFlatPrimary(done);
        onClick(*button, [this, done](const UiFlow&)
            {
                return complete(done ? std::optional(this->settings()) : std::nullopt);
            });
    }
    auto dismiss = [this](const UiFlow&)
    {
        return complete(std::nullopt);
    };
    onDismiss(dismiss);
    onContextMenu(std::move(dismiss));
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
    value.battleSpeed = 2 - speed_->value();
    value.simplifiedChinese = language_->value() == 1;
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
    value.borderlessFullscreen = SystemSettings::getInstance()->data().borderlessFullscreen;
#endif
    return value;
}

void ChessSystemSettingsMenu::onValueChanged()
{
    SystemSettings::getInstance()->update(settings(), false);
}

void ChessSystemSettingsMenu::draw()
{
    using namespace ChessUiStyle;
    Engine::getInstance()->fillColor(canvasScrim, 0, 0, 1280, 720);
    modalShell(panelFrame, "系統設定");
    Engine::getInstance()->fillRoundedRect(line, rowX, footer().leading.y - 24, rowWidth, 2, 1);
    for (const auto& toggle : toggles_)
    {
        drawToggle(*toggle.control, toggle.label, toggle.control->value());
    }
    for (const auto& volume : volumes_)
    {
        drawVolume(*volume.control, volume.label);
    }
    drawChoice(*speed_, "戰鬥速度", std::string(battleSpeedDisplayText(2 - speed_->value())));
    drawChoice(*language_, "文字", language_->value() ? "簡體" : "繁體");
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
    drawToggle(*fullscreen_, "無邊框全螢幕 (F10)", SystemSettings::getInstance()->data().borderlessFullscreen);
#endif
}
}    // namespace KysChess
