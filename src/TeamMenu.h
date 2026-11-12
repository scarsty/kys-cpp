#pragma once
#include "Button.h"
#include "Head.h"
#include "Menu.h"
#include "UiFlow.h"

//用于选择队伍中的角色，可以传入一个item作为过滤，为空会显示所有人
class TeamMenu : public Menu
{
public:
    [[nodiscard]] UiTask<int> run(UiFlow& ui);

    TeamMenu();
    ~TeamMenu();

    void setItem(Item* item) { item_ = item; }

    void setMode(int m) { mode_ = m; }

    void setForceMainRole(bool f) { force_main_ = f; }

    virtual void draw() override;

    bool onConfirm() override { return false; }
    virtual bool onCancel() override;
    void onInputStateTick() override;

    Role* getRole();
    std::vector<Role*> getRoles();

  private:
    std::vector<Head*> heads_;
    //std::set<int> selected_;
    Role* role_ = nullptr;
    Item* item_ = nullptr;
    int mode_ = 0;    //为0是单选，为1是多选
    bool force_main_ = false;

    Button* button_all_{};

    Button* button_ok_{};
};
