#include "ChessUiStyle.h"
#include "UiDiagnostics.h"
#include <format>

void UiDiagnostics::draw()
{
    if (!enabled_)
    {
        return;
    }
    const auto state = snapshot();
    auto* renderer = UIRenderer::getInstance();
    constexpr Color selectedColor{ 240, 190, 70, 255 };
    constexpr Color focusColor{ 90, 210, 235, 255 };
    constexpr Color captureColor{ 230, 110, 210, 255 };
    constexpr Color textColor{ 236, 232, 214, 255 };
    constexpr Color quietColor{ 183, 179, 166, 255 };
    const auto selected = std::ranges::find(state.controls, selected_, &Control::path);
    renderer->fillRoundedRect({ 20, 20, 24, 235 }, 540, 12, 728, 696, 6);
    renderer->pushClip({ 548, 20, 712, 680 });
    int y = 22;
    auto line = [&](const std::string& text, Color color = KysChess::ChessUiStyle::ink)
    {
        Font::getInstance()->draw(text, 14, 552, y, color);
        y += 20;
    };
    line("UI inspector  F10: close  Ctrl+PgUp/PgDn: select  F9: bounds");
    line("Yellow: selected   Cyan: focus   Magenta: pointer capture", quietColor);
    line("Owner: " + state.owner);
    line(std::string("Interactive: ") + (state.gate == UiInputGate::Ready ? "yes" : "no") + " | " + gateName(state.gate));
    line("Focus: " + state.focus, focusColor);
    line("Capture: " + state.capture, captureColor);
    if (state.pointer)
    {
        line(std::format("Pointer: {} id={} button={}", state.pointer->source == PointerSource::Mouse ? "mouse" : "touch", state.pointer->pointerId, state.pointer->button));
    }
    line("Hit: " + state.hit);
    line("Presentations: back -> front", quietColor);
    for (const auto& presentation : state.presentations)
    {
        line(presentation.path);
        std::string action = "no action scope";
        if (presentation.busy)
        {
            action = "action active";
        }
        else if (presentation.actionWaiting)
        {
            action = "waiting for action";
        }
        line(std::format("  {} {} | {} | {} | hover={} | {}",
            presentation.system ? "system" : "content", presentation.modal ? "modal" : "passive",
            presentation.presented ? "presented" : "NOT presented",
            action, presentation.hover, gateName(presentation.gate)));
    }
    // 保留底部給所選屬性與最近決策；樹隨選取位置捲動。
    const int rows = std::clamp((690 - y - 220) / 20, 1, 8);
    const int selectedIndex = selected == state.controls.end() ? 0 : int(selected - state.controls.begin());
    const int begin = std::clamp(selectedIndex - rows / 2, 0, std::max(0, int(state.controls.size()) - rows));
    line(std::format("Widget tree  {} controls", state.controls.size()), quietColor);
    for (int i = begin; i < std::min(begin + rows, int(state.controls.size())); ++i)
    {
        const auto& control = state.controls[i];
        std::string label = control.path;
        if (control.path.contains('/'))
        {
            label += " : " + control.type;
        }
        line((control.path == selected_ ? "> " : "  ") + label,
            control.path == selected_ ? selectedColor : textColor);
    }
    if (selected != state.controls.end())
    {
        const auto frame = selected->bounds;
        line(std::format("Selected: ({}, {}) {}x{} visible={} enabled={} ancestors={}", frame.x, frame.y, frame.w, frame.h,
                 selected->visible, selected->enabled, selected->ancestorsAvailable),
            selectedColor);
        line("Actions: " + (selected->actions.empty() ? std::string("none") : selected->actions));
        const auto separator = selected_.rfind('/');
        line("Ancestors: " + (separator == std::string::npos ? std::string("none (presentation root)") : selected_.substr(0, separator)), quietColor);
    }
    else
    {
        line("No selection. Ctrl+PgDn selects the first widget.", quietColor);
    }
    line(std::format("Recent decisions ({}/64)", trace_.size()), quietColor);
    const auto traceBegin = trace_.size() > 5 ? trace_.size() - 5 : 0;
    for (std::size_t i = traceBegin; i < trace_.size(); ++i)
    {
        const auto& entry = trace_[i];
        std::string reason = decisionName(entry.decision);
        if (entry.gate != UiInputGate::Ready)
        {
            reason += std::string(": ") + gateName(entry.gate);
        }
        line(reason + " | " + entry.target);
    }
    renderer->popClip();
    if (!showBounds_)
    {
        return;
    }
    for (const auto& control : state.controls)
    {
        const auto frame = control.bounds;
        const auto outline = [&](Color color, int inset)
        {
            renderer->drawRoundedRect(color, frame.x + inset, frame.y + inset,
                std::max(0, frame.w - inset * 2), std::max(0, frame.h - inset * 2), 1);
        };
        if (control.path == selected_)
        {
            outline(selectedColor, 0);
        }
        if (control.focused)
        {
            outline(focusColor, 2);
        }
        if (control.captured)
        {
            outline(captureColor, 4);
        }
    }
}
