#include "GameUtil.h"
#include "WebStorage.h"
#include "strfunc.h"
#include <cstdlib>

#ifdef __EMSCRIPTEN__
namespace
{
constexpr char browserConfigPath[] = "/persist/kysmod.ini";

INIReaderNormal& browserPreferences()
{
    static INIReaderNormal preferences;
    return preferences;
}

// Read older browser snapshots using only the keys exposed in UIConfig and UIKeyConfig.
constexpr struct
{
    const char* section;
    const char* key;
} playerPreferenceKeys[] = {
    { "music", "volume" },
    { "music", "volumewav" },
    { "game", "smooth_walking" },
    { "game", "battle_mode" },
    { "game", "expedition33" },
    { "game", "battle_presentation" },
    { "game", "easy_block" },
    { "game", "battle_debug_win" },
    { "game", "simplified_chinese" },
    { "game", "controller_rumble" },
    { "game", "use_virtual_stick" },
    { "game", "time_mode" },
    { "game", "dragon_environment" },
    { "game", "dragon_weather" },
    { "game", "dragon_reflections" },
    { "game", "dragon_details" },
    { "game", "texture_top_left_highlight" },
    { "game", "fullscreen" },
    { "game", "key" },
};
}
#endif

GameUtil::GameUtil()
{
    loadFile(GameUtil::PATH() + "config/kysmod.ini");
#ifdef __EMSCRIPTEN__
    INIReaderNormal saved;
    if (saved.loadFile(browserConfigPath) == 0)
    {
        for (const auto& [section, key] : playerPreferenceKeys)
        {
            if (saved.hasKey(section, key))
            {
                setPlayerPreference(section, key, saved.getString(section, key), true);
            }
        }
    }
#endif
}

GameUtil::~GameUtil()
{
}

bool GameUtil::setPlayerPreference(const std::string& section, const std::string& key,
    const std::string& value, [[maybe_unused]] bool changed)
{
#ifdef __EMSCRIPTEN__
    if (!changed) { return false; }
    browserPreferences().setKey(section, key, value);
#endif
    setKey(section, key, value);
    return true;
}

void GameUtil::saveConfig()
{
#ifdef __EMSCRIPTEN__
    if (browserPreferences().saveFile(browserConfigPath) == 0)
    {
        WebStorageWrite flush;
        flush.track(browserConfigPath);
    }
#else
    saveFile(GameUtil::PATH() + "config/kysmod.ini");
#endif
}

void GameUtil::quit()
{
#ifdef __EMSCRIPTEN__
    while (webStoragePending()) emscripten_sleep(16);
#endif
    std::exit(0);
}

void GameUtil::selectAndroidGamePath()
{
    const std::string root = "/sdcard/kys-cpp/";
    const std::string default_path = root + "game/";
    const std::string games_ini = root + "games.ini";
    if (!filefunc::fileExist(games_ini))
    {
        PATH() = default_path;
        return;
    }

    INIReaderNormal ini;
    if (ini.loadFile(games_ini) != 0)
    {
        PATH() = default_path;
        return;
    }
    int index = ini.getInt("games", "current", 0);
    std::string entry = ini.getString("games", std::to_string(index), "");
    size_t separator = entry.find_last_of(':');
    if (separator == std::string::npos)
    {
        PATH() = default_path;
        return;
    }

    std::string directory = strfunc::trim(entry.substr(separator + 1));
    if (directory.empty() || directory == "." || directory == ".."
        || directory.find_first_of("/\\") != std::string::npos)
    {
        PATH() = default_path;
        return;
    }

    std::string path = root + directory + "/";
    PATH() = filefunc::fileExist(path + "config/kysmod.ini") ? path : default_path;
}
