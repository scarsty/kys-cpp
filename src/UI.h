#pragma once
#include "UiFlow.h"
#include "UiCommand.h"
#include "Head.h"
#include "Widget.h"
#include "Types.h"
#include "UIItem.h"
#include "UIStatus.h"
#include "UISystem.h"

class UI : public Widget
{
public:
    struct Command
    {
        enum class Page
        {
            Item,
            Status,
            System
        };
        Page page{ };
        UiCommand command;
    };
    UiOutput<Command>& commands()
    {
        return commands_;
    }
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
        setComplete(true);
    }
    void setComplete(bool complete)
    {
        completed_ = complete;
        if (complete)
        {
            decisions_.publish(result_);
        }
    }
    bool isComplete() const
    {
        return completed_;
    }

protected:
    UiOutput<Decision> decisions_;
    UiOutput<Command> commands_;
    int result_ = -1;
    bool completed_{ };

public:
    [[nodiscard]] UiTask<int> run(UiFlow& ui);

public:
    UI();
    ~UI();
    //UI单例即可，无需重复创建
private:
    void selectPage(int page);
    void refreshHeads();
    int current_head_ = 0;
    int current_button_ = 0;

    int ui_index_ = 0;

public:
    void draw() override;
    void onEvent(EngineEvent& e) override;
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

    bool onConfirm() override;
    bool onCancel() override
    {
        commands_.publish({ Command::Page::Item, { UiCommand::Kind::Cancel } });
        return true;
    }
    Item* getUsedItem() { return ui_item_->getCurrentItem(); }

    std::vector<std::shared_ptr<Head>> heads_ptrs_;    //方便一些操作
};
