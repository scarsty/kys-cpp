#include "BattleVfxRenderer.h"
#include "Engine.h"
#include "TextureManager.h"
#include "ChessEftIds.h"
#include "BattleGroundSlam.h"
#include "BattleLightingMasks.h"
#include "BattlePresentationEffects.h"
#include "Camera.h"

#include <array>
#include <algorithm>
#include <cmath>
#include <format>

namespace
{
void drawAdditiveTextureMesh(Texture* texture, std::span<const FPoint> destination,
    std::span<const FPoint> source, std::span<const Color> colors, std::span<const int> indices,
    std::vector<int>& litIndices)
{
    BattleSceneRenderMath::collectLitTriangles(colors, indices, litIndices);
    if (litIndices.empty()) return;
    SDL_BlendMode previousBlend{};
    SDL_GetTextureBlendMode(texture, &previousBlend);
    // SDL 的幾何繪製已使用頂點顏色，無須改變貼圖的色調及透明度。
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_ADD);
    Engine::getInstance()->renderTextureMesh(texture, destination, source, colors, litIndices);
    SDL_SetTextureBlendMode(texture, previousBlend);
}
}

void BattleWaveRenderer::draw(const BattleAttackEffect& effect,
    const std::function<std::optional<Pointf>(Pointf)>& project)
{
    using namespace KysChess::Battle;
    assert(effect.WugongVfx && isBattleWave(effect.AttackForm) && effect.WugongPhase == BattleVfxPhase::Flight);
    const float radius = (effect.Pos - effect.TravelOrigin).norm();
    const auto path = std::format("eft/eft{:03}", battleWaveEftId(effect.WugongVfx->family));
    auto* textures = TextureManager::getInstance();
    const int count = textures->getTextureGroupCount(path);
    assert(count > 0);
    auto* texture = textures->getTexture(path, effect.Frame % count);
    texture->load();
    // 窄帶貼圖的亮脊固定在 u=.5；世界網格中心即正式判定的圓弧波前。
    constexpr int Columns = 4;
    constexpr int RingRows = 96;
    const bool ring = effect.AttackForm == BattleAttackForm::Ring;
    const int rows = ring ? RingRows : 24;
    static constexpr auto indices = [] {
        std::array<int, RingRows * Columns * 6> result{};
        BattleSceneRenderMath::writeGridIndices(Columns, RingRows, result);
        return result;
    }();
    static const auto ringDirections = [] {
        std::array<Pointf, RingRows + 1> directions;
        for (int row = 0; row <= RingRows; ++row)
            directions[row] = battleWaveFrontDirection(BattleAttackForm::Ring, {}, float(row) / RingRows, 0);
        return directions;
    }();
    std::array<float, Columns + 1> radii, sourceX;
    for (int column = 0; column <= Columns; ++column)
    {
        const float u = float(column) / Columns;
        radii[column] = std::max(0.0f, radius + (u - .5f) * 28 * battleFormVfxScale(effect.AttackForm));
        sourceX[column] = u * texture->w;
    }
    const int vertexCount = (rows + 1) * (Columns + 1);
    destination_.resize(vertexCount);
    source_.resize(vertexCount);
    const auto origin = effect.TravelOrigin + Pointf{0, 0, 2};
    for (int row = 0; row <= rows; ++row)
    {
        const float v = float(row) / rows;
        const auto direction = ring ? ringDirections[row]
            : battleWaveFrontDirection(effect.AttackForm, effect.RenderDirection, v, effect.FanSlope);
        const float sourceY = v * texture->h;
        for (int column = 0; column <= Columns; ++column)
        {
            const float radial = radii[column];
            const auto point = project(origin + Pointf{direction.x * radial, direction.y * radial});
            if (!point) return;
            const int index = row * (Columns + 1) + column;
            destination_[index] = {point->x, point->y};
            source_[index] = {sourceX[column], sourceY};
        }
    }
    const auto indexCount = static_cast<std::size_t>(rows * Columns * 6);
    colors_.assign(vertexCount, {255, 255, 255, battleAttackRenderAlpha(effect)});
    Engine::setColor(texture->getTexture(), {255, 255, 255, 255});
    Engine::getInstance()->renderTextureMesh(texture->getTexture(), destination_, source_, colors_,
        std::span{indices}.first(indexCount));
}

void drawBattleAttackEffect(const BattleAttackEffect& effect, Pointf position,
    const std::function<std::optional<BattleVfxProjection>(Pointf, Pointf)>& project,
    const std::function<std::optional<Pointf>(Pointf)>& projectPoint)
{
    using KysChess::Battle::BattleAttackForm;
    if (effect.AttackForm == BattleAttackForm::Chain && effect.WugongPhase == BattleVfxPhase::Flight)
    {
        const auto color = battleAttackLightColor(effect);
        drawBattleProjectedVfx(battleConductionGeometry(effect.TravelOrigin + Pointf{0, 0, BattleQiHeight},
            effect.TravelTarget + Pointf{0, 0, BattleQiHeight}, effect.Frame, effect.VisualAttackId,
            {color.r, color.g, color.b, 255}, battleAttackRenderAlpha(effect) / 255.0f), projectPoint);
        if (effect.WugongVfx)
        {
            const auto direction = effect.TravelTarget - effect.TravelOrigin;
            const auto point = project(effect.TravelTarget + Pointf{0, 0, BattleQiHeight}, direction);
            if (point)
                drawBattleWugongSprite(*effect.WugongVfx, BattleVfxPhase::Flight, effect.Frame, effect.TotalFrame,
                    point->anchor, point->scale * .48f * battleFormVfxScale(effect.AttackForm), point->angle, 1, battleAttackRenderAlpha(effect) / 255.0f);
        }
        return;
    }
    float spriteScale = battleFormVfxScale(effect.AttackForm);
    if (effect.WugongPhase == BattleVfxPhase::Impact)
    {
        if (usesOrdinaryRangedArt(effect)) spriteScale *= effect.UltimateCast ? .86f : .76f;
        else if (effect.UltimateCast) spriteScale *= 1.20f;
    }
    for (auto sample : battleAttackSpriteSamples(effect, position))
    {
        auto direction = sample.direction;
        direction.normXYTo(1);
        const auto point = project(sample.position, direction);
        if (!point) continue;
        if (effect.WugongVfx)
        {
            const auto phase = effect.WugongPhase;
            const auto draw = [&](int frame, float angle, float scale, float opacity) {
                drawBattleWugongSprite(*effect.WugongVfx, phase, frame, effect.TotalFrame,
                    point->anchor, point->scale * spriteScale * scale, angle, sample.reveal,
                    sample.alpha / 255.0f * opacity, effect.Through != 0);
            };
            if (phase == BattleVfxPhase::Impact && effect.CrossCutDirection)
            {
                auto casterDirection = *effect.CrossCutDirection;
                casterDirection.normXYTo(1);
                const auto caster = project(sample.position, casterDirection);
                const float firstAngle = caster ? caster->angle : point->angle;
                // 同側夾擊時仍分出兩道刀鋒；從兩側到達時沿用實際投影角度。
                const float cant = std::abs(std::sin(firstAngle - point->angle)) < .5f ? .55f : 0.0f;
                draw(effect.Frame + 2, firstAngle - cant, .78f, .72f);
                draw(effect.Frame, point->angle + cant, .84f, 1);
            }
            else draw(effect.Frame, point->angle, 1, 1);
        }
        else
            drawBattleVfxSprite(effect.VisualEffectId,
                effect.FollowUnitId >= 0 ? std::min(effect.Frame, effect.TotalEffectFrame - 1) : effect.Frame % effect.TotalEffectFrame,
                point->anchor, point->scale, point->angle, sample.reveal, sample.alpha / 255.0f);
    }
}

void drawBattleGroundSlam(const BattleGroundSlamWave& wave,
    const std::function<std::optional<Pointf>(Pointf)>& project)
{
    const auto anchor = project(wave.position);
    const auto x = project(wave.position + Pointf{96, 0, 0});
    const auto y = project(wave.position + Pointf{0, 96, 0});
    if (!anchor || !x || !y) return;
    const float scale = std::max((*x - *anchor).norm(), (*y - *anchor).norm()) / 96;
    const std::array sprites{BattleGroundSlam::sprite(wave)};
    drawBattleVfxSprites(sprites, *anchor, scale);
}

void BattleLightingRenderer::useMasks(const BattleLightingMasks* masks)
{
    masks_ = masks && masks->hasRegions() ? masks : nullptr;
}

void BattleLightingRenderer::drawSurface(Texture* texture, const BattleFogOfWar& lighting,
    std::span<const Pointf> world, std::span<const FPoint> destination,
    std::span<const FPoint> source, std::span<const int> indices, bool ground, std::uint8_t alpha)
{
    diffuse_.resize(world.size());
    for (std::size_t i = 0; i < world.size(); ++i)
    {
        auto color = lighting.surfaceLight(world[i], ground).diffuse;
        color.a = alpha;
        diffuse_[i] = color;
    }
    if (std::ranges::none_of(diffuse_, BattleSceneRenderMath::hasLightColor)) return;
    drawAdditiveTextureMesh(texture, destination, source, diffuse_, indices, lit_indices_);
}

template <typename Project>
void BattleLightingRenderer::drawActor(TextureWarpper& texture, const BattleFogOfWar& lighting,
    Pointf anchor, Pointf right, const Project& project, std::uint8_t alpha, float cellSize)
{
    if (alpha == 0) return;
    const auto left = anchor - right * texture.dx;
    const auto edge = anchor + right * (texture.w - texture.dx);
    const Pointf minimum{std::min(left.x, edge.x), std::min(left.y, edge.y),
        std::min(left.z, edge.z) + texture.dy - texture.h};
    const Pointf maximum{std::max(left.x, edge.x), std::max(left.y, edge.y),
        std::max(left.z, edge.z) + texture.dy};
    if (!lighting.hasLightInBounds(minimum, maximum)) return;
    // 保留手臂、衣袖與武器的受光範圍，只略過全透明的留白。
    actor_mesh_.build(
        {float(texture.w), float(texture.h)}, {float(texture.dx), float(texture.dy)}, cellSize, texture.alphaBounds());
    const auto& mesh = actor_mesh_;
    const auto size = mesh.local.size();
    if (size == 0) return;
    actor_destination_.resize(size);
    diffuse_.resize(size);
    scatter_.resize(size);
    for (std::size_t column = 0; column < mesh.stride; ++column)
    {
        const auto base = anchor + right * mesh.local[column].x;
        lighting.prepareActorLightColumn(base.x, base.y, base.z + mesh.local.back().z,
            base.z + mesh.local.front().z, actor_light_column_);
        for (std::size_t i = column; i < size; i += mesh.stride)
        {
            const auto position = base + Pointf{0, 0, mesh.local[i].z};
            actor_destination_[i] = project(position);
            auto light = actor_light_column_.sample(position.z);
            light.diffuse.a = light.scatter.a = alpha;
            diffuse_[i] = light.diffuse;
            scatter_[i] = light.scatter;
        }
    }
    if (std::ranges::none_of(diffuse_, BattleSceneRenderMath::hasLightColor)) return;
    drawAdditiveTextureMesh(texture.getTexture(), actor_destination_, mesh.source, diffuse_, mesh.indices, lit_indices_);
    if (std::ranges::none_of(scatter_, BattleSceneRenderMath::hasLightColor)) return;
    if (const auto* region = masks_ && !texture.tex_white ? masks_->find(texture) : nullptr)
    {
        for (auto& source : actor_mesh_.source)
        {
            source.x += region->origin.x;
            source.y += region->origin.y;
        }
        drawAdditiveTextureMesh(region->texture, actor_destination_, mesh.source, scatter_, mesh.indices, lit_indices_);
        return;
    }
    texture.createWhiteTexture();
    if (auto* mask = texture.tex_white)
        drawAdditiveTextureMesh(mask, actor_destination_, mesh.source, scatter_, mesh.indices, lit_indices_);
}

void BattleLightingRenderer::drawClassicActor(TextureWarpper& texture, const BattleFogOfWar& lighting,
    Pointf anchor, FPoint screenAnchor, std::uint8_t alpha)
{
    drawActor(texture, lighting, anchor, {1, 0, 0}, [=](Pointf point) -> FPoint {
        return {screenAnchor.x + point.x - anchor.x, screenAnchor.y - point.z + anchor.z};
    }, alpha, BattleSceneRenderMath::ClassicActorLightCellSize);
}

void BattleLightingRenderer::drawPaperActor(TextureWarpper& texture, const BattleFogOfWar& lighting,
    Pointf anchor, Pointf right, const Camera& camera, std::uint8_t alpha)
{
    drawActor(texture, lighting, anchor, right, [&](Pointf point) -> FPoint {
        const auto screen = camera.project(point);
        return {screen.x, screen.y};
    }, alpha, BattleSceneRenderMath::PaperActorLightCellSize);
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
    constexpr std::array indices{0, 1, 2, 1, 3, 2, 2, 3, 4, 3, 5, 4};
    std::array<Color, 6> colors;
    const float opacityScale = 255 * std::clamp(alpha, 0.0f, 1.0f);
    for (std::size_t i = 0; i < colors.size(); ++i)
        colors[i] = {255, 255, 255, static_cast<uint8_t>(mesh.opacity[i] * opacityScale)};
    auto* engine = Engine::getInstance();
    engine->setColor(texture->getTexture(), {255, 255, 255, 255});
    engine->renderTextureMesh(texture->getTexture(), mesh.positions, mesh.source, colors, indices);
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

void drawBattleWugongSprite(const BattleVfxProfile& profile, BattleVfxPhase phase,
    int frame, int duration, Pointf anchor, float scale, float angle, float reveal,
    float alpha, bool piercing)
{
    const int eftId = battleWugongEftId(profile, phase);
    if (phase == BattleVfxPhase::Strike)
    {
        if (frame >= BattleMeleeStrikeFrames) return;
        duration = BattleMeleeStrikeFrames;
    }
    const auto path = std::format("eft/eft{:03}", eftId);
    const int count = TextureManager::getInstance()->getTextureGroupCount(path);
    assert(count > 0 && duration > 0);
    const int sprite = phase == BattleVfxPhase::Flight ? frame % count : std::min(frame * count / duration, count - 1);
    const float contactScale = piercing && phase == BattleVfxPhase::Impact
        && !KysChess::isSignatureBattleEffect(profile.flightEftId) ? .72f : 1.0f;
    drawBattleVfxSprite(eftId, sprite, anchor, scale * contactScale,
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
    const float cos = std::cos(angle), sin = std::sin(angle);
    const auto project = [&](Pointf p)
    {
        p.x *= lengthScale;
        return anchor + Pointf{(p.x * cos - p.y * sin) * scale, (p.x * sin + p.y * cos) * scale};
    };
    for (const auto& stroke : geometry)
    {
        const auto from = project(stroke.from), to = project(stroke.to);
        auto normal = Pointf{from.y - to.y, to.x - from.x};
        const float lengthSquared = normal.x * normal.x + normal.y * normal.y;
        if (lengthSquared < 0.001f * 0.001f) continue;
        normal *= 1.0f / std::sqrt(lengthSquared);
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
