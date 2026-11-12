#include "UiFlow.h"
#include "Application.h"
#include "Audio.h"
#include "Engine.h"
#include "Event.h"
#include "Font.h"
#include "GameUtil.h"
#include "INIReader.h"
#include "TextureManager.h"
#include "TitleScene.h"
#include "Types.h"
#include "SystemSettings.h"
#include "UIKeyConfig.h"
#include "UiLoop.h"

namespace
{
UiTask<void> runTitle(UiSession& session)
{
    TitleScene title;
    UiFlow ui(session);
    co_await title.run(ui);
}
}    //namespace

void Application::start()
{
    config();

    auto engine = Engine::getInstance();
    engine->setUISize(1280, 720);
    engine->init(nullptr, 0, 0, renderer_);
    engine->setWindowTitle(title_);
    SDL_SetRenderVSync(engine->getRenderer(), 1);

    // 引擎初始化之後才能建立紋理。
    engine->createAssistTexture("scene", 1280, 720);

    session_.start(runTitle(session_));
}

void Application::config()
{
    auto game = GameUtil::getInstance();
    SystemSettings::getInstance()->load();
    //Widget::setRefreshInterval(game->getReal("game", "refresh_interval", 16));
    Event::getInstance()->setUseScript(game->getInt("game", "use_script", 1));
    Font::getInstance()->setStatMessage(game->getInt("game", "stat_font", 0));
    TextureManager::getInstance()->setLoadFromPath(game->getInt("game", "png_from_path", 0));
    TextureManager::getInstance()->setLoadAll(game->getInt("game", "load_all_png", 0));
    UIKeyConfig::readFromString(game->getString("game", "key", ""));
    Scene::setKeyWalkDealy(game->getInt("game", "walk_speed", 20));
    Widget ::setRenderMessage(game->getInt("game", "render_message", 0));
    Engine::initUIStyle();

    renderer_ = game->getString("game", "renderer", "");
    title_ = game->getString("game", "title", "All Heroes in Kam Yung Stories");

    Role::setMaxValue();
    Role::setLevelUpList();
    Item::setSpecialItems();
}
