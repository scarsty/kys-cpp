#include "TitleScene.h"
#include "UiFlow.h"
#include "UiSession.h"
#include "Audio.h"
#include "BattleScene.h"
#include "Button.h"
#include "Font.h"
#include "GameUtil.h"
#include "INIReader.h"
#include "InputBox.h"
#include "MainScene.h"
#include "Menu.h"
#include "Random.h"
#include "RandomRole.h"
#include "SubScene.h"
#include "UISave.h"
#include "Video.h"
#include "Weather.h"
#include <cstdlib>

int TitleScene::getTitleTextureID(int battle_mode)
{
    if (battle_mode == 2)
    {
        return 153;
    }
    return 154;
}

int TitleScene::getTitleTextureY(int texture_id)
{
    auto texture = TextureManager::getInstance()->getTexture("title", texture_id);
    if (texture == nullptr)
    {
        return 0;
    }
    texture->load();
    return (Engine::getInstance()->getUIHeight() - texture->h) / 2;
}

TitleScene::TitleScene()
{
    full_window_ = 1;
    battle_mode_ = GameUtil::getInstance()->getInt("game", "battle_mode");
    menu_ = std::make_shared<Menu>();
    menu_->setPosition(560, 550);
    menu_->addChild<Button>(-180, 0)->setTexture("title", 3, 23, 23);
    menu_->addChild<Button>(20, 0)->setTexture("title", 4, 24, 24);
    menu_->addChild<Button>(220, 0)->setTexture("title", 6, 26, 26);
    //render_message_ = 1;

    if (battle_mode_ == 2)
    {
        auto pe1 = std::make_shared<ParticleExample>();
        pe1->setStyle(ParticleExample::FIRE);
        addChild(pe1);
        pe1->setPosition(490, 80);
        pe1->setSize(20, 20);
    }
    else if (battle_mode_ == 3)
    {
        auto pe1 = std::make_shared<ParticleExample>();
        pe1->setPosition(Engine::getInstance()->getWindowWidth() * 0.15, 0);
        pe1->setStyle(ParticleExample::RAIN);    //先设置位置，再设置样式，有var的问题
        pe1->setTotalParticles(2000);
        pe1->setPosVar({ float(Engine::getInstance()->getWindowWidth() * 0.85), -50 });
        pe1->resetSystem();
        pe1->setEmissionRate(200);
        pe1->setGravity({ 200, 50 });
        addChild(pe1);
    }
}

TitleScene::~TitleScene()
{
}

void TitleScene::draw()
{
    Engine::getInstance()->fillColor({ 0, 0, 0, 255 }, 0, 0, Engine::getInstance()->getWindowWidth(), Engine::getInstance()->getWindowHeight());
    int title_texture_id = getTitleTextureID(battle_mode_);
    TextureManager::getInstance()->renderTexture("title", title_texture_id, 0, getTitleTextureY(title_texture_id));
    Font::getInstance()->draw(GameUtil::VERSION(), 28, 0, 0);
}

UiTask<void> TitleScene::play(UiSession& session)
{
    auto& ui = session.content;
    auto title = ui.show(shared_from_this());
    Video(Engine::getInstance()->getWindow()).playVideo(GameUtil::PATH() + "movie/1.mp4");
    Audio::getInstance()->playMusic(16);
    enum class Choice { NewGame, LoadGame, Quit };
    for (;;)
    {
        const auto choice = static_cast<Choice>(co_await ui.run(menu_));
        if (choice == Choice::NewGame)
        {
            Engine::getInstance()->gameControllerRumble(50, 50, 500);
            Save::getInstance()->load(0);
            std::string name = "";
            auto input = std::make_shared<InputBox>("請輸入姓名：", 30);
            input->setInputPosition(350, 300);
            input->setActionButtons(true);
            input->setText(Save::getInstance()->getRole(0)->Name);
            co_await ui.run(input);
            if (input->getResult() >= 0)
            {
                name = input->getText();
            }
            if (!name.empty())
            {
                auto random_role = std::make_shared<RandomRole>();
                random_role->setRole(Save::getInstance()->getRole(0));
                random_role->setRoleName(name);
                if (co_await ui.runAt(random_role, 300, 0) == 0)
                {
                    MainScene::getInstance()->setManPosition(Save::getInstance()->MainMapX, Save::getInstance()->MainMapY);
                    MainScene::getInstance()->setTowards(1);
                    int s = GameUtil::getInstance()->getInt("constant", "begin_scene", 70);
                    int x = GameUtil::getInstance()->getInt("constant", "begin_sx", 19);
                    int y = GameUtil::getInstance()->getInt("constant", "begin_sy", 20);
                    MainScene::getInstance()->forceEnterSubScene(s, x, y, GameUtil::getInstance()->getInt("constant", "begin_event", -1));
                    co_await session.runGame(ui.run(MainScene::getInstance()));
                }
            }
        }
        if (choice == Choice::LoadGame)
        {
            auto load = std::make_shared<UISave>();
            if (co_await ui.runAt(load, 500, 300) >= 0)
            {
                //Save::getInstance()->getRole(0)->MagicLevel[0] = 900;    //测试用
                co_await session.runGame(ui.run(MainScene::getInstance()));
            }
        }
        if (choice == Choice::Quit)
        {
            co_return;
        }
    }
}
