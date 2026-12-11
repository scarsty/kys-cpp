#include "BattleSceneRenderCommon.h"
#include "ScenePreloader.h"

#include "BattleSceneRenderMath.h"
#include "BattleVfxRenderer.h"
#include "Font.h"
#include "SystemSettings.h"
#include "strfunc.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <stdexcept>
#include <utility>

bool BattleSceneRenderCommon::fogOfWarActive() const
{
    return SystemSettings::getInstance()->data().battleFogOfWar;
}

bool BattleSceneRenderCommon::visibleInFog(Pointf position, bool isFormationPreview) const
{
    // Keep enemy positions visible during deployment while shading them with fog-of-war lighting.
    return isFormationPreview || !fogOfWarActive() || fog_.visible(position);
}

bool BattleSceneRenderCommon::unitVisibleInFog(
    const BattleSceneUnitStore& units,
    int unitId,
    bool isFormationPreview) const
{
    const auto& unit = units.requireRuntimeUnit(unitId);
    return unit.team == 0 || unit.feignedDeathFrames > 0
        || visibleInFog(units.presentationPosition(unitId), isFormationPreview)
        || units.combatVisible(unitId);
}

bool BattleSceneRenderCommon::effectVisibleInFog(
    const BattleSceneUnitStore& units,
    const BattleAttackEffect& effect,
    Pointf position,
    bool isFormationPreview) const
{
    return visibleInFog(position, isFormationPreview)
        || (effect.SourceUnitId >= 0 && unitVisibleInFog(units, effect.SourceUnitId, isFormationPreview))
        || (effect.TargetUnitId >= 0 && unitVisibleInFog(units, effect.TargetUnitId, isFormationPreview))
        || (effect.FollowUnitId >= 0 && unitVisibleInFog(units, effect.FollowUnitId, isFormationPreview));
}

void BattleSceneRenderCommon::resetFogOfWar(BattleSceneMapState& map, int coordCount, int tileW)
{
    const int cells = coordCount * 2;
    std::vector<std::uint8_t> blockers((cells + 1) * (cells + 1));
    for (int y = 0; y <= cells; ++y)
    {
        for (int x = 0; x <= cells; ++x)
        {
            const auto cell = map.pos90To45(x * tileW, y * tileW);
            blockers[y * (cells + 1) + x] = !map.isOutLine(cell.x, cell.y)
                && map.isBuilding(cell.x, cell.y);
        }
    }
    fog_.reset(cells, static_cast<float>(tileW), std::move(blockers));
}

void BattleSceneRenderCommon::updateFogOfWar(
    const BattleSceneUnitStore& units,
    const std::deque<BattleAttackEffect>& attackEffects,
    const BattleGroundSlam& groundSlams,
    const BattleAreaEffectSnapshot& areaEffects,
    bool isFormationPreview)
{
    constexpr float sightRadius = 36.0f * 10.0f;
    bool sightChanged{};
    if (fogOfWarActive())
    {
        fog_allies_.clear();
        for (const auto& unit : units.runtimeUnits())
            if (unit.team == 0 && unit.alive) fog_allies_.push_back(unit.motion.position);
        // Compute this frame's shared vision first before deciding which effects can illuminate the ground.
        constexpr float FogPositionTolerance = 4.0f;
        sightChanged = fog_.updateVisibility(fog_allies_, sightRadius, FogPositionTolerance);
    }
    battle_lights_.clear();
    for (const auto& effect : attackEffects)
    {
        Pointf position = effect.Pos;
        if (effect.FollowUnitId >= 0)
            position += units.requireRuntimeUnit(effect.FollowUnitId).motion.position;
        if (!effectVisibleInFog(units, effect, position, isFormationPreview)) continue;
        appendBattleAttackLights(battle_lights_, effect, position);
    }
    for (const auto& wave : groundSlams.waves())
    {
        if (!visibleInFog(wave.position, isFormationPreview)) continue;
        const float fade = 1 - float(wave.ageFrames) / wave.durationFrames;
        battle_lights_.push_back({wave.position + Pointf{0, 0, 20}, wave.ultimate ? 150.0f : 115.0f,
            {wave.color.r, wave.color.g, wave.color.b, 255}, (wave.ultimate ? .35f : .20f) * fade, .65f * fade});
    }
    for (const auto& area : areaEffects.areas)
    {
        if (area.style == KysChess::Battle::BattleAreaVisualStyle::Fire && visibleInFog(area.center, isFormationPreview))
            battle_lights_.push_back({area.center, static_cast<float>((area.radiusTiles + 2) * area.tileWidth),
                {255, 148, 58, 255}, 0.35f, .55f});
    }
    fog_.setLights(battle_lights_);
    if (!sightChanged) return;
    const int size = fog_.textureSize();
    auto* engine = Engine::getInstance();
    if (!fog_texture_)
    {
        fog_texture_.reset(SDL_CreateTexture(engine->getRenderer(), SDL_PIXELFORMAT_RGBA32,
            SDL_TEXTUREACCESS_STATIC, size, size));
        if (!fog_texture_) throw std::runtime_error(SDL_GetError());
        SDL_SetTextureBlendMode(fog_texture_.get(), SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(fog_texture_.get(), SDL_SCALEMODE_LINEAR);
    }
    fog_.writeTerrainShades(fog_shades_);
    static_assert(sizeof(Color) == 4);
    if (!SDL_UpdateTexture(fog_texture_.get(), nullptr, fog_shades_.data(), size * sizeof(Color)))
    {
        throw std::runtime_error(SDL_GetError());
    }
}

void BattleSceneRenderCommon::prepareActorSprites(
    std::pmr::vector<BattlePreparedActorSprite>& out,
    const BattleSceneUnitStore& units,
    const std::unordered_map<int, int>& hurtFlashTimers,
    bool isFormationPreview,
    bool battleEnded,
    std::optional<Pointf> paperViewDir,
    std::optional<Pointf> paperRight) const
{
    out.clear();
    out.reserve(units.runtimeUnits().size());
    const bool fogActive = fogOfWarActive();
    const bool isPaper = paperViewDir.has_value() && paperRight.has_value();

    for (const auto& unit : units.runtimeUnits())
    {
        if (!unitVisibleInFog(units, unit.id, isFormationPreview)) continue;
        const auto& presentation = units.requirePresentation(unit.id);
        const int baseFaceTowards = realTowardsToFaceTowards(unit.motion.facing);
        const int faceTowards = isPaper
            ? realTowardsToPaperFaceTowards(unit.motion.facing, *paperViewDir, *paperRight, baseFaceTowards)
            : baseFaceTowards;
        const int renderActType = unit.alive ? unit.animation.actType : -1;
        const int renderActFrame = unit.alive ? unit.animation.actFrame : 0;
        const Pointf picFacing = isPaper
            ? BattleSceneRenderMath::realTowardsFromFaceTowards(faceTowards)
            : unit.motion.facing;
        auto* tex = fightGroupTexture(
            presentation.fightGroup,
            BattleSceneRenderMath::calRenderUnitPic(
                presentation.fightFrames,
                picFacing,
                renderActType,
                renderActFrame));
        if (!tex) continue;
        if (isPaper)
        {
            tex->load();
            if (!tex->getTexture()) continue;
        }

        const Pointf sortPos = units.presentationPosition(unit.id);
        Pointf pos = sortPos;
        if (!battleEnded && presentation.shake)
        {
            pos.x += BattleSceneRenderMath::unitShakeOffset(presentation.shake, unit.id);
        }

        Color color = calculateHurtFlashColor(hurtFlashTimers, unit.id, {255, 255, 255, 255});
        if (fogActive)
        {
            color = fog_.spriteLight(isPaper ? sortPos : pos, color, units.combatVisible(unit.id));
        }

        out.push_back({
            .unit = &unit,
            .tex = tex,
            .position = pos,
            .sortPosition = sortPos,
            .color = color,
            .white = static_cast<std::uint8_t>(unit.feignedDeathFrames > 0 ? 255 : 0),
            .faceTowards = faceTowards,
            .roleInfoAnchorZ = presentation.roleInfoAnchorZ,
            .castsShadow = unit.alive || unit.feignedDeathFrames > 0,
        });
    }
}

void BattleSceneRenderCommon::drawGroundSlams(
    const BattleSceneUnitStore& units,
    const std::deque<BattleAttackEffect>& attackEffects,
    const BattleGroundSlam& groundSlams,
    bool isFormationPreview,
    const std::function<std::optional<Pointf>(Pointf)>& project,
    std::pmr::memory_resource* frameMemory) const
{
    BattleWaveRenderer waveRenderer(frameMemory);
    for (const auto& effect : attackEffects)
    {
        if (!effect.WugongVfx || !KysChess::Battle::isBattleWave(effect.AttackForm)
            || effect.WugongPhase != BattleVfxPhase::Flight
            || !effectVisibleInFog(units, effect, effect.Pos, isFormationPreview)) continue;
        waveRenderer.draw(effect, project);
    }
    for (const auto& wave : groundSlams.waves())
    {
        if (!visibleInFog(wave.position, isFormationPreview)
            && (wave.sourceUnitId < 0 || !unitVisibleInFog(units, wave.sourceUnitId, isFormationPreview))
            && (wave.targetUnitId < 0 || !unitVisibleInFog(units, wave.targetUnitId, isFormationPreview))) continue;
        drawBattleGroundSlam(wave, project);
    }
}

void BattleSceneRenderCommon::drawWugongEffects(
    const BattleSceneUnitStore& units,
    const BattleStatusVfx& statusVfx,
    const std::deque<BattleAttackEffect>& attackEffects,
    bool isFormationPreview,
    const std::function<std::optional<BattleVfxProjection>(Pointf, Pointf)>& project,
    const std::function<std::optional<Pointf>(Pointf)>& projectPoint,
    std::pmr::memory_resource* frameMemory) const
{
    for (const auto& unit : units.runtimeUnits())
    {
        if (!unit.alive || !unitVisibleInFog(units, unit.id, isFormationPreview)) continue;
        const auto sprites = statusVfx.sprites(unit.id, frameMemory);
        if (sprites.empty()) continue;
        if (const auto projected = project(unit.motion.position, {1, 0}))
            drawBattleVfxSprites(sprites, projected->anchor, projected->scale);
    }
    for (const auto& effect : attackEffects)
    {
        if (!battleAttackUsesDirectionalSprite(effect)) continue;
        if (KysChess::Battle::isBattleWave(effect.AttackForm) && effect.WugongPhase == BattleVfxPhase::Flight) continue;
        Pointf position = effect.Pos;
        if (effect.FollowUnitId >= 0)
            position += units.requireRuntimeUnit(effect.FollowUnitId).motion.position;
        if (effectVisibleInFog(units, effect, position, isFormationPreview))
            drawBattleAttackEffect(effect, position, project, projectPoint, frameMemory);
    }
}

void BattleSceneRenderCommon::renderRefractedBattleScene(
    std::span<const BattleAirTearingRing> rings,
    BattleAirTearingMesh& mesh,
    std::pmr::memory_resource* frameMemory,
    std::optional<Rect> sceneSource)
{
    auto* engine = Engine::getInstance();
    auto* scene = engine->getTexture("scene");
    const auto blitSceneToMain = [&] {
        if (!sceneSource)
        {
            engine->renderTextureToMain("scene");
            return;
        }
        engine->setRenderMainTexture();
        Rect src = *sceneSource;
        engine->renderTexture(scene, &src, nullptr);
    };
    if (rings.empty())
    {
        blitSceneToMain();
        return;
    }
    const FPoint canvas{float(engine->getUIWidth()), float(engine->getUIHeight())};
    if (!mesh.build(canvas, rings, frameMemory))
    {
        blitSceneToMain();
        return;
    }
    if (sceneSource)
    {
        int sceneW{}, sceneH{};
        Engine::getTextureSize(scene, sceneW, sceneH);
        if (sceneW > 0 && sceneH > 0)
        {
            const float u0 = float(sceneSource->x) / sceneW;
            const float v0 = float(sceneSource->y) / sceneH;
            const float uScale = float(sceneSource->w) / sceneW;
            const float vScale = float(sceneSource->h) / sceneH;
            for (auto& uv : mesh.uv)
            {
                uv.x = u0 + uv.x * uScale;
                uv.y = v0 + uv.y * vScale;
            }
        }
    }
    engine->setRenderMainTexture();
    engine->renderNormalizedTextureMesh(scene, mesh.destination, mesh.uv, mesh.indices);
    // Refraction lacks visual cues on flat ground; add two brief optical highlight arcs while keeping the center transparent.
    static const auto arcDirections = [] {
        std::array<std::array<FPoint, 21>, 2> directions;
        const std::array starts{-2.6f, .45f};
        for (std::size_t arc = 0; arc < starts.size(); ++arc)
            for (std::size_t i = 0; i < directions[arc].size(); ++i)
            {
                const float angle = starts[arc] + i * .065f;
                directions[arc][i] = {std::cos(angle), std::sin(angle)};
            }
        return directions;
    }();
    auto* renderer = engine->getRenderer();
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    for (const auto& ring : rings)
    {
        const auto alpha = static_cast<uint8_t>(std::clamp(ring.strength * 10.0f, 0.0f, 95.0f));
        if (alpha == 0) continue;
        SDL_SetRenderDrawColor(renderer, 225, 255, 250, alpha);
        for (const auto& directions : arcDirections)
        {
            auto points = directions;
            for (auto& point : points)
                point = {ring.center.x + point.x * ring.radius, ring.center.y + point.y * ring.radius};
            SDL_RenderLines(renderer, points.data(), static_cast<int>(points.size()));
        }
    }
}

namespace
{
constexpr int MinFloatingSize = 14;
constexpr int MaxFloatingSize = 26;

int floatingTextSize(int size)
{
    return std::clamp((size * 2 + 1) / 3, MinFloatingSize, MaxFloatingSize);
}
}

void BattleSceneRenderCommon::queueFloatingTextGlyphs(ScenePreloader::LoadQueue& loads, const std::string& skillNames)
{
    for (int size = MinFloatingSize; size <= MaxFloatingSize; ++size)
    {
        std::string text = "0123456789+-%!./×x()暴擊閃避格擋治療回復中毒流血灼燒眩暈護盾挪移處決！";
        if (size == floatingTextSize(36)) text += skillNames;
        loads.add("戰鬥文字", [size, text = Font::getInstance()->localize(text), offset = std::size_t{}](bool) mutable {
            offset = Font::getInstance()->warmNextGlyph(text, offset, size);
            return ScenePreloader::LoadProgress{offset, text.size()};
        });
    }
}

void BattleSceneRenderCommon::drawBattleFloatingTexts(std::span<BattleFloatingTextDraw> labels)
{
    const auto* engine = Engine::getInstance();
    const UiSize canvas{engine->getUIWidth(), engine->getUIHeight()};
    std::stable_sort(labels.begin(), labels.end(), [](const auto& a, const auto& b) {
        return std::pair{a.size, a.effect->DamageAmount} < std::pair{b.size, b.effect->DamageAmount};
    });
    auto* font = Font::getInstance();
    for (const auto& label : labels)
    {
        if (label.anchor.x < -80 || label.anchor.x > canvas.w + 80
            || label.anchor.y < -80 || label.anchor.y > canvas.h + 80) continue;
        const auto& text = *label.effect;
        const int size = floatingTextSize(label.size);
        const int width = (size / 2) * Font::getTextDrawSize(text.Text);
        const auto rect = BattleSceneRenderMath::placeFloatingText(
            {static_cast<int>(label.anchor.x) - width / 2, static_cast<int>(label.anchor.y), width, size + 2}, canvas);
        const auto alpha = battleTextRenderAlpha(text);
        font->draw(text.Text, size, rect.x + 1, rect.y + 1, {12, 17, 26, 255}, alpha);
        font->draw(text.Text, size, rect.x, rect.y, text.color, alpha);
    }
}

std::optional<BattleRoleEchoRenderState> BattleSceneRenderCommon::roleEchoRenderState(
    const BattleSceneUnitStore& units,
    const BattleRoleEchoEffect& effect)
{
    assert(effect.SourceUnitId >= 0);
    assert(effect.TargetUnitId >= 0);

    const auto& source = units.requireRuntimeUnit(effect.SourceUnitId);
    if (!source.alive)
    {
        return std::nullopt;
    }
    const auto& target = units.requireRuntimeUnit(effect.TargetUnitId);
    auto facing = target.motion.position - source.motion.position;
    if (facing.norm() <= 0.01)
    {
        facing = source.motion.facing;
    }
    facing.z = 0.0f;
    facing.normTo(1.0f);

    Pointf offset{ -facing.y, facing.x, 0.0f };
    if ((effect.SourceUnitId & 1) != 0)
    {
        offset.x = -offset.x;
        offset.y = -offset.y;
    }
    offset.normTo(effect.Offset);
    return BattleRoleEchoRenderState{
        &source,
        source.motion.position + offset,
        facing,
    };
}

TextureWarpper* BattleSceneRenderCommon::fightGroupTexture(TextureGroup* group, int index)
{
    if (!group || index < 0 || index >= group->getTextureCount()) return nullptr;
    return group->group_[index];
}

std::array<int, 5> BattleSceneRenderCommon::readBattleFightFramesForGroup(TextureGroup* group)
{
    std::array<int, 5> fightFrames{};
    if (!group) return fightFrames;
    const auto frameText = group->getFileContent("fightframe.txt");
    std::vector<int> frames;
    strfunc::findNumbers(frameText, &frames);
    for (int index = 0; index < static_cast<int>(frames.size()) / 2; ++index)
    {
        fightFrames[frames[index * 2]] = frames[index * 2 + 1];
    }
    return fightFrames;
}

double BattleSceneRenderCommon::renderGroundY(const Pointf& position)
{
    return position.y / 2.0 - position.z;
}

Color BattleSceneRenderCommon::calculateHurtFlashColor(
    const std::unordered_map<int, int>& hurtFlashTimers,
    int unitId,
    const Color& baseColor)
{
    auto it = hurtFlashTimers.find(unitId);
    const int timer = it != hurtFlashTimers.end() ? it->second : 0;
    return BattleSceneRenderMath::hurtFlashColor(timer, baseColor);
}

int BattleSceneRenderCommon::realTowardsToPaperFaceTowards(
    const Pointf& dir,
    const Pointf& viewDir,
    const Pointf& paperRight,
    int currentFaceTowards)
{
    Pointf n = dir;
    n.z = 0;
    if (n.norm() == 0)
    {
        return currentFaceTowards;
    }
    n.normTo(1);
    const float right = n.x * paperRight.x + n.y * paperRight.y;
    const float forward = n.x * viewDir.x + n.y * viewDir.y;
    constexpr float rightEpsilon = 0.2f;
    if (std::abs(right) < rightEpsilon)
    {
        const bool keepRight = currentFaceTowards == Towards_RightUp || currentFaceTowards == Towards_RightDown;
        return keepRight ? (forward > 0 ? Towards_RightUp : Towards_RightDown)
                         : (forward > 0 ? Towards_LeftUp : Towards_LeftDown);
    }
    if (right > 0 && forward > 0) { return Towards_RightUp; }
    if (right > 0 && forward <= 0) { return Towards_RightDown; }
    if (right < 0 && forward >= 0) { return Towards_LeftUp; }
    if (right < 0 && forward < 0) { return Towards_LeftDown; }
    return currentFaceTowards;
}
