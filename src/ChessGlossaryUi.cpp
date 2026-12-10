#include "ChessGlossaryUi.h"

#include "UiControls.h"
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
    UiRect frame;
    std::vector<ChessTermMark> marks;
    UIRenderer::Drawing drawing;

    DefinitionCard(const ChessInfoCardContent& content, UiRect anchor,
        std::span<const ChessGlossaryTopic> visited = {}, bool closable = false, bool hasBack = false)
    {
        constexpr int width = 360;
        auto rows = content.rows;
        if (!content.description.empty())
            rows.insert(rows.begin(), {.text = content.description, .spacingAfter = 5,
                .wrapping = DisplayTextWrapping::Prose});
        for (auto& row : rows)
        {
            if (row.terms.empty()) row.terms = chessEffectTerms(row.text);
            std::erase_if(row.terms, [&](const auto& term) { return std::ranges::contains(visited, term.topic); });
        }
        const auto body = layoutPanelText(rows, width - 2 * Spacing::gutter, Type::body, true);
        const int bodyOffset = body.lines.empty() ? 0 : Spacing::gap + body.height;
        frame = UiGeometry::placeNear(anchor,
            {width, 2 * Spacing::gutter + Type::sectionTitle + bodyOffset},
            {Spacing::gutter, Spacing::gutter, 1280 - 2 * Spacing::gutter, 720 - 2 * Spacing::gutter});

        auto recording = UIRenderer::getInstance()->record(drawing);
        tooltipSurface(frame);
        const int x = frame.x + Spacing::gutter;
        const int y = frame.y + Spacing::gutter;
        const int leftInset = hasBack ? 36 : 0;
        const int rightReserve = closable ? 48 : Spacing::gutter;
        label(content.title, Type::sectionTitle, x + leftInset, y, content.titleColor,
            width - Spacing::gutter - leftInset - rightReserve);
        for (const auto& row : body.lines)
        {
            auto links = drawChessTermLine(row, x + row.indentPixels, y + Type::sectionTitle + Spacing::gap + row.y,
                panelTextColor(row.tone));
            marks.insert(marks.end(), links.begin(), links.end());
        }
    }

    void draw() const { UIRenderer::getInstance()->draw(drawing); }
};

class GlossaryView : public UiScreen<int>
{
public:
    GlossaryView(const ChessInfoCardContent& content, UiRect anchor, bool keyboard,
        const std::vector<ChessGlossaryTopic>& visited) : anchor_(anchor)
    {
        setBackgroundPolicy(UiBackground::PreviousScreen);
        setKeyboardFocusMode(keyboard);
        addChild<UiCanvasRegion>()->onClick(resultAction(0));
        controls_ = addChild<UiFocusGroup>();
        history_.push_back({content, visited});
        rebuildCard();
        onBack([this] -> UiTask<void>
            {
                if (history_.size() > 1)
                {
                    history_.pop_back();
                    rebuildCard(history_.back().focusedTopic);
                }
                else
                {
                    co_await complete(0);
                }
            });
    }

private:
    struct Entry
    {
        ChessInfoCardContent content;
        std::vector<ChessGlossaryTopic> visited;
        std::optional<ChessGlossaryTopic> focusedTopic;
    };

    void rebuildCard(std::optional<ChessGlossaryTopic> focusTopic = std::nullopt)
    {
        controls_->clearChilds();
        links_.clear();
        back_ = nullptr;
        const auto& current = history_.back();
        const bool hasBack = history_.size() > 1;
        card_.emplace(current.content, anchor_, current.visited, true, hasBack);
        const auto frame = card_->frame;
        if (hasBack)
        {
            back_ = controls_->addChild<UiRegion>(UiRect{frame.x + 8, frame.y + 6, 36, 36});
            back_->onClick([this]
                {
                    history_.pop_back();
                    rebuildCard(history_.back().focusedTopic);
                });
        }
        close_ = controls_->addChild<UiRegion>(UiRect{frame.x + frame.w - 48, frame.y + 4, 44, 44});
        close_->onClick(resultAction(0));
        UiRegion* restoredFocus{};
        for (const auto& mark : card_->marks)
        {
            auto* link = controls_->addChild<UiRegion>(mark.frame);
            links_.push_back({mark.topic, link});
            if (focusTopic && !restoredFocus && mark.topic == *focusTopic)
            {
                restoredFocus = link;
            }
            link->onClick([this, topic = mark.topic]
                {
                    history_.back().focusedTopic = topic;
                    auto path = history_.back().visited;
                    path.push_back(topic);
                    history_.push_back({topicInfo(topic), std::move(path)});
                    rebuildCard();
                });
        }
        (restoredFocus ? restoredFocus : close_)->focus();
    }

    void draw() override
    {
        card_->draw();
        if (back_)
        {
            auto style = back_->interaction();
            style.quiet = true;
            controlButton(back_->bounds(), {}, Type::body, style, Icon::Left, ink, 18, muted);
        }
        auto style = close_->interaction();
        style.quiet = true;
        controlButton(close_->bounds(), {}, Type::body, style, Icon::Close, ink, 18, muted);
    }

    void drawTopmostOverlay() override
    {
        if (!isInputOwner()) return;
        for (const auto& link : links_)
            drawChessTermFocus(*link.control);
        auto& pointer = PointerInput::instance();
        if (pointer.hasMouseHover())
            drawChessTermPreview(links_, hoverTarget(pointer.logicalPointerUiPosition()));
    }

    UiRect anchor_{};
    UiFocusGroup* controls_{};
    std::vector<Entry> history_;
    std::optional<DefinitionCard> card_;
    UiRegion* back_{};
    UiRegion* close_{};
    std::vector<ChessTermTarget> links_;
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
        const Color underline{accent.r, accent.g, accent.b, 115};
        for (int dot = start + 1; dot < left - 2; dot += 5)
            renderer->drawLine(underline, {float(dot), float(bottom)}, {float(dot + 2), float(bottom)});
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
    DefinitionCard(topicInfo(topic), anchor, std::span(&topic, 1)).draw();
}

void drawChessInfoPreview(const ChessInfoCardContent& content, UiRect anchor)
{
    DefinitionCard(content, anchor).draw();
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
        GlossaryView view(content, anchor, owner.hasKeyboardFocus(), {});
        co_await ui.run(view);
    };
}

UiAction chessGlossaryAction(const Widget& owner, UiRect anchor, ChessGlossaryTopic topic)
{
    return [&owner, anchor, topic](UiFlow ui) -> UiTask<void>
    {
        GlossaryView view(topicInfo(topic), anchor, owner.hasKeyboardFocus(), {topic});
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
