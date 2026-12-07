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

Color topicColor(ChessGlossaryTopic topic)
{
    const auto* term = std::get_if<ChessTerm>(&topic);
    return term ? termColor(*term) : context;
}

ChessInfoCardContent topicInfo(ChessGlossaryTopic topic)
{
    if (const auto* term = std::get_if<ChessTerm>(&topic))
    {
        const auto& definition = chessTermDefinition(*term);
        return {std::string(definition.label), std::string(definition.description), termColor(*term)};
    }
    const int frames = std::get<ChessDurationLink>(topic).frames;
    return {BattleTerms::formatBattleSeconds(frames),
        std::format("{}（每秒 {} 幀）", BattleTerms::formatBattleFrames(frames), BattleTerms::battleTicksPerSecond)};
}

struct DefinitionCard
{
    static constexpr int rowHeight = Type::body + 6;
    ChessInfoCardContent content;
    std::vector<std::string> rows;
    UiRect frame;

    DefinitionCard(ChessInfoCardContent selected, UiRect anchor) : content(std::move(selected))
    {
        constexpr int width = 360;
        rows = wrapLines(content.description,
            (width - 2 * Spacing::gutter) * 2 / Type::body, DisplayTextWrapping::Prose);
        int bodyHeight = 0;
        for (std::size_t i = 0; i < rows.size(); ++i)
        {
            if (rows[i].empty())
                bodyHeight += Spacing::gap;
            else
                bodyHeight += (i + 1 == rows.size()) ? Type::body : rowHeight;
        }
        if (bodyHeight == 0) bodyHeight = Type::body;
        frame = UiGeometry::placeNear(anchor,
            {width, 2 * Spacing::gutter + Type::sectionTitle + Spacing::gap + bodyHeight},
            {Spacing::gutter, Spacing::gutter, 1280 - 2 * Spacing::gutter, 720 - 2 * Spacing::gutter});
    }

    void draw() const
    {
        tooltipSurface(frame);
        const int x = frame.x + Spacing::gutter;
        int y = frame.y + Spacing::gutter;
        auto* font = Font::getInstance();
        font->draw(content.title, Type::sectionTitle, x, y, content.titleColor);
        y += Type::sectionTitle + Spacing::gap;
        for (const auto& row : rows)
        {
            if (!row.empty())
                font->draw(row, Type::body, x, y, ink);
            y += row.empty() ? Spacing::gap : rowHeight;
        }
    }
};

class GlossaryView : public UiScreen<int>
{
public:
    GlossaryView(ChessInfoCardContent content, UiRect anchor, bool keyboard) : card_(std::move(content), anchor)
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
        const auto accent = topicColor(term.topic);
        drawRun(text.substr(term.start, term.end - term.start), accent);
        const int bottom = y + line.fontSize;
        for (int dot = start + 1; dot < left - 2; dot += 5)
            renderer->drawLine(accent, {float(dot), float(bottom)}, {float(dot + 2), float(bottom)});
        marks.push_back({term.topic, {start, y, left - start, line.fontSize + 1},
            static_cast<int>(line.sourceRow), static_cast<int>(line.sourceOffset + term.start)});
        cursor = term.end;
    }
    drawRun(text.substr(cursor), color);
    return marks;
}

bool drawChessTermPreview(std::span<const ChessTermTarget> targets, const Widget* target)
{
    const auto found = std::ranges::find(targets, target, &ChessTermTarget::control);
    if (found == targets.end()) return false;
    drawChessGlossaryPreview(found->topic, found->control->bounds());
    return true;
}

void drawChessGlossaryPreview(ChessGlossaryTopic topic, UiRect anchor)
{
    DefinitionCard(topicInfo(topic), anchor).draw();
}

void drawChessTermFocus(const UiRegion& control)
{
    if (!control.hasKeyboardFocus()) return;
    const auto frame = control.bounds();
    UIRenderer::getInstance()->drawRoundedRect(ChessUiStyle::focusLine, frame.x - 1, frame.y - 1, frame.w + 2, frame.h + 2, 3);
}

UiAction chessInfoPopoverAction(const Widget& owner, UiRect anchor, ChessInfoCardContent content)
{
    return [&owner, anchor, content = std::move(content)](UiFlow ui) -> UiTask<void>
    {
        // Preserve the underlying inspector's page, scroll offset, and focus; the overlay only captures input.
        GlossaryView view(content, anchor, owner.hasKeyboardFocus());
        co_await ui.run(view);
    };
}

UiAction chessGlossaryAction(const Widget& owner, UiRect anchor, ChessGlossaryTopic topic)
{
    return chessInfoPopoverAction(owner, anchor, topicInfo(topic));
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
