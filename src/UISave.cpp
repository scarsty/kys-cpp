#include "UISave.h"
#include "UiFlow.h"
#include "Event.h"
#include "MainScene.h"
#include "Save.h"
#include "SubScene.h"
#include "UI.h"
#include "filefunc.h"

UISave::UISave()
{
    std::vector<std::string> strings;
    auto get_save_time = [](int i) -> std::string
    {
        //获取存档文件名，如果zip文件不存在，则获取r文件名
        auto filename = Save::getInstance()->getFilename(i, '\0');
        if (!filefunc::fileExist(filename))
        {
            filename = Save::getInstance()->getFilename(i, 'r');
        }
        auto str = filefunc::getFileTime(filename);
        if (str.empty())
        {
            str = "-------------------";
        }
        return str;
    };
    for (int i = 0; i <= 10; i++)
    {
        auto str = std::format("進度{:02}  {}", i, get_save_time(i));
        strings.push_back(str);
    }
    auto str = std::format("自動檔  {}", get_save_time(AUTO_SAVE_ID));
    strings.push_back(str);
    setStrings(strings);
    childs_[0]->setVisible(false);    //屏蔽进度0
    forceActiveChild(1);
    arrange(0, 0, 0, 28);
}

UISave::~UISave()
{
}

UiTask<void> UISave::onEntrance()
{
    //存档时屏蔽自动档
    if (mode_ == 1)
    {
        childs_.back()->setVisible(false);
    }
    return boost::cobalt::noop{};
}

void UISave::onConfirm(UiActions& actions, UiFlow& ui)
{
    defer(actions, [this, &ui] { return confirmSelection(ui); });
}

UiTask<void> UISave::confirmSelection(UiFlow& ui)
{
    checkActiveToResult();
    if (result_ >= 0)
    {
        if (mode_ == 0)
        {
            setExit(co_await loadSlot(ui, result_));
        }
        if (mode_ == 1)
        {
            Event::getInstance()->arrangeBag();    //存档时会整理物品背包
            save(ui, result_);
            setExit(true);
        }
    }
}

UiTask<bool> UISave::loadSlot(UiFlow& ui, int r)
{
    auto* sub_scene = ui.game() ? ui.game()->location : nullptr;
    auto save = Save::getInstance();
    auto& main_scene = ui.game() ? ui.game()->world : *MainScene::getInstance();
    if (save->load(r))
    {
        main_scene.setManPosition(save->MainMapX, save->MainMapY);
        if (save->InSubMap >= 0)
        {
            if (sub_scene)
            {
                sub_scene->forceJumpSubScene(save->InSubMap, save->SubMapX, save->SubMapY);
            }
            else
            {
                main_scene.forceEnterSubScene(save->InSubMap, save->SubMapX, save->SubMapY);
            }
        }
        else
        {
            if (sub_scene)
            {
                sub_scene->forceExit();
            }
        }
        UI::getInstance()->setExit(true);
        co_return true;
    }
    else
    {
        auto text = std::make_shared<TextBox>();
        text->setText("存檔讀取失敗!");
        text->setFontSize(24);
        text->setTextColor({255, 0, 0});
        co_await ui.runAt(text, Engine::getInstance()->getUIWidth() / 2 - 100, 620);
    }
    co_return false;
}

void UISave::save(UiFlow& ui, int r)
{
    auto* sub_scene = ui.game() ? ui.game()->location : nullptr;
    auto save = Save::getInstance();
    auto& main_scene = ui.game() ? ui.game()->world : *MainScene::getInstance();
    main_scene.getManPosition(save->MainMapX, save->MainMapY);
    if (sub_scene)
    {
        sub_scene->getManPosition(save->SubMapX, save->SubMapY);
        save->InSubMap = sub_scene->getMapInfo()->ID;
    }
    else
    {
        save->InSubMap = -1;
    }
    save->save(r);
}
