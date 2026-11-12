#pragma once
#include "Head.h"
#include "Types.h"
#include "UIItem.h"
#include "UIStatus.h"
#include "UISystem.h"
#include "UiFlow.h"
#include "UiScreen.h"
#include "Widget.h"

class UI : public UiScreen<int>
{
public:
    UiBackground backgroundPolicy() const override
    {
        return UiBackground::PreviousScreen;
    }

    using Decision = int;

    void onPresentation() override;

    int getResult() const
    {
        return result_;
    }

    UiTask<void> completeWithResult(int value)
    {
        result_ = value;
        co_await complete(result_);
    }

    UI();
    ~UI();
    //UI单例即可，无需重复创建

    void draw() override;
    bool onEvent(EngineEvent& e) override;
    bool onNavigate(UiNavigation navigation) override;
    void onInputStateTick() override;

    static UI* getInstance()
    {
        static UI instance;
        return &instance;
    }

    Menu* heads_{};

    Button* button_status_{};
    Button* button_item_{};
    Button* button_system_{};
    UIStatus* ui_status_{};
    UIItem* ui_item_{};
    UISystem* ui_system_{};
    int item_id_ = -1;

    Item* getUsedItem() { return ui_item_->getCurrentItem(); }

    std::vector<Head*> heads_ptrs_; // 方便一些操作

  protected:
    int result_ = -1;

private:
    UiTask<void> useItem(UiFlow ui, int index);
    UiTask<void> systemAction(UiFlow ui, int index);
    void selectPage(int page);
    int current_head_ = 0;
    int current_button_ = 0;

    int ui_index_ = 0;
};
