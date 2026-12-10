#ifndef KYS_SRC_TEXT_INPUT_STATE_H
#define KYS_SRC_TEXT_INPUT_STATE_H

#include "DisplayText.h"
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_keycode.h>
#include <array>

// Single-line append input; pre-edit and committed text are stored separately without cursor movement or grapheme cluster handling.
struct TextInputState
{
    std::string composition;
    std::size_t cursor{ };
    std::size_t selectionEnd{ };

    enum class Change
    {
        Ignored,
        Editing,
        Committed
    };

    Change handle(std::string& committed, const SDL_Event& event)
    {
        if (event.type == SDL_EVENT_TEXT_EDITING)
        {
            ended_ = ended_ || (!composition.empty() && !*event.edit.text);
            composition = event.edit.text;
            // SDL 3 start/length are character counts; -1 means no position was provided.
            cursor = byteOffset(composition, event.edit.start < 0 ? int(composition.size()) : event.edit.start);
            selectionEnd = byteOffset(composition, std::max(0, event.edit.length), cursor);
            return Change::Editing;
        }
        if (event.type == SDL_EVENT_TEXT_INPUT)
        {
            ended_ = ended_ || !composition.empty();
            composition.clear();
            cursor = selectionEnd = 0;
            committed += event.text.text;
            return *event.text.text ? Change::Committed : Change::Editing;
        }
        if (event.type != SDL_EVENT_KEY_DOWN && event.type != SDL_EVENT_KEY_UP)
        {
            return Change::Ignored;
        }

        const auto found = std::ranges::find(keys_, event.key.key);
        if (found == keys_.end())
        {
            return composition.empty() ? Change::Ignored : Change::Editing;
        }
        const auto index = found - keys_.begin();
        if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat)
        {
            ended_ = false;
            suppressed_[index] = !composition.empty();
        }
        const bool suppress = !composition.empty() || suppressed_[index] || ended_;
        if (event.type == SDL_EVENT_KEY_UP)
        {
            suppressed_[index] = false;
        }
        if (suppress)
        {
            return Change::Editing;
        }
        if (event.key.key == SDLK_SPACE)
        {
            return Change::Editing;
        }
        if (event.key.key == SDLK_BACKSPACE && event.type == SDL_EVENT_KEY_DOWN)
        {
            if (committed.empty())
            {
                return Change::Editing;
            }
            auto last = committed.size() - 1;
            while (last > 0 && (static_cast<unsigned char>(committed[last]) & 0xC0) == 0x80)
            {
                --last;
            }
            committed.erase(last);
            return Change::Committed;
        }
        return Change::Ignored;
    }

    void reset() { *this = { }; }

private:
    static std::size_t byteOffset(std::string_view text, int characters, std::size_t offset = 0)
    {
        while (characters-- > 0 && offset < text.size())
        {
            offset += KysChess::utf8DisplayTextCharacterLength(static_cast<unsigned char>(text[offset]));
        }
        return offset;
    }

    static constexpr std::array<SDL_Keycode, 4> keys_{ SDLK_RETURN, SDLK_SPACE, SDLK_ESCAPE, SDLK_BACKSPACE };
    std::array<bool, keys_.size()> suppressed_{ };
    // Windows IME may swallow key-down, leaving only a key-up after a commit/clear event.
    bool ended_{ };
};

#endif // KYS_SRC_TEXT_INPUT_STATE_H
