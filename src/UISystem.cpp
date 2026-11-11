#include "UISystem.h"
#include "Engine.h"
#include "Event.h"
#include "GameUtil.h"
#include "Script.h"
#include "UIKeyConfig.h"
#include "UISave.h"
#include "UiFlow.h"

UISystem::UISystem()
{
    title_ = std::make_shared<MenuText>();
    title_->setStrings({ "讀取進度", "保存進度", "我的代碼", "戰鬥模式", "離開遊戲" });
    title_->setFontSize(24);
    title_->arrange(100, 50, 120, 0);
    title_->setLRStyle(1);
    addChild(title_);
    active_child_ = title_->getTag();
    onDismiss(ui::co_invoke([this](UiFlow) -> UiTask<void>
        {
            completeWithResult(-1);
            co_return;
        }));
    int index{ };
    for (const auto& button : title_->getChilds())
    {
        onClick(*button, [this, selection = index++](UiFlow ui)
            {
                return selectAction(std::move(ui), selection);
            });
    }
}

UISystem::~UISystem()
{
}

UiTask<int> UISystem::askExit(UiFlow& ui, int mode)
{
    static bool asking = false;
    int ret = -1;
    if (!asking)
    {
        asking = true;
        UiScopeExit resetAsking([&]
            {
                asking = false;
            });
        auto menu = std::make_shared<MenuText>();
        menu->setStrings({ "我點錯了", "離開遊戲", "返回開頭" });
        menu->setFontSize(24);
        int x = 880, y = 100;
        if (mode == 1)
        {
            //menu->getChild(1)->setVisible(false);
            x = Engine::getInstance()->getUIWidth() - 150;
            y = 20;
            menu->setIsDark(1);
        }
        if (!ui.inGame())
        {
            menu->getChild(2)->setVisible(false);
        }
        menu->arrange(0, 0, 0, 40);
        menu->setPosition(x, y);
        int r = co_await ui.choose(*menu);
        if (r == 1)
        {
            ui.requestShutdown();
        }
        else if (r == 2)
        {
            ui.returnToTitle();
        }
    }
    co_return ret;
}

UiTask<void> UISystem::selectAction(UiFlow ui, int selection)
{
    result_ = -1;
    int x = 400 + 120 * selection;
    if (selection == 0)
    {
        //读档
        auto ui_load = std::make_shared<UISave>();
        ui_load->setMode(0);
        ui_load->setFontSize(22);
        ui_load->setPosition(x, 100);
        result_ = co_await ui.choose(*ui_load);
    }
    else if (selection == 1)
    {
        //存档
        auto ui_save = std::make_shared<UISave>();
        ui_save->setMode(1);
        ui_save->setFontSize(22);
        ui_save->setPosition(x, 100);
        result_ = co_await ui.choose(*ui_save);
    }
    else if (selection == 2)
    {
        co_await Script::getInstance()->runScript(ui, GameUtil::PATH() + "script/1.lua");
    }
    else if (selection == 3)
    {
        std::vector<std::string> modes = { "回合制", "半即時回合制", "黑帝斯", "隻狼" };
        int mode = GameUtil::getInstance()->getInt("game", "battle_mode", 0);
        if (mode >= 0 && mode < modes.size())
        {
            modes[mode] += "（當前）";
        }
        auto menu = std::make_shared<MenuText>();
        menu->setStrings(modes);
        menu->setFontSize(24);
        if (!ui.inGame())
        {
            menu->getChild(2)->setVisible(false);
        }
        menu->arrange(0, 0, 0, 40);
        menu->setPosition(x, 100);
        result_ = co_await ui.choose(*menu);
        if (result_ >= 0)
        {
            GameUtil::getInstance()->setKey("game", "battle_mode", std::to_string(result_));
            auto text = std::make_shared<DismissibleTextBox>();
            mode = GameUtil::getInstance()->getInt("game", "battle_mode", 0);
            text->setText("戰鬥模式已設置為：" + modes[mode]);
            text->setFontSize(24);
            text->setPosition(x, 100);
            co_await ui.choose(*text);
        }
    }
    else if (selection == title_->getChildCount() - 1)
    {
        result_ = co_await askExit(ui);
    }
    title_->setResult(-1);
}
