#ifndef KYS_TESTS_UI_TEST_SUPPORT_H
#define KYS_TESTS_UI_TEST_SUPPORT_H

#include "UiFlow.h"
#include "UiTestDriver.h"
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

namespace UiTests
{
inline UiTask<void> waitForShutdown(UiFlow& ui)
{
    for (;;)
    {
        co_await ui.nextAnimationTick();
    }
}

struct MemoryUi
{
    int frames{ };
    int dismissals{ };
    std::vector<std::string> drawn;
    std::function<void()> onPresent = []
    {
    };
    std::function<void(Widget&)> onInput = [](Widget&)
    {
    };

    UiSession::Driver driver()
    {
        return {
            .present =
                [this]
            {
                if (++frames > 100)
                {
                    throw std::runtime_error("UI did not finish");
                }
                onPresent();
            },
            .drawScrim = []
            {
            },
            .modalDismissed = [this]
            {
                ++dismissals;
            },
            .dispatchInput = [this](UiSession&, Widget* view, bool interactive, std::uint64_t)
            {
                if (interactive)
                {
                    onInput(*view);
                }
            },
            .inputPending = []
            {
                return false;
            },
            .inputTime = []
            {
                return std::uint64_t{ };
            },
        };
    }
};

class TestView : public UiScreen<int>
{
public:
    TestView(MemoryUi& memory, std::string name) : memory_(memory), name_(std::move(name))
    {
        setBackgroundPolicy(UiBackground::PreviousScreen);
        onClick([this](UiFlow)
            {
                ++confirms;
                return complete(42);
            });
    }

    bool answer(int value) { return completeFromInput(value); }

    void draw() override
    {
        memory_.drawn.push_back(name_);
    }

    PointerResult onPointerEvent(const PointerEvent& event) override
    {
        if (event.phase != PointerPhase::Cancel)
        {
            return PointerResult::Ignored;
        }
        ++pointerCancels;
        return PointerResult::Handled;
    }

    int pointerCancels{ };
    int confirms{ };

private:
    MemoryUi& memory_;
    std::string name_;
};
}    // namespace UiTests

#endif // KYS_TESTS_UI_TEST_SUPPORT_H
