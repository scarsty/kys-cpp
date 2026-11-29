#include "ChessGlossaryUi.h"

#include "UiChoiceList.h"
#include "UiFlow.h"
#include "UiGeometry.h"
#include <cmath>

namespace KysChess
{
namespace
{
using namespace ChessUiStyle;

auto definitionLines(ChessTerm term, int width)
{
    return wrapDisplayText(std::string(chessTermDefinition(term).description), width * 2 / 17,
        true, DisplayTextWrapping::Prose);
}

void definition(ChessTerm selected, std::span<const std::string> rows, UiPoint position)
{
    const auto& entry = chessTermDefinition(selected);
    auto* font = Font::getInstance();
    const int x = static_cast<int>(position.x), y = static_cast<int>(position.y);
    font->draw(std::string(entry.label), 20, x, y, context);
    for (std::size_t i = 0; i < rows.size(); ++i)
        font->draw(rows[i], 17, x, y + 28 + static_cast<int>(i) * 21, ink);
}

class GlossaryChoices : public UiChoiceList
{
    bool onNavigate(UiNavigation navigation) override
    {
        if (navigation.action == UiNavigation::Next || navigation.action == UiNavigation::Previous)
            return false;
        return UiChoiceList::onNavigate(navigation);
    }
};

class GlossaryView : public UiScreen<int>
{
public:
    GlossaryView(UiRect frame, const std::vector<ChessTerm>& terms, std::optional<ChessTerm> selected, bool keyboard)
        : frame_(frame), terms_(terms), selected_(selected)
    {
        setBackgroundPolicy(UiBackground::PreviousScreen);
        setFocusNavigation(UiFocusDirection::Vertical);
        setKeyboardFocusMode(keyboard);
        auto body = UiGeometry::inset(frame_, 12);
        const auto footer = UiGeometry::takeBottom(body, 44, 8);
        if (!selected_)
        {
            choices_ = addChild<GlossaryChoices>();
            UiRect list;
            if (body.w >= 440)
            {
                list = {body.x, body.y, 162, body.h};
                body.x += 174;
                body.w -= 174;
            }
            else
            {
                const int height = std::min(static_cast<int>(terms_.size()) * 44, std::max(44, body.h / 2));
                list = UiGeometry::takeTop(body, height, 8);
            }
            choices_->layoutChoices({list.x, list.y, list.w - 20, list.h}, static_cast<int>(terms_.size()), 44);
        }
        definitionFrame_ = {body.x, body.y, body.w - 20, body.h};
        definitionScroll_ = addChild<UiScrollArea>();
        back_ = addChild<UiRegion>(UiRect{footer.x + footer.w - 96, footer.y, 96, 44});
        back_->onClick(resultAction(0));
        onBack(resultAction(0));
        if (choices_)
            choices_->focus();
        else
            back_->focus();
    }

private:
    void layout() override
    {
        const auto term = selected_ ? *selected_ : terms_[choices_->selected()];
        if (definitionTerm_ == term) return;
        definitionTerm_ = term;
        definitionLines_ = definitionLines(term, definitionFrame_.w);
        definitionScroll_->scroll({UiNavigation::First});
        const int height = 28 + static_cast<int>(definitionLines_.size()) * 21;
        definitionScroll_->layout(definitionFrame_, {definitionFrame_.w, height});
        definitionScroll_->setVisible(height > definitionFrame_.h);
    }

    void draw() override
    {
        auto background = panelFill;
        background.a = 255;
        panel(frame_.x, frame_.y, frame_.w, frame_.h, background);
        if (choices_)
        {
            const auto viewport = choices_->state().viewport();
            auto* renderer = UIRenderer::getInstance();
            renderer->pushClip(viewport);
            for (int i = choices_->firstVisible(); i < static_cast<int>(terms_.size()); ++i)
            {
                const auto y = viewport.y + i * 44 - static_cast<int>(choices_->offset().y);
                if (y >= viewport.y + viewport.h) break;
                const UiRect frame{viewport.x, y, viewport.w, 44};
                controlButton(frame, std::string(chessTermDefinition(terms_[i]).label), 18,
                    {.hovered = PointerInput::instance().hasMouseHover() && frame.contains(PointerInput::instance().logicalPointerUiPosition()),
                     .selected = choices_->selected() == i, .focused = choices_->hasKeyboardFocus() && choices_->selected() == i});
            }
            renderer->popClip();
            choices_->drawScrollbars();
        }
        auto* renderer = UIRenderer::getInstance();
        renderer->pushClip(definitionFrame_);
        definition(*definitionTerm_, definitionLines_,
            {float(definitionFrame_.x), definitionFrame_.y - definitionScroll_->offset().y});
        renderer->popClip();
        if (definitionScroll_->getVisible())
            definitionScroll_->drawScrollbars();
        controlButton(back_->bounds(), "返回", 18, back_->interaction());
    }

    UiRect frame_;
    const std::vector<ChessTerm>& terms_;
    std::optional<ChessTerm> selected_;
    UiRect definitionFrame_{};
    std::optional<ChessTerm> definitionTerm_;
    std::vector<std::string> definitionLines_;
    GlossaryChoices* choices_{};
    UiScrollArea* definitionScroll_{};
    UiRegion* back_{};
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
    // 以完整行轉換用字，並在輸出縮放前計算字形與詞條位置。
    renderer->drawText(line.text, line.fontSize, x, y, color, 255, true);
    const std::string_view text = line.text;
    for (const auto& term : line.terms)
    {
        const int left = x + displayTextAdvance(text.substr(0, term.start), line.fontSize);
        const auto word = text.substr(term.start, term.end - term.start);
        const int width = displayTextAdvance(word, line.fontSize);
        const int bottom = y + line.fontSize - 1;
        for (int dot = 1; dot < width - 2; dot += 5)
            renderer->drawLine(muted, {float(left + dot), float(bottom)}, {float(left + dot + 2), float(bottom)});
        marks.push_back({term.term, {left, y, width, line.fontSize}});
    }
    return marks;
}

bool drawChessTermPreview(std::span<const ChessTermTarget> targets, const Widget* target)
{
    const auto found = std::ranges::find(targets, target, &ChessTermTarget::control);
    if (found == targets.end()) return false;
    constexpr int width = 360;
    const auto lines = definitionLines(found->term, width - 24);
    const auto frame = UiGeometry::placeNear(found->control->bounds(),
        {width, 52 + static_cast<int>(lines.size()) * 21}, {12, 12, 1256, 696});
    panel(frame.x, frame.y, frame.w, frame.h, {29, 26, 23, 250});
    definition(found->term, lines, {float(frame.x + 12), float(frame.y + 12)});
    return true;
}

void drawChessTermFocus(const UiRegion& control)
{
    if (!control.hasKeyboardFocus()) return;
    const auto frame = control.bounds();
    UIRenderer::getInstance()->drawRoundedRect(ChessUiStyle::context, frame.x, frame.y, frame.w, frame.h, 3);
}

UiAction chessGlossaryAction(const Widget& owner, UiRect frame, std::vector<ChessTerm> terms,
    std::optional<ChessTerm> selected)
{
    return [&owner, frame, terms = std::move(terms), selected](UiFlow ui) -> UiTask<void>
    {
        // 保留原檢視器的頁數、捲動位置和焦點，詞條畫面只接管輸入。
        GlossaryView view(frame, terms, selected, owner.hasKeyboardFocus());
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

bool ChessGlossaryScrollArea::onTap(UiPoint start, UiPoint end)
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
