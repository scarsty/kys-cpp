#pragma once
#include "UiFlow.h"
#include "UiCommand.h"
#include "Menu.h"
#include <array>

class UISave : public MenuText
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

private:
    bool completed_{ };

public:
    UiOutput<UiCommand>& commands()
    {
        return commands_;
    }

private:
    UiOutput<UiCommand> commands_;

public:
    [[nodiscard]] UiTask<int> run(UiFlow& ui);

public:
    [[nodiscard]] UiTask<void> handleAction(UiFlow& ui, UiCommand action);

public:
    UISave();
    ~UISave();

    enum class Slot
    {
        Auto = 4,
    };

private:
    int mode_ = 0;  //0为读档，1为存档
    struct SlotDisplay
    {
        std::string timestamp;
        std::string status;
    };
    std::array<SlotDisplay, 5> slotDisplay_{};
public:
    void setMode(int m) { mode_ = m; }
    void refreshEntries();

    void draw() override;
    virtual bool onConfirm() override;
    bool onCancel() override
    {
        commands_.publish({ UiCommand::Kind::Cancel });
        return true;
    }

    [[nodiscard]] static UiTask<bool> load(UiFlow& ui, int r);
    static void save(UiFlow& ui, int r);
    static void autoSave(UiFlow& ui)
    {
        save(ui, static_cast<int>(Slot::Auto));
    }
    [[nodiscard]] static UiTask<bool> loadAuto(UiFlow& ui)
    {
        co_return co_await load(ui, static_cast<int>(Slot::Auto));
    }
};
