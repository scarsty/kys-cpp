#include "ChessGlossaryUi.h"

#include "UiFlow.h"
#include "UiGeometry.h"

namespace KysChess
{
namespace
{
using namespace ChessUiStyle;

Color termColor(ChessTerm term)
{
    using enum ChessTerm;
    switch (term)
    {
    case PhysicalDamage:
    case SkillDamage: return gold;
    case DamageOverTime:
    case PoisonDamage:
    case BleedDamage:
    case Stun: return negative;
    case EffectDamage:
    case PureDamage:
    case ExecuteDamage:
    case Afterimage: return exclusive;
    case Block:
    case Dodge:
    case MeleeGuard:
    case Shield:
    case StatusShield:
    case StaggerShield:
    case Lifesteal: return positive;
    default: return context;
    }
}

struct DefinitionCard
{
    static constexpr int rowHeight = Type::body + 6;
    ChessTerm term;
    std::vector<std::string> rows;
    UiRect frame;

    DefinitionCard(ChessTerm selected, UiRect anchor) : term(selected)
    {
        constexpr int width = 360;
        rows = wrapDisplayText(std::string(chessTermDefinition(term).description),
            (width - 2 * Spacing::gutter) * 2 / Type::body, true, DisplayTextWrapping::Prose);
        frame = UiGeometry::placeNear(anchor,
            {width, 2 * Spacing::gutter + Type::sectionTitle + Spacing::gap + Type::body
                + (static_cast<int>(rows.size()) - 1) * rowHeight},
            {Spacing::gutter, Spacing::gutter, 1280 - 2 * Spacing::gutter, 720 - 2 * Spacing::gutter});
    }

    void draw() const
    {
        tooltipSurface(frame);
        const int x = frame.x + Spacing::gutter;
        int y = frame.y + Spacing::gutter;
        auto* font = Font::getInstance();
        font->draw(std::string(chessTermDefinition(term).label), Type::sectionTitle, x, y, termColor(term));
        y += Type::sectionTitle + Spacing::gap;
        for (const auto& row : rows)
        {
            font->draw(row, Type::body, x, y, ink);
            y += rowHeight;
        }
    }
};

class GlossaryView : public UiScreen<int>
{
public:
    GlossaryView(ChessTerm term, UiRect anchor, bool keyboard) : card_(term, anchor)
    {
        setBackgroundPolicy(UiBackground::PreviousScreen);
        setKeyboardFocusMode(keyboard);
        addChild<UiCanvasRegion>()->onClick(resultAction(0));
        const auto frame = card_.frame;
        close_ = addChild<UiRegion>(UiRect{frame.x + frame.w - 48, frame.y + 4, 44, 44});
        close_->onClick(resultAction(0));
        onBack(resultAction(0));
        close_->focus();
    }

private:
    void draw() override
    {
        card_.draw();
        auto style = close_->interaction();
        style.quiet = true;
        controlButton(close_->bounds(), {}, Type::body, style, Icon::Close, ink, 18, muted);
    }

    DefinitionCard card_;
    UiRegion* close_{};
};
}

std::vector<ChessTermMark> drawChessTermLine(const PanelTextPhysicalLine& line, int x, int y, Color color)
{
    auto* font = Font::getInstance();
    if (line.terms.empty())
    {
        font->draw(line.text, line.fontSize, x, y, color);
        return {};
    }
    std::vector<ChessTermMark> marks;
    auto* renderer = UIRenderer::getInstance();
    const std::string_view text = line.text;
    std::size_t cursor{};
    int left = x;
    const auto drawRun = [&](std::string_view run, Color tone)
    {
        if (!run.empty())
        {
            renderer->drawText(std::string(run), line.fontSize, left, y, tone, 255, true);
            left += displayTextAdvance(run, line.fontSize);
        }
    };
    for (const auto& term : line.terms)
    {
        drawRun(text.substr(cursor, term.start - cursor), color);
        const int start = left;
        const auto accent = termColor(term.term);
        drawRun(text.substr(term.start, term.end - term.start), accent);
        const int bottom = y + line.fontSize;
        for (int dot = start + 1; dot < left - 2; dot += 5)
            renderer->drawLine(accent, {float(dot), float(bottom)}, {float(dot + 2), float(bottom)});
        marks.push_back({term.term, {start, y, left - start, line.fontSize + 1}});
        cursor = term.end;
    }
    drawRun(text.substr(cursor), color);
    return marks;
}

bool drawChessTermPreview(std::span<const ChessTermTarget> targets, const Widget* target)
{
    const auto found = std::ranges::find(targets, target, &ChessTermTarget::control);
    if (found == targets.end()) return false;
    DefinitionCard(found->term, found->control->bounds()).draw();
    return true;
}

void drawChessTermFocus(const UiRegion& control)
{
    if (!control.hasKeyboardFocus()) return;
    const auto frame = control.bounds();
    UIRenderer::getInstance()->drawRoundedRect(ChessUiStyle::focusLine, frame.x - 1, frame.y - 1, frame.w + 2, frame.h + 2, 3);
}

UiAction chessGlossaryAction(const Widget& owner, UiRect anchor, ChessTerm term)
{
    return [&owner, anchor, term](UiFlow ui) -> UiTask<void>
    {
        // Preserve the underlying inspector's page, scroll offset, and focus; the glossary overlay only captures input.
        GlossaryView view(term, anchor, owner.hasKeyboardFocus());
        co_await ui.run(view);
    };
}

void ChessGlossaryScrollArea::addTerm(UiRegion& control, UiAction action)
{
    control.onClick(action);
    control.setPointerClick(false);
    targets_.push_back({&control, std::move(action)});
}

bool ChessGlossaryScrollArea::onNavigate(UiNavigation navigation)
{
    if (UiScrollArea::onNavigate(navigation)) return true;
    if (navigation.action != UiNavigation::Next && navigation.action != UiNavigation::Previous && !navigation.dy())
        return false;
    const int step = navigation.step();
    int index = focusedIndex();
    if (index < 0 && step < 0) index = getChildCount();
    for (index += step; index >= 0 && index < getChildCount(); index += step)
    {
        auto* target = getChild(index);
        if (target->getVisible() && target->enabled())
        {
            target->focus();
            return true;
        }
    }
    focusChild(-1);
    return false;
}

bool ChessGlossaryScrollArea::onTap(UiPoint start, UiPoint end, const PointerEvent&)
{
    const auto viewport = state().viewport();
    const auto scroll = offset();
    const auto toView = [&](UiPoint point)
    {
        return UiPoint{point.x - scroll.x + viewport.x, point.y - scroll.y + viewport.y};
    };
    const auto pressed = toView(start);
    const auto released = toView(end);
    for (const auto& target : targets_)
    {
        if (target.control->bounds().contains(pressed) && target.control->bounds().contains(released))
        {
            target.control->focus();
            activate(target.action);
            return false;
        }
    }
    return true;
}
}
