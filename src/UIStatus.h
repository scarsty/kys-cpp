#pragma once
#include "Button.h"
#include "Menu.h"
#include "Types.h"
#include "UiCommand.h"
#include "UiFlow.h"

class UIStatus : public Widget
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

    UIStatus();
    ~UIStatus();

    virtual void draw() override;
    virtual void onEvent(EngineEvent& e) override;
    virtual bool onConfirm() override;

    bool onCancel() override
    {
        return commands_.publish({ UiCommand::Kind::Cancel }) == UiPublishResult::Accepted;
    }

    void setShowButton(bool b) { show_button_ = b; }

    void setRole(Role* r) { role_ = r; }

    void setRoleName(const std::string& name);

    Role* getRole() { return role_; }

    void setExtentionVisible(bool b);

    std::shared_ptr<Menu>& getMenu() { return menu_; }

protected:
    UiOutput<Decision> decisions_;
    int result_ = -1;
    bool completed_{ };

    std::shared_ptr<Button> button_medicine_, button_detoxification_, button_leave_;
    std::shared_ptr<Button> button_equip0_, button_equip1_, button_learning_book_;
    std::shared_ptr<Menu> menu_;    //, menu_equip_magic_, menu_equip_item_;
    std::vector<std::shared_ptr<Button>> equip_magics_;
    std::shared_ptr<Button> equip_item_;

    bool show_button_ = true;
    Role* role_ = nullptr;

private:
    UiOutput<UiCommand> commands_;
};
