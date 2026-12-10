#ifndef KYS_SRC_CHESS_SYSTEM_SETTINGS_MENU_H
#define KYS_SRC_CHESS_SYSTEM_SETTINGS_MENU_H

#include "SystemSettings.h"
#include "UiControls.h"
#include "UiScreen.h"

#include <array>
#include <optional>

namespace KysChess
{

class ChessSystemSettingsMenu final : public UiScreen<std::optional<SystemSettingsData>, UiFocusGroup>
{
public:
    explicit ChessSystemSettingsMenu(SystemSettingsData settings);

private:
    SystemSettingsData settings() const;
    void draw() override;

    struct Toggle
    {
        const char* label;
        bool SystemSettingsData::* field;
        UiToggle* control{ };
    };

    struct Volume
    {
        const char* label;
        int SystemSettingsData::* field;
        UiSlider* control{ };
    };

    SystemSettingsData settings_;
    std::array<Toggle, 5> toggles_{ {
        { "手動鏡頭", &SystemSettingsData::manualCamera },
        { "顯示戰鬥日誌", &SystemSettingsData::showBattleLog },
        { "紙片3D戰場", &SystemSettingsData::paperBattleView },
        { "戰場迷霧與光照", &SystemSettingsData::battleFogOfWar },
        { "戰前點擊空白處繼續", &SystemSettingsData::preBattleTapAnywhere },
    } };
    std::array<Volume, 2> volumes_{ {
        { "音樂", &SystemSettingsData::musicVolume },
        { "音效", &SystemSettingsData::soundVolume },
    } };
    std::array<UiRegion*, 3> speedButtons_{ };
    int speedIndex_{ };
    std::array<UiRegion*, 2> languageButtons_{ };
    int languageIndex_{ };
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
    UiRegion* fullscreen_{ };
#endif
};

}    // namespace KysChess

#endif // KYS_SRC_CHESS_SYSTEM_SETTINGS_MENU_H
