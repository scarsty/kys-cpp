#pragma once
#include "Menu.h"
#include "UiCommand.h"
#include "UiFlow.h"
#include "Widget.h"

class UISystem : public Widget
{
public:
    UiOutput<UiCommand>& commands()
    {
        return commands_;
    }

    using Decision = int;

    UiOutput<Decision>& decisions()
    {
        return decisions_;
    }

    void onPresentation() override
    {
        completed_ = false;
        result_ = -1;
    }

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

    [[nodiscard]] UiTask<int> run(UiFlow& ui);

    [[nodiscard]] UiTask<void> handleAction(UiFlow& ui, UiCommand action);

    UISystem();
    ~UISystem();

    std::shared_ptr<MenuText> title_;

    virtual bool onConfirm() override;

    virtual bool onCancel() override
    {
        return commands_.publish({ UiCommand::Kind::Cancel }) == UiPublishResult::Accepted;
    }

    [[nodiscard]] static UiTask<int> askExit(UiFlow& ui, int mode = 0);

protected:
    UiOutput<Decision> decisions_;
    int result_ = -1;
    bool completed_{ };

private:
    UiOutput<UiCommand> commands_;
};
