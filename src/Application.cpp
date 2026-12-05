#include "Application.h"
#include "Audio.h"
#include "BattleWugongVfx.h"
#include "Engine.h"
#include "Font.h"
#include "GameUtil.h"
#include "INIReader.h"
#include "Menu.h"
#include "SystemSettings.h"
#include "TextureManager.h"
#include "TitleScene.h"
#include "Scene.h"
#include "UiFlow.h"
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
#ifdef __EMSCRIPTEN__
    // SDL's main loop already yields to the browser via requestAnimationFrame; no need to suspend on present.
    SDL_SetHint(SDL_HINT_EMSCRIPTEN_ASYNCIFY, "0");
#endif

    // Textures can only be created after engine initialization.
    engine->createAssistTexture("scene", 1280, 720);

    session_.start(runTitle(session_), serveSystemRequests());
}

bool Application::iterate()
{
    return session_.iterate();
}

void Application::enqueueEvent(const SDL_Event& event)
{
    driver_.enqueueEvent(session_, event);
}

UiTask<void> Application::serveSystemRequests()
{
    UiFlow system(session_, UiPriority::System);
    for (;;)
    {
        const auto request = co_await session_.waitForCloseRequest();
        const int choice = co_await showSystemExit(system, !request.game.expired());
        if (choice == 1)
        {
            session_.requestShutdown();
        }
        else if (choice == 2)
        {
            if (auto scope = request.game.lock())
            {
                scope->returnRequested.offer(true);
            }
        }
    }
}

UiTask<int> Application::showSystemExit(UiFlow& ui, bool inGame)
{
    MenuText menu({ "我點錯了", "離開遊戲", "返回開頭" });
    menu.setDimBackground(true);
    menu.arrange(0, 0, 0, 40);
    menu.setPosition(Engine::getInstance()->getUIWidth() - 150, 20);
    if (!inGame)
    {
        menu.getChild(2)->setVisible(false);
    }
    co_return co_await ui.run(menu);
}

void Application::config()
{
    auto game = GameUtil::getInstance();
    SystemSettings::getInstance()->load();
    Font::getInstance()->setStatMessage(game->getInt("game", "stat_font", 0));
    TextureManager::getInstance()->setLoadFromPath(game->getInt("game", "png_from_path", 0));
    setBattleVfxMetadataReader([](std::string_view groupPath) -> BattleVfxMetadata {
        auto* group = TextureManager::getInstance()->getTextureGroup(std::string(groupPath));
        return {group->getFileContent("vfx.json"), group->getTextureCount()};
    });
    Scene::setKeyWalkDelay(game->getInt("game", "walk_speed", 20));
    driver_.setRenderStats(game->getInt("game", "render_message", 0) != 0);

    renderer_ = game->getString("game", "renderer", "");
    title_ = game->getString("game", "title", "All Heroes in Kam Yung Stories");

}
