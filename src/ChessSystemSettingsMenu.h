#pragma once
#include "UiOutput.h"

#include "ChessUiStyle.h"
#include "SystemSettings.h"
#include "Widget.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <optional>

namespace KysChess
{

inline int settingsSliderValueFromPointer(int pointerX, int trackX, int trackWidth)
{
    assert(trackWidth > 0);
    const int relative = std::clamp(pointerX - trackX, 0, trackWidth);
    return static_cast<int>(std::lround(relative * 100.0 / trackWidth));
}

inline int adjustSettingsSliderValue(int value, int delta)
{
    return std::clamp(value + delta, 0, 100);
}

inline Color settingsToggleValueColor(bool enabled)
{
    return enabled ? ChessUiStyle::positive : ChessUiStyle::negative;
}

inline int settingsFooterActionY(int panelY, int panelH, int rowH, int bottomPadding)
{
    return panelY + panelH - bottomPadding - rowH;
}

inline int settingsRowHeight(int panelH, int settingRows, int rowGap, int bottomPadding, int dividerGap)
{
    constexpr int firstRowY = 82;
    return std::min(44, (panelH - firstRowY - bottomPadding - dividerGap - (settingRows - 1) * rowGap) / (settingRows + 1));
}

class ChessSystemSettingsMenu : public Widget
{
public:
    using Decision = int;

    UiOutput<Decision>& decisions()
    {
        return decisions_;
    }

    void completeWithResult(int value)
    {
        decisions_.publish(value);
    }

    void setComplete(bool complete)
    {
        if (complete)
        {
            decisions_.publish(0);
        }
    }

    explicit ChessSystemSettingsMenu(SystemSettingsData settings);

    const SystemSettingsData& settings() const { return settings_; }

    void draw() override;
    bool onNavigate(UiNavigation navigation) override;
    UiNavigationKeys navigationKeys() const override
    {
        return UiNavigationKeys::ArrowsAndWasd;
    }
    PointerResult onPointerEvent(const PointerEvent& event) override;
    bool onConfirm() override;
    bool onCancel() override;

private:
    UiOutput<Decision> decisions_;

    void onToggleFullscreen() override;

    enum class Row
    {
        ManualCamera,
        ShowBattleLog,
        PaperBattleView,
        PreBattleTapAnywhere,
        MusicVolume,
        SoundVolume,
        BattleSpeed,
        Language,
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
        BorderlessFullscreen,
#endif
        Done,
        Cancel,
        Count
    };

    struct PointerPosition
    {
        int x{ };
        int y{ };
    };

    struct Layout
    {
        int panelX{ };
        int panelY{ };
        int panelW{ };
        int panelH{ };
        int rowX{ };
        int rowY{ };
        int rowW{ };
        int rowH{ };
        int rowGap{ };
        int labelX{ };
        int valueX{ };
        int sliderX{ };
        int sliderW{ };
        int actionY{ };
        int actionButtonW{ };
        int actionButtonGap{ };
        int actionDoneX{ };
        int actionCancelX{ };
    };

    Layout layout() const;
    int rowCount() const;
    int rowIndex(Row row) const;
    Row rowFromIndex(int index) const;
    int rowTop(const Layout& layout, Row row) const;
    std::optional<Row> rowAt(const Layout& layout, int x, int y) const;
    bool isActionRow(Row row) const;
    int actionX(const Layout& layout, Row row) const;
    bool isVolumeRow(Row row) const;
    int& volumeForRow(Row row);
    int volumeForRow(Row row) const;
    void moveSelection(int delta);
    void adjustSelectedRow(int delta);
    void activateSelectedRow();
    void startSliderDrag(Row row, int pointerX);
    void updateSliderDrag(int pointerX);
    void stopSliderDrag();
    void applyPreview();
    void restorePreview();

    SystemSettingsData original_;
    SystemSettingsData settings_;
    Row selectedRow_ = Row::ManualCamera;
    std::optional<Row> draggingSlider_;
    bool keyboardFocus_{ };
    std::optional<Row> pointerDownRow_;
};

}    // namespace KysChess
