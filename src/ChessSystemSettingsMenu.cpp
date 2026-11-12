#include "ChessSystemSettingsMenu.h"

#include "Audio.h"
#include "BattleScenePauseControl.h"
#include "ChessUiStyle.h"
#include "Engine.h"
#include "Font.h"
#include "GameUtil.h"
#include "UiFlow.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <format>
#include <string>

namespace KysChess
{

namespace
{

constexpr int kFooterBottomPadding = 48;
constexpr int kFooterDividerGap = 24;

std::string boolText(bool value)
{
    return value ? "開" : "關";
}

std::string languageText(bool simplifiedChinese)
{
    return simplifiedChinese ? "簡體" : "繁體";
}

Color textColorForStyle()
{
    return ChessUiStyle::ink;
}

Color mutedTextColorForStyle()
{
    return ChessUiStyle::muted;
}

}    // namespace

ChessSystemSettingsMenu::ChessSystemSettingsMenu(SystemSettingsData settings) : settings_(settings)
{
    rows_ = addChild<UiFocusGroup>(UiFocusDirection::Vertical);
    focusChild(0);
    for (int i = 0; i < rowCount(); ++i)
    {
        const auto row = rowFromIndex(i);
        if (isVolumeRow(row))
        {
            auto slider = rows_->addChild<UiSlider>();
            slider->setValue(volumeForRow(row));
            controls_[i] = std::move(slider);
        }
        else if (isToggleRow(row))
        {
            auto toggle = rows_->addChild<UiToggle>();
            toggle->setValue(toggleValue(settings_, row));
            controls_[i] = std::move(toggle);
        }
        else if (row == Row::BattleSpeed)
        {
            auto choice = rows_->addChild<UiChoice>(3);
            choice->select(2 - settings.battleSpeed);
            controls_[i] = std::move(choice);
        }
        else
        {
            auto button = rows_->addChild<UiRegion>();
            onClick(*button, ui::co_invoke([this, row](UiFlow) -> UiTask<void>
                                 {
                                     co_await activateRow(row);
                                     co_return;
                                 }));
            controls_[i] = std::move(button);
        }
    }
    rows_->focusChild(0);
    onDismiss(ui::co_invoke([this](UiFlow) -> UiTask<void>
        {
            co_await complete(std::nullopt);
            co_return;
        }));
}

SystemSettingsData ChessSystemSettingsMenu::settings() const
{
    auto value = settings_;
    for (int i = 0; i < rowCount(); ++i)
    {
        const auto row = rowFromIndex(i);
        if (isVolumeRow(row))
        {
            auto &volume = row == Row::MusicVolume ? value.musicVolume : value.soundVolume;
            volume = static_cast<UiSlider &>(*controls_[i]).value();
        }
        else if (isToggleRow(row))
            toggleValue(value, row) = static_cast<UiToggle &>(*controls_[i]).value();
        else if (row == Row::BattleSpeed)
            value.battleSpeed = 2 - static_cast<UiChoice &>(*controls_[i]).value();
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
        else if (row == Row::BorderlessFullscreen)
        {
            value.borderlessFullscreen = SystemSettings::getInstance()->data().borderlessFullscreen;
        }
#endif
    }
    return value;
}

bool ChessSystemSettingsMenu::isToggleRow(Row row) const
{
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
    if (row == Row::BorderlessFullscreen)
    {
        return false;
    }
#endif
    return !isVolumeRow(row) && !isActionRow(row) && row != Row::BattleSpeed;
}

bool &ChessSystemSettingsMenu::toggleValue(SystemSettingsData &value, Row row) const
{
    switch (row)
    {
    case Row::ManualCamera:
        return value.manualCamera;
    case Row::ShowBattleLog:
        return value.showBattleLog;
    case Row::PaperBattleView:
        return value.paperBattleView;
    case Row::PreBattleTapAnywhere:
        return value.preBattleTapAnywhere;
    case Row::Language:
        return value.simplifiedChinese;
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
    case Row::BorderlessFullscreen:
        return value.borderlessFullscreen;
#endif
    default:
        std::unreachable();
    }
}

void ChessSystemSettingsMenu::layout()
{
    const auto current = calculateLayout();
    for (int i = 0; i < rowCount(); ++i)
    {
        const auto row = rowFromIndex(i);
        const SDL_Rect frame{isActionRow(row) ? actionX(current, row) : current.rowX, rowTop(current, row),
                             isActionRow(row) ? current.actionButtonW : current.rowW, current.rowH};
        if (isVolumeRow(row))
            static_cast<UiSlider &>(*controls_[i]).layoutTrack(frame, current.sliderX, current.sliderW);
        else
            controls_[i]->setFrame(frame);
    }
}

int ChessSystemSettingsMenu::rowCount() const
{
    return static_cast<int>(Row::Count);
}

int ChessSystemSettingsMenu::rowIndex(Row row) const
{
    return static_cast<int>(row);
}

ChessSystemSettingsMenu::Row ChessSystemSettingsMenu::rowFromIndex(int index) const
{
    assert(index >= 0 && index < rowCount());
    return static_cast<Row>(index);
}

ChessSystemSettingsMenu::Layout ChessSystemSettingsMenu::calculateLayout() const
{
    auto* engine = Engine::getInstance();
    const int uiW = engine->getUIWidth();
    const int uiH = engine->getUIHeight();

    Layout out;
    out.panelW = std::min(760, uiW - 80);
    out.panelH = std::min(660, uiH - 60);
    out.panelX = (uiW - out.panelW) / 2;
    out.panelY = (uiH - out.panelH) / 2;
    out.rowX = out.panelX + 36;
    out.rowY = out.panelY + 82;
    out.rowW = out.panelW - 72;
    out.rowGap = 8;
    out.rowH = settingsRowHeight(out.panelH, rowIndex(Row::Done), out.rowGap, kFooterBottomPadding, kFooterDividerGap);
    out.labelX = out.rowX + 18;
    out.valueX = out.rowX + out.rowW - 150;
    out.sliderX = out.rowX + 270;
    out.sliderW = std::max(180, out.rowW - 430);
    out.actionButtonGap = 24;
    out.actionButtonW = (out.rowW - out.actionButtonGap) / 2;
    const auto footer = ChessUiStyle::actionFooter({out.rowX - 16, out.panelY,
        out.rowW + 32, out.panelH - kFooterBottomPadding + 16}, out.actionButtonW, out.rowH);
    out.actionCancelX = footer.leading.x;
    out.actionDoneX = footer.trailing.x;
    out.actionY = footer.leading.y;
    return out;
}

int ChessSystemSettingsMenu::rowTop(const Layout& layout, Row row) const
{
    if (isActionRow(row))
    {
        return layout.actionY;
    }
    return layout.rowY + rowIndex(row) * (layout.rowH + layout.rowGap);
}

bool ChessSystemSettingsMenu::isVolumeRow(Row row) const
{
    return row == Row::MusicVolume || row == Row::SoundVolume;
}

bool ChessSystemSettingsMenu::isActionRow(Row row) const
{
    return row == Row::Done || row == Row::Cancel;
}

int ChessSystemSettingsMenu::actionX(const Layout& layout, Row row) const
{
    assert(isActionRow(row));
    return row == Row::Done ? layout.actionDoneX : layout.actionCancelX;
}

int& ChessSystemSettingsMenu::volumeForRow(Row row)
{
    assert(isVolumeRow(row));
    return row == Row::MusicVolume ? settings_.musicVolume : settings_.soundVolume;
}

int ChessSystemSettingsMenu::volumeForRow(Row row) const
{
    assert(isVolumeRow(row));
    return row == Row::MusicVolume ? settings_.musicVolume : settings_.soundVolume;
}

UiTask<void> ChessSystemSettingsMenu::activateRow(Row row)
{
    switch (row)
    {
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
    case Row::BorderlessFullscreen:
        SystemSettings::getInstance()->setBorderlessFullscreen(!SystemSettings::getInstance()->data().borderlessFullscreen);
        break;
#endif
    case Row::Done:
        co_await complete(settings());
        break;
    case Row::Cancel:
        co_await complete(std::nullopt);
        break;
    default:
        std::unreachable();
    }
}

void ChessSystemSettingsMenu::onValueChanged()
{
    SystemSettings::getInstance()->update(settings(), false);
}

void ChessSystemSettingsMenu::draw()
{
    const auto currentLayout = calculateLayout();
    const auto currentSettings = settings();
    auto* engine = Engine::getInstance();
    auto* font = Font::getInstance();

    using namespace ChessUiStyle;
    const Color trackBg{59, 54, 45, 230};
    const Color trackFill = gold;
    const Color knobColor = ink;
    const Color textColor = textColorForStyle();
    const Color mutedTextColor = mutedTextColorForStyle();
    const Color dividerColor = line;

    engine->fillColor(canvasScrim, 0, 0, engine->getUIWidth(), engine->getUIHeight());
    modalShell({currentLayout.panelX, currentLayout.panelY, currentLayout.panelW, currentLayout.panelH}, "系統設定");
    engine->fillRoundedRect(dividerColor, currentLayout.rowX, currentLayout.actionY - kFooterDividerGap, currentLayout.rowW, 2, 1);

    const std::array<std::string, static_cast<int>(Row::Count)> labels = {
        "手動鏡頭",
        "顯示戰鬥日誌",
        "紙片3D戰場",
        "戰前點擊空白處繼續",
        "音樂",
        "音效",
        "戰鬥速度",
        "文字",
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
        "無邊框全螢幕 (F10)",
#endif
        "完成",
        "取消"
    };

    for (int i = 0; i < rowCount(); ++i)
    {
        const Row row = rowFromIndex(i);
        const int top = rowTop(currentLayout, row);
        const bool actionRow = isActionRow(row);
        const int itemX = actionRow ? actionX(currentLayout, row) : currentLayout.rowX;
        const int itemW = actionRow ? currentLayout.actionButtonW : currentLayout.rowW;
        auto state = controls_[i]->interaction();
        state.primary = row == Row::Done;
        controlSurface({itemX, top, itemW, currentLayout.rowH}, state);

        if (actionRow)
        {
            const int fontSize = Type::sectionTitle;
            const int textW = fontSize * Font::getTextDrawSize(labels[i]) / 2;
            font->draw(labels[i], fontSize, itemX + (itemW - textW) / 2,
                top + (currentLayout.rowH - fontSize) / 2, row == Row::Done ? darkLabel : textColor);
            continue;
        }

        const int fontSize = Type::sectionTitle;
        const int textY = top + (currentLayout.rowH - fontSize) / 2;
        font->draw(labels[i], fontSize,
            currentLayout.labelX, textY, textColor);

        if (isVolumeRow(row))
        {
            const int value = row == Row::MusicVolume ? currentSettings.musicVolume : currentSettings.soundVolume;
            const int trackY = top + currentLayout.rowH / 2 - 4;
            const int fillW = currentLayout.sliderW * value / 100;
            const int knobRadius = 11;
            const int trackX = currentLayout.sliderX;
            const int knobCenterX = trackX + fillW;
            engine->fillRoundedRect(trackBg, trackX, trackY, currentLayout.sliderW, 8, 4);
            engine->fillRoundedRect(trackFill, trackX, trackY, fillW, 8, 4);
            engine->fillRoundedRect(knobColor, knobCenterX - knobRadius, trackY - 7, knobRadius * 2, knobRadius * 2, knobRadius);
            font->draw(std::format("{}%", value), fontSize,
                currentLayout.valueX, textY, mutedTextColor);
            continue;
        }

        std::string value;
        Color valueColor = mutedTextColor;
        switch (row)
        {
        case Row::ManualCamera:
            value = boolText(currentSettings.manualCamera);
            valueColor = settingsToggleValueColor(currentSettings.manualCamera);
            break;
        case Row::ShowBattleLog:
            value = boolText(currentSettings.showBattleLog);
            valueColor = settingsToggleValueColor(currentSettings.showBattleLog);
            break;
        case Row::PaperBattleView:
            value = boolText(currentSettings.paperBattleView);
            valueColor = settingsToggleValueColor(currentSettings.paperBattleView);
            break;
        case Row::PreBattleTapAnywhere:
            value = boolText(currentSettings.preBattleTapAnywhere);
            valueColor = settingsToggleValueColor(currentSettings.preBattleTapAnywhere);
            break;
        case Row::BattleSpeed:
            value = std::string(battleSpeedDisplayText(currentSettings.battleSpeed));
            break;
        case Row::Language:
            value = languageText(currentSettings.simplifiedChinese);
            break;
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
        case Row::BorderlessFullscreen:
            value = boolText(currentSettings.borderlessFullscreen);
            valueColor = settingsToggleValueColor(currentSettings.borderlessFullscreen);
            break;
#endif
        case Row::Done:
        case Row::Cancel:
            value = "";
            break;
        case Row::MusicVolume:
        case Row::SoundVolume:
        case Row::Count:
            assert(false);
            break;
        }
        if (!value.empty())
        {
            const int controlW = 136;
            const int controlX = itemX + itemW - controlW - 12;
            if (row == Row::BattleSpeed || row == Row::Language)
            {
                const int iconSize = 20;
                controlSurface({controlX, top + 4, controlW, currentLayout.rowH - 8}, {});
                asset("chess-preparation", iconId(Icon::Refresh), {controlX + controlW - iconSize - 8, top + (currentLayout.rowH - iconSize) / 2, iconSize, iconSize});
                font->draw(value, fontSize, controlX + 10, textY, textColor);
            }
            else
            {
                const bool enabled = value == "開";
                const int h = 28;
                const int w = 56;
                const int switchX = controlX + controlW - w;
                const int switchY = top + (currentLayout.rowH - h) / 2;
                engine->fillRoundedRect(enabled ? actionHoverFill : trackBg, switchX, switchY, w, h, h / 2);
                engine->fillRoundedRect(enabled ? gold : muted, switchX + (enabled ? w - h + 3 : 3), switchY + 3, h - 6, h - 6, (h - 6) / 2);
                font->draw(value, fontSize, controlX + 4, textY, valueColor);
            }
        }
    }
}

}    // namespace KysChess
