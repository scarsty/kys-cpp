#include "BattleVfxRenderer.h"
#include "Engine.h"
#include "BattleSceneRenderMath.h"
#include "BattleFogOfWar.h"
#include "TextureManager.h"
#include "ChessEftIds.h"

#include <array>
#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>

void drawBattleActorLight(TextureWarpper& texture, const BattleFogOfWar& lighting,
    Pointf anchor, Pointf right, const std::function<Pointf(Pointf)>& project, std::uint8_t alpha)
{
    if (!lighting.hasActorLights() || alpha == 0) return;
    // 僅覆蓋本體；排除動作圖的大幅留白與武器，網格細分讓光斑不跨越整個角色。
    const float left = std::max(-48.0f, -float(texture.dx));
    const float end = std::min(48.0f, float(texture.w - texture.dx));
    const float bottom = std::max(0.0f, float(texture.dy - texture.h));
    const float top = std::min(128.0f, float(texture.dy));
    if (end <= left || top <= bottom) return;
    const int columns = static_cast<int>(std::ceil((end - left) / 8));
    const int rows = static_cast<int>(std::ceil((top - bottom) / 8));
    std::vector<FPoint> destination, source;
    std::vector<Color> colors;
    std::vector<int> indices;
    destination.reserve((columns + 1) * (rows + 1));
    source.reserve(destination.capacity());
    colors.reserve(destination.capacity());
    indices.reserve(columns * rows * 6);
    for (int row = 0; row <= rows; ++row)
        for (int column = 0; column <= columns; ++column)
        {
            const float x = std::lerp(left, end, float(column) / columns);
            const float z = std::lerp(top, bottom, float(row) / rows);
            const auto position = anchor + right * x + Pointf{0, 0, z};
            const auto screen = project(position);
            destination.push_back({screen.x, screen.y});
            source.push_back({texture.dx + x, texture.dy - z});
            auto light = lighting.spriteGlow(position);
            light.a = alpha;
            colors.push_back(light);
        }
    if (std::ranges::none_of(colors, [](const auto& color) { return color.r || color.g || color.b; })) return;
    for (int row = 0; row < rows; ++row)
        for (int column = 0; column < columns; ++column)
        {
            const int a = row * (columns + 1) + column, b = a + columns + 1;
            indices.insert(indices.end(), {a, a + 1, b + 1, b + 1, b, a});
        }
    texture.createWhiteTexture();
    auto* mask = texture.tex_white;
    assert(mask);
    SDL_BlendMode previousBlend{};
    Color previousColor{};
    SDL_GetTextureBlendMode(mask, &previousBlend);
    SDL_GetTextureColorMod(mask, &previousColor.r, &previousColor.g, &previousColor.b);
    SDL_GetTextureAlphaMod(mask, &previousColor.a);
    SDL_SetTextureBlendMode(mask, SDL_BLENDMODE_ADD);
    Engine::setColor(mask, {255, 255, 255, 255});
    Engine::getInstance()->renderTextureMesh(mask, destination, source, colors, indices);
    SDL_SetTextureBlendMode(mask, previousBlend);
    Engine::setColor(mask, previousColor);
}

void drawBattleVfxSprite(int eftId, int frame, Pointf anchor, float scale,
    float angle, float reveal, float alpha)
{
    if (reveal <= 0 || alpha <= 0) return;
    auto* textures = TextureManager::getInstance();
    const auto path = std::format("eft/eft{:03}", eftId);
    auto* texture = textures->getTexture(path, frame);
    texture->load();
    const auto appearance = battleVfxSpriteAppearance(eftId);
    alpha *= appearance.alpha;
    const auto mesh = BattleSceneRenderMath::revealedDirectionalSprite(
        {anchor.x, anchor.y}, {float(texture->w), float(texture->h)},
        {float(texture->dx), float(texture->dy)},
        {scale * appearance.scale.x, scale * appearance.scale.y}, angle, reveal);
    std::vector<Color> colors;
    for (const float opacity : mesh.opacity)
        colors.push_back({255, 255, 255, static_cast<uint8_t>(255 * opacity * std::clamp(alpha, 0.0f, 1.0f))});
    auto* engine = Engine::getInstance();
    engine->setColor(texture->getTexture(), {255, 255, 255, 255});
    engine->renderTextureMesh(texture->getTexture(),
        {mesh.positions.begin(), mesh.positions.end()}, {mesh.source.begin(), mesh.source.end()},
        colors, {0, 1, 2, 1, 3, 2, 2, 3, 4, 3, 5, 4});
}

void drawBattleVfxSprites(std::span<const BattleVfxSprite> sprites, Pointf anchor, float scale)
{
    for (const auto& sprite : sprites)
    {
        int frame = sprite.frame;
        if (sprite.durationFrames > 0)
        {
            const int count = TextureManager::getInstance()->getTextureGroupCount(std::format("eft/eft{:03}", sprite.eftId));
            assert(count > 0);
            frame = std::min(frame * count / sprite.durationFrames, count - 1);
        }
        drawBattleVfxSprite(sprite.eftId, frame, anchor + sprite.offset * scale,
            sprite.scale * scale, 0, 1, sprite.alpha);
    }
}

void drawBattleVfxLight(Pointf anchor, KysChess::Battle::BattlePresentationColor color,
    float radius, float strength)
{
    std::vector<SDL_Vertex> vertices;
    std::vector<int> indices;
    vertices.push_back({{anchor.x, anchor.y}, {color.r / 255.0f, color.g / 255.0f,
        color.b / 255.0f, .3f * strength}, {}});
    for (int i = 0; i <= 32; ++i)
    {
        const float angle = i * 2 * std::numbers::pi_v<float> / 32;
        vertices.push_back({{anchor.x + std::cos(angle) * radius,
            anchor.y + std::sin(angle) * radius * .45f},
            {color.r / 255.0f, color.g / 255.0f, color.b / 255.0f, 0}, {}});
        if (i > 0) indices.insert(indices.end(), {0, i, i + 1});
    }
    Engine::getInstance()->renderColoredMesh(vertices, indices);
}

void drawBattleWugongSprite(const BattleVfxProfile& profile, BattleVfxPhase phase,
    int frame, int duration, Pointf anchor, float scale, float angle, float reveal,
    float alpha, bool piercing)
{
    const int eftId = battleWugongEftId(profile, phase);
    if (phase == BattleVfxPhase::Strike)
    {
        if (frame >= 10) return;
        duration = 10;
    }
    const auto path = std::format("eft/eft{:03}", eftId);
    const int count = TextureManager::getInstance()->getTextureGroupCount(path);
    assert(count > 0 && duration > 0);
    // 飛行使用已成形的分鏡輕微往返，避免每圈縮回起手大小。
    const int sprite = phase == BattleVfxPhase::Flight
        ? (battleWugongUsesSlash(profile.family)
            ? std::clamp(count - 3 + int(std::round(std::sin(frame * .28f))), 0, count - 1)
            : frame % count)
        : std::min(frame * count / duration, count - 1);
    const float contactScale = piercing && phase == BattleVfxPhase::Impact
        && !KysChess::isSignatureBattleEffect(profile.flightEftId) ? .72f : 1.0f;
    drawBattleVfxSprite(eftId, sprite, anchor, scale * profile.size * contactScale,
        angle, reveal, alpha);
}

void drawBattleProjectedVfx(std::span<const BattleVfxStroke> geometry,
    const std::function<std::optional<Pointf>(Pointf)>& project)
{
    BattleVfxGeometry projected;
    projected.reserve(geometry.size());
    for (const auto& stroke : geometry)
    {
        const auto from = project(stroke.from), to = project(stroke.to);
        const auto edge = project(stroke.from + Pointf{stroke.width, 0, 0});
        if (!from || !to || !edge) continue;
        projected.push_back({*from, *to, stroke.color, std::max(.7f, (*edge - *from).norm())});
    }
    drawBattleVfx(projected, {});
}

void drawBattleVfx(std::span<const BattleVfxStroke> geometry, Pointf anchor, float scale,
    float angle, float lengthScale, float alpha)
{
    // 每段使用透明羽化邊的彩色四邊形，一次提交，避免大量單像素線與貼圖資源。
    std::vector<SDL_Vertex> vertices;
    std::vector<int> indices;
    vertices.reserve(geometry.size() * 8);
    indices.reserve(geometry.size() * 18);
    const auto project = [&](Pointf p)
    {
        p.x *= lengthScale;
        return anchor + Pointf{(p.x * std::cos(angle) - p.y * std::sin(angle)) * scale,
            (p.x * std::sin(angle) + p.y * std::cos(angle)) * scale};
    };
    for (const auto& stroke : geometry)
    {
        const auto from = project(stroke.from), to = project(stroke.to);
        auto normal = Pointf{from.y - to.y, to.x - from.x};
        if (normal.norm() < 0.001f) continue;
        normal.normTo(1);
        const float half = stroke.width * scale * .5f;
        const std::array offsets{-half - 1.4f, -half, half, half + 1.4f};
        const int base = static_cast<int>(vertices.size());
        for (int i = 0; i < 4; ++i)
        {
            const auto a = from + normal * offsets[i], b = to + normal * offsets[i];
            const SDL_FColor color{stroke.color.r / 255.0f, stroke.color.g / 255.0f,
                stroke.color.b / 255.0f, i == 0 || i == 3 ? 0.0f : stroke.color.a / 255.0f * alpha};
            vertices.push_back({{a.x, a.y}, color, {}});
            vertices.push_back({{b.x, b.y}, color, {}});
        }
        for (int i = 0; i < 3; ++i)
        {
            const int a = base + i * 2;
            indices.insert(indices.end(), {a, a + 1, a + 2, a + 1, a + 3, a + 2});
        }
    }
    Engine::getInstance()->renderColoredMesh(vertices, indices);
}
