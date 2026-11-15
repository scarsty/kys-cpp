#include "BattleVfxRenderer.h"
#include "Engine.h"
#include "BattleSceneRenderMath.h"
#include "TextureManager.h"
#include "ChessEftIds.h"

#include <array>
#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>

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
        drawBattleVfxSprite(sprite.eftId, sprite.frame, anchor + sprite.offset * scale,
            sprite.scale * scale, 0, 1, sprite.alpha);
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
    const int sprite = phase == BattleVfxPhase::Flight ? frame % count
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
