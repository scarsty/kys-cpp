#pragma once
#include "Menu.h"
#include "UiCommand.h"
#include "UiFlow.h"

class UIKeyConfig : public MenuText
{
public:
    void onPresentation() override
    {
        Menu::onPresentation();
        completed_ = false;
    }

    bool isComplete() const
    {
        return completed_;
    }

    void setComplete(bool value)
    {
        completed_ = value;
    }

    void completeWithResult(int value)
    {
        result_ = value;
        completed_ = true;
    }

    UiOutput<UiCommand>& commands()
    {
        return commands_;
    }

    [[nodiscard]] UiTask<int> run(UiFlow& ui);

    [[nodiscard]] UiTask<void> handleAction(UiFlow& ui, UiCommand action);

    struct Keys
    {
        int Left = K_A, Up = K_W, Right = K_D, Down = K_S;
        int Light = K_J, Heavy = K_I, Long = K_K, Slash = K_M;
        int Item = K_P;
    };

    UIKeyConfig();

    virtual ~UIKeyConfig() { }

    virtual bool onConfirm() override;
    virtual bool onCancel() override;

    static Keys* getKeyConfig()
    {
        static Keys k;
        return &k;
    }

    static void readFromString(std::string str);
    static std::string toString();

private:
    bool completed_{ };

    UiOutput<UiCommand> commands_;

    Keys key_;
    std::string keyToString(int k);
};
