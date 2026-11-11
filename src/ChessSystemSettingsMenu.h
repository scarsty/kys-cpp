#pragma once
#include "UiOutput.h"

#include "ChessUiStyle.h"
#include "SystemSettings.h"
#include "UiControls.h"
#include "UiScreen.h"
#include <array>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <optional>

namespace KysChess
{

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

class ChessSystemSettingsMenu final : public UiScreen<std::optional<SystemSettingsData>>
{
public:
  explicit ChessSystemSettingsMenu(SystemSettingsData settings);
  SystemSettingsData settings() const;
  void draw() override;
  void layout() override;

private:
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

    Layout calculateLayout() const;
    int rowCount() const;
    int rowIndex(Row row) const;
    Row rowFromIndex(int index) const;
    int rowTop(const Layout& layout, Row row) const;
    bool isActionRow(Row row) const;
    int actionX(const Layout& layout, Row row) const;
    bool isVolumeRow(Row row) const;
    int& volumeForRow(Row row);
    int volumeForRow(Row row) const;
    bool isToggleRow(Row row) const;
    bool &toggleValue(SystemSettingsData &settings, Row row) const;
    void activateRow(Row row);

    SystemSettingsData settings_;
    std::shared_ptr<UiFocusGroup> rows_;
    std::array<std::shared_ptr<UiRegion>, static_cast<int>(Row::Count)> controls_;
};

}    // namespace KysChess
