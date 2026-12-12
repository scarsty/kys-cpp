#ifndef KYS_SRC_CHESS_UI_STYLE_H
#define KYS_SRC_CHESS_UI_STYLE_H

#include "DisplayText.h"
#include "Engine.h"
#include "Font.h"
#include "UIRenderer.h"
#include "battle/BattleAttackForm.h"
#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace KysChess::ChessUiStyle
{
inline constexpr Color ink{ 236, 232, 214, 255 };
inline constexpr Color muted{ 183, 179, 166, 255 };
inline constexpr Color gold{ 221, 200, 141, 255 };
inline constexpr Color line{ 177, 158, 120, 40 };
inline constexpr Color panelFill{ 25, 23, 22, 180 };
inline constexpr Color activeFill{ 115, 98, 67, 90 };
inline constexpr Color actionFill{ 88, 75, 53, 220 };
inline constexpr Color actionHoverFill{ 132, 111, 69, 235 };
inline constexpr Color disabledFill{ 69, 62, 49, 190 };
inline constexpr Color positive{ 184, 204, 164, 255 };
inline constexpr Color negative{ 218, 159, 146, 255 };
// Battlefield health bars also distinguish teams, so keep more vivid green/red than general UI cues.
inline constexpr Color allyHealth{ 0, 255, 0, 255 };
inline constexpr Color enemyHealth{ 255, 0, 0, 255 };
inline constexpr Color mana{ 55, 125, 255, 255 };
inline constexpr Color destructiveFill{ 112, 48, 39, 230 };
inline constexpr Color context{ 158, 201, 213, 255 };
inline constexpr Color exclusive{ 210, 182, 229, 255 };
inline constexpr Color canvasScrim{ 18, 17, 16, 48 };
inline constexpr Color quietFill{ 12, 11, 10, 48 };
inline constexpr Color modalFill = panelFill;
inline constexpr Color focusLine{ 236, 232, 214, 255 };
inline constexpr Color darkLabel{ 32, 27, 20, 255 };

namespace Spacing
{
inline constexpr int gutter = 16;
inline constexpr int gap = 12;
inline constexpr int padding = 24;
inline constexpr int panelCorner = 6;
inline constexpr int controlCorner = 4;
}    //namespace Spacing

namespace Type
{
inline constexpr int pageTitle = 24;
inline constexpr int sectionTitle = 22;
inline constexpr int body = 18;
inline constexpr int metadata = 16;
}    //namespace Type

enum class Icon : int
{
    Coin,
    Bag,
    Armor,
    Seal,
    Left,
    Right,
    Up,
    Down,
    Link,
    Eye,
    Refresh,
    Lock,
    Collapse,
    Sword,
    More,
    Sliders,
    Mountain,
    Spark,
    Book,
    Cultivation,
    Close,
    Ultimate,
    Character,
    Formation,
    Load,
    Save,
    Search,
    Transfer,
    Home,
    Play,
    Pause,
    Speed,
    CameraFollow,
    CameraFree,
    View2D,
    View3D,
    Flag,
    List,
    Map,
    Ban,
    Catalog,
    Expedition,
    Duel,
    Dice,
    Luck,
    Victory,
    LightStrike,
    HeavyStrike,
    RangedStrike,
    Help,
    AttackFormMelee = 50,
    AttackFormRanged,
    AttackFormFan,
    AttackFormRing,
    AttackFormChain,
    Bookmark,
    BookmarkFilled,
    TagEquipment = 57,
    TagTalentEquipment,
    TagDivineShop,
    TagEnemyArmed,
};

inline int iconId(Icon icon) { return static_cast<int>(icon); }

inline Icon attackFormIcon(Battle::BattleAttackForm form)
{
    using enum Battle::BattleAttackForm;
    switch (form)
    {
    case Melee: return Icon::AttackFormMelee;
    case Ranged: return Icon::AttackFormRanged;
    case Fan: return Icon::AttackFormFan;
    case Ring: return Icon::AttackFormRing;
    case Chain: return Icon::AttackFormChain;
    }
    std::unreachable();
}

struct ControlState
{
    bool hovered{ };
    bool selected{ };
    bool focused{ };
    bool disabled{ };
    bool primary{ };
    bool action{ };
    bool destructive{ };
    bool quiet{};
};

inline void controlSurface(UiRect frame, ControlState state)
{
    Color fill = quietFill;
    if (state.disabled)
    {
        fill = disabledFill;
    }
    else if (state.destructive)
    {
        fill = destructiveFill;
    }
    else if (state.primary)
    {
        fill = gold;
    }
    else if (state.action)
    {
        fill = actionFill;
        if (state.hovered || state.selected)
        {
            fill = actionHoverFill;
        }
    }
    else if (state.selected || state.hovered)
    {
        fill = activeFill;
    }
    UIRenderer::getInstance()->fillRoundedRect(fill, frame.x, frame.y, frame.w, frame.h, Spacing::controlCorner);
    if (state.focused)
    {
        UIRenderer::getInstance()->drawRoundedRect(focusLine, frame.x, frame.y, frame.w, frame.h, Spacing::controlCorner);
        UIRenderer::getInstance()->drawRoundedRect(focusLine, frame.x + 1, frame.y + 1,
            frame.w - 2, frame.h - 2, Spacing::controlCorner);
    }
    if (state.selected && !state.primary)
    {
        UIRenderer::getInstance()->fillColor(gold, frame.x + 8, frame.y + frame.h - 3, frame.w - 16, 3);
    }
    if (state.destructive)
    {
        UIRenderer::getInstance()->fillColor(negative, frame.x + 8, frame.y + frame.h - 3, frame.w - 16, 2);
    }
}

inline Color controlText(ControlState state)
{
    if (state.disabled)
    {
        return muted;
    }
    if (state.primary)
    {
        return darkLabel;
    }
    if (state.destructive)
    {
        return negative;
    }
    return ink;
}

inline void drawClickableUnderline(int x, int y, int width, Color accent)
{
    auto* renderer = UIRenderer::getInstance();
    const Color underline{ accent.r, accent.g, accent.b, 165 };
    for (int dot = x + 1; dot < x + width - 2; dot += 5)
    {
        renderer->drawLine(underline, { static_cast<float>(dot), static_cast<float>(y) },
            { static_cast<float>(std::min(dot + 2, x + width - 1)), static_cast<float>(y) });
    }
}

inline void attentionOutline(UiRect frame, Color color, int thickness = 3)
{
    for (int inset = 0; inset < thickness; ++inset)
    {
        UIRenderer::getInstance()->drawAnimatedRoundedRect(color, frame.x + inset, frame.y + inset,
            frame.w - inset * 2, frame.h - inset * 2, std::max(0, 4 - inset),
            std::fmod(Engine::getTicks() * 0.0005, 1.0));
    }
}

inline void bannedOutline(UiRect frame)
{
    // Inset steady red border so the outer keyboard focus ring and bottom selection marker remain visible.
    constexpr int inset = 5;
    UIRenderer::getInstance()->drawRoundedRect(negative, frame.x + inset, frame.y + inset,
        frame.w - inset * 2, frame.h - inset * 2, Spacing::controlCorner);
}

inline void panel(int x, int y, int w, int h, Color fill = panelFill)
{
    UIRenderer::getInstance()->fillRoundedRect(fill, x, y, w, h, Spacing::panelCorner);
}

inline void tooltipSurface(UiRect frame)
{
    constexpr Color fill{29, 26, 23, 250};
    panel(frame.x, frame.y, frame.w, frame.h, fill);
    UIRenderer::getInstance()->drawRoundedRect(line, frame.x, frame.y, frame.w, frame.h, Spacing::panelCorner);
}

inline std::vector<std::string> wrapLines(
    const std::string& value, int width, DisplayTextWrapping wrapping = DisplayTextWrapping::Semantic)
{
    std::vector<std::string> rows;
    if (value.empty())
    {
        return rows;
    }
    for (std::size_t start = 0; start <= value.size();)
    {
        const auto end = value.find('\n', start);
        const auto paragraph = value.substr(start, end == std::string::npos ? end : end - start);
        const auto wrapped = wrapDisplayText(paragraph, width, true, wrapping);
        if (wrapped.empty())
        {
            rows.emplace_back();
        }
        else
        {
            rows.insert(rows.end(), wrapped.begin(), wrapped.end());
        }
        if (end == std::string::npos)
        {
            break;
        }
        start = end + 1;
    }
    return rows;
}

inline void label(const std::string& value, int size, int x, int y, Color color, int width, int lines = 1, int spacing = 2)
{
    const int maxWidth = std::max(2, width * 2 / size);
    if (lines <= 0 || value.empty()) return;
    if (value.back() != ' ' && value.find('\n') == std::string::npos && displayTextAdvance(value, 2) <= maxWidth)
    {
        Font::getInstance()->draw(value, size, x, y, color);
        return;
    }
    const auto rows = wrapLines(value, maxWidth);
    for (int i = 0; i < std::min(lines, static_cast<int>(rows.size())); ++i)
    {
        auto row = rows[i];
        if (i + 1 == lines && static_cast<int>(rows.size()) > lines)
        {
            if (!row.empty())
            {
                row = wrapDisplayText(row, std::max(2, width * 2 / size - 2), true).front();
            }
            row += "…";
        }
        Font::getInstance()->draw(row, size, x, y + i * (size + spacing), color);
    }
}

inline void asset(std::string_view group, int id, UiRect frame, bool bottomAligned = false,
    std::optional<Color> tintOverride = std::nullopt)
{
    UIRenderer::getInstance()->drawAsset(group, id, frame, bottomAligned, tintOverride);
}

inline void controlLabel(UiRect frame, const std::string& text, int size, Color color,
    std::optional<Icon> symbol = std::nullopt, Color iconColor = gold, int iconSize = 0)
{
    if (iconSize == 0)
    {
        iconSize = size >= 28 ? 36 : 24;
    }
    const int inset = symbol && !text.empty() ? iconSize + 8 : 0;
    const int labelWidth = Font::getTextDrawSize(text) * size / 2;
    const int contentWidth = text.empty() && symbol ? iconSize : inset + labelWidth;
    const int x = frame.x + std::max(text.empty() ? 0 : 8, (frame.w - contentWidth) / 2);
    if (symbol)
    {
        asset("chess-preparation", iconId(*symbol),
            { x, frame.y + (frame.h - iconSize) / 2, iconSize, iconSize }, false, iconColor);
    }
    if (!text.empty())
    {
        label(text, size, x + inset, frame.y + (frame.h - size) / 2,
            color, frame.w - (x - frame.x) - inset - 8);
    }
}

inline void controlButton(UiRect frame, const std::string& caption, int fontSize, ControlState state,
    std::optional<Icon> symbol = std::nullopt, Color color = ink, int iconSize = 0,
    std::optional<Color> iconColor = std::nullopt)
{
    if (!state.quiet || state.hovered || state.selected || state.focused || state.destructive)
    {
        controlSurface(frame, state);
    }
    auto symbolColor = iconColor.value_or(gold);
    if (state.disabled || state.primary || state.destructive)
    {
        color = controlText(state);
        symbolColor = color;
    }
    if (iconSize == 0)
    {
        iconSize = fontSize >= 28 ? 36 : 24;
    }
    iconSize = std::min(iconSize, frame.h - 8);
    int available = frame.w - 16;
    if (symbol && !caption.empty())
    {
        available -= iconSize + 8;
    }
    const int units = Font::getTextDrawSize(caption);
    if (units > 0)
    {
        fontSize = std::min(fontSize, std::max(12, available * 2 / units));
    }
    controlLabel(frame, caption, fontSize, color, symbol, symbolColor, iconSize);
}

inline int page(const std::string& title, const std::string& hint = { }, int headingSize = Type::pageTitle)
{
    auto* engine = Engine::getInstance();
    const int width = engine->getUIWidth();
    const int height = engine->getUIHeight();
    panel(16, 16, width - 32, 52);
    const int titleUnits = Font::getTextDrawSize(title);
    const int titleSize = std::min(headingSize, (width - 288) * 2 / std::max(1, titleUnits));
    Font::getInstance()->draw(title, titleSize, 32, 30, gold);
    if (!hint.empty())
    {
        Font::getInstance()->draw(hint, 18, 96, height - 40, muted);
    }
    return 32 + (titleUnits * titleSize + 1) / 2;
}

struct ActionFooter
{
    UiRect leading{ };
    UiRect trailing{ };
};

inline ActionFooter actionFooter(UiRect frame, int actionWidth = 0, int controlHeight = 0)
{
    const int padding = 16;
    const int height = controlHeight > 0 ? controlHeight : 52;
    const int width = actionWidth > 0 ? actionWidth : 224;
    const int y = frame.y + frame.h - padding - height;
    return { { frame.x + padding, y, width, height },
        { frame.x + frame.w - padding - width, y, width, height } };
}

inline UiRect modalFrame()
{
    return UiRect{ 328, 234, 624, 252 };
}

inline void modalShell(UiRect frame, const std::string& title, bool closable = false)
{
    panel(frame.x, frame.y, frame.w, frame.h, modalFill);
    label(title, Type::pageTitle, frame.x + 32, frame.y + 28, gold, frame.w - (closable ? 100 : 64));
}
}    // namespace KysChess::ChessUiStyle

#endif // KYS_SRC_CHESS_UI_STYLE_H
