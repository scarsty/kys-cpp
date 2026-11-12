#pragma once
#include "Button.h"
#include "Menu.h"
#include "Types.h"
#include "UiFlow.h"
#include "UiScreen.h"

class UIStatus : public UiScreen<int>
{
public:
    UiBackground backgroundPolicy() const override
    {
        return UiBackground::PreviousScreen;
    }

    using Decision = int;

    void onPresentation() override
    {
        result_ = -1;
    }

    int getResult() const
    {
        return result_;
    }

    UiTask<void> completeWithResult(int value)
    {
        result_ = value;
        co_await complete(result_);
    }

    [[nodiscard]] UiTask<void> selectAction(UiFlow ui, int selection);
    UiTask<void> selectEquipment(UiFlow ui, std::set<int> types);

    UIStatus();
    ~UIStatus();

    virtual void draw() override;

    void setShowButton(bool b) { show_button_ = b; }

    void setRole(Role* r) { role_ = r; }

    void setRoleName(const std::string& name);

    Role* getRole() { return role_; }

    void setExtentionVisible(bool b);

    Menu* getMenu()
    {
        return menu_;
    }

protected:
    int result_ = -1;

    Button* button_medicine_{};

    Button* button_detoxification_{};

    Button* button_leave_{};
    Button* button_equip0_{};
    Button* button_equip1_{};
    Button* button_learning_book_{};
    Menu* menu_{}; //, menu_equip_magic_, menu_equip_item_;
    std::vector<Button*> equip_magics_;
    Button* equip_item_{};

    bool show_button_ = true;
    Role* role_ = nullptr;

private:
};
