#include "UiTestSupport.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>

#if defined(_MSC_VER) && defined(_M_X64)
#include <coroutine>
#include <cstdint>
#endif

using namespace std::chrono_literals;
using namespace UiTests;

#if defined(_MSC_VER) && defined(_M_X64)
TEST_CASE("UI coroutine frame has default new alignment on MSVC x64", "[ui][coroutine][session]")
{
    struct FrameAddress
    {
        bool await_ready() const noexcept { return false; }
        bool await_suspend(std::coroutine_handle<> self) noexcept
        {
            address = reinterpret_cast<std::uintptr_t>(self.address());
            return false;
        }
        std::uintptr_t await_resume() const noexcept { return address; }
        std::uintptr_t address{};
    };

    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    const auto application = []() -> UiTask<void>
    {
        const auto address = co_await FrameAddress{};
        CHECK(address % __STDCPP_DEFAULT_NEW_ALIGNMENT__ == 0);
    };
    runUi(session, application(), waitForShutdown(ui));
}
#endif

TEST_CASE("Session joins both workflows before returning or propagating failure", "[ui][coroutine][session]")
{
    enum class Finish
    {
        Application,
        ApplicationFailure,
        SystemFailure,
        SystemReturn,
        FrameFailure
    };
    Finish finish{ };
    std::string expectedError;
    SECTION("Application completes")
    {
        finish = Finish::Application;
    }
    SECTION("Application fails")
    {
        finish = Finish::ApplicationFailure;
        expectedError = "application failed";
    }
    SECTION("System workflow fails")
    {
        finish = Finish::SystemFailure;
        expectedError = "system failed";
    }
    SECTION("System workflow completes")
    {
        finish = Finish::SystemReturn;
    }
    SECTION("Platform frame fails")
    {
        finish = Finish::FrameFailure;
        expectedError = "frame failed";
    }

    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView view(memory, "application");
    bool applicationDestroyed{ };
    bool systemDestroyed{ };
    memory.onPresent = [&]
    {
        if (finish == Finish::FrameFailure)
        {
            throw std::runtime_error("frame failed");
        }
    };
    auto application = [&]() -> UiTask<void>
    {
        UiScopeExit cleanup(
            [&]
            {
                applicationDestroyed = true;
            });
        auto screen = ui.open(view);
        if (finish == Finish::Application || finish == Finish::ApplicationFailure)
        {
            co_await ui.nextAnimationTick();
            if (finish == Finish::ApplicationFailure)
            {
                throw std::runtime_error("application failed");
            }
        }
        else
        {
            co_await ui.delay(1h);
        }
    };
    auto system = [&]() -> UiTask<void>
    {
        UiScopeExit cleanup(
            [&]
            {
                systemDestroyed = true;
            });
        if (finish == Finish::SystemFailure || finish == Finish::SystemReturn)
        {
            co_await ui.nextAnimationTick();
            if (finish == Finish::SystemFailure)
            {
                throw std::runtime_error("system failed");
            }
        }
        else
        {
            co_await waitForShutdown(ui);
        }
    };
    if (expectedError.empty())
    {
        runUi(session, application(), system());
    }
    else
    {
        CHECK_THROWS_WITH(runUi(session, application(), system()), expectedError);
    }
    CHECK(applicationDestroyed);
    CHECK(systemDestroyed);
    CHECK(session.inputOwner() == nullptr);
}

TEST_CASE("SDL termination before the first tick unwinds deferred UI work", "[ui][coroutine][lifetime]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    int started{ }, destroyed{ };
    auto application = [&]() -> UiTask<void>
    {
        ++started;
        UiScopeExit cleanup([&]
            {
                ++destroyed;
            });
        co_await UiLoop::current().delay(1h);
    };
    session.start(application(), application());
    CHECK(started == 0);
    session.stop();
    CHECK(started == 2);
    CHECK(destroyed == 2);
    CHECK(memory.frames == 0);
}

TEST_CASE("SDL input batches let posted actions run between events", "[ui][coroutine][input]")
{
    MemoryUi memory;
    auto driver = memory.driver();
    int pending = 2;
    bool actionCompleted{ };
    driver.inputPending = [&]
    {
        return pending != 0;
    };
    driver.dispatchInput = [&](UiSession&, Widget*, bool, std::uint64_t)
    {
        if (pending == 2)
        {
            boost::asio::post(UiLoop::current().executor(), [&]
                {
                    actionCompleted = true;
                });
        }
        else if (pending == 1)
        {
            CHECK(actionCompleted);
            CHECK(memory.frames == 0);
        }
        if (pending)
        {
            --pending;
        }
    };
    UiSession session(std::move(driver), 1ms);
    auto application = [&]() -> UiTask<void>
    {
        co_await UiLoop::current().nextAnimationTick();
    };
    runUi(session, application(), application());
    CHECK(pending == 0);
}
