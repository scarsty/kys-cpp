#pragma once
#include "UiFlow.h"
#include "UiCommand.h"
#include "Button.h"
#include "DrawableOnCall.h"
#include "InputBox.h"
#include "Menu.h"
#include "Widget.h"

#include <unordered_map>
#include <unordered_set>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

struct SuperMenuTextExtraOptions
{
    std::vector<Color> itemColors_;
    std::vector<Color> outlineColors_;     // Per-item custom outline color (empty = default)
    std::vector<bool> animateOutlines_;    // Per-item animated outline flag (empty = no animation)
    std::vector<int> outlineThicknesses_;  // Per-item outline thickness (empty = default 1)
    bool needInputBox_ = true;
    bool confirmation_ = false;
    bool exitable_ = false;
};

enum class SuperMenuTapAction { Lock, Commit };

constexpr SuperMenuTapAction superMenuTapAction(bool doubleTapMode, int item, int lockedItem)
{
    return doubleTapMode && lockedItem != item
        ? SuperMenuTapAction::Lock
        : SuperMenuTapAction::Commit;
}

class SuperMenuText : public Widget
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
    void onEvent(EngineEvent& event) override;
    void onTextEdited() override;

public:
    Widget* textInputTarget() override
    {
        return inputBox_.get();
    }
    SuperMenuText(const std::string& title, int fontSize, const std::vector<std::string>& allItems, int itemsPerPage);
    SuperMenuText(const std::string& title, int fontSize, const std::vector<std::string>& allItems, int itemsPerPage, SuperMenuTextExtraOptions extraOpts);

    virtual ~SuperMenuText() = default;

    PointerResult onPointerEvent(const PointerEvent& event) override;
    bool onConfirm() override;
    bool onCancel() override;
    virtual void setInputPosition(int x, int y);
    void addDrawableOnCall(std::shared_ptr<DrawableOnCall> doc);
    void setMatchFunction(std::function<bool(const std::string&, const std::string&)> match);

    void setSearchTextVisible(bool v)
    {
        if (inputBox_)
        {
            inputBox_->setVisible(v);
        }
    }
    void setShowNavigationButtons(bool v)
    {
        showNavButtons_ = v;
        previousButton_->setVisible(v);
        nextButton_->setVisible(v);
        // Re-layout if position was already set
        if (inputPosSet_)
            setInputPosition(inputX_, inputY_);
    }

    void setInputText(const std::string& text)
    {
        if (inputBox_)
        {
            inputBox_->setText(text);
        }
    }
    std::string getInputText() const { return inputBox_ ? inputBox_->getText() : std::string(); }

    void setSelectedItem(int index);
    void setDoubleTapMode(bool v) { doubleTapMode_ = v; }

protected:
    void setConfirmation(bool confirmation) { extraOpts_.confirmation_ = confirmation; }

private:
    void defaultPage();
    void flipPage(int pageIncrement);
    void search(const std::string& text);
    void updateMaxPages();
    void updateNavigationButtons();
    void setActiveItems(const std::vector<int>& itemIndices, bool forceFirstActive);
    void applyCurrentPage(bool forceFirstActive);
    [[nodiscard]] UiTask<void> consumeSelectionResult(UiFlow& ui, int itemIdx);
    [[nodiscard]] UiTask<bool> confirmSelection(UiFlow& ui, int selectionIdx);

    std::shared_ptr<InputBox> inputBox_;    // Only present if needed, always added as child if present
    std::shared_ptr<TextBox> titleBox_;
    std::shared_ptr<Button> previousButton_, nextButton_;
    int currentPage_ = 0;
    int maxPages_ = 1;
    int itemsPerPage_ = 10;
    bool isDefaultPage_ = false;
    int fontSize_ = 20;
    std::shared_ptr<MenuText> selections_;

    std::vector<std::string> items_;
    SuperMenuTextExtraOptions extraOpts_;

    std::vector<int> activeIndices_;
    std::vector<int> searchResultIndices_;
    std::vector<std::shared_ptr<DrawableOnCall>> drawableDocs_;
    std::function<bool(const std::string&, const std::string&)> matchFunction_;
    bool showNavButtons_ = true;
    bool inputPosSet_ = false;
    int inputX_ = 0, inputY_ = 0;
    bool doubleTapMode_ = false;
    int lastTappedIdx_ = -1;
};
