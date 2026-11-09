#pragma once
#include "UiFlow.h"
#include "UiCommand.h"
#include "Widget.h"
#include "Menu.h"

class UISystem : public Widget
{
public:
    UiOutput<UiCommand>& commands()
    {
        return commands_;
    }

private:
    UiOutput<UiCommand> commands_;

public:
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

protected:
    UiOutput<Decision> decisions_;
    int result_ = -1;
    bool completed_{ };

public:
    [[nodiscard]] UiTask<int> run(UiFlow& ui);

public:
    [[nodiscard]] UiTask<void> handleAction(UiFlow& ui, UiCommand action);

public:
    UISystem();
    ~UISystem();

    std::shared_ptr<MenuText> title_;

    virtual bool onConfirm() override;
    virtual bool onCancel() override
    {
        return commands_.publish({ UiCommand::Kind::Cancel }) == UiPublishResult::Accepted;
    }

    [[nodiscard]] static UiTask<int> askExit(UiFlow& ui, int mode = 0);
};
