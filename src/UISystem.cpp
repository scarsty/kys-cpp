#include "UISystem.h"
#include "UiFlow.h"
#include "UiSession.h"
#include "Engine.h"
#include "Event.h"
#include "GameUtil.h"
#include "UIConfig.h"
#include "UISave.h"

namespace
{
class WindowCloseMenu : public MenuText
{
public:
    void onWindowResized() override
    {
        setPosition(Engine::getInstance()->getUIWidth() - 150, 20);
        MenuText::onWindowResized();
    }
};
}

UISystem::UISystem()
{
    title_ = std::make_shared<MenuText>();
    title_->setStrings({ "讀取進度", "保存進度", "遊戲配置", "離開遊戲" });
    title_->setFontSize(24);
    title_->arrange(100, 50, 120, 0);
    title_->setLRStyle(1);
    addChild(title_);
}

UISystem::~UISystem()
{
}

void UISystem::onConfirm(UiActions& actions, UiFlow& ui)
{
    defer(actions, [this, &ui] { return confirmSelection(ui); });
}

UiTask<void> UISystem::confirmSelection(UiFlow& ui)
{
    result_ = -1;
    int x = 400 + 120 * title_->getResult();
    if (title_->getResult() == 0)
    {
        //读档
        auto ui_load = std::make_shared<UISave>();
        ui_load->setMode(0);
        ui_load->setFontSize(22);
        result_ = co_await ui.runAt(ui_load, x, 100);
    }
    else if (title_->getResult() == 1)
    {
        //存档
        auto ui_save = std::make_shared<UISave>();
        ui_save->setMode(1);
        ui_save->setFontSize(22);
        result_ = co_await ui.runAt(ui_save, x, 100);
    }
    else if (title_->getResult() == 2)
    {
        auto menu = std::make_shared<UIConfig>();
        result_ = co_await ui.runAt(menu, x, 100);
    }
    else if (title_->getResult() == title_->getChildCount() - 1)
    {
        result_ = co_await askExit(ui);
    }
    title_->setResult(-1);
}

UiTask<int> UISystem::askExit(UiFlow& ui, bool windowClose)
{
    static bool asking = false;
    int ret = -1;
    if (!asking)
    {
        asking = true;
        UiScopeExit reset([&] { asking = false; });
        std::shared_ptr<MenuText> menu = windowClose ? std::make_shared<WindowCloseMenu>() : std::make_shared<MenuText>();
        menu->setStrings({ "我點錯了", "離開遊戲", "返回開頭" });
        menu->getChild(2)->setVisible(UiSession::current().inGame());
        menu->setFontSize(24);
        menu->arrange(0, 0, 0, 40);
        if (windowClose)
        {
            menu->onWindowResized();
            menu->setIsDark(1);
        }
        else menu->setPosition(760, 100);
        enum class Choice { Resume, Quit, Title };
        const auto choice = static_cast<Choice>(co_await ui.run(menu));
        if (choice == Choice::Quit)
        {
            UiSession::current().requestShutdown();
        }
        else if (choice == Choice::Title)
        {
            UiSession::current().returnToTitle();
            Event::getInstance()->forceExit();
            ret = 0;
        }
    }
    co_return ret;
}
