#include "UIRenderer.h"
#include "ChessUiStyle.h"
#include "Font.h"
#include <algorithm>
#include <cassert>
#include <type_traits>
#include <utility>

UIRenderer::Recording::Recording(UIRenderer& renderer, Drawing& drawing) : renderer_(renderer), previous_(std::exchange(renderer.destination_, &drawing.commands_))
{
}

UIRenderer::Recording::~Recording()
{
    renderer_.destination_ = previous_;
}

UIRenderer::Recording UIRenderer::record(Drawing& drawing)
{
    return Recording(*this, drawing);
}

void UIRenderer::draw(const Drawing& drawing)
{
    assert(destination_ != &drawing.commands_);
    destination_->insert(destination_->end(), drawing.commands_.begin(), drawing.commands_.end());
}

namespace
{
using namespace KysChess::ChessUiStyle;

void drawUtilityIcon(Icon symbol, SDL_Rect frame, Color color)
{
    auto* engine = Engine::getInstance();
    const int unit = std::min(frame.w, frame.h);
    const int x = frame.x + (frame.w - unit) / 2, y = frame.y + (frame.h - unit) / 2;
    const auto box = [&](int left, int top, int width, int height)
    {
        engine->fillColor(color, x + left * unit / 24, y + top * unit / 24,
            std::max(1, width * unit / 24), std::max(1, height * unit / 24));
    };
    const auto line = [&](int x1, int y1, int x2, int y2)
    {
        for (int offset = 0; offset < std::max(1, unit / 16); ++offset)
        {
            engine->drawLine(color, { float(x + x1 * unit / 24), float(y + y1 * unit / 24 + offset) },
                { float(x + x2 * unit / 24), float(y + y2 * unit / 24 + offset) });
        }
    };
    switch (symbol)
    {
    case Icon::Dice:
        line(3, 3, 21, 3);
        line(21, 3, 21, 21);
        line(21, 21, 3, 21);
        line(3, 21, 3, 3);
        box(6, 6, 3, 3);
        box(15, 6, 3, 3);
        box(10, 10, 4, 4);
        box(6, 15, 3, 3);
        box(15, 15, 3, 3);
        break;
    default: assert(false); break;
    }
}

void renderAsset(const std::string& group, int id, SDL_Rect frame, bool bottomAligned,
    std::optional<Color> tintOverride, float scale)
{
    if (id < 0)
    {
        return;
    }
    const Color tint = tintOverride.value_or(group == "chess-preparation" || group == "chess-synergies" ? gold : Color{ 255, 255, 255, 255 });
    if (group == "chess-preparation" && id == iconId(Icon::Dice))
    {
        drawUtilityIcon(static_cast<Icon>(id), frame, tint);
        return;
    }
    if (group == "chess-preparation" && id == iconId(Icon::Home))
    {
        const int unit = std::min(frame.w, frame.h);
        const int x = frame.x + (frame.w - unit) / 2, y = frame.y + (frame.h - unit) / 2;
        auto* engine = Engine::getInstance();
        for (int row = 0; row < unit / 3; ++row)
        {
            engine->fillColor(tint, x + unit / 2 - row, y + unit / 8 + row, row * 2 + 1, 1);
        }
        engine->fillColor(tint, x + unit / 4, y + unit * 5 / 12, unit / 2, unit * 5 / 12);
        engine->fillColor(darkLabel, x + unit * 5 / 12, y + unit * 7 / 12, std::max(2, unit / 6), unit / 4);
        return;
    }
    if (group == "chess-preparation" && id == iconId(Icon::Formation))
    {
        // Roster icon depicts three chess-piece silhouettes, sharing tool-icon padding without an embedded button frame.
        const int unit = std::min(frame.w, frame.h);
        const int left = frame.x + (frame.w - unit) / 2, top = frame.y + (frame.h - unit) / 2;
        for (int i = 0; i < 3; ++i)
        {
            const int x = left + unit * (20 + i * 30) / 100;
            const int y = top + unit * (48 - i * 16) / 100;
            const int head = std::max(3, unit * 14 / 100);
            Engine::getInstance()->fillRoundedRect(tint, x - head / 2, y, head, head, head / 2);
            Engine::getInstance()->fillRoundedRect(tint, x - head / 2, y + head,
                head, unit * 22 / 100, std::max(1, head / 4));
            Engine::getInstance()->fillRoundedRect(tint, x - unit * 11 / 100, y + unit * 34 / 100,
                unit * 22 / 100, std::max(2, unit * 6 / 100), 1);
        }
        return;
    }
    auto* textures = TextureManager::getInstance();
    auto availability = textures->prepareTexture(group, id);
    if (availability == TextureManager::Availability::Ready)
    {
        // Keep showing the loading placeholder while the preload queue owns a staged atlas upload.
        if (const auto* existing = textures->findTexture(group, id); existing && existing->isUploadPending())
        {
            availability = TextureManager::Availability::Loading;
        }
    }
    if (availability != TextureManager::Availability::Ready)
    {
        const int size = std::min({ frame.w, frame.h, int(28 * scale) });
        const SDL_Rect indicator{ frame.x + (frame.w - size) / 2, frame.y + (frame.h - size) / 2, size, size };
        Engine::getInstance()->fillRoundedRect(quietFill, frame.x, frame.y, frame.w, frame.h, int(Spacing::panelCorner * scale));
        if (availability == TextureManager::Availability::Loading)
        {
            Engine::getInstance()->drawAnimatedRoundedRect(context, indicator.x, indicator.y,
                indicator.w, indicator.h, int(Spacing::controlCorner * scale),
                std::fmod(Engine::getTicks() * 0.001, 1.0));
            const int dot = std::max(1, size / 8);
            for (int i = 0; i < 3; ++i)
            {
                auto color = context;
                if (static_cast<int>(Engine::getTicks() / 250) % 3 != i)
                {
                    color.a = 100;
                }
                Engine::getInstance()->fillColor(color,
                    indicator.x + size / 2 + (i - 1) * dot * 2 - dot / 2,
                    indicator.y + (size - dot) / 2, dot, dot);
            }
        }
        else
        {
            Font::getInstance()->renderText("!", int(Type::metadata * scale), indicator.x + size / 3, indicator.y, negative, 255);
        }
        return;
    }
    auto* texture = textures->getTexture(group, id);
    if (!texture)
    {
        return;
    }
    texture->load();
    if (texture->w <= 0 || texture->h <= 0)
    {
        return;
    }
    const double fit = std::min(double(frame.w) / texture->w, double(frame.h) / texture->h);
    const int width = static_cast<int>(texture->w * fit);
    const int height = static_cast<int>(texture->h * fit);
    TextureManager::getInstance()->renderTexture(texture,
        frame.x + (frame.w - width) / 2 + texture->dx,
        frame.y + (frame.h - height) / (bottomAligned ? 1 : 2) + texture->dy, { tint, tint.a }, width, height);
}

int scalePosition(int origin, int value, float scale)
{
    return origin + int(value * scale);
}

int scaleSize(int value, float scale)
{
    return value < 0 ? value : int(value * scale);
}

int scaleRadius(int radius, float sx, float sy)
{
    return int(radius * (std::min)(sx, sy));
}
}

void UIRenderer::drawText(const std::string& text, int size, int x, int y, Color color, uint8_t alpha, bool logicalAdvances)
{
    destination_->emplace_back(TextCommand{ text, size, x, y, color, alpha, logicalAdvances });
}

void UIRenderer::fillColor(Color color, int x, int y, int w, int h, BlendMode blend)
{
    destination_->emplace_back(FillCommand{ color, x, y, w, h, blend });
}

void UIRenderer::drawLine(Color color, UiPoint start, UiPoint end, BlendMode blend)
{
    destination_->emplace_back(LineCommand{ color, start, end, blend });
}

void UIRenderer::fillRoundedRect(Color color, int x, int y, int w, int h, int radius, BlendMode blend)
{
    destination_->emplace_back(RoundedRectCommand{ color, x, y, w, h, radius, blend, true });
}

void UIRenderer::drawRoundedRect(Color color, int x, int y, int w, int h, int radius, BlendMode blend)
{
    destination_->emplace_back(RoundedRectCommand{ color, x, y, w, h, radius, blend, false });
}

void UIRenderer::drawAnimatedRoundedRect(Color color, int x, int y, int w, int h, int radius,
    double phase, int dotCount, double dotLength, BlendMode blend)
{
    destination_->emplace_back(AnimatedRoundedRectCommand{
        color, x, y, w, h, radius, phase, dotCount, dotLength, blend });
}

void UIRenderer::drawTexture(TextureWarpper* texture, int x, int y,
    const TextureManager::RenderInfo& info, int w, int h)
{
    if (texture == nullptr)
    {
        return;
    }
    destination_->emplace_back(TextureCommand{ texture, x, y, info, w, h });
}

void UIRenderer::drawTexture(const std::string& group, int id, int x, int y,
    const TextureManager::RenderInfo& info, int w, int h)
{
    drawTexture(TextureManager::getInstance()->getTexture(group, id), x, y, info, w, h);
}

void UIRenderer::drawAsset(std::string_view group, int id, UiRect frame, bool bottomAligned,
    std::optional<Color> tint)
{
    auto it = asset_groups_.lower_bound(group);
    if (it == asset_groups_.end() || *it != group)
        it = asset_groups_.emplace_hint(it, group);
    destination_->emplace_back(AssetCommand{ &*it, id, frame, bottomAligned, tint });
}

void UIRenderer::pushClip(UiRect frame)
{
    destination_->emplace_back(ClipCommand{ frame });
}
void UIRenderer::popClip()
{
    destination_->emplace_back(ClipCommand{ });
}

void UIRenderer::execute()
{
    assert(destination_ == &commands_);
    auto* engine = Engine::getInstance();
    int presentX = 0, presentY = 0, presentW = 0, presentH = 0;
    engine->getPresentRect(presentX, presentY, presentW, presentH);
    int uiW = 0, uiH = 0;
    engine->getUISize(uiW, uiH);

    if (presentW <= 0 || presentH <= 0 || uiW <= 0 || uiH <= 0)
    {
        commands_.clear();
        return;
    }

    const float sx = float(presentW) / uiW;
    const float sy = float(presentH) / uiH;
    const bool originallyClipped = SDL_RenderClipEnabled(engine->getRenderer());
    SDL_Rect originalClip{ };
    SDL_GetRenderClipRect(engine->getRenderer(), &originalClip);
    std::vector<SDL_Rect> clips;

    for (auto& command : commands_)
    {
        std::visit([&](auto& draw)
        {
            using T = std::decay_t<decltype(draw)>;
            if constexpr (std::is_same_v<T, TextCommand>)
            {
                Font::getInstance()->renderText(draw.text, (std::max)(1, int(draw.size * sx)),
                    scalePosition(presentX, draw.x, sx), scalePosition(presentY, draw.y, sy),
                    draw.color, draw.alpha, draw.logicalAdvances ? draw.size : 0, draw.logicalAdvances ? sx : 1);
            }
            else if constexpr (std::is_same_v<T, FillCommand>)
            {
                const int w = draw.w < 0 ? presentW : scaleSize(draw.w, sx);
                const int h = draw.h < 0 ? presentH : scaleSize(draw.h, sy);
                engine->fillColor(draw.color,
                    scalePosition(presentX, draw.x, sx), scalePosition(presentY, draw.y, sy),
                    w, h, draw.blend);
            }
            else if constexpr (std::is_same_v<T, AssetCommand>)
            {
                renderAsset(*draw.group, draw.id,
                    { scalePosition(presentX, draw.frame.x, sx), scalePosition(presentY, draw.frame.y, sy),
                        scaleSize(draw.frame.w, sx), scaleSize(draw.frame.h, sy) },
                    draw.bottomAligned, draw.tint, sx);
            }
            else if constexpr (std::is_same_v<T, LineCommand>)
            {
                engine->drawLine(draw.color,
                    {presentX + draw.start.x * sx, presentY + draw.start.y * sy},
                    {presentX + draw.end.x * sx, presentY + draw.end.y * sy}, draw.blend);
            }
            else if constexpr (std::is_same_v<T, RoundedRectCommand>)
            {
                const int x = scalePosition(presentX, draw.x, sx);
                const int y = scalePosition(presentY, draw.y, sy);
                const int w = scaleSize(draw.w, sx);
                const int h = scaleSize(draw.h, sy);
                const int radius = scaleRadius(draw.radius, sx, sy);
                if (draw.filled)
                {
                    engine->fillRoundedRect(draw.color, x, y, w, h, radius, draw.blend);
                }
                else
                {
                    engine->drawRoundedRect(draw.color, x, y, w, h, radius, draw.blend);
                }
            }
            else if constexpr (std::is_same_v<T, AnimatedRoundedRectCommand>)
            {
                engine->drawAnimatedRoundedRect(draw.color,
                    scalePosition(presentX, draw.x, sx), scalePosition(presentY, draw.y, sy),
                    scaleSize(draw.w, sx), scaleSize(draw.h, sy), scaleRadius(draw.radius, sx, sy),
                    draw.phase, draw.dotCount, draw.dotLength, draw.blend);
            }
            else if constexpr (std::is_same_v<T, TextureCommand>)
            {
                draw.texture->load();
                auto info = draw.info;
                info.zoom_x *= sx;
                info.zoom_y *= sy;
                const int w = scaleSize(draw.w, sx);
                const int h = scaleSize(draw.h, sy);
                const int x = presentX + int((draw.x - draw.texture->dx) * sx) + draw.texture->dx;
                const int y = presentY + int((draw.y - draw.texture->dy) * sy) + draw.texture->dy;
                TextureManager::getInstance()->renderTexture(draw.texture, x, y, info, w, h);
            }
            else
            {
                if (draw.frame)
                {
                    SDL_Rect frame{
                        scalePosition(presentX, draw.frame->x, sx),
                        scalePosition(presentY, draw.frame->y, sy),
                        scaleSize(draw.frame->w, sx), scaleSize(draw.frame->h, sy)
                    };
                    if (!clips.empty())
                    {
                        SDL_GetRectIntersection(&clips.back(), &frame, &frame);
                    }
                    else if (originallyClipped)
                    {
                        SDL_GetRectIntersection(&originalClip, &frame, &frame);
                    }
                    clips.push_back(frame);
                }
                else
                {
                    assert(!clips.empty());
                    clips.pop_back();
                }
                SDL_SetRenderClipRect(engine->getRenderer(), !clips.empty() ? &clips.back() : originallyClipped ? &originalClip :
                                                                                                                  nullptr);
            }
        }, command);
    }

    assert(clips.empty());
    commands_.clear();
}
