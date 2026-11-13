#include "TextInputState.h"
#include "UiRegion.h"
#include "UiTestSupport.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

using namespace UiTests;
using namespace std::chrono_literals;

namespace
{
SDL_Event key(SDL_Keycode code, bool down)
{
    SDL_Event event{ };
    event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    event.key.key = code;
    return event;
}

SDL_Event editing(const char* text, int start = 0, int length = 0)
{
    SDL_Event event{ };
    event.type = SDL_EVENT_TEXT_EDITING;
    event.edit.text = text;
    event.edit.start = start;
    event.edit.length = length;
    return event;
}

SDL_Event commit(const char* text)
{
    SDL_Event event{ };
    event.type = SDL_EVENT_TEXT_INPUT;
    event.text.text = text;
    return event;
}

// 與 TextInput 共用編輯狀態及通知規則，無需字型、紋理或遊戲資源。
struct Editable : Widget
{
    TextInputState editing;
    std::string text;
    int ends{ };

    std::optional<SDL_Rect> textInputArea() const override { return bounds(); }

    void onTextInputEnded() override
    {
        editing.reset();
        ++ends;
    }

    bool onEvent(EngineEvent& event) override
    {
        const auto change = editing.handle(text, event);
        if (change == TextInputState::Change::Committed)
        {
            notifyValueChanged();
        }
        return change != TextInputState::Change::Ignored;
    }
};
}    //namespace

TEST_CASE("Backspace removes one UTF-8 code point", "[ui][text-input]")
{
    auto character = GENERATE(std::string("A"), std::string("é"), std::string("漢"), std::string("😀"));
    TextInputState state;
    std::string text = "前Aé😀" + character;
    CHECK(state.handle(text, key(SDLK_BACKSPACE, true)) == TextInputState::Change::Committed);
    CHECK(text == "前Aé😀");
    for (const auto& expected : { "前Aé", "前A", "前", "" })
    {
        CHECK(state.handle(text, key(SDLK_BACKSPACE, true)) == TextInputState::Change::Committed);
        CHECK(text == expected);
    }
    CHECK(state.handle(text, key(SDLK_BACKSPACE, true)) == TextInputState::Change::Editing);
    CHECK(text.empty());
}

TEST_CASE("Composition replaces preedit and commits once using SDL character offsets", "[ui][text-input]")
{
    TextInputState state;
    std::string text = "原文";
    CHECK(state.handle(text, editing("ni")) == TextInputState::Change::Editing);
    CHECK(state.handle(text, editing("Aé中😀", 2, 2)) == TextInputState::Change::Editing);
    CHECK(state.composition == "Aé中😀");
    CHECK(state.cursor == 3);
    CHECK(state.selectionEnd == 10);
    CHECK(text == "原文");
    state.handle(text, editing("新", -1, -1));
    CHECK(state.cursor == 3);
    CHECK(state.selectionEnd == 3);
    CHECK(state.handle(text, commit("新")) == TextInputState::Change::Committed);
    CHECK(text == "原文新");
    CHECK(state.composition.empty());
    CHECK(state.handle(text, editing("")) == TextInputState::Change::Editing);
    CHECK(text == "原文新");
    CHECK(state.handle(text, commit("")) == TextInputState::Change::Editing);
    state.handle(text, editing("取消"));
    state.handle(text, editing(""));
    CHECK(text == "原文新");
    CHECK(state.composition.empty());
    state.handle(text, editing("未完成"));
    state.reset();
    CHECK(state.composition.empty());
    CHECK(state.cursor == 0);
}

TEST_CASE("IME keys cannot delete committed text or activate a dialog on release", "[ui][text-input][interactions]")
{
    const auto code = GENERATE(SDLK_RETURN, SDLK_SPACE, SDLK_ESCAPE, SDLK_BACKSPACE);
    const bool downDelivered = GENERATE(true, false);
    TextInputState state;
    std::string text = "保留";
    state.handle(text, editing("候選"));
    if (downDelivered)
    {
        CHECK(state.handle(text, key(code, true)) == TextInputState::Change::Editing);
    }
    if (code == SDLK_RETURN || code == SDLK_SPACE)
    {
        state.handle(text, commit("字"));
    }
    else
    {
        state.handle(text, editing(""));
    }
    CHECK(state.handle(text, key(code, false)) == TextInputState::Change::Editing);
    CHECK(text == (code == SDLK_RETURN || code == SDLK_SPACE ? "保留字" : "保留"));
    state.handle(text, key(SDLK_RETURN, true));
    CHECK(state.handle(text, key(SDLK_RETURN, false)) == TextInputState::Change::Ignored);
}

TEST_CASE("Text notifications, composition confirmation and session reset follow focused routing", "[ui][text-input][session]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);

    struct Screen : TestView
    {
        using TestView::TestView;
        int changes{ };

        void onValueChanged() override { ++changes; }
    } screen(memory, "text");
    screen.onBack(screen.resultAction(-1));

    auto* input = screen.addChild<Editable>();
    input->setSize(300, 24).focus();
    auto* button = input->addChild<UiRegion>();
    screen.onClick(*button, screen.resultAction(42));
    button->focus();
    int stage{ };
    memory.onInput = [&](Widget& target)
    {
        if (stage++ == 0)
        {
            REQUIRE(input->textInputActive());
            auto event = editing("ni");
            target.dispatchTextEvent(event);
            event = key(SDLK_BACKSPACE, true);
            target.dispatchInput(event);
            CHECK(screen.changes == 0);
            event = key(SDLK_ESCAPE, true);
            target.dispatchInput(event);
            event = editing("");
            target.dispatchTextEvent(event);
            event = key(SDLK_ESCAPE, false);
            target.dispatchInput(event);
            event = editing("ni");
            target.dispatchTextEvent(event);
            event = key(SDLK_RETURN, true);
            target.dispatchInput(event);
            event = commit("你");
            target.dispatchTextEvent(event);
            event = key(SDLK_RETURN, false);
            target.dispatchInput(event);
            CHECK(screen.confirms == 0);
            CHECK(screen.changes == 1);
            CHECK(input->text == "你");
            event = editing("繼續");
            target.dispatchTextEvent(event);
            input->setVisible(false);
        }
        else if (stage == 2)
        {
            CHECK_FALSE(input->textInputActive());
            CHECK(input->editing.composition.empty());
            input->setVisible(true).focus();
        }
        else
        {
            CHECK(input->textInputActive());
            auto event = key(SDLK_RETURN, true);
            target.dispatchInput(event);
            event = key(SDLK_RETURN, false);
            target.dispatchInput(event);
        }
    };
    auto application = [&]() -> UiTask<void>
    {
        CHECK(co_await ui.run(screen) == 42);
        CHECK_FALSE(input->textInputActive());
        CHECK(input->editing.composition.empty());
        CHECK(input->ends == 2);
        // 重開相同畫面不保留上次的預編輯。
        stage = 2;
        CHECK(co_await ui.run(screen) == 42);
    };
    runUi(session, application(), waitForShutdown(ui));
}

TEST_CASE("Removing the focused text input ends its session before destruction", "[ui][text-input][lifetime]")
{
    MemoryUi memory;
    UiSession session(memory.driver(), 1ms);
    UiFlow ui(session);
    TestView screen(memory, "text removal");
    auto* input = screen.addChild<Editable>();
    input->focus();
    memory.onInput = [&](Widget&)
    {
        screen.activate([&]
            {
                CHECK_FALSE(input->textInputActive());
                screen.removeChild(*input);
                return screen.complete(1);
            });
    };
    auto application = [&]() -> UiTask<void>
    {
        CHECK(co_await ui.run(screen) == 1);
    };
    runUi(session, application(), waitForShutdown(ui));
}
