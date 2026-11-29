#include "Application.h"
#include "UiSession.h"
#include "Audio.h"
#include "DayNightSystem.h"
#include "Engine.h"
#include "Event.h"
#include "Font.h"
#include "GameUtil.h"
#include "TextureManager.h"
#include "TitleScene.h"
#include "Types.h"
#include "UIKeyConfig.h"
#include <algorithm>

static UiTask<void> play(UiSession& session)
{
    auto eventUi = Event::getInstance()->useUi(session.content);
    auto daylight = DayNightSystem::getInstance();
    auto background = session.content.show(daylight);
    auto title = std::make_shared<TitleScene>();
    co_await title->play(session);
}

bool Application::start()
{
#ifdef __ANDROID__
    // 首次运行时将 assets/game.zip 解压到默认游戏目录，引擎初始化前完成。
    Engine::extractAssetsIfNeeded();
    GameUtil::selectAndroidGamePath();
#endif
    static constexpr int UI_WIDTH = 1280;
    static constexpr int UI_HEIGHT = 720;

    auto game = GameUtil::getInstance();
    const auto renderer = game->getString("game", "renderer", "");
    int fullscreen = game->getInt("game", "fullscreen", 0);

    auto engine = Engine::getInstance();
    engine->setUISize(UI_WIDTH, UI_HEIGHT);
    if (engine->init(nullptr, 0, 0, renderer, fullscreen) != 0)
    {
        LOG("Engine initialization failed: {}\n", SDL_GetError());
        return false;
    }
    engine->setWindowTitle(game->getString("game", "title", "All Heroes in Kam Yung Stories"));
    //引擎初始化之后才能创建纹理
    int render_width = (std::max)(1, game->getInt("game", "render_width", UI_WIDTH));
    int render_height = (std::max)(1, game->getInt("game", "render_height", UI_HEIGHT));
    engine->createAssistTexture("scene", render_width, render_height);

    config();

    engine->setRenderMainTexture();
    session.start(play(session));
    return true;
}

void Application::config()
{
    auto game = GameUtil::getInstance();
    Audio::getInstance()->setVolume(game->getInt("music", "volume", 50));
    Audio::getInstance()->setVolumeWav(game->getInt("music", "volumewav", 50));
    Event::getInstance()->setUseScript(game->getInt("game", "use_script", 1));
    Font::getInstance()->setStatMessage(game->getInt("game", "stat_font", 0));
    Font::getInstance()->setSimplified(game->getInt("game", "simplified_chinese", 1));
    TextureManager::getInstance()->setLoadFromPath(game->getInt("game", "png_from_path", 0));
    TextureManager::getInstance()->setLoadAll(game->getInt("game", "load_all_png", 0));
    UIKeyConfig::readFromString(game->getString("game", "key", ""));
    Scene::setKeyWalkDealy(game->getInt("game", "walk_speed", 20));
    UiSession::current().useVirtualStick(game->getInt("game", "use_virtual_stick", 0));
    Scene::setTileScale(game->getInt("game", "tile_scale", 1));
#ifdef __ANDROID__
    UiSession::current().useVirtualStick(game->getInt("game", "use_virtual_stick", 1));
#endif
    RunNode ::setRenderMessage(game->getInt("game", "render_message", 0));
    Save::getInstance()->setZipSave(game->getInt("game", "zip_save", 1));

    Role::setMaxValue();
    Role::setLevelUpList();
    Item::setSpecialItems();
}
