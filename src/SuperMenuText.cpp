#include "SuperMenuText.h"
#include "../others/Hanz2Piny.h"
#include "Font.h"
#include "UiFlow.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <numeric>
#include <utility>

namespace
{

constexpr Color kLockedSelectionOutline{ 245, 245, 230, 235 };
constexpr Color kLockedSelectionFill{ 255, 255, 255, 32 };
constexpr int kLockedSelectionThickness = 2;

struct VisibleMenuItems
{
    std::vector<std::string> displays;
    std::vector<Color> colors;
    std::vector<Color> outlines;
    std::vector<bool> animates;
    std::vector<int> thicknesses;
};

VisibleMenuItems buildVisibleMenuItems(const std::vector<std::string>& items,
    const SuperMenuTextExtraOptions& extraOpts,
    const std::vector<int>& indices)
{
    VisibleMenuItems visible;
    visible.displays.reserve(indices.size());
    visible.colors.reserve(indices.size());
    visible.outlines.reserve(indices.size());
    visible.animates.reserve(indices.size());
    visible.thicknesses.reserve(indices.size());

    for (int idx : indices)
    {
        visible.displays.push_back(items[idx]);
        visible.colors.push_back(extraOpts.itemColors_[idx]);
        visible.outlines.push_back(idx < extraOpts.outlineColors_.size() ? extraOpts.outlineColors_[idx] : Color{ 0, 0, 0, 0 });
        visible.animates.push_back(idx < extraOpts.animateOutlines_.size() ? extraOpts.animateOutlines_[idx] : false);
        visible.thicknesses.push_back(idx < extraOpts.outlineThicknesses_.size() ? extraOpts.outlineThicknesses_[idx] : 1);
    }

    return visible;
}

}    // namespace

SuperMenuText::SuperMenuText(const std::string& title, int fontSize,
    const std::vector<std::string>& allItems, int itemsPerPage) : SuperMenuText(title, fontSize, allItems, itemsPerPage, SuperMenuTextExtraOptions{ })
{
}

SuperMenuText::SuperMenuText(const std::string& title, int fontSize,
    const std::vector<std::string>& allItems, int itemsPerPage,
    SuperMenuTextExtraOptions extraOpts) : items_(allItems),
                                           itemsPerPage_(itemsPerPage),
                                           fontSize_(fontSize),
                                           extraOpts_{ extraOpts }
{
    if (extraOpts_.needInputBox_)
    {
        inputBox_ = addChild<InputBox>(title, fontSize_);
    }
    else
    {
        titleBox_ = addChild<TextBox>();
        titleBox_->setText(title);
        titleBox_->setFontSize(fontSize_);
    }

    if (extraOpts_.itemColors_.size() < items_.size())
    {
        extraOpts_.itemColors_.resize(items_.size(), { 128, 128, 128, 255 });
    }

    previousButton_ = addChild<Button>();
    previousButton_->setText("上一頁");
    previousButton_->setFontSize(fontSize_);

    nextButton_ = addChild<Button>();
    nextButton_->setText("下一頁");
    nextButton_->setFontSize(fontSize_);

    selections_ = addChild<MenuText>();
    selections_->setFontSize(fontSize_);

    active_child_ = selections_->getTag();

    setAllChildState(NodeNormal);
    isDefaultPage_ = false;
    currentPage_ = 0;
    maxPages_ = 1;
    defaultPage();

    // Default match function (pinyin search)
    std::function<bool(const std::string&, const std::string&)> match = [&](const std::string& text, const std::string& name) -> bool
    {
        std::string pinyin = Hanz2Piny::hanz2pinyin(name);
        std::size_t p = 0;
        for (std::size_t i = 0; i < text.size(); i++)
        {
            std::size_t p1 = pinyin.find_first_of(text[i], p);
            if (p1 == std::string::npos)
            {
                return false;
            }
            p = p1 + 1;
        }
        return true;
    };
    setMatchFunction(match);
    onClick(*previousButton_, ui::co_invoke(
                                  [this](UiFlow) -> UiTask<void>
                                  {
                                      flipPage(-1);
                                      co_return;
                                  }));
    onClick(*nextButton_, ui::co_invoke(
                              [this](UiFlow) -> UiTask<void>
                              {
                                  flipPage(1);
                                  co_return;
                              }));
    onShortcut(K_PAGEUP, ui::co_invoke(
                             [this](UiFlow) -> UiTask<void>
                             {
                                 flipPage(-1);
                                 co_return;
                             }));
    onShortcut(K_PAGEDOWN, ui::co_invoke(
                               [this](UiFlow) -> UiTask<void>
                               {
                                   flipPage(1);
                                   co_return;
                               }));
    onUpdate(ui::co_invoke(
        [this](UiFlow) -> UiTask<void>
        {
            refreshSearch();
            co_return;
        }));
    onDismiss(ui::co_invoke([this](UiFlow) -> UiTask<void>
        {
            if (extraOpts_.exitable_)
            {
                completeWithResult(-1);
            }
            co_return;
        }));
}

void SuperMenuText::setInputPosition(int x, int y)
{
    inputX_ = x;
    inputY_ = y;
    inputPosSet_ = true;

    int navHeight = showNavButtons_ ? (fontSize_ + 12) : 0;
    int navBtnGap = Font::getTextDrawSize(previousButton_->getText()) * fontSize_ / 2 + 24;

    if (inputBox_)
    {
        if (showNavButtons_)
        {
            previousButton_->setPosition(x, y);
            nextButton_->setPosition(x + navBtnGap, y);
        }
        inputBox_->setInputPosition(x, y + navHeight);
        selections_->setPosition(x, y + navHeight + fontSize_ * 3);
    }
    else
    {
        if (showNavButtons_)
        {
            previousButton_->setPosition(x, y);
            nextButton_->setPosition(x + navBtnGap, y);
        }
        titleBox_->setPosition(x, y + navHeight);
        selections_->setPosition(x, y + navHeight + fontSize_ + 16);
    }
}

void SuperMenuText::addDrawableOnCall(std::unique_ptr<DrawableOnCall> doc)
{
    drawableDocs_.push_back(doc.get());
    addChild(std::move(doc));
}

void SuperMenuText::setMatchFunction(std::function<bool(const std::string&, const std::string&)> match)
{
    matchFunction_ = match;
}

void SuperMenuText::defaultPage()
{
    if (isDefaultPage_)
    {
        return;
    }
    searchResultIndices_.resize(items_.size());
    std::iota(searchResultIndices_.begin(), searchResultIndices_.end(), 0);
    currentPage_ = 0;
    updateMaxPages();
    applyCurrentPage(true);
    isDefaultPage_ = true;
}

void SuperMenuText::flipPage(int pageIncrement)
{
    if (currentPage_ + pageIncrement >= 0 && currentPage_ + pageIncrement < maxPages_)
    {
        lastTappedIdx_ = -1;    // Reset locked item when changing pages
        currentPage_ += pageIncrement;
        applyCurrentPage(false);
    }
}

void SuperMenuText::search(const std::string& text)
{
    searchResultIndices_.clear();
    for (int i = 0; i < items_.size(); i++)
    {
        bool matched = false;
        auto& opt = items_[i];
        if (Font::getInstance()->T2S(opt).contains(text) || (matchFunction_ && matchFunction_(text, opt)))
        {
            matched = true;
        }
        if (matched)
        {
            searchResultIndices_.push_back(i);
        }
    }
    updateMaxPages();
    currentPage_ = 0;
    applyCurrentPage(true);
    isDefaultPage_ = false;
}

void SuperMenuText::updateMaxPages()
{
    maxPages_ = std::max(1, static_cast<int>(std::ceil(searchResultIndices_.size() / static_cast<double>(itemsPerPage_))));
}

void SuperMenuText::updateNavigationButtons()
{
    bool canGoPrev = currentPage_ > 0;
    bool canGoNext = currentPage_ < maxPages_ - 1;

    if (canGoPrev)
    {
        previousButton_->setCustomOutline({ 100, 200, 255, 220 });
        previousButton_->setAnimateOutline(true);
        previousButton_->setOutlineThickness(1);
    }
    else
    {
        previousButton_->clearCustomOutline();
        previousButton_->setAnimateOutline(false);
    }

    if (canGoNext)
    {
        nextButton_->setCustomOutline({ 100, 200, 255, 220 });
        nextButton_->setAnimateOutline(true);
        nextButton_->setOutlineThickness(1);
    }
    else
    {
        nextButton_->clearCustomOutline();
        nextButton_->setAnimateOutline(false);
    }
}

UiTask<void> SuperMenuText::consumeSelectionResult(UiFlow ui, int itemIdx)
{
    const auto selected = std::ranges::find(activeIndices_, itemIdx);
    assert(selected != activeIndices_.end());
    const int selectionIdx = static_cast<int>(selected - activeIndices_.begin());

    if (superMenuTapAction(doubleTapMode_, itemIdx, lastTappedIdx_) == SuperMenuTapAction::Lock)
    {
        if (lastTappedIdx_ >= 0)
        {
            for (int i = 0; i < activeIndices_.size(); i++)
            {
                if (activeIndices_[i] == lastTappedIdx_)
                {
                    auto button = dynamic_cast<Button*>(selections_->getChild(i));
                    if (button)
                    {
                        button->clearSelectionOverlay();
                    }
                    break;
                }
            }
        }
        lastTappedIdx_ = itemIdx;
        auto button = dynamic_cast<Button*>(selections_->getChild(selectionIdx));
        if (button)
        {
            button->setSelectionOverlay(kLockedSelectionOutline, kLockedSelectionFill, kLockedSelectionThickness);
        }
        selections_->forceActiveChild(selectionIdx);
        selections_->setResult(-1);
        co_return;
    }

    auto button = dynamic_cast<Button*>(selections_->getChild(selectionIdx));
    if (button)
    {
        button->clearSelectionOverlay();
    }
    if (!co_await confirmSelection(ui, selectionIdx))
    {
        co_return;
    }
    result_ = itemIdx;
    decisions_.publish(result_);
}

UiTask<bool> SuperMenuText::confirmSelection(UiFlow& ui, int selectionIdx)
{
    if (!extraOpts_.confirmation_)
    {
        co_return true;
    }

    auto confirm = std::make_unique<MenuText>();
    confirm->setStrings({ "確認", "取消" });
    confirm->setFontSize(fontSize_);
    confirm->setHaveBox(true);
    confirm->arrange(150, 350, 150, 0);
    if (co_await ui.choose(*confirm) == 0)
    {
        co_return true;
    }

    selections_->forceActiveChild(selectionIdx);
    selections_->setResult(-1);
    co_return false;
}

Widget::PointerResult SuperMenuText::onPointerEvent(const PointerEvent& event)
{
    if (event.phase == PointerPhase::Wheel && event.wheel.y != 0)
    {
        activate(ui::co_invoke(
            [this, direction = event.wheel.y > 0 ? -1 : 1](UiFlow) -> UiTask<void>
            {
                flipPage(direction);
                co_return;
            }));
        return PointerResult::Handled;
    }
    return Widget::onPointerEvent(event);
}

void SuperMenuText::setActiveItems(const std::vector<int>& itemIndices, bool forceFirstActive)
{
    activeIndices_ = itemIndices;
    auto visibleItems = buildVisibleMenuItems(items_, extraOpts_, activeIndices_);
    selections_->setStrings(visibleItems.displays, visibleItems.colors, visibleItems.outlines, visibleItems.animates, visibleItems.thicknesses);
    for (int i = 0; i < selections_->getChildCount(); ++i)
    {
        onClick(*selections_->getChild(i), [this, index = activeIndices_.at(i)](UiFlow ui)
            {
                return consumeSelectionResult(std::move(ui), index);
            });
    }

    if (forceFirstActive && !visibleItems.displays.empty())
    {
        selections_->forceActiveChild(0);
    }
}

void SuperMenuText::applyCurrentPage(bool forceFirstActive)
{
    const int startIdx = currentPage_ * itemsPerPage_;
    const int endIdx = std::min(static_cast<int>(searchResultIndices_.size()), startIdx + itemsPerPage_);
    std::vector<int> pageIndices;
    pageIndices.reserve(std::max(0, endIdx - startIdx));
    for (int i = startIdx; i < endIdx; ++i)
    {
        pageIndices.push_back(searchResultIndices_[i]);
    }
    setActiveItems(pageIndices, forceFirstActive);
    updateNavigationButtons();
}

void SuperMenuText::setSelectedItem(int index)
{
    assert(index >= 0 && index < static_cast<int>(items_.size()));
    currentPage_ = index / itemsPerPage_;
    applyCurrentPage(false);
    selections_->forceActiveChild(index % itemsPerPage_);
}

void SuperMenuText::onEvent(EngineEvent& event)
{
    if (inputBox_ && event.type == EVENT_KEY_DOWN && event.key.key == K_BACKSPACE)
    {
        inputBox_->onEvent(event);
    }
    int selectionIdx = selections_->getActiveChildIndex();
    if (selectionIdx >= 0 && selectionIdx < activeIndices_.size())
    {
        int idx = activeIndices_[selectionIdx];
        for (auto& doc : drawableDocs_)
        {
            DrawableItemContext context;
            context.itemIndex = idx;
            doc->updateScreenWithContext(context);
        }
    }
    else
    {
        for (auto& doc : drawableDocs_)
        {
            doc->updateScreenWithContext({ });
        }
    }

    return;
}

void SuperMenuText::refreshSearch()
{
    if (!inputBox_)
        return;
    const auto query = Font::getInstance()->T2S(inputBox_->getText());
    if (query == appliedQuery_)
        return;
    appliedQuery_ = query;
    if (query.empty())
    {
        defaultPage();
    }
    else
    {
        search(query);
    }
}
