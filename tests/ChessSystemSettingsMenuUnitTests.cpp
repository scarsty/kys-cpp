#include "Engine.h"
#include "SystemSettings.h"

#include <catch2/catch_test_macros.hpp>
#include <glaze/json.hpp>

TEST_CASE("Battle fog defaults on and persists", "[chess][settings]")
{
    SystemSettingsData settings;
    CHECK(settings.battleFogOfWar);
    for (const bool enabled : {false, true})
    {
        settings.battleFogOfWar = enabled;
        std::string payload;
        REQUIRE_FALSE(glz::write_json(settings, payload));
        SystemSettingsData restored;
        REQUIRE_FALSE(glz::read_json(restored, payload));
        CHECK(restored.battleFogOfWar == enabled);
    }
}

TEST_CASE("prebattle tap anywhere is opt in and persists", "[chess][settings]")
{
    SystemSettingsData settings;
    CHECK_FALSE(settings.preBattleTapAnywhere);
    REQUIRE_FALSE(glz::read_json(settings, R"({"musicVolume":37})"));
    CHECK_FALSE(settings.preBattleTapAnywhere);
    for (const bool enabled : {true, false})
    {
        settings.preBattleTapAnywhere = enabled;
        std::string payload;
        REQUIRE_FALSE(glz::write_json(settings, payload));
        SystemSettingsData restored;
        REQUIRE_FALSE(glz::read_json(restored, payload));
        CHECK(restored.preBattleTapAnywhere == enabled);
        CHECK(restored.musicVolume == 37);
    }
}

TEST_CASE("SystemSettings_FullscreenPreferenceDefaultsOffAndRoundTrips", "[chess][settings]")
{
    SystemSettingsData settings;
    CHECK_FALSE(settings.borderlessFullscreen);

    for (const bool fullscreen : {true, false})
    {
        settings.borderlessFullscreen = fullscreen;
        settings.musicVolume = 37;
        std::string payload;
        REQUIRE_FALSE(glz::write_json(settings, payload));

        SystemSettingsData restored;
        REQUIRE_FALSE(glz::read_json(restored, payload));
        CHECK(restored.borderlessFullscreen == fullscreen);
        CHECK(restored.musicVolume == 37);
    }
}

TEST_CASE("preparation guide and movement preferences persist without changing other settings", "[chess][settings]")
{
    SystemSettingsData settings;
    CHECK_FALSE(settings.preparationGuideSeen);
    CHECK_FALSE(settings.preparationSingleClick);
    settings.preparationGuideSeen = true;
    settings.preparationSingleClick = true;
    settings.musicVolume = 37;
    std::string payload;
    REQUIRE_FALSE(glz::write_json(settings, payload));
    SystemSettingsData restored;
    REQUIRE_FALSE(glz::read_json(restored, payload));
    CHECK(restored.preparationGuideSeen);
    CHECK(restored.preparationSingleClick);
    CHECK(restored.musicVolume == 37);
}

TEST_CASE("FullscreenHotkey_ConsumesBothEdgesAndIgnoresModifiedKeys", "[ui][fullscreen]")
{
    EngineEvent event{};
    event.type = EVENT_KEY_DOWN;
    event.key.key = SDLK_F10;
    CHECK(Engine::isFullscreenHotkey(event) == Engine::supportsDesktopFullscreen());

    event.key.repeat = true;
    CHECK(Engine::isFullscreenHotkey(event) == Engine::supportsDesktopFullscreen());
    event.type = EVENT_KEY_UP;
    CHECK(Engine::isFullscreenHotkey(event) == Engine::supportsDesktopFullscreen());

    for (const auto mod : {SDL_KMOD_SHIFT, SDL_KMOD_CTRL, SDL_KMOD_ALT, SDL_KMOD_GUI})
    {
        event.key.mod = mod;
        CHECK_FALSE(Engine::isFullscreenHotkey(event));
    }
    event.key.mod = SDL_KMOD_CAPS | SDL_KMOD_NUM;
    CHECK(Engine::isFullscreenHotkey(event) == Engine::supportsDesktopFullscreen());
    event.key.mod = 0;
    event.key.key = SDLK_F1;
    CHECK_FALSE(Engine::isFullscreenHotkey(event));
    event.key.key = SDLK_F10;
    event.type = EVENT_FIRST;
    CHECK_FALSE(Engine::isFullscreenHotkey(event));
}

TEST_CASE("Formation defaults on and an explicit saved preference is retained", "[chess][settings]")
{
    SystemSettingsData settings;
    CHECK(settings.positionSwapEnabled);
    CHECK_FALSE(glz::read_json(settings, R"({"positionSwapEnabled":false})"));
    CHECK_FALSE(settings.positionSwapEnabled);
}
