#include "UiFlow.h"
#include "UIKeyConfig.h"

#include "Button.h"
#include "INIReader.h"
#include "strfunc.h"
#include "GameUtil.h"

UIKeyConfig::UIKeyConfig()
{
    key_ = *getKeyConfig();
    setStrings({ "左" + keyToString(key_.Left), "上" + keyToString(key_.Up), "右" + keyToString(key_.Right), "下" + keyToString(key_.Down),
                 "轻" + keyToString(key_.Light), "重" + keyToString(key_.Heavy), "远" + keyToString(key_.Long), "闪" + keyToString(key_.Slash), "器" + keyToString(key_.Item),
                 "確定", "取消" });
    setFontSize(30);
    childs_[0]->setPosition(0, 50);
    childs_[1]->setPosition(120, 0);
    childs_[2]->setPosition(240, 50);
    childs_[3]->setPosition(120, 100);

    childs_[4]->setPosition(400, 50);
    childs_[5]->setPosition(520, 0);
    childs_[6]->setPosition(640, 50);
    childs_[7]->setPosition(520, 100);
    childs_[8]->setPosition(760, 100);

    childs_[9]->setPosition(500, 200);
    childs_[10]->setPosition(600, 200);

}

bool UIKeyConfig::onConfirm()
{
    return commands_.publish({ UiCommand::Kind::Confirm, active_child_ }) == UiPublishResult::Accepted;
}

bool UIKeyConfig::onCancel()
{
    commands_.publish({ UiCommand::Kind::Cancel });

    return true;
}

void UIKeyConfig::readFromString(std::string str)
{
    auto& k = *getKeyConfig();
    auto v = strfunc::findNumbers<int>(str);
    if (v.size() >= 9)
    {
        k = Keys{ v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8] };
    }
}

std::string UIKeyConfig::toString()
{
    auto k = getKeyConfig();
    return std::format("{},{},{},{},{},{},{},{},{}", k->Left, k->Up, k->Right, k->Down, k->Light, k->Heavy, k->Long, k->Slash, k->Item);
}

std::string UIKeyConfig::keyToString(int k)
{
    std::string str=R"([ ])";
    str[1] = char(k);
    return str;
}

UiTask<void> UIKeyConfig::handleAction(UiFlow& ui, UiCommand action)
{
    auto& view = *this;
    if (action.kind == UiCommand::Kind::Cancel)
    {
        view.completed_ = true;
        view.result_ = -1;
        co_return;
    }
    switch (action.kind)
    {
    case UiCommand::Kind::Confirm:
    {
        view.result_ = action.value;
        if (view.result_ >= 0 && view.result_ < 9)
        {
            auto button = std::make_shared<ButtonGetKey>();
            int x, y;
            view.childs_[view.result_]->getPosition(x, y);
            button->setText("按下一個鍵");
            button->setPosition(x + 20, y + 20);
            int r = co_await ui.choose(*button);

            auto b = (Button*)view.childs_[view.result_].get();
            b->setText(b->getText().substr(0, 3) + view.keyToString(r));
            switch (view.result_)
            {
            case 0:
                view.key_.Left = r;
                break;
            case 1:
                view.key_.Up = r;
                break;
            case 2:
                view.key_.Right = r;
                break;
            case 3:
                view.key_.Down = r;
                break;
            case 4:
                view.key_.Light = r;
                break;
            case 5:
                view.key_.Heavy = r;
                break;
            case 6:
                view.key_.Long = r;
                break;
            case 7:
                view.key_.Slash = r;
                break;
            case 8:
                view.key_.Item = r;
                break;
            }
        }
        if (view.result_ == 9)
        {
            *view.getKeyConfig() = view.key_;
            GameUtil::getInstance()->setKey("game", "key", view.toString());
            view.setComplete(true);
        }
        if (view.result_ == 10)
        {
            view.setComplete(true);
        }
        co_return;
    }
    default:
        break;
    }
}

UiTask<int> UIKeyConfig::run(UiFlow& ui)
{
    auto& view = *this;
    auto presentation = ui.show(view);
    while (!view.isComplete())
    {
        co_await view.handleAction(ui, co_await presentation.waitFor(view.commands()));
    }
    co_return view.getResult();
}
