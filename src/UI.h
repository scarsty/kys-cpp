#pragma once
#include "Head.h"
#include "Types.h"
#include "UIItem.h"
#include "UIStatus.h"
#include "UISystem.h"
#include "UiFlow.h"
#include "Widget.h"

class UI : public Widget
{
public:
    using Decision = int;

    UiOutput<Decision>& decisions()
    {
        return decisions_;
    }

    void onPresentation() override;

    int getResult() const
    {
        return result_;
    }

    void completeWithResult(int value)
    {
        result_ = value;
        decisions_.publish(result_);
    }

    UI();
    ~UI();
    //UI单例即可，无需重复创建

    void draw() override;
    void onEvent(EngineEvent& e) override;
    bool onNavigate(UiNavigation navigation) override;
    void onInputStateTick() override;
    PointerResult onPointerEvent(const PointerEvent& event) override;
    void backRun() override;

    static std::shared_ptr<UI> getInstance()
    {
        static std::shared_ptr<UI> ui = std::make_shared<UI>();
        return ui;
    }

    std::shared_ptr<Menu> heads_;

    std::shared_ptr<Button> button_status_, button_item_, button_system_;
    std::shared_ptr<UIStatus> ui_status_;
    std::shared_ptr<UIItem> ui_item_;
    std::shared_ptr<UISystem> ui_system_;
    int item_id_ = -1;

    Item* getUsedItem() { return ui_item_->getCurrentItem(); }

    std::vector<std::shared_ptr<Head>> heads_ptrs_;    //方便一些操作

protected:
    UiOutput<Decision> decisions_;
    int result_ = -1;

private:
    UiTask<void> useItem(UiFlow ui, int index);
    UiTask<void> systemAction(UiFlow ui, int index);
    void selectPage(int page);
    void refreshHeads();
    int current_head_ = 0;
    int current_button_ = 0;

    int ui_index_ = 0;
};
