#include "BattleSceneHades.h"
#include "BattleVfxRenderer.h"
#include "Audio.h"
#include "BattleLogPresenter.h"
#include "BattleLogView.h"
#include "BattleScenePauseControl.h"
#include "BattleScenePresentationConstants.h"
#include "BattleSetupFactory.h"
#include "Button.h"
#include "ChessGameSession.h"
#include "ChessGuiBattleFlow.h"
#include "ChessPvp.h"
#include "ChessSelectionScreen.h"
#include "ChessUiCommon.h"
#include "ChessUiStyle.h"
#include "Engine.h"
#include "Find.h"
#include "Font.h"
#include "GameUtil.h"
#include "Menu.h"
#include "PaperCameraControlMath.h"
#include "SystemSettings.h"
#include "TextureManager.h"
#include "UIRenderer.h"
#include "UiFlow.h"
#include "Weather.h"
#include "battle/BattleAttackSystem.h"
#include "battle/BattleCombatIntent.h"
#include "battle/BattleInitialization.h"
#include "battle/BattleOperation.h"
#include "battle/BattlePresentationVisuals.h"
#include "battle/BattleStatusSystem.h"
#include "filefunc.h"
#include "strfunc.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <numeric>
#include <set>
#include <stdexcept>
#include <tuple>
#include <unordered_map>
#include <utility>

namespace
{
constexpr float CAMERA_DEATH_ZOOM_SCALE = 0.5f;        // 0.5 == original half-screen zoom; 1.0 disables zoom
constexpr int CAMERA_ZOOM_EASE_FRAMES = 0;             // 0 restores the old hard snap zoom; higher = softer zoom edges
constexpr double CORPSE_SHADOW_Y_OFFSET_RATIO = 0.1;
constexpr double CORPSE_BODY_SCALE_X = 0.5;
constexpr double CORPSE_BODY_SCALE_Y = 1.0;
constexpr int BATTLE_COORD_COUNT = BATTLEMAP_COORD_COUNT;
constexpr int ROLE_STATUS_BAR_WIDTH = 48;
constexpr int ROLE_STATUS_BAR_HEIGHT = 6;
constexpr int ROLE_STATUS_BAR_Y = -120;
constexpr int ROLE_STATUS_BAR_STEP_Y = ROLE_STATUS_BAR_HEIGHT + ROLE_STATUS_BAR_HEIGHT / 3;
constexpr int ROLE_STATUS_BAR_MP_Y = ROLE_STATUS_BAR_Y + ROLE_STATUS_BAR_STEP_Y;
constexpr int ROLE_STATUS_BAR_FROZEN_Y = ROLE_STATUS_BAR_Y + ROLE_STATUS_BAR_STEP_Y * 2;
constexpr double BATTLE_FRAME_PROFILE_SLOW_MS = 4.0;

void renderRefractedBattleScene(std::span<const BattleAirTearingRing> rings)
{
    auto* engine = Engine::getInstance();
    if (rings.empty())
    {
        engine->renderTextureToMain("scene");
        return;
    }
    const Pointf canvas{float(engine->getUIWidth()), float(engine->getUIHeight())};
    auto* texture = engine->getTexture("scene");
    int textureW{}, textureH{};
    Engine::getTextureSize(texture, textureW, textureH);
    constexpr int Columns = 160;
    constexpr int Rows = 90;
    std::vector<FPoint> vertices;
    std::vector<FPoint> samples;
    std::vector<int> indices;
    vertices.reserve((Columns + 1) * (Rows + 1));
    samples.reserve(vertices.capacity());
    indices.reserve(Columns * Rows * 6);
    for (int y = 0; y <= Rows; ++y)
    {
        for (int x = 0; x <= Columns; ++x)
        {
            const Pointf destination{canvas.x * x / Columns, canvas.y * y / Rows};
            const auto source = BattleAirTearing::sourceSample(destination, canvas, rings);
            vertices.push_back({destination.x, destination.y});
            samples.push_back({source.x * textureW / canvas.x, source.y * textureH / canvas.y});
            if (x < Columns && y < Rows)
            {
                const int a = y * (Columns + 1) + x;
                const int b = a + Columns + 1;
                indices.insert(indices.end(), {a, a + 1, b, a + 1, b + 1, b});
            }
        }
    }
    engine->setRenderMainTexture();
    engine->renderTextureMesh(texture, vertices, samples, {}, indices);
    // 折射在純色地面上缺少參照，補上兩段短暫光學亮邊，仍保留中心的透明穿透感。
    for (const auto& ring : rings)
    {
        const auto alpha = static_cast<uint8_t>(std::clamp(ring.strength * 10.0f, 0.0f, 95.0f));
        if (alpha == 0) continue;
        for (const float start : {-2.6f, 0.45f})
        {
            for (int i = 0; i < 20; ++i)
            {
                const float a = start + i * 0.065f;
                const float b = a + 0.065f;
                engine->drawLine({225, 255, 250, alpha},
                    {ring.center.x + std::cos(a) * ring.radius, ring.center.y + std::sin(a) * ring.radius},
                    {ring.center.x + std::cos(b) * ring.radius, ring.center.y + std::sin(b) * ring.radius});
            }
        }
    }
}

struct BattleFloatingTextDraw
{
    const BattleTextEffect* effect{ };
    UiPoint anchor;
    int size{ };
};

void drawBattleFloatingTexts(std::vector<BattleFloatingTextDraw> labels)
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
        const int size = std::clamp((label.size * 2 + 1) / 3, 14, 26);
        const int width = (size / 2) * Font::getTextDrawSize(text.Text);
        const auto rect = BattleSceneRenderMath::placeFloatingText(
            {static_cast<int>(label.anchor.x) - width / 2, static_cast<int>(label.anchor.y), width, size + 2}, canvas);
        const auto alpha = battleTextRenderAlpha(text);
        font->draw(text.Text, size, rect.x + 1, rect.y + 1, {12, 17, 26, 255}, alpha);
        font->draw(text.Text, size, rect.x, rect.y, text.color, alpha);
    }
}

constexpr float PAPER_CAMERA_FOV = 60.0f;
constexpr float PAPER_CAMERA_CLASSIC_VIEW_ANGLE = -0.17453292520f;
constexpr float PAPER_FREE_CAMERA_ROTATE_SPEED = 0.035f;
constexpr float PAPER_FREE_CAMERA_HEIGHT_SPEED = 6.0f;
constexpr float PAPER_FREE_CAMERA_PAN_SPEED = 10.0f;
constexpr float PAPER_CAMERA_MIN_DISTANCE = 220.0f;
constexpr float PAPER_CAMERA_MAX_DISTANCE = 1200.0f;
constexpr float PAPER_CAMERA_ZOOM_STEP = 24.0f;
constexpr float PAPER_CAMERA_MOUSE_WHEEL_ZOOM_STEP = 80.0f;
constexpr float PAPER_CAMERA_MIN_HEIGHT = 80.0f;
constexpr float PAPER_CAMERA_MAX_HEIGHT = 520.0f;
constexpr int PAPER_DEATH_SHAKE_FRAMES = 60;
constexpr float PAPER_AUTO_CENTER_DEAD_ZONE = 18.0f;
constexpr float PAPER_AUTO_CENTER_MAX_STEP = 16.0f;
constexpr float PAPER_GROUND_MESH_CENTER_RATIO = 0.64f;
constexpr int PAPER_GROUND_MESH_TARGET_DIVISIONS = 160;
constexpr int PAPER_GROUND_MESH_EXTENSION_DIVISIONS_PER_SIDE = 10;
constexpr int PAPER_GROUND_MESH_ORIGINAL_EDGE_DIVISIONS_PER_SIDE = 18;
constexpr float PAPER_GROUND_EDGE_FADE_TILE_COUNT = 16.0f;
constexpr float PAPER_GROUND_HORIZON_FADE_START_RATIO = 0.72f;
constexpr float PAPER_GROUND_HORIZON_FADE_END_RATIO = 1.35f;
constexpr float PAPER_GROUND_RADIAL_FADE_START_RATIO = 0.34f;
constexpr float PAPER_GROUND_RADIAL_FADE_END_RATIO = 0.48f;
constexpr uint8_t PAPER_GROUND_EDGE_MIN_ALPHA = 0;
constexpr uint8_t PAPER_GROUND_HORIZON_MIN_ALPHA = 0;

void zoomPaperCameraKeepingPitch(float& distance, float& height, float targetDistance)
{
    assert(distance > 0.0f);
    const float heightPerDistance = height / distance;
    const float minDistance = std::max(PAPER_CAMERA_MIN_DISTANCE, PAPER_CAMERA_MIN_HEIGHT / heightPerDistance);
    const float maxDistance = std::min(PAPER_CAMERA_MAX_DISTANCE, PAPER_CAMERA_MAX_HEIGHT / heightPerDistance);
    distance = std::clamp(targetDistance, minDistance, maxDistance);
    height = distance * heightPerDistance;
}

bool isPaperWallTile(int num)
{
    return (num >= 701 && num <= 1139)
        || (num >= 1410 && num <= 1436)
        || (num >= 1505 && num <= 1621)
        || (num >= 1816 && num <= 1849)
        || (num >= 2116 && num <= 2144)
        || (num >= 2184 && num <= 2285);
}

struct RuntimeFrozenStatus
{
    int frames{};
    int maxFrames{};
};

RuntimeFrozenStatus runtimeFrozenStatusForUnit(
    const KysChess::Battle::BattleRuntimeSession* session,
    int unitId)
{
    if (session == nullptr)
    {
        return {};
    }
    const auto& record = session->runtime().units.require(unitId);
    return {
        record.status.effects.remainingFrames(KysChess::BattleStatusKind::Stun),
        record.status.effects.maximumFrames(KysChess::BattleStatusKind::Stun),
    };
}

struct RoleEchoRenderState
{
    const KysChess::Battle::BattleRuntimeUnit* source = nullptr;
    Pointf position;
    Pointf facing;
};

std::optional<RoleEchoRenderState> roleEchoRenderState(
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
    return RoleEchoRenderState{
        &source,
        source.motion.position + offset,
        facing,
    };
}

Pointf normalizeOr(Pointf value, Pointf fallback)
{
    if (value.norm() == 0)
    {
        value = fallback;
    }
    if (value.norm() != 0)
    {
        value.normTo(1);
    }
    return value;
}

int realTowardsToPaperFaceTowards(const Pointf& dir, const Pointf& viewDir, const Pointf& paperRight, int currentFaceTowards)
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

bool pointsInCameraFront(Camera& camera, const std::vector<Pointf>& points)
{
    for (const auto& point : points)
    {
        if (camera.getDepth(point) <= camera.getNearPlane())
        {
            return false;
        }
    }
    return true;
}

void renderProjectedQuad(Camera& camera, Texture* texture, const std::vector<Pointf>& world,
    const std::vector<FPoint>& source, Color color = {255, 255, 255, 255})
{
    if (!texture || world.size() != 4 || !pointsInCameraFront(camera, world))
    {
        return;
    }
    auto projected = camera.getProj(world);
    std::vector<FPoint> destination;
    destination.reserve(projected.size());
    for (const auto& point : projected)
    {
        destination.push_back({ static_cast<float>(point.x), static_cast<float>(point.y) });
    }
    Engine::getInstance()->renderTextureMesh(texture, destination, source,
        std::vector<Color>(4, color), {0, 1, 2, 2, 3, 0});
}

void renderProjectedPlaneMesh(Camera& camera, Texture* texture, const std::vector<Pointf>& world,
    const std::vector<FPoint>& source, int columns, int rows, Color color = {255, 255, 255, 255})
{
    if (!texture || world.size() != 4 || source.size() != 4 || !pointsInCameraFront(camera, world))
    {
        return;
    }

    columns = std::clamp(columns, 1, 32);
    rows = std::clamp(rows, 1, 32);
    std::vector<FPoint> destination;
    std::vector<FPoint> meshSource;
    std::vector<int> indices;
    destination.reserve((columns + 1) * (rows + 1));
    meshSource.reserve((columns + 1) * (rows + 1));
    indices.reserve(columns * rows * 6);

    for (int row = 0; row <= rows; ++row)
    {
        const float v = static_cast<float>(row) / rows;
        for (int column = 0; column <= columns; ++column)
        {
            const float u = static_cast<float>(column) / columns;
            const Pointf top = world[0] * (1.0f - u) + world[1] * u;
            const Pointf bottom = world[3] * (1.0f - u) + world[2] * u;
            const auto projected = camera.getProj({ top * (1.0f - v) + bottom * v }).front();
            destination.push_back({ projected.x, projected.y });

            const FPoint sourceTop = {
                source[0].x + (source[1].x - source[0].x) * u,
                source[0].y + (source[1].y - source[0].y) * u,
            };
            const FPoint sourceBottom = {
                source[3].x + (source[2].x - source[3].x) * u,
                source[3].y + (source[2].y - source[3].y) * u,
            };
            meshSource.push_back({
                sourceTop.x + (sourceBottom.x - sourceTop.x) * v,
                sourceTop.y + (sourceBottom.y - sourceTop.y) * v,
            });
        }
    }

    for (int row = 0; row < rows; ++row)
    {
        for (int column = 0; column < columns; ++column)
        {
            const int topLeft = row * (columns + 1) + column;
            const int topRight = topLeft + 1;
            const int bottomLeft = topLeft + columns + 1;
            const int bottomRight = bottomLeft + 1;
            indices.insert(indices.end(), { topLeft, topRight, bottomRight, bottomRight, bottomLeft, topLeft });
        }
    }
    Engine::getInstance()->renderTextureMesh(texture, destination, meshSource,
        std::vector<Color>(destination.size(), color), indices);
}

float smoothStep(float edge0, float edge1, float value)
{
    if (edge1 <= edge0)
    {
        return value >= edge1 ? 1.0f : 0.0f;
    }
    const float t = std::clamp((value - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

float smoothStep(float t)
{
    t = (std::max)(0.0f, (std::min)(t, 1.0f));
    return t * t * (3.0f - 2.0f * t);
}

float cameraZoomBlend(int closeUp, int closeUpTotal)
{
    if (closeUp <= 0 || closeUpTotal <= 0)
    {
        return 0.0f;
    }

    if (CAMERA_ZOOM_EASE_FRAMES <= 0)
    {
        return 1.0f;
    }

    int easeFrames = std::max(1, std::min(CAMERA_ZOOM_EASE_FRAMES, closeUpTotal / 2));
    int elapsed = closeUpTotal - closeUp;
    if (elapsed < easeFrames)
    {
        return smoothStep(static_cast<float>(elapsed) / easeFrames);
    }
    if (closeUp < easeFrames)
    {
        return smoothStep(static_cast<float>(closeUp) / easeFrames);
    }
    return 1.0f;
}

double renderGroundY(const Pointf& position)
{
    return position.y / 2.0 - position.z;
}

Color attackLightColor(const BattleAttackEffect& effect)
{
    if (effect.WugongVfx)
    {
        const auto color = effect.WugongVfx->color;
        return {color.r, color.g, color.b, 255};
    }
    if (effect.RoleEffectType == KysChess::Battle::BattleRoleEffectType::FireCue) return {255, 152, 64, 255};
    if (KysChess::isMeridianBattleEffect(effect.VisualEffectId)) return {184, 255, 222, 255};
    if (effect.VisualEffectId == KysChess::EFT_PALM_PROJECTILE
        || effect.VisualEffectId == KysChess::EFT_PALM_CAST) return {180, 232, 255, 255};
    return battleAttackUsesDirectionalSprite(effect) ? Color{255, 222, 160, 255} : Color{160, 212, 255, 255};
}

double corpseShadowY(const Pointf& position, const TextureWarpper& tex)
{
    return renderGroundY(position) + tex.dy * CORPSE_SHADOW_Y_OFFSET_RATIO;
}

Point corpseShadowRenderPosition(
    const TextureWarpper& tex,
    const Point& bodyRenderPosition,
    double bodyScaleX,
    double bodyScaleY,
    double shadowScaleX,
    double shadowScaleY)
{
    const double bodyCenterX = bodyRenderPosition.x - tex.dx + tex.w * bodyScaleX / 2.0;
    const double bodyCenterY = bodyRenderPosition.y - tex.dy + tex.h * bodyScaleY / 2.0;
    return {
        static_cast<int>(bodyCenterX - tex.w * shadowScaleX / 2.0 + tex.dx),
        static_cast<int>(bodyCenterY - tex.h * shadowScaleY / 2.0 + tex.dy),
    };
}

Point rotatedAnchorRenderPosition(const TextureWarpper& tex, int anchorX, int anchorY, double zoomX, double zoomY, double angle)
{
    if (angle == 0.0)
    {
        return { anchorX, anchorY };
    }

    const double width = tex.w * zoomX;
    const double height = tex.h * zoomY;
    const double centerX = width / 2.0;
    const double centerY = height / 2.0;
    const double localAnchorX = tex.dx - centerX;
    const double localAnchorY = tex.dy - centerY;
    const double radians = angle * M_PI / 180.0;
    const double rotatedAnchorX = localAnchorX * std::cos(radians) - localAnchorY * std::sin(radians);
    const double rotatedAnchorY = localAnchorX * std::sin(radians) + localAnchorY * std::cos(radians);

    return {
        static_cast<int>(anchorX + tex.dx - centerX - rotatedAnchorX),
        static_cast<int>(anchorY + tex.dy - centerY - rotatedAnchorY),
    };
}

std::array<int, 5> readBattleFightFramesForHeadId(int headId)
{
    std::array<int, 5> fightFrames{};
    const auto textGroup = std::format("fight/fight{:03}", headId);
    const auto frameText = TextureManager::getInstance()->getTextureGroup(textGroup)->getFileContent("fightframe.txt");
    std::vector<int> frames;
    strfunc::findNumbers(frameText, &frames);
    for (int index = 0; index < static_cast<int>(frames.size()) / 2; ++index)
    {
        fightFrames[frames[index * 2]] = frames[index * 2 + 1];
    }
    return fightFrames;
}

struct BattleSceneRuntimeFrameEffects
{
    void playEffectSound(int effectSoundId)
    {
        Audio::getInstance()->playESound(effectSoundId);
    }

    void playAttackSound(int attackSoundId)
    {
        Audio::getInstance()->playASound(attackSoundId);
    }

    void rumble(int lowFrequency, int highFrequency, int durationMs)
    {
        Engine::getInstance()->gameControllerRumble(lowFrequency, highFrequency, durationMs);
    }

    int textDrawSize(const std::string& text)
    {
        return Font::getTextDrawSize(text);
    }

    int effectFrameCount(const std::string& path)
    {
        return TextureManager::getInstance()->getTextureGroupCount(path);
    }
};
}    // namespace

BattleSceneHades::BattleSceneHades(
    KysChess::ChessGameSession& session, std::optional<int> playbackSpeed,
    std::optional<int> pauseAtFrame, bool pauseOnDeath) :
    session_transition_source_(&session),
    playback_speed_override_(playbackSpeed),
    pause_at_frame_(pauseAtFrame),
    pause_on_death_(pauseOnDeath),
    frame_applier_({
        scene_units_,
        attack_effects_,
        role_echo_effects_,
        text_effects_,
        area_effects_,
        hurt_flash_timers_,
        rand_,
        pos_,
        result_,
        playback_pacing_,
        camera_shake_updates_remaining_,
        x_,
        y_,
        camera_,
        frame_applier_camera_bounds_,
        manual_camera_enabled_,
    })
{
    setBackgroundPolicy(UiBackground::None);
    onShortcut(K_O, [this]
        {
            toggleCameraMode();
        });
    rand_.set_seed();
    onBack([this]
        {
            dismissPieceInspector();
        });
    previous_music_ = Audio::getInstance()->getCurrentMusic();
    battle_map_.initialize(COORD_COUNT);
    assert(session.state().preparedBattle);
    assert(session.state().preparedBattle->chosenMapId >= 0);
    setID(session.state().preparedBattle->chosenMapId);
    updateFrameApplierContext();
}

const KysChess::Battle::BattleRuntimeSession* BattleSceneHades::activeRuntimeSession() const
{
    if (formation_preview_runtime_)
    {
        return &*formation_preview_runtime_;
    }
    return session_transition_source_->presentationBattleRuntime();
}
BattleSceneHades::~BattleSceneHades()
{
    Audio::getInstance()->playMusic(KysChess::isChessSceneMusic(previous_music_) ? KysChess::getRandomChessMusic() : previous_music_);
}

void BattleSceneHades::setID(int id)
{
    battle_id_ = id;
    const auto& content = session_transition_source_->content();
    const auto map = content.battleMaps().find(id);
    assert(map != content.battleMaps().end());
    const bool pvpArena = session_transition_source_->state().preparedBattle->layout
        == KysChess::PreparedChessBattleLayout::PvpArena;
    const int battlefieldId = pvpArena
        ? KysChess::ChessPvpMapLayout::BattlefieldId
        : map->second.battlefieldId;
    const auto battlefield = content.battlefields().find(battlefieldId);
    assert(battlefield != content.battlefields().end());
    battle_map_.loadBattlefield(battlefield->second);
}

bool BattleSceneHades::isManualCameraEnabled() const
{
    return battle_paused_
        || !camera_auto_center_
        || active_paper_battle_view_;
}

BattleSceneCameraBounds BattleSceneHades::makeCameraBounds() const
{
    return {
        static_cast<float>(COORD_COUNT * TILE_W * 2),
        static_cast<float>(COORD_COUNT * TILE_H * 2),
        static_cast<float>(render_center_x_),
        static_cast<float>(render_center_y_),
    };
}

Pointf BattleSceneHades::clampPaperCameraCenter(Pointf center) const
{
    const float groundExtent = static_cast<float>(COORD_COUNT * TILE_W * 2);
    return BattleSceneRenderMath::clampPaperCameraCenter(center, groundExtent, groundExtent);
}

Pointf BattleSceneHades::clampCameraCenterForActiveView(Pointf center) const
{
    return active_paper_battle_view_
        ? clampPaperCameraCenter(center)
        : BattleSceneCamera::clampCenter(center, makeCameraBounds());
}

Color BattleSceneHades::calculateHurtFlashColor(int unitId, const Color& baseColor) const
{
    auto it = hurt_flash_timers_.find(unitId);
    const int timer = it != hurt_flash_timers_.end() ? it->second : 0;
    return BattleSceneRenderMath::hurtFlashColor(timer, baseColor);
}

void BattleSceneHades::updateFrameApplierContext()
{
    frame_applier_camera_bounds_ = makeCameraBounds();
    manual_camera_enabled_ = isManualCameraEnabled();
}

void BattleSceneHades::initializeSceneRuntime(
    const KysChess::Battle::BattleRuntimeSession& runtime)
{
    inspected_unit_id_ = -1;
    inspector_pinned_ = false;
    inspector_layout_.page = 0;
    piece_hit_targets_.clear();
    initializeScenePresentationUnits(scene_units_.initialize(runtime));
    resetFogOfWar();
    air_tearing_.clear();
    ground_slams_.clear();
    status_vfx_.clear();
    std::vector<BattleStatusVfxUnit> statusUnits;
    for (const auto& record : runtime.runtime().units.all()) statusUnits.push_back(snapshotBattleStatusVfx(record));
    status_vfx_.synchronize(runtime.runtime().movement.frame, statusUnits, {}, {});

    const auto cameraCenter = KysChess::chessGuiInitialBattleCameraCenter(
        runtime.runtimeUnits(),
        [this](int x, int y) { return battle_map_.pos45To90(x, y); });
    pos_ = cameraCenter.world;
    const auto cameraCell = battle_map_.pos90To45(pos_.x, pos_.y);
    man_x_ = cameraCell.x;
    man_y_ = cameraCell.y;
    playback_pacing_ = {};
    camera_shake_updates_remaining_ = 0;
    x_ = 0;
    y_ = 0;
    half_speed_step_on_next_render_ = true;
    battle_paused_ = false;
    camera_.reset(pos_);
    pos_ = clampCameraCenterForActiveView(pos_);
}

void BattleSceneHades::initializeScenePresentationUnits(const std::vector<int>& unitIds)
{
    for (const int unitId : unitIds)
    {
        const auto& unit = scene_units_.requireRuntimeUnit(unitId);
        scene_units_.setFightFrames(unitId, readBattleFightFramesForHeadId(unit.headId));
    }
}

void BattleSceneHades::initializeFormationPreviewRuntime()
{
    assert(session_transition_source_);
    assert(session_transition_source_->state().phase == KysChess::ChessSessionPhase::BattlePreparation);
    assert(session_transition_source_->state().preparedBattle);
    auto input = KysChess::BattleSetupFactory::build(
        *session_transition_source_->state().preparedBattle,
        session_transition_source_->content(),
        session_transition_source_->state().options.battleFrameLimit);
    auto creation = KysChess::Battle::BattleRuntimeSession::createInitialized(std::move(input));
    formation_preview_runtime_.emplace(std::move(creation.session));
    initializeSceneRuntime(*formation_preview_runtime_);
}

void BattleSceneHades::initializeSessionBattleRuntime()
{
    assert(session_transition_source_);
    const auto* runtime = session_transition_source_->pendingBattleRuntime();
    const auto* initialization = session_transition_source_->pendingBattleInitialization();
    assert(runtime);
    assert(initialization);
    initializeSceneRuntime(*runtime);
    battle_report_.consumeInitialization(*initialization, *runtime);

    KysChess::Battle::BattlePresentationFrame frame;
    frame.visualEvents = initialization->visualEvents;
    frame.logEvents = initialization->logEvents;
    mapBattleWugongVisuals(frame, session_transition_source_->content());
    if (!frame.logEvents.empty() || !frame.visualEvents.empty())
    {
        BattleSceneRuntimeFrameEffects effects;
        updateFrameApplierContext();
        frame_applier_.apply(frame, effects);
    }

}

UiTask<void> BattleSceneHades::runPreBattlePositionSwapIfEnabled(UiFlow& ui)
{
    if (!session_transition_source_->state().options.positionSwapEnabled)
    {
        co_return;
    }

    using namespace KysChess;
    using ChessUiStyle::Icon;
    ChessSelectionScreen menu("戰前佈陣",
                              std::vector<ChessSelectionItem>{
                                  { .title = "地圖佈陣", .image = chessSelectionIcon(Icon::Map) },
                                  { .title = "列表佈陣", .image = chessSelectionIcon(Icon::List) },
                                  { .title = "開始戰鬥", .image = chessSelectionIcon(Icon::Play) },
                              });
    menu.setCommandMode(true);
    menu.setExitable(false);
    for (;;)
    {
        const int choice = co_await ui.run(menu);
        if (choice == 2)
        {
            co_return;
        }
        if (choice == 0)
        {
            co_await runPositionSwapLoop(ui);
        }
        else if (choice == 1)
        {
            co_await runListBasedSwap(ui);
        }
    }
}

void BattleSceneHades::drawBackground()
{
    piece_hit_targets_.clear();
    updateFogOfWar();
    if (active_paper_battle_view_)
    {
        drawPaperView();
    }
    else drawClassicView();
    Weather::getInstance()->draw();
}

void BattleSceneHades::draw()
{
    Font::getInstance()->draw(std::to_string(activeRuntimeSession()->runtime().movement.frame),
        20, 10, 10, { 255, 255, 255, 255 }, 200);
    drawBattleControls();
    drawPieceInspector();
}

std::optional<float> BattleSceneHades::defaultPaperCameraAngleFromRuntimeUnits() const
{
    // Keep a stable near-top-down direction so switching from 2D does not rotate to the enemy formation.
    return PAPER_CAMERA_CLASSIC_VIEW_ANGLE;
}

std::optional<Pointf> BattleSceneHades::defaultPaperCameraCenterFromRuntimeUnits() const
{
    if (!activeRuntimeSession())
    {
        return std::nullopt;
    }

    double bestDistanceSquared = -1.0;
    Pointf selectedAlly;
    Pointf selectedEnemy;
    for (const auto& ally : scene_units_.runtimeUnits())
    {
        if (!ally.alive || ally.team != 0)
        {
            continue;
        }
        for (const auto& enemy : scene_units_.runtimeUnits())
        {
            if (!enemy.alive || enemy.team != 1)
            {
                continue;
            }
            const Pointf delta = enemy.motion.position - ally.motion.position;
            const double distanceSquared = delta.x * delta.x + delta.y * delta.y;
            if (bestDistanceSquared < 0.0 || distanceSquared < bestDistanceSquared)
            {
                bestDistanceSquared = distanceSquared;
                selectedAlly = ally.motion.position;
                selectedEnemy = enemy.motion.position;
            }
        }
    }

    if (bestDistanceSquared < 0.0)
    {
        return std::nullopt;
    }
    Pointf center = (selectedAlly + selectedEnemy) * 0.5;
    center.z = 0.0f;
    return clampPaperCameraCenter(center);
}

void BattleSceneHades::updatePaperCameraAutoCenter(bool snap)
{
    auto center = defaultPaperCameraCenterFromRuntimeUnits();
    if (!center)
    {
        return;
    }
    if (snap)
    {
        pos_ = *center;
        return;
    }

    Pointf delta = *center - pos_;
    delta.z = 0.0f;
    const float distance = delta.norm();
    if (distance <= PAPER_AUTO_CENTER_DEAD_ZONE)
    {
        return;
    }
    const float step = std::min(PAPER_AUTO_CENTER_MAX_STEP, distance - PAPER_AUTO_CENTER_DEAD_ZONE);
    delta.normTo(step);
    pos_ = clampPaperCameraCenter(pos_ + delta);
}

void BattleSceneHades::switchBattleViewMode(bool paperView)
{
    paper_camera_touch_.reset();
    battle_control_capture_.reset();
    invalidatePointerOwnership();
    active_paper_battle_view_ = paperView;
    pos_ = clampCameraCenterForActiveView(pos_);
    x_ = 0;
    y_ = 0;
    if (paperView)
    {
        if (auto angle = defaultPaperCameraAngleFromRuntimeUnits())
        {
            paper_camera_angle_ = *angle;
        }
        // The classic view already initialized pos_; preserve it as the 3D entry center.
        paper_camera_distance_ = std::clamp(paper_camera_distance_, PAPER_CAMERA_MIN_DISTANCE, PAPER_CAMERA_MAX_DISTANCE);
        paper_camera_height_ = std::clamp(paper_camera_height_, PAPER_CAMERA_MIN_HEIGHT, PAPER_CAMERA_MAX_HEIGHT);
    }
    else
    {
        camera_.reset(pos_);
    }
    updateFrameApplierContext();
}

bool BattleSceneHades::fogOfWarActive() const
{
    return SystemSettings::getInstance()->data().battleFogOfWar;
}

void BattleSceneHades::drawGroundSlams(const std::function<std::optional<Pointf>(Pointf)>& project) const
{
    for (const auto& wave : ground_slams_.waves())
    {
        if (!visibleInFog(wave.position)
            && (wave.sourceUnitId < 0 || !unitVisibleInFog(wave.sourceUnitId))
            && (wave.targetUnitId < 0 || !unitVisibleInFog(wave.targetUnitId))) continue;
        drawBattleProjectedVfx(BattleGroundSlam::geometry(wave), project);
    }
}

void BattleSceneHades::drawWugongEffects(
    const std::function<std::optional<BattleVfxProjection>(Pointf, Pointf)>& project) const
{
    for (const auto& unit : scene_units_.runtimeUnits())
    {
        if (!unit.alive || !unitVisibleInFog(unit.id)) continue;
        if (const auto projected = project(unit.motion.position, {1, 0}))
            drawBattleVfxSprites(status_vfx_.sprites(unit.id), projected->anchor, projected->scale);
    }
    for (const auto& effect : attack_effects_)
    {
        if (!battleAttackUsesDirectionalSprite(effect)) continue;
        Pointf position = effect.Pos;
        if (effect.FollowUnitId >= 0)
            position += scene_units_.requireRuntimeUnit(effect.FollowUnitId).motion.position;
        for (const auto& sample : battleAttackSpriteSamples(effect, position))
        {
            if (!effectVisibleInFog(effect, sample.position)) continue;
            auto direction = sample.direction;
            direction.normXYTo(1);
            if (const auto projected = project(sample.position, direction))
            {
                if (effect.WugongVfx)
                    drawBattleWugongSprite(*effect.WugongVfx, effect.WugongPhase, effect.Frame,
                        effect.TotalFrame, projected->anchor, projected->scale, projected->angle,
                        sample.reveal, sample.alpha / 255.0f, effect.Through != 0);
                else
                {
                    const int frame = effect.FollowUnitId >= 0 ? std::min(effect.Frame, effect.TotalEffectFrame - 1)
                        : effect.Frame % effect.TotalEffectFrame;
                    drawBattleVfxSprite(effect.VisualEffectId, frame, projected->anchor,
                        projected->scale, projected->angle, sample.reveal, sample.alpha / 255.0f);
                }
            }
        }
    }
}

bool BattleSceneHades::visibleInFog(Pointf position) const
{
    // 佈陣時保留敵方位置，仍以迷霧光照呈現其明暗。
    return formation_preview_runtime_.has_value() || !fogOfWarActive() || fog_.visible(position);
}

bool BattleSceneHades::unitVisibleInFog(int unitId) const
{
    const auto& unit = scene_units_.requireRuntimeUnit(unitId);
    return unit.team == 0 || unit.feignedDeathFrames > 0
        || visibleInFog(scene_units_.presentationPosition(unitId)) || scene_units_.combatVisible(unitId);
}

bool BattleSceneHades::effectVisibleInFog(const BattleAttackEffect& effect, Pointf position) const
{
    return visibleInFog(position)
        || (effect.SourceUnitId >= 0 && unitVisibleInFog(effect.SourceUnitId))
        || (effect.TargetUnitId >= 0 && unitVisibleInFog(effect.TargetUnitId))
        || (effect.FollowUnitId >= 0 && unitVisibleInFog(effect.FollowUnitId));
}

void BattleSceneHades::resetFogOfWar()
{
    const int cells = COORD_COUNT * 2;
    std::vector<std::uint8_t> blockers((cells + 1) * (cells + 1));
    for (int y = 0; y <= cells; ++y)
    {
        for (int x = 0; x <= cells; ++x)
        {
            const auto cell = battle_map_.pos90To45(x * TILE_W, y * TILE_W);
            blockers[y * (cells + 1) + x] = !battle_map_.isOutLine(cell.x, cell.y)
                && battle_map_.isBuilding(cell.x, cell.y);
        }
    }
    fog_.reset(cells, static_cast<float>(TILE_W), std::move(blockers));
}

void BattleSceneHades::updateFogOfWar()
{
    constexpr float sightRadius = TILE_W * 10.0f;
    std::vector<Pointf> allies;
    std::vector<BattleFogLight> lights;
    for (const auto& unit : scene_units_.runtimeUnits())
    {
        if (unit.team != 0 || !unit.alive) continue;
        allies.push_back(unit.motion.position);
    }
    // 先取得本幀共享視野，再決定哪些特效能照亮地面。
    if (fogOfWarActive()) fog_.update(allies, sightRadius, {});
    for (const auto& effect : attack_effects_)
    {
        if (effect.WugongPhase == BattleVfxPhase::Impact && effect.ImpactFrames > 0
            && effectVisibleInFog(effect, effect.ImpactPosition))
        {
            const float fade = float(effect.ImpactFrames) / BattleImpactLightFrames;
            lights.push_back({effect.ImpactPosition, TILE_W * 3.2f, attackLightColor(effect), fade * fade * 1.25f});
        }
        Pointf position = effect.Pos;
        if (effect.FollowUnitId >= 0)
            position += scene_units_.requireRuntimeUnit(effect.FollowUnitId).motion.position;
        if (!effectVisibleInFog(effect, position)) continue;
        const Color color = attackLightColor(effect);
        const bool qiSprite = battleAttackUsesDirectionalSprite(effect);
        const bool melee = effect.WugongVfx && effect.WugongPhase == BattleVfxPhase::Strike;
        const bool transient = (effect.FollowUnitId >= 0 && qiSprite) || melee
            || effect.WugongPhase == BattleVfxPhase::Impact;
        const float age = std::min(1.0f, float(effect.Frame) / (melee ? 10 : effect.TotalFrame));
        const float radius = TILE_W * (transient ? 2.7f : qiSprite ? 2.1f : 3.5f);
        const float strength = transient ? .9f * (1 - age) * (1 - age) : qiSprite ? .28f : .35f;
        const float alpha = battleAttackRenderAlpha(effect) / 255.0f;
        const bool actorLight = qiSprite && effect.WugongPhase != BattleVfxPhase::Cast;
        // 使用與正式彈體相同的高度及起步淡入，不把地面的大光圈套到身體。
        if (qiSprite) position.z += BattleQiHeight;
        const float release = effect.HasLaunchPose ? std::min(1.0f, (effect.Frame + 1) / 4.0f) : 1.0f;
        lights.push_back({position, radius, color, strength * alpha,
            actorLight ? .85f * alpha * release * (transient ? 1 - age : 1) : 0.0f});
    }
    for (const auto& area : area_effects_.areas)
    {
        if (area.style == KysChess::Battle::BattleAreaVisualStyle::Fire && visibleInFog(area.center))
            lights.push_back({area.center, static_cast<float>((area.radiusTiles + 2) * area.tileWidth),
                {255, 148, 58, 255}, 0.9f});
    }
    fog_.setLights(lights);
    // 局部受光獨立於迷霧；關閉迷霧只略過地面遮罩的更新。
    if (!fogOfWarActive()) return;
    const int size = fog_.textureSize();
    auto* engine = Engine::getInstance();
    if (!fog_texture_)
    {
        fog_texture_.reset(SDL_CreateTexture(engine->getRenderer(), SDL_PIXELFORMAT_RGBA32,
            SDL_TEXTUREACCESS_STREAMING, size, size));
        light_texture_.reset(SDL_CreateTexture(engine->getRenderer(), SDL_PIXELFORMAT_RGBA32,
            SDL_TEXTUREACCESS_STREAMING, size, size));
        if (!fog_texture_ || !light_texture_) throw std::runtime_error(SDL_GetError());
        SDL_SetTextureBlendMode(fog_texture_.get(), SDL_BLENDMODE_BLEND);
        SDL_SetTextureBlendMode(light_texture_.get(), SDL_BLENDMODE_ADD);
        SDL_SetTextureScaleMode(fog_texture_.get(), SDL_SCALEMODE_LINEAR);
        SDL_SetTextureScaleMode(light_texture_.get(), SDL_SCALEMODE_LINEAR);
    }
    std::vector<Color> shades(size * size), glows(size * size);
    for (int y = 0; y < size; ++y)
    {
        for (int x = 0; x < size; ++x)
        {
            const auto position = fog_.nodePosition(x, y);
            shades[y * size + x] = fog_.terrainShade(position);
            glows[y * size + x] = fog_.lightGlow(position);
        }
    }
    if (!SDL_UpdateTexture(fog_texture_.get(), nullptr, shades.data(), size * sizeof(Color))
        || !SDL_UpdateTexture(light_texture_.get(), nullptr, glows.data(), size * sizeof(Color)))
        throw std::runtime_error(SDL_GetError());
}

void BattleSceneHades::drawClassicFog(const Rect& source, const Rect& destination, bool wholeScene)
{
    if (!fogOfWarActive()) return;
    const float extent = fog_.extent();
    auto project = [&](float x, float y) -> FPoint
    {
        if (wholeScene) return {x, y * 0.5f};
        return {destination.x + (x - source.x) * destination.w / source.w,
            destination.y + (y * 0.5f - source.y) * destination.h / source.h};
    };
    const float left = static_cast<float>(source.x), right = static_cast<float>(source.x + source.w);
    const float top = source.y * 2.0f, bottom = (source.y + source.h) * 2.0f;
    const std::vector<FPoint> vertices{project(left, top), project(right, top), project(right, bottom), project(left, bottom)};
    auto texel = [&](float x, float y) -> FPoint
    {
        return {0.5f + x / extent * (fog_.textureSize() - 1), 0.5f + y / extent * (fog_.textureSize() - 1)};
    };
    const std::vector<FPoint> uv{texel(left, top), texel(right, top), texel(right, bottom), texel(left, bottom)};
    for (auto* texture : {fog_texture_.get(), light_texture_.get()})
        Engine::getInstance()->renderTextureMesh(texture, vertices, uv, {}, {0, 1, 2, 2, 3, 0});
}

void BattleSceneHades::drawPaperFog()
{
    if (!fogOfWarActive()) return;
    constexpr int divisions = 96;
    std::vector<Pointf> world;
    std::vector<FPoint> uv;
    for (int y = 0; y <= divisions; ++y)
    {
        for (int x = 0; x <= divisions; ++x)
        {
            const float u = static_cast<float>(x) / divisions;
            const float v = static_cast<float>(y) / divisions;
            world.push_back({u * fog_.extent(), v * fog_.extent(), 0.5f});
            uv.push_back({0.5f + u * (fog_.textureSize() - 1), 0.5f + v * (fog_.textureSize() - 1)});
        }
    }
    const auto projected = paper_camera_.getProj(world);
    std::vector<FPoint> vertices;
    for (const auto& point : projected) vertices.push_back({point.x, point.y});
    std::vector<int> indices;
    for (int y = 0; y < divisions; ++y)
    {
        for (int x = 0; x < divisions; ++x)
        {
            const int a = y * (divisions + 1) + x;
            const int b = a + 1, c = b + divisions + 1, d = c - 1;
            if (!pointsInCameraFront(paper_camera_, {world[a], world[b], world[c], world[d]})) continue;
            indices.insert(indices.end(), {a, b, c, c, d, a});
        }
    }
    for (auto* texture : {fog_texture_.get(), light_texture_.get()})
        Engine::getInstance()->renderTextureMesh(texture, vertices, uv, {}, indices);
}

void BattleSceneHades::drawClassicView()
{
    constexpr int kCullMargin = 96;

    auto* engine = Engine::getInstance();
    int w = render_center_x_ * 2;
    int h = render_center_y_ * 2;

    //在这个模式下，使用的是直角坐标
    engine->setRenderTarget("scene");
    engine->fillColor({ 0, 0, 0, 255 }, 0, 0, w, h);

    //以下是计算出需要画的区域，先画到一个大图上，再转贴到窗口
    {
        auto p = battle_map_.pos90To45(pos_.x, pos_.y);
        man_x_ = p.x;
        man_y_ = p.y;
    }

    Rect rect0 = { int(pos_.x - render_center_x_ - x_), int(pos_.y / 2 - render_center_y_ - y_), w, h };
    Rect rect1 = { 0, 0, w, h };
    if (rect0.x < 0)
    {
        rect1.x = -rect0.x;
        rect0.x = 0;
        rect0.w = w - rect1.x;
    }
    if (rect0.y < 0)
    {
        rect1.y = -rect0.y;
        rect0.y = 0;
        rect0.h = h - rect1.y;
    }
    rect0.w = std::min(rect0.w, COORD_COUNT * TILE_W * 2 - rect0.x);
    rect0.h = std::min(rect0.h, COORD_COUNT * TILE_H * 2 - rect0.y);

    auto whole_scene = engine->getTexture("whole_scene");
    bool use_whole_scene = use_whole_scene_ && whole_scene != nullptr;
    float zoomBlend = use_whole_scene ? cameraZoomBlend(camera_.closeUpFrames(), camera_.closeUpTotalFrames()) : 0.0f;
    if (zoomBlend > 0.0f)
    {
        float zoomScale = 1.0f + (CAMERA_DEATH_ZOOM_SCALE - 1.0f) * zoomBlend;
        int zoomedW = std::max(1, int(rect0.w * zoomScale + 0.5f));
        int zoomedH = std::max(1, int(rect0.h * zoomScale + 0.5f));
        rect0.x += (rect0.w - zoomedW) / 2;
        rect0.y += (rect0.h - zoomedH) / 2 - int(20.0f * zoomBlend);
        rect0.w = zoomedW;
        rect0.h = zoomedH;
        rect0.x = std::max(0, std::min(rect0.x, COORD_COUNT * TILE_W * 2 - rect0.w));
        rect0.y = std::max(0, std::min(rect0.y, COORD_COUNT * TILE_H * 2 - rect0.h));
    }

    Rect clear_rect = {
        rect0.x - kCullMargin,
        rect0.y - kCullMargin,
        rect0.w + kCullMargin * 2,
        rect0.h + kCullMargin * 2
    };
    clear_rect.x = std::max(0, clear_rect.x);
    clear_rect.y = std::max(0, clear_rect.y);
    clear_rect.w = std::min(clear_rect.w, COORD_COUNT * TILE_W * 2 - clear_rect.x);
    clear_rect.h = std::min(clear_rect.h, COORD_COUNT * TILE_H * 2 - clear_rect.y);

    if (use_whole_scene)
    {
        engine->setRenderTarget(whole_scene);
        if (clear_rect.w > 0 && clear_rect.h > 0)
        {
            engine->fillColor({ 0, 0, 0, 255 }, clear_rect.x, clear_rect.y, clear_rect.w, clear_rect.h);
        }
    }
    else
    {
        engine->setRenderTarget("scene");
    }

    auto is_visible_world = [&](double world_x, double world_y) -> bool
    {
        return world_x >= clear_rect.x && world_x <= clear_rect.x + clear_rect.w
            && world_y >= clear_rect.y && world_y <= clear_rect.y + clear_rect.h;
    };
    float viewScaleX = (rect0.w > 0) ? float(rect1.w) / rect0.w : 1.0f;
    float viewScaleY = (rect0.h > 0) ? float(rect1.h) / rect0.h : 1.0f;
    auto renderWorldX = [&](double world_x) -> int
    {
        if (use_whole_scene)
        {
            return int(world_x);
        }
        return int(rect1.x + (world_x - rect0.x) * viewScaleX);
    };
    auto renderWorldY = [&](double world_y) -> int
    {
        if (use_whole_scene)
        {
            return int(world_y);
        }
        return int(rect1.y + (world_y - rect0.y) * viewScaleY);
    };
    std::optional<Point> swapSelectedCell;
    if (swapSelectedUnitId_ >= 0)
    {
        const auto& selected = scene_units_.requireRuntimeUnit(swapSelectedUnitId_);
        swapSelectedCell = Point{selected.grid.x, selected.grid.y};
    }

    auto earth_tex = Engine::getInstance()->getTexture("earth_base");
    if (earth_tex)
    {
        Color c = { 255, 255, 255, 255 };
        engine->setColor(earth_tex, c);
        int earthTextureW = COORD_COUNT * TILE_W * 2;
        int earthTextureH = COORD_COUNT * TILE_H * 2;
        Engine::getTextureSize(earth_tex, earthTextureW, earthTextureH);
        const int earthOffsetX = std::max(0, (earthTextureW - COORD_COUNT * TILE_W * 2) / 2);
        const int earthOffsetY = std::max(0, (earthTextureH - COORD_COUNT * TILE_H * 2) / 2);
        Rect earth_src = rect0;
        Rect earth_dst = use_whole_scene ? rect0 : rect1;
        earth_src.y += TILE_H * 2;
        if (earth_src.x < 0)
        {
            earth_dst.x -= earth_src.x;
            earth_src.x = 0;
        }
        if (earth_src.y < 0)
        {
            earth_dst.y -= earth_src.y;
            earth_src.y = 0;
        }
        if (earth_src.x + earth_src.w > COORD_COUNT * TILE_W * 2)
        {
            earth_dst.w -= (earth_src.x + earth_src.w - COORD_COUNT * TILE_W * 2);
            earth_src.w = COORD_COUNT * TILE_W * 2 - earth_src.x;
        }
        if (earth_src.y + earth_src.h > COORD_COUNT * TILE_H * 2)
        {
            earth_dst.h -= (earth_src.y + earth_src.h - COORD_COUNT * TILE_H * 2);
            earth_src.h = COORD_COUNT * TILE_H * 2 - earth_src.y;
        }
        earth_src.x += earthOffsetX;
        earth_src.y += earthOffsetY;
        if (earth_src.w > 0 && earth_src.h > 0 && earth_dst.w > 0 && earth_dst.h > 0)
        {
            if (use_whole_scene)
            {
                std::vector<Color> color_v(4, { 255, 255, 255, 255 });
                engine->renderTextureLight(earth_tex, &earth_src, &earth_dst, color_v, { 0.25f, 0.0f, 0.0f, 0.0f });
            }
            else
            {
                engine->renderTexture(earth_tex, &earth_src, &earth_dst);
            }
        }
    }

    for (const auto& area : area_effects_.areas)
    {
        const auto path = std::format("eft/eft{:03}", KysChess::Battle::battleAreaEffectId(area.style));
        const int frameCount = TextureManager::getInstance()->getTextureGroupCount(path);
        if (frameCount <= 0)
        {
            continue;
        }
        const int frame = std::max(0, area_effects_.frame - area.createdFrame) % frameCount;
        auto* texture = TextureManager::getInstance()->getTexture(path, frame);
        if (!texture)
        {
            continue;
        }
        const double diameter = 2.0 * area.radiusTiles * area.tileWidth;
        const double centerY = area.center.y / 2.0;
        const int left = renderWorldX(area.center.x - diameter / 2.0);
        const int right = renderWorldX(area.center.x + diameter / 2.0);
        const int top = renderWorldY(centerY - diameter / 4.0);
        const int bottom = renderWorldY(centerY + diameter / 4.0);
        TextureManager::getInstance()->renderTexture(
            texture,
            left,
            top,
            TextureManager::RenderInfo{
                { 255, 255, 255, 255 },
                KysChess::Battle::battleAreaVisualAlpha(area, area_effects_.frame),
            },
            std::max(1, right - left),
            std::max(1, bottom - top));
    }

    for (int sum = -view_sum_region_; sum <= view_sum_region_ + 15; sum++)
    {
        for (int i = -view_width_region_; i <= view_width_region_; i++)
        {
            int ix = man_x_ + i + (sum / 2);
            int iy = man_y_ - i + (sum - sum / 2);
            auto p = battle_map_.pos45To90(ix, iy);
            if (!battle_map_.isOutLine(ix, iy))
            {
                int num = battle_map_.earthLayer().data(ix, iy) / 2;
                if (!earth_tex && num > 0)
                {
                    TextureManager::getInstance()->renderTexture("smap", num, renderWorldX(p.x), renderWorldY(p.y / 2.0));
                }
                const bool selectedForSwap = swapSelectedCell
                    && swapSelectedCell->x == ix
                    && swapSelectedCell->y == iy;
                const bool hoveredForSwap = swapHoverCell_
                    && swapHoverCell_->x == ix
                    && swapHoverCell_->y == iy;
                if (selectedForSwap || hoveredForSwap)
                {
                    TextureManager::getInstance()->renderTexture("smap", 1,
                        renderWorldX(p.x), renderWorldY(p.y / 2.0),
                        TextureManager::RenderInfo{ { 255, 255, 255, 255 }, 128 });
                }
            }
        }
    }

    drawClassicFog(rect0, rect1, use_whole_scene);
    drawGroundSlams([&](Pointf p) -> std::optional<Pointf> {
        return Pointf{float(renderWorldX(p.x)), float(renderWorldY(renderGroundY(p)))};
    });

    struct DrawInfo
    {
        int unitId = -1;
        TextureWarpper* tex = nullptr;
        Pointf p;
        Color color{ 255, 255, 255, 255 };
        uint8_t alpha = 255;
        int rot = 0;
        int shadow = 0;
        uint8_t white = 0;
        bool corpse = false;
        bool emissive = false;
    };

    std::vector<DrawInfo> draw_infos;
    draw_infos.reserve(10000);

    for (int sum = -view_sum_region_; sum <= view_sum_region_ + 15; sum++)
    {
        for (int i = -view_width_region_; i <= view_width_region_; i++)
        {
            int ix = man_x_ + i + (sum / 2);
            int iy = man_y_ - i + (sum - sum / 2);
            auto p = battle_map_.pos45To90(ix, iy);
            if (!battle_map_.isOutLine(ix, iy))
            {
                int num = battle_map_.buildingLayer().data(ix, iy) / 2;
                if (num > 0)
                {
                    // TODO: Browser fallback path only
                    // TextureManager::getInstance()->renderTexture("smap", num, p.x, p.y/2);
                    DrawInfo info;
                    info.tex = TextureManager::getInstance()->getTexture("smap", num);
                    if (!info.tex)
                    {
                        continue;
                    }
                    info.p.x = float(p.x);
                    info.p.y = float(p.y);
                    info.shadow = 0;
                    draw_infos.emplace_back(std::move(info));
                }
            }
        }
    }
    for (const auto& unit : scene_units_.runtimeUnits())
    {
        //if (r->Dead) { continue; }
        if (!unitVisibleInFog(unit.id)) continue;
        DrawInfo info;
        const auto& presentation = scene_units_.requirePresentation(unit.id);
        info.unitId = unit.alive || unit.feignedDeathFrames > 0 ? unit.id : -1;
        auto path = std::format("fight/fight{:03}", unit.headId);
        info.color = { 255, 255, 255, 255 };
        info.alpha = 255;
        info.white = 0;
        info.p = scene_units_.presentationPosition(unit.id);
        if (result_ == -1 && presentation.shake)
        {
            info.p.x += BattleSceneRenderMath::unitShakeOffset(presentation.shake, unit.id);
        }
        const int renderActType = unit.alive ? unit.animation.actType : -1;
        const int renderActFrame = unit.alive ? unit.animation.actFrame : 0;
        info.tex = TextureManager::getInstance()->getTexture(
            path,
            BattleSceneRenderMath::calRenderUnitPic(
                presentation.fightFrames,
                unit.motion.facing,
                renderActType,
                renderActFrame));
        if (!info.tex)
        {
            continue;
        }
        if (!unit.alive && unit.feignedDeathFrames == 0)
        {
            info.corpse = true;
            //if (r->Frozen == 0)
            {
                if (realTowardsToFaceTowards(unit.motion.facing) >= 2)
                {
                    info.rot = 90;
                }
                else
                {
                    info.rot = 270;
                }
            }
        }
        if (presentation.attention)
        {
            info.alpha = 255 - presentation.attention * 4;
        }

        // 應用受击闪红
        info.color = calculateHurtFlashColor(unit.id, info.color);
        if (fogOfWarActive()) info.color = fog_.spriteLight(info.p, info.color,
            scene_units_.combatVisible(unit.id));
        if (unit.feignedDeathFrames > 0)
        {
            info.alpha = 255;
            info.white = 255;
        }

        info.shadow = 1;
        //TextureManager::getInstance()->renderTexture(path, pic, r->X1, r->Y1, color, alpha);
        draw_infos.emplace_back(std::move(info));
    }

    for (const auto& echo : role_echo_effects_)
    {
        const auto render = roleEchoRenderState(scene_units_, echo);
        if (!render || !unitVisibleInFog(echo.SourceUnitId))
        {
            continue;
        }
        const auto& presentation = scene_units_.requirePresentation(echo.SourceUnitId);
        DrawInfo info;
        info.p = render->position;
        info.tex = TextureManager::getInstance()->getTexture(
            std::format("fight/fight{:03}", render->source->headId),
            BattleSceneRenderMath::calRenderUnitPic(
                presentation.fightFrames,
                render->facing,
                echo.ActType,
                echo.Frame));
        if (!info.tex)
        {
            continue;
        }
        info.color = battleRoleEchoTint();
        info.alpha = static_cast<uint8_t>(std::clamp(battleRoleEchoRenderAlpha(echo), 0, 255));
        draw_infos.emplace_back(std::move(info));
    }

    //effects
    for (auto& ae : attack_effects_)
    {
        {
            Pointf effect_pos = ae.Pos;
            if (ae.FollowUnitId >= 0)
            {
                effect_pos = scene_units_.requireRuntimeUnit(ae.FollowUnitId).motion.position + ae.Pos;
            }
            if (!is_visible_world(effect_pos.x, effect_pos.y / 2.0) || !effectVisibleInFog(ae, effect_pos))
            {
                continue;
            }
            int frame = 0;
            if (ae.TotalEffectFrame > 0)
            {
                frame = ae.Frame % ae.TotalEffectFrame;
            }
            if (battleAttackUsesDirectionalSprite(ae)) continue;
            auto* texture = TextureManager::getInstance()->getTexture(ae.Path, frame);
            if (!texture)
            {
                continue;
            }
            for (const auto& sample : battleAttackSpriteSamples(ae, effect_pos))
            {
                if (!effectVisibleInFog(ae, sample.position)) continue;
                DrawInfo info;
                info.tex = texture;
                info.p = sample.position;
                info.color = ae.Tint;
                info.alpha = sample.alpha;
                info.emissive = true;
                info.shadow = 0;
                draw_infos.push_back(std::move(info));
            }
            //TextureManager::getInstance()->renderTexture(ae.Path, ae.Frame % ae.TotalEffectFrame, ae.X1, ae.Y1 / 2, { 255, 255, 255, 255 }, 192);
        }
    }

    auto sort_building = [](const DrawInfo& d1, const DrawInfo& d2)
    {
        const auto& p1 = d1.p;
        const auto& p2 = d2.p;
        if (p1.y != p2.y)
        {
            return p1.y < p2.y;
        }
        else
        {
            return p1.x < p2.x;
        }
    };
    std::stable_sort(draw_infos.begin(), draw_infos.end(), sort_building);

    //影子
    for (auto& d : draw_infos)
    {
        if (d.shadow)
        {
            d.tex->load();
            if (d.tex->getTexture())
            {
                double scalex = 1, scaley = 0.3;
                int yd = d.tex->dy * 0.7;
                if (d.rot)
                {
                    scalex = 0.3;
                    scaley = 1;
                    yd = d.tex->dy * 0.1;
                }
                double shadowY = d.p.y / 2.0 + yd;
                if (d.corpse)
                {
                    shadowY = corpseShadowY(d.p, *d.tex);
                }
                Point shadowRenderPosition = rotatedAnchorRenderPosition(
                    *d.tex,
                    renderWorldX(d.p.x),
                    renderWorldY(shadowY),
                    scalex,
                    scaley,
                    static_cast<double>(d.rot));
                if (d.corpse)
                {
                    const Point bodyRenderPosition = rotatedAnchorRenderPosition(
                        *d.tex,
                        renderWorldX(d.p.x),
                        renderWorldY(renderGroundY(d.p)),
                        CORPSE_BODY_SCALE_X,
                        CORPSE_BODY_SCALE_Y,
                        static_cast<double>(d.rot));
                    shadowRenderPosition = corpseShadowRenderPosition(
                        *d.tex,
                        bodyRenderPosition,
                        CORPSE_BODY_SCALE_X,
                        CORPSE_BODY_SCALE_Y,
                        scalex,
                        scaley);
                    shadowRenderPosition.y += static_cast<int>(d.tex->dy * CORPSE_SHADOW_Y_OFFSET_RATIO);
                }
                TextureManager::getInstance()->renderTexture(d.tex, shadowRenderPosition.x, shadowRenderPosition.y,
                    TextureManager::RenderInfo{ { 32, 32, 32, 255 }, uint8_t(d.alpha / 2), scalex, scaley, double(d.rot) });
                // if (d.shadow == 1)
                // {
                //     TextureManager::getInstance()->renderTexture(d.tex, d.p.x, d.p.y / 2 + yd, { 32, 32, 32, 255 }, d.alpha / 2, scalex, scaley, d.rot);
                // }
                // if (d.shadow == 2)
                // {
                //     TextureManager::getInstance()->renderTexture(d.tex, d.p.x, d.p.y / 2 + yd, { 128, 128, 128, 255 }, d.alpha / 2, scalex, scaley, d.rot, 128);
                // }
            }
        }
    }
    for (auto& d : draw_infos)
    {
        double scaley = 1;
        if (fogOfWarActive() && d.shadow == 0 && d.unitId < 0 && !d.emissive)
            d.color = fog_.spriteLight(d.p, d.color);
        if (d.rot)
        {
            scaley = CORPSE_BODY_SCALE_X;
        }
        std::vector<Color> color_v;
        //color_v[0] = { 128, 128, 64, 255 };
        std::vector<float> brightness_v(4, 0);
        brightness_v[0] = 0.5;
        brightness_v[2] = 0;
        const double scalex = scaley;
        const double zoomY = d.rot ? CORPSE_BODY_SCALE_Y : 1.0;
        Point renderPosition = rotatedAnchorRenderPosition(
            *d.tex,
            renderWorldX(d.p.x),
            renderWorldY(renderGroundY(d.p)),
            scalex,
            zoomY,
            d.rot);
        if (d.emissive)
        {
            const auto anchored = BattleSceneRenderMath::directionalSpriteRenderPosition(
                {float(renderWorldX(d.p.x)), float(renderWorldY(renderGroundY(d.p)))},
                {float(d.tex->w), float(d.tex->h)}, {float(d.tex->dx), float(d.tex->dy)},
                {float(scalex), float(zoomY)}, 0);
            renderPosition = {int(std::round(anchored.x)), int(std::round(anchored.y))};
        }
        TextureManager::getInstance()->renderTexture(d.tex,
            renderPosition.x,
            renderPosition.y,
            TextureManager::RenderInfo{ d.color, d.alpha, scalex, zoomY, static_cast<double>(d.rot), d.white, color_v, {} });
        if (d.unitId >= 0 && d.white == 0)
            drawBattleActorLight(*d.tex, fog_, d.p, {1, 0, 0}, [&](Pointf position) -> Pointf
            {
                return {float(renderPosition.x) + position.x - d.p.x,
                    float(renderPosition.y) - position.z + d.p.z, 0};
            }, d.alpha);
    }

    for (const auto& unit : scene_units_.runtimeUnits())
    {
        if (unitVisibleInFog(unit.id)
            && is_visible_world(unit.motion.position.x, unit.motion.position.y / 2.0))
        {
            renderExtraRoleInfo(
                unit,
                renderWorldX(unit.motion.position.x),
                renderWorldY(unit.motion.position.y / 2.0) + ROLE_STATUS_BAR_Y);
        }
    }

    if (use_whole_scene)
    {
        Color c = { 255, 255, 255, 255 };
        engine->setColor(whole_scene, c);
        engine->setRenderTarget("scene");
        engine->renderTexture(whole_scene, &rect0, &rect1, 0);
    }
    // World→UI coordinate transform for deferred text rendering.
    // world coords live on the battle map; rect0→rect1 maps them to the scene texture (w x h).
    // The scene texture is then stretched to fill the main texture (ui_w x ui_h).
    int ui_w = engine->getUIWidth();
    int ui_h = engine->getUIHeight();
    float sceneToUiX = (w > 0) ? float(ui_w) / w : 1.0f;
    float sceneToUiY = (h > 0) ? float(ui_h) / h : 1.0f;
    auto worldToUiX = [&](double wx) -> int
    {
        return int((rect1.x + (wx - rect0.x) * viewScaleX) * sceneToUiX);
    };
    auto worldToUiY = [&](double wy) -> int
    {
        return int((rect1.y + (wy - rect0.y) * viewScaleY) * sceneToUiY);
    };
    float sizeScale = viewScaleX * sceneToUiX;

    std::vector<BattleAirTearingRing> rings;
    for (const auto& wave : air_tearing_.waves())
    {
        if (!visibleInFog(wave.position) && (wave.targetUnitId < 0 || !unitVisibleInFog(wave.targetUnitId))) continue;
        rings.push_back(BattleAirTearing::project(wave,
            {(rect1.x + (wave.position.x - rect0.x) * viewScaleX) * sceneToUiX,
                float((rect1.y + (renderGroundY(wave.position) - rect0.y) * viewScaleY) * sceneToUiY)}, sizeScale));
    }
    renderRefractedBattleScene(rings);

    drawWugongEffects([&](Pointf position, Pointf direction) -> std::optional<BattleVfxProjection>
    {
        return BattleVfxProjection{{float(worldToUiX(position.x)), float(worldToUiY(renderGroundY(position)))},
            BattleSceneRenderMath::projectedProjectileAngle({0, 0}, {direction.x, direction.y * .5f}), sizeScale};
    });

    for (const auto& info : draw_infos)
    {
        if (info.unitId < 0) continue;
        const float scaleX = (use_whole_scene ? viewScaleX : 1.0f) * sceneToUiX;
        const float scaleY = (use_whole_scene ? viewScaleY : 1.0f) * sceneToUiY;
        // 動作圖含有大片透明留白與武器特效；命中區域只涵蓋棋子本體。
        const float height = std::min(128.0f, float(info.tex->dy));
        piece_hit_targets_.push_back({info.unitId,
            {worldToUiX(info.p.x) - 36 * scaleX,
                worldToUiY(renderGroundY(info.p)) - height * scaleY,
                72 * scaleX, (height + 8) * scaleY}});
    }

    // Text effects (damage numbers etc.) - deferred for crisp rendering
    std::vector<BattleFloatingTextDraw> textLabels;
    textLabels.reserve(text_effects_.size());
    for (auto it = text_effects_.rbegin(); it != text_effects_.rend(); ++it)
    {
        const auto& text = *it;
        const auto position = text.FollowUnitId >= 0 && scene_units_.requireRuntimeUnit(text.FollowUnitId).alive
            ? scene_units_.presentationPosition(text.FollowUnitId) : text.Pos;
        if (text.FollowUnitId >= 0 ? !unitVisibleInFog(text.FollowUnitId) : !visibleInFog(position)) continue;
        const int rise = text.Type == 0 ? text.Frame : 0;
        textLabels.push_back({&text,
            {float(worldToUiX(position.x)),
                float(worldToUiY(renderGroundY(position) - BattleSceneRenderMath::paperFloatingTextAnchorZ()) - rise)},
            text.Size});
    }
    drawBattleFloatingTexts(textLabels);

    // Role info text
    for (const auto& unit : scene_units_.runtimeUnits())
    {
        if (!unit.alive && unit.feignedDeathFrames == 0) { continue; }
        if (!unitVisibleInFog(unit.id)) continue;
        double wx = unit.motion.position.x;
        double wy = unit.motion.position.y / 2.0;
        int ux = worldToUiX(wx);
        int uy = worldToUiY(wy);
        if (ux < -80 || ux >= ui_w + 80 || uy < -80 || uy >= ui_h + 80) { continue; }
        if (unit.feignedDeathFrames > 0)
        {
            continue;
        }
        const auto frozen = runtimeFrozenStatusForUnit(activeRuntimeSession(), unit.id);
        if (frozen.frames > 0 && frozen.maxFrames > 0)
        {
            Font::getInstance()->draw(std::to_string(frozen.frames),
                (std::max)(1, int(9 * sizeScale)),
                worldToUiX(wx - 5), worldToUiY(wy + ROLE_STATUS_BAR_FROZEN_Y - 1),
                { 255, 255, 255, 255 });
        }
        else if (unit.animation.cooldown > 0 && unit.animation.cooldownMax > 0)
        {
            Font::getInstance()->draw(std::to_string(unit.animation.cooldown),
                (std::max)(1, int(9 * sizeScale)),
                worldToUiX(wx - 5), worldToUiY(wy + ROLE_STATUS_BAR_FROZEN_Y - 1),
                { 230, 195, 120, 240 });
        }
    }

    //if (result_ >= 0)
    //{
    //    Engine::getInstance()->fillColor({ 0, 0, 0, 128 }, 0, 0, -1, -1);
    //}
}

void BattleSceneHades::drawPaperView()
{
    auto* engine = Engine::getInstance();
    const int sceneW = render_center_x_ * 2;
    const int sceneH = render_center_y_ * 2;

    if (camera_auto_center_ && !battle_paused_)
    {
        updatePaperCameraAutoCenter(false);
    }

    engine->setRenderTarget("scene");
    engine->fillColor({ 72, 94, 118, 255 }, 0, 0, sceneW, sceneH);
    engine->fillColor({ 42, 48, 46, 255 }, 0, sceneH * 2 / 3, sceneW, sceneH / 3);

    paper_camera_.setViewport(static_cast<float>(sceneW), static_cast<float>(sceneH));
    paper_camera_.setFov(PAPER_CAMERA_FOV);
    paper_camera_.setNearPlane(8.0f);
    paper_camera_.center = { pos_.x, pos_.y, 0.0f };
    paper_camera_distance_ = std::clamp(paper_camera_distance_, PAPER_CAMERA_MIN_DISTANCE, PAPER_CAMERA_MAX_DISTANCE);
    paper_camera_height_ = std::clamp(paper_camera_height_, PAPER_CAMERA_MIN_HEIGHT, PAPER_CAMERA_MAX_HEIGHT);
    paper_camera_.pos = {
        pos_.x + std::cos(paper_camera_angle_) * paper_camera_distance_,
        pos_.y + std::sin(paper_camera_angle_) * paper_camera_distance_,
        paper_camera_height_
    };

    if (camera_shake_updates_remaining_ > 0)
    {
        Pointf viewDir = paper_camera_.center - paper_camera_.pos;
        viewDir.z = 0;
        viewDir = normalizeOr(viewDir, { 0, 1, 0 });
        const Pointf paperRight = normalizeOr({ viewDir.y, -viewDir.x, 0 }, { 1, 0, 0 });
        const Pointf shakeOffset = paperRight * static_cast<float>(x_ * 2) + viewDir * static_cast<float>(y_ * 2);
        paper_camera_.center += shakeOffset;
        paper_camera_.pos += shakeOffset;
    }

    paper_sky_.render(engine, sceneW, sceneH, paper_camera_.pos, paper_camera_.center);

    Pointf viewDir = paper_camera_.center - paper_camera_.pos;
    viewDir.z = 0;
    viewDir = normalizeOr(viewDir, { 0, 1, 0 });
    const Pointf paperRight = normalizeOr({ viewDir.y, -viewDir.x, 0 }, { 1, 0, 0 });

    auto earthTexture = engine->getTexture("earth");
    if (earthTexture)
    {
        Engine::setColor(earthTexture, { 255, 255, 255, 255 });

        int earthW = 0;
        int earthH = 0;
        Engine::getTextureSize(earthTexture, earthW, earthH);
        const float originalW = static_cast<float>(BATTLE_COORD_COUNT * TILE_W * 2);
        const float originalH = static_cast<float>(BATTLE_COORD_COUNT * TILE_W * 2);
        const float textureW = static_cast<float>(std::max(1, earthW));
        const float textureH = static_cast<float>(std::max(1, earthH));
        const float groundSourceOffsetX = std::max(0.0f, (textureW - originalW) * 0.5f);
        const float groundSourceOffsetY = std::max(0.0f, (textureH - originalH) * 0.5f);
        const float minX = -groundSourceOffsetX;
        const float minY = -groundSourceOffsetY;
        const float maxX = textureW - groundSourceOffsetX;
        const float maxY = textureH - groundSourceOffsetY;

        auto makeGroundMeshLines = [](float minValue, float maxValue, float originalSize)
        {
            std::vector<float> lines;
            lines.reserve(PAPER_GROUND_MESH_TARGET_DIVISIONS + PAPER_GROUND_MESH_EXTENSION_DIVISIONS_PER_SIDE * 2 + 8);
            auto addLine = [&](float value)
            {
                lines.push_back(std::clamp(value, minValue, maxValue));
            };
            auto addSegment = [&](float start, float end, int divisions)
            {
                if (start > maxValue || end < minValue)
                {
                    return;
                }
                start = std::clamp(start, minValue, maxValue);
                end = std::clamp(end, minValue, maxValue);
                if (end < start)
                {
                    return;
                }
                divisions = std::max(1, divisions);
                for (int i = 0; i <= divisions; ++i)
                {
                    const float factor = static_cast<float>(i) / divisions;
                    addLine(start + (end - start) * factor);
                }
            };

            const float centerMargin = originalSize * (1.0f - PAPER_GROUND_MESH_CENTER_RATIO) * 0.5f;
            const float originalMin = 0.0f;
            const float originalMax = originalSize;
            const float centerMin = originalMin + centerMargin;
            const float centerMax = originalMax - centerMargin;
            const int centerDivisions = std::max(16,
                PAPER_GROUND_MESH_TARGET_DIVISIONS
                - PAPER_GROUND_MESH_EXTENSION_DIVISIONS_PER_SIDE * 2
                - PAPER_GROUND_MESH_ORIGINAL_EDGE_DIVISIONS_PER_SIDE * 2);

            addSegment(minValue, originalMin, PAPER_GROUND_MESH_EXTENSION_DIVISIONS_PER_SIDE);
            addSegment(originalMin, centerMin, PAPER_GROUND_MESH_ORIGINAL_EDGE_DIVISIONS_PER_SIDE);
            addSegment(centerMin, centerMax, centerDivisions);
            addSegment(centerMax, originalMax, PAPER_GROUND_MESH_ORIGINAL_EDGE_DIVISIONS_PER_SIDE);
            addSegment(originalMax, maxValue, PAPER_GROUND_MESH_EXTENSION_DIVISIONS_PER_SIDE);

            std::sort(lines.begin(), lines.end());
            std::vector<float> uniqueLines;
            uniqueLines.reserve(lines.size());
            for (float value : lines)
            {
                if (uniqueLines.empty() || std::abs(value - uniqueLines.back()) > 0.25f)
                {
                    uniqueLines.push_back(value);
                }
            }
            if (uniqueLines.size() < 2)
            {
                uniqueLines = { minValue, maxValue };
            }
            return uniqueLines;
        };

        const auto meshXLines = makeGroundMeshLines(minX, maxX, originalW);
        const auto meshYLines = makeGroundMeshLines(minY, maxY, originalH);
        const int meshX = static_cast<int>(meshXLines.size()) - 1;
        const int meshY = static_cast<int>(meshYLines.size()) - 1;
        const float groundEdgeFadeDistance = static_cast<float>(TILE_W) * PAPER_GROUND_EDGE_FADE_TILE_COUNT;
        const float horizonFadeStart = std::max(groundEdgeFadeDistance, originalW * PAPER_GROUND_HORIZON_FADE_START_RATIO);
        const float horizonFadeEnd = std::max(horizonFadeStart + groundEdgeFadeDistance, originalW * PAPER_GROUND_HORIZON_FADE_END_RATIO);
        const float groundCenterX = textureW * 0.5f;
        const float groundCenterY = textureH * 0.5f;
        const float groundRadialBase = std::min(textureW, textureH);
        const float groundRadialFadeStart = groundRadialBase * PAPER_GROUND_RADIAL_FADE_START_RATIO;
        const float groundRadialFadeEnd = groundRadialBase * PAPER_GROUND_RADIAL_FADE_END_RATIO;

        std::vector<Pointf> world;
        std::vector<FPoint> source;
        std::vector<Color> colors;
        world.reserve(meshXLines.size() * meshYLines.size());
        source.reserve(meshXLines.size() * meshYLines.size());
        colors.reserve(meshXLines.size() * meshYLines.size());

        for (float sourceY : meshYLines)
        {
            for (float sourceX : meshXLines)
            {
                const float clampedSourceX = std::clamp(sourceX + groundSourceOffsetX, 0.0f, textureW);
                const float clampedSourceY = std::clamp(sourceY + groundSourceOffsetY, 0.0f, textureH);
                const float distanceToEdge = std::min(
                    std::min(clampedSourceX, textureW - clampedSourceX),
                    std::min(clampedSourceY, textureH - clampedSourceY));
                const float edgeFade = smoothStep(0.0f, groundEdgeFadeDistance, distanceToEdge);
                float alpha = PAPER_GROUND_EDGE_MIN_ALPHA + (255.0f - PAPER_GROUND_EDGE_MIN_ALPHA) * edgeFade;
                const float centerDx = clampedSourceX - groundCenterX;
                const float centerDy = clampedSourceY - groundCenterY;
                const float centerDistance = std::sqrt(centerDx * centerDx + centerDy * centerDy);
                const float radialFade = 1.0f - smoothStep(groundRadialFadeStart, groundRadialFadeEnd, centerDistance);
                alpha = std::min(alpha, 255.0f * radialFade);

                world.push_back({ sourceX, sourceY, 0 });
                source.push_back({ clampedSourceX, clampedSourceY });
                colors.push_back({ 255, 255, 255, static_cast<uint8_t>(std::clamp(alpha, 0.0f, 255.0f)) });
            }
        }

        const auto projected = paper_camera_.getProj(world);
        std::vector<FPoint> destination;
        std::vector<float> depths;
        destination.reserve(projected.size());
        depths.reserve(world.size());
        for (size_t i = 0; i < world.size(); ++i)
        {
            const float depth = paper_camera_.getDepth(world[i]);
            const float horizonFade = smoothStep(horizonFadeStart, horizonFadeEnd, depth);
            const float horizonAlpha = PAPER_GROUND_HORIZON_MIN_ALPHA
                + (255.0f - PAPER_GROUND_HORIZON_MIN_ALPHA) * (1.0f - horizonFade);
            colors[i].a = std::min(colors[i].a, static_cast<uint8_t>(std::clamp(horizonAlpha, 0.0f, 255.0f)));
            destination.push_back({ static_cast<float>(projected[i].x), static_cast<float>(projected[i].y) });
            depths.push_back(depth);
        }

        std::vector<int> indices;
        indices.reserve(meshX * meshY * 6);
        auto indexOf = [&](int ix, int iy)
        {
            return iy * (meshX + 1) + ix;
        };
        for (int iy = 0; iy < meshY; ++iy)
        {
            for (int ix = 0; ix < meshX; ++ix)
            {
                const int i0 = indexOf(ix, iy);
                const int i1 = indexOf(ix + 1, iy);
                const int i2 = indexOf(ix + 1, iy + 1);
                const int i3 = indexOf(ix, iy + 1);
                if (depths[i0] <= paper_camera_.getNearPlane()
                    || depths[i1] <= paper_camera_.getNearPlane()
                    || depths[i2] <= paper_camera_.getNearPlane()
                    || depths[i3] <= paper_camera_.getNearPlane())
                {
                    continue;
                }
                indices.insert(indices.end(), { i0, i1, i2, i2, i3, i0 });
            }
        }

        engine->renderTextureMesh(earthTexture, destination, source, colors, indices);
    }

    for (const auto& area : area_effects_.areas)
    {
        const auto path = std::format("eft/eft{:03}", KysChess::Battle::battleAreaEffectId(area.style));
        const int frameCount = TextureManager::getInstance()->getTextureGroupCount(path);
        if (frameCount <= 0)
        {
            continue;
        }
        const int frame = std::max(0, area_effects_.frame - area.createdFrame) % frameCount;
        auto* texture = TextureManager::getInstance()->getTexture(path, frame);
        if (!texture)
        {
            continue;
        }
        texture->load();
        auto* rawTexture = texture->getTexture();
        if (!rawTexture)
        {
            continue;
        }
        const float radius = static_cast<float>(area.radiusTiles * area.tileWidth);
        constexpr float GroundOffset = 1.25f;
        const std::vector<Pointf> world = {
            { area.center.x - radius, area.center.y - radius, GroundOffset },
            { area.center.x + radius, area.center.y - radius, GroundOffset },
            { area.center.x + radius, area.center.y + radius, GroundOffset },
            { area.center.x - radius, area.center.y + radius, GroundOffset },
        };
        const std::vector<FPoint> source = {
            { 0, 0 },
            { static_cast<float>(texture->w), 0 },
            { static_cast<float>(texture->w), static_cast<float>(texture->h) },
            { 0, static_cast<float>(texture->h) },
        };
        renderProjectedPlaneMesh(paper_camera_, rawTexture, world, source, 6, 6,
            {255, 255, 255, KysChess::Battle::battleAreaVisualAlpha(area, area_effects_.frame)});
    }

    drawPaperFog();
    drawGroundSlams([&](Pointf p) -> std::optional<Pointf> {
        if (paper_camera_.getDepth(p) <= paper_camera_.getNearPlane()) return {};
        const auto point = paper_camera_.getProj({p}).front();
        return Pointf{point.x, point.y};
    });

    struct PaperSprite
    {
        int unitId = -1;
        Texture* texture = nullptr;
        TextureWarpper* tex = nullptr;
        Pointf anchor;
        Pointf sortAnchor;
        std::vector<Pointf> world;
        std::vector<FPoint> source;
        Color color{ 255, 255, 255, 255 };
        uint8_t alpha = 255;
        int rot = 0;
        int turn = 1;
        bool subdivideVertical = false;
        bool faceCamera = false;
        bool usePerspectiveMesh = false;
        bool debugRoleTexture = false;
        uint8_t white{};
        int debugHeadId = -1;
    };

    std::vector<PaperSprite> sprites;
    sprites.reserve(scene_units_.runtimeUnits().size() + role_echo_effects_.size() + attack_effects_.size() + 512);
    std::vector<std::pair<FPoint, std::string>> roleTextureDebugLabels;
    roleTextureDebugLabels.reserve(scene_units_.runtimeUnits().size());
    std::unordered_map<int, float> roleInfoAnchorZByUnitId;
    roleInfoAnchorZByUnitId.reserve(scene_units_.runtimeUnits().size());

    const auto cameraCell = battle_map_.pos90To45(pos_.x, pos_.y);
    const int buildingMargin = 8;
    auto paperDepth = [&](const Pointf& point)
    {
        return paper_camera_.getDepth(point);
    };
    auto isPaperWallAt = [&](int x, int y)
    {
        return !battle_map_.isOutLine(x, y)
            && isPaperWallTile(battle_map_.buildingLayer().data(x, y) / 2);
    };

    bool needDrawWallTexture = true;
    if (auto oldWallTexture = engine->getTexture("paper-wall-edge"))
    {
        int oldW = 0;
        int oldH = 0;
        Engine::getTextureSize(oldWallTexture, oldW, oldH);
        needDrawWallTexture = oldW != 16 || oldH != 16;
    }
    engine->createRenderedTexture("paper-wall-edge", 16, 16);
    auto wallTexture = engine->getTexture("paper-wall-edge");
    if (needDrawWallTexture)
    {
        auto previousTarget = engine->getRenderTarget();
        engine->setRenderTarget(wallTexture);
        engine->fillColor({ 70, 62, 50, 235 }, 0, 0, 16, 16, BLENDMODE_NONE);
        engine->fillColor({ 94, 84, 66, 235 }, 0, 1, 16, 1, BLENDMODE_NONE);
        engine->fillColor({ 47, 42, 35, 235 }, 0, 4, 16, 1, BLENDMODE_NONE);
        engine->fillColor({ 88, 78, 61, 235 }, 0, 8, 16, 1, BLENDMODE_NONE);
        engine->fillColor({ 42, 37, 31, 235 }, 0, 12, 16, 1, BLENDMODE_NONE);
        engine->fillColor({ 104, 92, 72, 210 }, 0, 15, 16, 1, BLENDMODE_NONE);
        engine->setRenderTarget(previousTarget);
    }

    std::unordered_map<int, TextureWarpper*> paperWallTextureCache;
    auto getPaperWallTexture = [&](int tile) -> TextureWarpper*
    {
        auto it = paperWallTextureCache.find(tile);
        if (it != paperWallTextureCache.end())
        {
            return it->second;
        }

        TextureWarpper* tex = nullptr;
        const auto filename = GameUtil::PATH() + "resource/paper-wall-texture/" + std::to_string(tile) + ".png";
        if (filefunc::fileExist(filename))
        {
            tex = TextureManager::getInstance()->getTexture("paper-wall-texture", tile);
            if (tex)
            {
                tex->load();
                if (!tex->getTexture())
                {
                    tex = nullptr;
                }
            }
        }
        paperWallTextureCache[tile] = tex;
        return tex;
    };

    auto addWallEdge = [&](const Pointf& a, const Pointf& b, int tile)
    {
        constexpr float wallHeight = 80.0f;
        const std::vector<Pointf> world = {
            { a.x, a.y, wallHeight },
            { b.x, b.y, wallHeight },
            { b.x, b.y, 0.0f },
            { a.x, a.y, 0.0f },
        };
        PaperSprite sprite;
        if (auto tex = getPaperWallTexture(tile))
        {
            sprite.texture = tex->getTexture();
            sprite.source = {
                { 0, 0 },
                { static_cast<float>(tex->w), 0 },
                { static_cast<float>(tex->w), static_cast<float>(tex->h) },
                { 0, static_cast<float>(tex->h) },
            };
        }
        else
        {
            sprite.texture = wallTexture;
            sprite.source = { { 0, 0 }, { 16, 0 }, { 16, 16 }, { 0, 16 } };
        }
        sprite.world = world;
        sprite.sortAnchor = { (a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, wallHeight * 0.5f };
        sprite.usePerspectiveMesh = true;
        sprites.emplace_back(std::move(sprite));
    };

    for (int sum = -view_sum_region_ - buildingMargin; sum <= view_sum_region_ + 15 + buildingMargin; ++sum)
    {
        for (int i = -view_width_region_ - buildingMargin; i <= view_width_region_ + buildingMargin; ++i)
        {
            const int ix = cameraCell.x + i + (sum / 2);
            const int iy = cameraCell.y - i + (sum - sum / 2);
            if (battle_map_.isOutLine(ix, iy))
            {
                continue;
            }
            const int tile = battle_map_.buildingLayer().data(ix, iy) / 2;
            if (tile <= 0)
            {
                continue;
            }
            if (isPaperWallTile(tile))
            {
                auto p00 = battle_map_.pos45To90(ix, iy);
                auto p10 = battle_map_.pos45To90(ix + 1, iy);
                auto p01 = battle_map_.pos45To90(ix, iy + 1);
                auto p11 = battle_map_.pos45To90(ix + 1, iy + 1);
                if (!isPaperWallAt(ix, iy - 1))
                {
                    addWallEdge(p00, p10, tile);
                }
                if (!isPaperWallAt(ix + 1, iy))
                {
                    addWallEdge(p10, p11, tile);
                }
                if (!isPaperWallAt(ix, iy + 1))
                {
                    addWallEdge(p11, p01, tile);
                }
                if (!isPaperWallAt(ix - 1, iy))
                {
                    addWallEdge(p01, p00, tile);
                }
                continue;
            }
            auto tex = TextureManager::getInstance()->getTexture("smap", tile);
            if (!tex)
            {
                continue;
            }
            auto anchor = battle_map_.pos45To90(ix, iy);
            PaperSprite sprite;
            sprite.tex = tex;
            sprite.anchor = anchor;
            sprite.sortAnchor = anchor + Pointf{ 0, 18, 0 };
            sprite.usePerspectiveMesh = true;
            sprites.push_back(std::move(sprite));
        }
    }

    for (const auto& unit : scene_units_.runtimeUnits())
    {
        const auto& presentation = scene_units_.requirePresentation(unit.id);
        if (!unitVisibleInFog(unit.id)) continue;
        const int faceTowards = realTowardsToPaperFaceTowards(
            unit.motion.facing,
            viewDir,
            paperRight,
            realTowardsToFaceTowards(unit.motion.facing));
        const int renderActType = unit.alive ? unit.animation.actType : -1;
        const int renderActFrame = unit.alive ? unit.animation.actFrame : 0;
        auto tex = TextureManager::getInstance()->getTexture(
            std::format("fight/fight{:03}", unit.headId),
            BattleSceneRenderMath::calRenderUnitPic(
                presentation.fightFrames,
                BattleSceneRenderMath::realTowardsFromFaceTowards(faceTowards),
                renderActType,
                renderActFrame));
        if (!tex)
        {
            continue;
        }
        tex->load();
        if (!tex->getTexture())
        {
            continue;
        }

        PaperSprite sprite;
        sprite.tex = tex;
        sprite.anchor = scene_units_.presentationPosition(unit.id);
        sprite.sortAnchor = sprite.anchor;
        sprite.debugRoleTexture = true;
        sprite.unitId = unit.alive || unit.feignedDeathFrames > 0 ? unit.id : -1;
        sprite.debugHeadId = unit.headId;
        sprite.alpha = presentation.attention ? 255 - presentation.attention * 4 : 255;
        sprite.color = calculateHurtFlashColor(unit.id, sprite.color);
        if (fogOfWarActive()) sprite.color = fog_.spriteLight(sprite.anchor, sprite.color,
            scene_units_.combatVisible(unit.id));
        if (unit.feignedDeathFrames > 0)
        {
            sprite.alpha = 255;
            sprite.white = 255;
        }
        roleInfoAnchorZByUnitId[unit.id] = BattleSceneRenderMath::paperRoleInfoAnchorZ(tex->dy);
        if (result_ == -1 && presentation.shake)
        {
            sprite.anchor.x += BattleSceneRenderMath::unitShakeOffset(presentation.shake, unit.id);
        }
        if (!unit.alive && unit.feignedDeathFrames == 0)
        {
            sprite.rot = faceTowards >= 2 ? 90 : 270;
            sprite.turn = 0;
        }
        sprites.push_back(std::move(sprite));
    }

    for (const auto& echo : role_echo_effects_)
    {
        const auto render = roleEchoRenderState(scene_units_, echo);
        if (!render || !unitVisibleInFog(echo.SourceUnitId))
        {
            continue;
        }
        const auto& presentation = scene_units_.requirePresentation(echo.SourceUnitId);
        const int faceTowards = realTowardsToPaperFaceTowards(
            render->facing,
            viewDir,
            paperRight,
            realTowardsToFaceTowards(render->facing));
        auto tex = TextureManager::getInstance()->getTexture(
            std::format("fight/fight{:03}", render->source->headId),
            BattleSceneRenderMath::calRenderUnitPic(
                presentation.fightFrames,
                BattleSceneRenderMath::realTowardsFromFaceTowards(faceTowards),
                echo.ActType,
                echo.Frame));
        if (!tex)
        {
            continue;
        }
        tex->load();
        if (!tex->getTexture())
        {
            continue;
        }

        PaperSprite sprite;
        sprite.tex = tex;
        sprite.anchor = render->position;
        sprite.sortAnchor = render->position;
        sprite.alpha = static_cast<uint8_t>(std::clamp(battleRoleEchoRenderAlpha(echo), 0, 255));
        sprite.color = battleRoleEchoTint();
        sprites.push_back(std::move(sprite));
    }

    for (const auto& effect : attack_effects_)
    {
        if (battleAttackUsesDirectionalSprite(effect)) continue;
        const int frame = effect.TotalEffectFrame > 0 ? effect.Frame % effect.TotalEffectFrame : 0;
        auto tex = TextureManager::getInstance()->getTexture(effect.Path, frame);
        if (!tex)
        {
            continue;
        }
        Pointf effectPosition = effect.Pos;
        if (effect.FollowUnitId >= 0)
        {
            effectPosition = scene_units_.requireRuntimeUnit(effect.FollowUnitId).motion.position + effect.Pos;
        }
        for (const auto& sample : battleAttackSpriteSamples(effect, effectPosition))
        {
            if (!effectVisibleInFog(effect, sample.position)) continue;
            PaperSprite sprite;
            sprite.tex = tex;
            sprite.anchor = sample.position;
            sprite.sortAnchor = sample.position;
            sprite.faceCamera = true;
            sprite.color = effect.Tint;
            sprite.alpha = sample.alpha;
            sprites.push_back(std::move(sprite));
        }
    }

    std::stable_sort(sprites.begin(), sprites.end(), [&](const PaperSprite& lhs, const PaperSprite& rhs)
        {
            const float leftDepth = paperDepth(lhs.sortAnchor);
            const float rightDepth = paperDepth(rhs.sortAnchor);
            if (leftDepth != rightDepth)
            {
                return leftDepth > rightDepth;
            }
            return lhs.turn < rhs.turn;
        });

    auto renderPaperTexture = [&](const PaperSprite& sprite)
    {
        if (sprite.texture && sprite.world.size() == 4 && sprite.source.size() == 4)
        {
            if (pointsInCameraFront(paper_camera_, sprite.world))
            {
                if (sprite.usePerspectiveMesh)
                {
                    renderProjectedPlaneMesh(paper_camera_, sprite.texture, sprite.world, sprite.source, 4, 4, sprite.color);
                }
                else
                {
                    renderProjectedQuad(paper_camera_, sprite.texture, sprite.world, sprite.source, sprite.color);
                }
            }
            return;
        }
        if (!sprite.tex)
        {
            return;
        }
        sprite.tex->load();
        auto* texture = sprite.tex->getTexture();
        if (!texture)
        {
            return;
        }
        const float left = -static_cast<float>(sprite.tex->dx);
        const float right = static_cast<float>(sprite.tex->w - sprite.tex->dx);
        const float top = static_cast<float>(sprite.tex->dy);
        const float bottom = static_cast<float>(sprite.tex->dy - sprite.tex->h);
        const Pointf cameraForward = normalizeOr(paper_camera_.center - paper_camera_.pos, { 0, 1, 0 });
        const Pointf cameraUp = normalizeOr(
            {
                paperRight.y * cameraForward.z - paperRight.z * cameraForward.y,
                paperRight.z * cameraForward.x - paperRight.x * cameraForward.z,
                paperRight.x * cameraForward.y - paperRight.y * cameraForward.x,
            },
            { 0, 0, 1 });
        auto localPoint = [&](float x, float z)
        {
            if (sprite.faceCamera)
            {
                return sprite.anchor + paperRight * x + cameraUp * z;
            }
            if (sprite.rot == 90)
            {
                return sprite.anchor + paperRight * -z + Pointf{ 0, 0, x };
            }
            if (sprite.rot == 270)
            {
                return sprite.anchor + paperRight * z + Pointf{ 0, 0, -x };
            }
            return sprite.anchor + paperRight * x + Pointf{ 0, 0, z };
        };
        const std::vector<Pointf> world = {
            localPoint(left, top),
            localPoint(right, top),
            localPoint(right, bottom),
            localPoint(left, bottom),
        };
        if (sprite.unitId >= 0 && pointsInCameraFront(paper_camera_, world))
        {
            // 與 2D 共用本體範圍，排除透明留白，並套用目前的相機投影。
            const float bodyTop = std::min(128.0f, top);
            const auto projected = paper_camera_.getProj({
                localPoint(-36, bodyTop), localPoint(36, bodyTop),
                localPoint(36, -8), localPoint(-36, -8)});
            float minX = projected.front().x, maxX = minX;
            float minY = projected.front().y, maxY = minY;
            for (const auto& point : projected)
            {
                minX = std::min(minX, point.x);
                maxX = std::max(maxX, point.x);
                minY = std::min(minY, point.y);
                maxY = std::max(maxY, point.y);
            }
            const float scaleX = float(engine->getUIWidth()) / sceneW;
            const float scaleY = float(engine->getUIHeight()) / sceneH;
            piece_hit_targets_.push_back({sprite.unitId,
                {minX * scaleX, minY * scaleY, (maxX - minX) * scaleX, (maxY - minY) * scaleY}});
        }
        const std::vector<FPoint> source = {
            { 0, 0 },
            { static_cast<float>(sprite.tex->w), 0 },
            { static_cast<float>(sprite.tex->w), static_cast<float>(sprite.tex->h) },
            { 0, static_cast<float>(sprite.tex->h) },
        };
        Color color = sprite.color;
        color.a = sprite.alpha;
        Engine::setColor(texture, color);
        if (sprite.debugRoleTexture || sprite.usePerspectiveMesh)
        {
            constexpr int maxCellSize = 32;
            const int columnCount = std::clamp((sprite.tex->w + maxCellSize - 1) / maxCellSize, 1, 32);
            const int rowCount = std::clamp((sprite.tex->h + maxCellSize - 1) / maxCellSize, 1, 32);
            std::vector<FPoint> destination;
            std::vector<FPoint> meshSource;
            std::vector<int> indices;
            destination.reserve((columnCount + 1) * (rowCount + 1));
            meshSource.reserve((columnCount + 1) * (rowCount + 1));
            indices.reserve(columnCount * rowCount * 6);

            for (int row = 0; row <= rowCount; ++row)
            {
                const float v = static_cast<float>(row) / rowCount;
                const float z = top + (bottom - top) * v;
                for (int column = 0; column <= columnCount; ++column)
                {
                    const float u = static_cast<float>(column) / columnCount;
                    const float x = left + (right - left) * u;
                    const auto projected = paper_camera_.getProj({ localPoint(x, z) }).front();
                    destination.push_back({ projected.x, projected.y });
                    meshSource.push_back({ static_cast<float>(sprite.tex->w) * u, static_cast<float>(sprite.tex->h) * v });
                }
            }

            for (int row = 0; row < rowCount; ++row)
            {
                for (int column = 0; column < columnCount; ++column)
                {
                    const int topLeft = row * (columnCount + 1) + column;
                    const int topRight = topLeft + 1;
                    const int bottomLeft = topLeft + columnCount + 1;
                    const int bottomRight = bottomLeft + 1;
                    indices.insert(indices.end(), { topLeft, topRight, bottomRight, bottomRight, bottomLeft, topLeft });
                }
            }
            engine->renderTextureMesh(texture, destination, meshSource,
                std::vector<Color>(destination.size(), color), indices);
            if (sprite.unitId >= 0 && sprite.white == 0 && pointsInCameraFront(paper_camera_, world))
                drawBattleActorLight(*sprite.tex, fog_, sprite.anchor, paperRight, [&](Pointf position) -> Pointf
                {
                    return paper_camera_.getProj({position}).front();
                }, sprite.alpha);
            if (sprite.white > 0)
            {
                sprite.tex->createWhiteTexture();
                Engine::setColor(sprite.tex->tex_white, {255, 255, 255, sprite.white});
                engine->renderTextureMesh(sprite.tex->tex_white, destination, meshSource,
                    std::vector<Color>(destination.size(), {255, 255, 255, sprite.white}), indices);
            }
        }
        else if (sprite.subdivideVertical && sprite.tex->h > 64)
        {
            const int segmentCount = std::clamp((sprite.tex->h + 63) / 64, 2, 16);
            for (int segment = 0; segment < segmentCount; ++segment)
            {
                const float t0 = static_cast<float>(segment) / segmentCount;
                const float t1 = static_cast<float>(segment + 1) / segmentCount;
                const float z0 = top + (bottom - top) * t0;
                const float z1 = top + (bottom - top) * t1;
                const std::vector<Pointf> segmentWorld = {
                    localPoint(left, z0),
                    localPoint(right, z0),
                    localPoint(right, z1),
                    localPoint(left, z1),
                };
                const std::vector<FPoint> segmentSource = {
                    { 0, static_cast<float>(sprite.tex->h) * t0 },
                    { static_cast<float>(sprite.tex->w), static_cast<float>(sprite.tex->h) * t0 },
                    { static_cast<float>(sprite.tex->w), static_cast<float>(sprite.tex->h) * t1 },
                    { 0, static_cast<float>(sprite.tex->h) * t1 },
                };
                renderProjectedQuad(paper_camera_, texture, segmentWorld, segmentSource, color);
                if (sprite.white > 0)
                {
                    sprite.tex->createWhiteTexture();
                    renderProjectedQuad(paper_camera_, sprite.tex->tex_white, segmentWorld, segmentSource,
                        {255, 255, 255, sprite.white});
                }
            }
        }
        else
        {
            renderProjectedQuad(paper_camera_, texture, world, source, color);
            if (sprite.white > 0)
            {
                sprite.tex->createWhiteTexture();
                renderProjectedQuad(paper_camera_, sprite.tex->tex_white, world, source,
                    {255, 255, 255, sprite.white});
            }
        }

        /*
        // Temporarily disabled texture-placement diagnostics. Uncomment this block and the label loop below
        // to inspect the projected canvas, its anchor, and the parsed frame offset again.
        if (sprite.debugRoleTexture && pointsInCameraFront(paper_camera_, world))
        {
            constexpr int gridDivisions = 4;
            for (int grid = 1; grid < gridDivisions; ++grid)
            {
                const float t = static_cast<float>(grid) / gridDivisions;
                const auto gridTop = paper_camera_.getProj({ localPoint(left + (right - left) * t, top) }).front();
                const auto gridBottom = paper_camera_.getProj({ localPoint(left + (right - left) * t, bottom) }).front();
                const auto gridLeft = paper_camera_.getProj({ localPoint(left, top + (bottom - top) * t) }).front();
                const auto gridRight = paper_camera_.getProj({ localPoint(right, top + (bottom - top) * t) }).front();
                engine->drawLine({ 255, 255, 255, 80 }, { gridTop.x, gridTop.y }, { gridBottom.x, gridBottom.y });
                engine->drawLine({ 255, 255, 255, 80 }, { gridLeft.x, gridLeft.y }, { gridRight.x, gridRight.y });
            }
            const auto projected = paper_camera_.getProj(world);
            for (int index = 0; index < 4; ++index)
            {
                const auto& from = projected[index];
                const auto& to = projected[(index + 1) % 4];
                engine->drawLine({ 255, 255, 255, 180 }, { from.x, from.y }, { to.x, to.y });
            }

            if (paper_camera_.getDepth(sprite.anchor) > paper_camera_.getNearPlane())
            {
                const auto anchor = paper_camera_.getProj({ sprite.anchor }).front();
                constexpr float crossRadius = 7.0f;
                engine->drawLine({ 255, 64, 64, 255 },
                    { anchor.x - crossRadius, anchor.y }, { anchor.x + crossRadius, anchor.y });
                engine->drawLine({ 255, 64, 64, 255 },
                    { anchor.x, anchor.y - crossRadius }, { anchor.x, anchor.y + crossRadius });
                roleTextureDebugLabels.emplace_back(
                    FPoint{ anchor.x + 10.0f, anchor.y + 10.0f },
                    std::format("H{} {}x{} d{},{}", sprite.debugHeadId, sprite.tex->w, sprite.tex->h,
                        sprite.tex->dx, sprite.tex->dy));
            }
        }
        */
    };

    for (auto& sprite : sprites)
    {
        if (fogOfWarActive() && sprite.unitId < 0 && !sprite.faceCamera)
            sprite.color = fog_.spriteLight(sprite.sortAnchor, sprite.color);
        renderPaperTexture(sprite);
    }

    for (const auto& unit : scene_units_.runtimeUnits())
    {
        if (!unit.alive && unit.feignedDeathFrames == 0)
        {
            continue;
        }
        const auto anchorZ = roleInfoAnchorZByUnitId.find(unit.id);
        if (anchorZ == roleInfoAnchorZByUnitId.end())
        {
            continue;
        }
        Pointf barWorld = unit.motion.position;
        barWorld.z += anchorZ->second;
        if (paper_camera_.getDepth(barWorld) <= paper_camera_.getNearPlane())
        {
            continue;
        }
        const auto projected = paper_camera_.getProj({ barWorld });
        if (!projected.empty())
        {
            renderExtraRoleInfo(unit, projected.front().x, projected.front().y);
        }
    }

    std::vector<BattleAirTearingRing> rings;
    for (const auto& wave : air_tearing_.waves())
    {
        if ((!visibleInFog(wave.position) && (wave.targetUnitId < 0 || !unitVisibleInFog(wave.targetUnitId)))
            || paper_camera_.getDepth(wave.position) <= paper_camera_.getNearPlane()) continue;
        const auto projected = paper_camera_.getProj({wave.position, wave.position + paperRight * 24.0f});
        const Pointf scale{float(engine->getUIWidth()) / sceneW, float(engine->getUIHeight()) / sceneH};
        const float worldToScreen = std::hypot((projected[1].x - projected[0].x) * scale.x,
            (projected[1].y - projected[0].y) * scale.y) / 24.0f;
        rings.push_back(BattleAirTearing::project(wave,
            {projected[0].x * scale.x, projected[0].y * scale.y}, worldToScreen));
    }
    renderRefractedBattleScene(rings);

    drawWugongEffects([&](Pointf position, Pointf direction) -> std::optional<BattleVfxProjection>
    {
        if (paper_camera_.getDepth(position) <= paper_camera_.getNearPlane()) return {};
        const auto points = paper_camera_.getProj({position, position + direction * 24,
            position + paperRight * 24});
        const Pointf scale{float(engine->getUIWidth()) / sceneW, float(engine->getUIHeight()) / sceneH};
        const FPoint delta{(points[1].x - points[0].x) * scale.x, (points[1].y - points[0].y) * scale.y};
        return BattleVfxProjection{{points[0].x * scale.x, points[0].y * scale.y},
            std::atan2(delta.y, delta.x), std::hypot((points[2].x - points[0].x) * scale.x,
                (points[2].y - points[0].y) * scale.y) / 24};
    });

    /* Temporarily disabled companion labels for the texture-placement diagnostics above.
    for (const auto& [position, label] : roleTextureDebugLabels)
    {
        Font::getInstance()->draw(label, 12, position.x, position.y, { 255, 240, 255, 255 }, 255);
    }
    */

    std::vector<BattleFloatingTextDraw> textLabels;
    textLabels.reserve(text_effects_.size());
    for (auto it = text_effects_.rbegin(); it != text_effects_.rend(); ++it)
    {
        const auto& text = *it;
        Pointf textWorld = text.FollowUnitId >= 0 && scene_units_.requireRuntimeUnit(text.FollowUnitId).alive
            ? scene_units_.presentationPosition(text.FollowUnitId) : text.Pos;
        if (text.FollowUnitId >= 0 ? !unitVisibleInFog(text.FollowUnitId) : !visibleInFog(textWorld)) continue;
        double screenYOffset = 0.0;
        if (text.Type == 0)
        {
            screenYOffset = -static_cast<double>(text.Frame);
        }
        textWorld.z += BattleSceneRenderMath::paperFloatingTextAnchorZ();
        if (paper_camera_.getDepth(textWorld) <= paper_camera_.getNearPlane())
        {
            continue;
        }
        const auto projected = paper_camera_.getProj({ textWorld });
        if (!projected.empty())
        {
            const float scaleX = float(engine->getUIWidth()) / sceneW;
            const float scaleY = float(engine->getUIHeight()) / sceneH;
            textLabels.push_back({&text,
                {projected.front().x * scaleX, projected.front().y * scaleY + float(screenYOffset)}, text.Size});
        }
    }
    drawBattleFloatingTexts(textLabels);

}

Widget::PointerResult BattleSceneHades::onPointerEvent(const PointerEvent& event)
{
    if (event.phase == PointerPhase::Cancel)
    {
        piece_pointer_.reset();
        paper_camera_touch_.reset();
        battle_control_capture_.reset();
        camera_.cancelDrag();
        return PointerResult::Handled;
    }
    const PointerIdentity pointer{event.source, event.pointerId,
        event.phase == PointerPhase::Motion ? std::uint8_t{SDL_BUTTON_LEFT} : event.button};
    int uiW = 0;
    int uiH = 0;
    Engine::getInstance()->getUISize(uiW, uiH);
    const auto controls = battleControlLayout();

    if (event.phase == PointerPhase::ButtonDown && event.button == SDL_BUTTON_LEFT)
    {
        if (battle_control_capture_.onDown(pointer, event.uiPosition, controls) != BattleControlId::None)
        {
            return PointerResult::Captured;
        }
    }
    if (battle_control_capture_.owns(pointer))
    {
        if (event.phase == PointerPhase::ButtonUp)
        {
            const auto control = battle_control_capture_.onUp(pointer, event.uiPosition, controls);
            activate(
                [this, control](UiFlow ui)
                {
                    return activateBattleControl(std::move(ui), control);
                });
        }
        return PointerResult::Handled;
    }

    if (piece_pointer_ && *piece_pointer_ == pointer)
    {
        if (event.phase == PointerPhase::Motion
            && std::hypot(event.uiPosition.x - piece_press_position_.x,
                event.uiPosition.y - piece_press_position_.y) > 10.0f)
            pressed_unit_id_ = -1;
        if (event.phase == PointerPhase::ButtonUp)
        {
            if (event.insidePresent && pressed_unit_id_ >= 0
                && std::hypot(event.uiPosition.x - piece_press_position_.x,
                       event.uiPosition.y - piece_press_position_.y)
                    <= 10.0f)
            {
                inspected_unit_id_ = pressed_unit_id_;
                inspector_pinned_ = true;
                inspector_layout_.page = 0;
            }
            piece_pointer_.reset();
        }
        return PointerResult::Handled;
    }
    if (event.phase == PointerPhase::Wheel && inspected_unit_id_ >= 0
        && (controls.hitTest(event.uiPosition) == BattleControlId::InspectorEffects
            || controls.hitTest(event.uiPosition) == BattleControlId::InspectorPrevious
            || controls.hitTest(event.uiPosition) == BattleControlId::InspectorNext))
    {
        inspector_layout_.page = std::clamp(inspector_layout_.page - int(event.wheel.y),
            0, std::max(0, int(inspector_layout_.pages.size()) - 1));
        return PointerResult::Handled;
    }
    if (event.phase == PointerPhase::Motion && !inspector_pinned_ && !camera_.manualDragging()
        && !Engine::checkMouseButtonPress(SDL_BUTTON_RIGHT)
        && controls.hitTest(event.uiPosition) == BattleControlId::None)
    {
        const int hovered = event.insidePresent ? battleScenePieceAtPoint(piece_hit_targets_, event.uiPosition) : -1;
        if (hovered != inspected_unit_id_) inspector_layout_.page = 0;
        inspected_unit_id_ = hovered;
    }
    if (event.phase == PointerPhase::ButtonDown && event.button == SDL_BUTTON_LEFT && event.insidePresent)
    {
        pressed_unit_id_ = battleScenePieceAtPoint(piece_hit_targets_, event.uiPosition);
        if (pressed_unit_id_ >= 0)
        {
            piece_pointer_ = pointer;
            piece_press_position_ = event.uiPosition;
            return PointerResult::Captured;
        }
        dismissPieceInspector();
    }

    // 已在戰場開始的拖曳仍須收到放開事件，避免移入面板後卡住相機。
    if (controls.hitTest(event.uiPosition) != BattleControlId::None && !camera_.manualDragging())
        return PointerResult::Handled;

    if (active_paper_battle_view_
        && event.source == PointerSource::Mouse
        && event.phase == PointerPhase::Motion
        && Engine::checkMouseButtonPress(SDL_BUTTON_RIGHT))
    {
        paper_camera_angle_ -= paperTouchRotationDelta(event.uiDelta.x, static_cast<float>(uiW));
        paper_camera_height_ = std::clamp(
            paper_camera_height_ - paperTouchHeightDelta(
                event.uiDelta.y,
                static_cast<float>(uiH),
                PAPER_CAMERA_MIN_HEIGHT,
                PAPER_CAMERA_MAX_HEIGHT),
            PAPER_CAMERA_MIN_HEIGHT,
            PAPER_CAMERA_MAX_HEIGHT);
        return PointerResult::Handled;
    }

    if (active_paper_battle_view_
        && event.source == PointerSource::Mouse
        && event.phase == PointerPhase::Wheel)
    {
        zoomPaperCameraKeepingPitch(
            paper_camera_distance_,
            paper_camera_height_,
            paper_camera_distance_ - event.wheel.y * PAPER_CAMERA_MOUSE_WHEEL_ZOOM_STEP);
        return PointerResult::Handled;
    }

    if (!active_paper_battle_view_)
    {
        if (auto center = camera_.handleManualInput(event, pos_, makeCameraBounds(), isManualCameraEnabled()))
        {
            pos_ = *center;
        }
        if (event.phase == PointerPhase::ButtonDown && camera_.manualDragging())
        {
            return PointerResult::Captured;
        }
        if (event.phase == PointerPhase::Motion && camera_.manualDragging())
        {
            return PointerResult::Handled;
        }
        if (event.phase == PointerPhase::ButtonUp)
        {
            return PointerResult::Handled;
        }
    }
    return PointerResult::Ignored;
}

TouchPolicy BattleSceneHades::touchPolicy() const
{
    return active_paper_battle_view_ ? TouchPolicy::DirectTouch : TouchPolicy::PrimaryPointer;
}

void BattleSceneHades::onTouchSample(const TouchSample& sample)
{
    if (!active_paper_battle_view_)
    {
        paper_camera_touch_.reset();
        return;
    }

    int uiW = 0;
    int uiH = 0;
    Engine::getInstance()->getUISize(uiW, uiH);
    const auto controls = battleControlLayout();
    for (const auto& action : paper_camera_touch_.process(sample, controls))
    {
        switch (action.type)
        {
        case PaperCameraTouchActionType::Tap:
            selectPieceAtPoint(action.delta);
            break;
        case PaperCameraTouchActionType::ControlActivated:
            activate(
                [this, control = action.control](UiFlow ui)
                {
                    return activateBattleControl(std::move(ui), control);
                });
            break;
        case PaperCameraTouchActionType::PanActivated:
            camera_auto_center_ = false;
            break;
        case PaperCameraTouchActionType::Pan:
            pos_ = clampPaperCameraCenter(pos_ + paperTouchPanDelta(
                paper_camera_angle_,
                paper_camera_distance_,
                paper_camera_height_,
                PAPER_CAMERA_FOV,
                static_cast<float>(uiH),
                action.delta.x,
                action.delta.y));
            break;
        case PaperCameraTouchActionType::Pair:
            if (action.previousSpan > 0.001f && action.currentSpan > 0.001f)
            {
                zoomPaperCameraKeepingPitch(
                    paper_camera_distance_,
                    paper_camera_height_,
                    paperTouchPinchDistance(paper_camera_distance_, action.previousSpan, action.currentSpan));
            }
            paper_camera_angle_ += paperTouchRotationDelta(action.delta.x, static_cast<float>(uiW));
            paper_camera_height_ = std::clamp(
                paper_camera_height_ + paperTouchHeightDelta(
                    action.delta.y,
                    static_cast<float>(uiH),
                    PAPER_CAMERA_MIN_HEIGHT,
                    PAPER_CAMERA_MAX_HEIGHT),
                PAPER_CAMERA_MIN_HEIGHT,
                PAPER_CAMERA_MAX_HEIGHT);
            break;
        }
    }
}

bool BattleSceneHades::canToggleBattlePause() const
{
    return pause_on_death_ || battleSceneCanTogglePause(result_);
}

void BattleSceneHades::toggleBattlePause()
{
    setBattlePaused(!battle_paused_);
}

void BattleSceneHades::setBattlePaused(bool paused)
{
    if (paused && !canToggleBattlePause())
    {
        return;
    }
    battle_paused_ = paused;
    updateFrameApplierContext();
}

BattleLogViewModel BattleSceneHades::makeInBattleLogModel() const
{
    auto model = BattleLogPresenter().present(makePostBattleSummary(), battle_report_.report());
    model.title = "即時戰鬥日誌";
    model.live = true;
    model.paused = battle_paused_;
    model.finished = result_ >= 0;
    if (!model.finished) model.resultText = battle_paused_ ? "已暫停" : "戰鬥中";
    if (!model.finished) model.totalFrames = activeRuntimeSession()->runtime().movement.frame;
    return model;
}

UiTask<void> BattleSceneHades::confirmBattleSurrender(UiFlow& ui)
{
    if (result_ >= 0)
    {
        co_return;
    }

    const bool wasPaused = battle_paused_;
    setBattlePaused(true);
    invalidatePointerOwnership();
    const int choice = co_await KysChess::runChessChoiceMenu(ui, "是否結束本場戰鬥？", { "繼續戰鬥", "確認投降（本場判負）" });
    invalidatePointerOwnership();
    if (choice != 1)
    {
        setBattlePaused(wasPaused);
        co_return;
    }

    applyBattleAdvance(session_transition_source_->surrenderBattle());
    playback_pacing_ = {};
    camera_shake_updates_remaining_ = 0;
    x_ = 0;
    y_ = 0;
    camera_.reset(pos_);
    setBattlePaused(false);
}

void BattleSceneHades::cycleBattleSpeed()
{
    if (playback_speed_override_)
        playback_speed_override_ = nextBattleSpeedSetting(*playback_speed_override_);
    else
    {
        auto* settings = SystemSettings::getInstance();
        auto updated = settings->snapshot();
        updated.battleSpeed = nextBattleSpeedSetting(updated.battleSpeed);
        settings->update(updated);
    }
    half_speed_step_on_next_render_ = true;
}

void BattleSceneHades::togglePaperBattleView()
{
    const bool nextPaperView = !active_paper_battle_view_;
    auto* settings = SystemSettings::getInstance();
    auto updated = settings->snapshot();
    if (updated.paperBattleView != nextPaperView)
    {
        updated.paperBattleView = nextPaperView;
        settings->update(updated);
    }
    switchBattleViewMode(nextPaperView);
}

void BattleSceneHades::toggleCameraMode()
{
    camera_auto_center_ = !camera_auto_center_;
    camera_.reset(pos_);
    if (camera_auto_center_ && active_paper_battle_view_)
    {
        updatePaperCameraAutoCenter(true);
    }
    else if (camera_auto_center_)
    {
        pos_ = camera_.updateAuto(pos_, scene_units_, makeCameraBounds());
    }
    updateFrameApplierContext();
}

UiTask<void> BattleSceneHades::activateBattleControl(UiFlow ui, BattleControlId control)
{
    switch (control)
    {
    case BattleControlId::InspectorPrevious:
        inspector_layout_.page = std::max(0, inspector_layout_.page - 1);
        break;
    case BattleControlId::InspectorNext:
        inspector_layout_.page = std::min(std::max(0, int(inspector_layout_.pages.size()) - 1), inspector_layout_.page + 1);
        break;
    case BattleControlId::InspectorBody:
    case BattleControlId::InspectorEffects:
        inspector_pinned_ = true;
        break;
    case BattleControlId::Pause:
        toggleBattlePause();
        break;
    case BattleControlId::Speed:
        cycleBattleSpeed();
        break;
    case BattleControlId::PaperView:
        togglePaperBattleView();
        break;
    case BattleControlId::CameraMode:
        toggleCameraMode();
        break;
    case BattleControlId::Log:
    {
        BattleLogView log(makeInBattleLogModel());
        log.onClick(log.pauseButton(), [this, &log]
            {
                toggleBattlePause();
                log.update(makeInBattleLogModel());
            });
        co_await ui.run(log, refreshLog(ui, log));
        break;
    }
    case BattleControlId::Surrender:
        co_await confirmBattleSurrender(ui);
        break;
    case BattleControlId::None:
        break;
    }
}

void BattleSceneHades::drawBattleControls()
{
    if (formation_preview_runtime_) return;
    int uiW = 0;
    int uiH = 0;
    Engine::getInstance()->getUISize(uiW, uiH);
    const auto layout = makeBattleControlLayout(uiW);
    const bool pauseEnabled = canToggleBattlePause();
    const auto* settings = SystemSettings::getInstance();
    const std::string speedText(battleSpeedDisplayText(
        playback_speed_override_.value_or(settings->data().battleSpeed)));
    const std::string paperViewText(battlePaperViewDisplayText(active_paper_battle_view_));
    const std::string cameraModeText(battleCameraModeDisplayText(camera_auto_center_));

    const auto pointer = PointerInput::instance().logicalPointerUiPosition();
    using namespace KysChess::ChessUiStyle;
    const auto drawControl = [&](BattleControlId id, const std::string& caption, Icon symbol, bool enabled = true) {
        const auto rect = *layout.rect(id);
        const bool hovered = enabled && layout.hitTest(pointer) == id;
        UIRenderer::getInstance()->fillRoundedRect(hovered ? activeFill : panelFill, rect.x, rect.y, rect.w, rect.h, 6);
        const auto color = enabled ? gold : muted;
        asset("chess-preparation", iconId(symbol), {rect.x + 18, rect.y + 7, 28, 28}, false, color);
        const int textWidth = Font::getTextDrawSize(caption) * 16 / 2;
        label(caption, 16, rect.x + (rect.w - textWidth) / 2, rect.y + 42, color, rect.w - 8);
    };
    drawControl(BattleControlId::Speed, speedText, Icon::Speed);
    drawControl(BattleControlId::PaperView, paperViewText, active_paper_battle_view_ ? Icon::View3D : Icon::View2D);
    drawControl(BattleControlId::CameraMode, cameraModeText, camera_auto_center_ ? Icon::CameraFollow : Icon::CameraFree);
    drawControl(BattleControlId::Log, "日誌", Icon::List);
    drawControl(BattleControlId::Pause, battle_paused_ ? "繼續" : "暫停", battle_paused_ ? Icon::Play : Icon::Pause, pauseEnabled || battle_paused_);
    drawControl(BattleControlId::Surrender, "投降", Icon::Flag, result_ < 0);
}

int BattleSceneHades::getPlaybackUpdatesThisRender()
{
    switch (playback_speed_override_.value_or(SystemSettings::getInstance()->data().battleSpeed))
    {
    case 0:
        half_speed_step_on_next_render_ = true;
        return 2;
    case 2:
    {
        const int steps = half_speed_step_on_next_render_ ? 1 : 0;
        half_speed_step_on_next_render_ = !half_speed_step_on_next_render_;
        return steps;
    }
    default:
        half_speed_step_on_next_render_ = true;
        return 1;
    }
}

UiTask<void> BattleSceneHades::advanceBattlePlayback(UiFlow& ui)
{
    const int steps = battle_paused_ ? 0 : getPlaybackUpdatesThisRender();
    for (int step = 0; step < steps && !battle_paused_ && (result_ < 0 || playback_pacing_.active()); ++step)
    {
        co_await advanceBattleStep(ui);
    }
}

UiTask<void> BattleSceneHades::advanceBattleStep(UiFlow& ui)
{
    auto* engine = Engine::getInstance();
    if (camera_shake_updates_remaining_ > 0)
    {
        x_ = rand_.rand_int(3) - rand_.rand_int(3);
        y_ = rand_.rand_int(3) - rand_.rand_int(3);
        --camera_shake_updates_remaining_;
    }
    else
    {
        x_ = 0;
        y_ = 0;
    }
    const auto step = playback_pacing_.advance();
    if (step == BattlePlaybackStep::HitStop)
    {
        engine->gameControllerRumble(100, 100, 50);
        co_return;
    }
    camera_.decreaseCloseUp();
    if (!camera_.closeUpActive())
    {
        if (isManualCameraEnabled())
        {
            pos_ = clampCameraCenterForActiveView(pos_);
        }
        else
        {
            pos_ = camera_.updateAuto(pos_, scene_units_, makeCameraBounds());
        }
    }

    ageHurtFlashTimers();
    if (step == BattlePlaybackStep::AdvanceCombat)
    {
        co_await advanceBattleSimulation(ui);
    }
}

BattlePostBattleSummary BattleSceneHades::makePostBattleSummary() const
{
    return scene_units_.makePostBattleSummary(battle_report_.report(), result_);
}

struct PositionSwapDecision
{
    int first = -1;
    int second = -1;
};

class PositionSwapNode : public UiScreen<PositionSwapDecision>
{
public:
    explicit PositionSwapNode(BattleSceneHades* battle) : battle_(battle)
    {
        setBackgroundPolicy(UiBackground::PreviousScreen);
        auto* back = addChild<Button>();
        back->setText("返回佈陣選單")
            .setFontSize(18)
            .setFlatStyle(208, 48)
            .setFlatIcon(KysChess::ChessUiStyle::Icon::Left)
            .setPosition(bounds().x + (1056), bounds().y + (16));
        auto close = resultAction({ });
        onClick(*back, close);
        onBack(std::move(close));
        back->focus();
    }

    void draw() override
    {
        KysChess::ChessUiStyle::panel(16, 16, 1248, 48);
        KysChess::ChessUiStyle::label("地圖佈陣 · 點選兩枚友軍交換位置", 20, 32, 30, KysChess::ChessUiStyle::ink, 620);
    }

    PointerResult onPointerEvent(const PointerEvent& event) override
    {
        if (event.phase == PointerPhase::Motion)
        {
            updateHoverCell(event);
            return PointerResult::Handled;
        }
        if (event.button != SDL_BUTTON_LEFT)
        {
            return PointerResult::Ignored;
        }
        if (event.phase == PointerPhase::ButtonDown)
        {
            updateHoverCell(event);
            return event.insidePresent ? PointerResult::Captured : PointerResult::Ignored;
        }
        if (event.phase != PointerPhase::ButtonUp)
        {
            return PointerResult::Handled;
        }

        updateHoverCell(event);
        if (!battle_->swapHoverCell_)
        {
            return PointerResult::Handled;
        }
        const auto position = *battle_->swapHoverCell_;
        int clickedUnitId = -1;
        for (const int unitId : battle_->scene_units_.allyUnitIds())
        {
            const auto& unit = battle_->scene_units_.requireRuntimeUnit(unitId);
            if (unit.grid.x == position.x && unit.grid.y == position.y)
            {
                clickedUnitId = unitId;
                break;
            }
        }
        if (clickedUnitId < 0)
        {
            return PointerResult::Handled;
        }
        if (battle_->swapSelectedUnitId_ < 0)
        {
            battle_->swapSelectedUnitId_ = clickedUnitId;
        }
        else if (clickedUnitId != battle_->swapSelectedUnitId_)
        {
            completeFromInput({ battle_->swapSelectedUnitId_, clickedUnitId });
        }
        return PointerResult::Handled;
    }

private:
    void updateHoverCell(const PointerEvent& event)
    {
        if (!event.insidePresent)
        {
            battle_->swapHoverCell_.reset();
            return;
        }
        const auto position = battle_->cellAtPoint(event.uiPosition);
        if (battle_->battle_map_.isOutLine(position.x, position.y))
        {
            battle_->swapHoverCell_.reset();
            return;
        }
        battle_->swapHoverCell_ = position;
    }

    BattleSceneHades* battle_{};
};

UiTask<void> BattleSceneHades::runPositionSwapLoop(UiFlow& ui)
{
    swapSelectedUnitId_ = -1;
    swapHoverCell_ = cellAtPoint(PointerInput::instance().logicalPointerUiPosition());
    if (battle_map_.isOutLine(swapHoverCell_->x, swapHoverCell_->y))
    {
        swapHoverCell_.reset();
    }
    PositionSwapNode node(this);
    for (;;)
    {
        const auto command = co_await ui.run(node);
        if (command.first < 0)
        {
            break;
        }
        KysChess::ChessAction action;
        action.type = KysChess::ChessActionType::SwapPositions;
        action.chessInstanceId = command.first;
        action.targetChessInstanceId = command.second;
        const auto result = session_transition_source_->beginAction(action);
        assert(result.accepted);
        formation_preview_runtime_->swapSetupUnitPositions(command.first, command.second);
        swapSelectedUnitId_ = -1;
    }
    swapSelectedUnitId_ = -1;
    swapHoverCell_.reset();
}

UiTask<void> BattleSceneHades::runListBasedSwap(UiFlow& ui)
{
    const auto allies = scene_units_.allyUnitIds();
    if (allies.size() < 2)
    {
        co_return;
    }

    const auto buildNames = [&](int highlight = -1) {
        int maximumNameWidth = 0;
        int maximumCoordinateWidth = 0;
        for (const int unitId : allies)
        {
            const auto& unit = scene_units_.requireRuntimeUnit(unitId);
            maximumNameWidth = std::max(maximumNameWidth, Font::getTextDrawSize(unit.name));
            maximumCoordinateWidth = std::max(
                maximumCoordinateWidth,
                Font::getTextDrawSize(std::format("({},{})", unit.grid.x, unit.grid.y)));
        }

        std::vector<std::string> names;
        for (int index = 0; index < static_cast<int>(allies.size()); ++index)
        {
            const auto& unit = scene_units_.requireRuntimeUnit(allies[index]);
            const auto coordinate = std::format("({},{})", unit.grid.x, unit.grid.y);
            const int gap = maximumNameWidth - Font::getTextDrawSize(unit.name)
                + maximumCoordinateWidth - Font::getTextDrawSize(coordinate)
                + 2;
            names.push_back(std::format("{}{}{}", unit.name, std::string(gap, ' '), coordinate));
            if (index == highlight) names.back() += "  已選";
        }
        return names;
    };

    KysChess::ChessSelectionPosition firstPosition, secondPosition;
    for (;;)
    {
        const int first = co_await KysChess::runChessChoiceMenu(ui, "列表佈陣 · 選擇第一個陣位", buildNames(),
                                                                KysChess::ChessChoiceStyle::Options, &firstPosition);
        if (first < 0) break;

        const int second = co_await KysChess::runChessChoiceMenu(ui, "選擇要交換的陣位", buildNames(first),
                                                                 KysChess::ChessChoiceStyle::Options, &secondPosition);
        if (second < 0 || second == first)
        {
            continue;
        }

        KysChess::ChessAction action;
        action.type = KysChess::ChessActionType::SwapPositions;
        action.chessInstanceId = allies[first];
        action.targetChessInstanceId = allies[second];
        const auto result = session_transition_source_->beginAction(action);
        assert(result.accepted);
        formation_preview_runtime_->swapSetupUnitPositions(allies[first], allies[second]);
    }
    swapSelectedUnitId_ = -1;
}

UiTask<void> BattleSceneHades::advanceBattleSimulation(UiFlow& ui)
{
    advanceBattlePresentationEffects(attack_effects_, true);
    advanceBattleRoleEchoEffects(role_echo_effects_, true);
    air_tearing_.advance();
    ground_slams_.advance();
    if (result_ < 0)
    {
        applyBattleAdvance(session_transition_source_->advanceAutomatic(1));
    }
    else
    {
        // 勝負已定後只播放收尾：屍體與特效繼續，假死倒數及正式戰鬥狀態停格。
        scene_units_.advancePostBattleMotion();
        status_vfx_.advanceTo(++area_effects_.frame);
    }
    advanceScenePresentationFrame();
    co_return;
}

void BattleSceneHades::applyBattleAdvance(KysChess::ChessAutomaticAdvanceResult advance)
{
    KysChess::Battle::BattlePresentationFrame frame;
    assert(advance.frames.size() <= 1);
    initializeScenePresentationUnits(scene_units_.synchronizeRuntimeUnits());
    if (!advance.frames.empty())
    {
        frame = std::move(advance.frames.front());
    }
    const auto* runtime = activeRuntimeSession();
    assert(runtime);
    battle_report_.consumeFrame(frame, *runtime);
    mapBattleWugongVisuals(frame, session_transition_source_->content());
    if (!advance.frames.empty())
    {
        std::vector<BattleStatusVfxUnit> statusUnits;
        for (const auto& record : runtime->runtime().units.all()) statusUnits.push_back(snapshotBattleStatusVfx(record));
        status_vfx_.synchronize(frame.frame, statusUnits, frame.logEvents, frame.visualEvents);
    }
    BattleSceneRuntimeFrameEffects effects;
    updateFrameApplierContext();
    frame_applier_.apply(frame, effects);
    if (pause_at_frame_ && frame.frame >= *pause_at_frame_)
    {
        setBattlePaused(true);
        pause_at_frame_.reset();
    }
    if (pause_on_death_ && std::ranges::any_of(frame.gameplayEvents, [](const auto& event)
        { return event.type == KysChess::Battle::BattleGameplayEventType::UnitDied; }))
    {
        setBattlePaused(true);
    }
    for (const auto& event : frame.visualEvents)
    {
        if (event.type == KysChess::Battle::BattleVisualEventType::ProjectileHit)
        {
            air_tearing_.addImpact(event, scene_units_.requireRuntimeUnit(event.targetUnitId).motion.position);
            ground_slams_.addImpact(event, scene_units_.requireRuntimeUnit(event.targetUnitId).motion.position);
        }
    }
    if (active_paper_battle_view_)
    {
        for (const auto& event : frame.gameplayEvents)
        {
            if (event.type == KysChess::Battle::BattleGameplayEventType::UnitDied)
            {
                camera_shake_updates_remaining_ = std::max(camera_shake_updates_remaining_, PAPER_DEATH_SHAKE_FRAMES);
                break;
            }
        }
    }
    KysChess::captureChessGuiBattleCompletion(
        completed_action_result_,
        advance.completedAction,
        session_transition_source_->state().lastBattleOutcome,
        result_);
}

void BattleSceneHades::ageHurtFlashTimers()
{
    // 更新受擊閃紅計時器
    for (auto it = hurt_flash_timers_.begin(); it != hurt_flash_timers_.end();)
    {
        it->second--;
        if (it->second <= 0)
        {
            it = hurt_flash_timers_.erase(it);
        }
        else
        {
            ++it;
        }
    }
}

void BattleSceneHades::advanceScenePresentationFrame()
{
    scene_units_.decreaseTransientPresentationState();

    // 處理文字
    {
        for (auto& te : text_effects_)
        {
            te.Frame++;
        }
        for (auto it = text_effects_.begin(); it != text_effects_.end();)
        {
            if (it->Frame >= BattleTextLifetimeFrames)
            {
                it = text_effects_.erase(it);
            }
            else
            {
                it++;
            }
        }
    }
}

void BattleSceneHades::renderExtraRoleInfo(
    const KysChess::Battle::BattleRuntimeUnit& unit,
    double x,
    double statusBarY)
{
    if (!unit.alive && unit.feignedDeathFrames == 0)
    {
        return;
    }

    // 畫個血條
    Color outline_color = { 0, 0, 0, 128 };
    const int barLeft = int(std::round(x - ROLE_STATUS_BAR_WIDTH / 2.0));
    const int hpBarY = static_cast<int>(std::round(statusBarY));
    const int mpBarY = hpBarY + (ROLE_STATUS_BAR_MP_Y - ROLE_STATUS_BAR_Y);
    const int extraBarY = hpBarY + (ROLE_STATUS_BAR_FROZEN_Y - ROLE_STATUS_BAR_Y);

    auto renderOutline = [&](int bar_x, int bar_y, int width, int height, Color color, int alpha)
    {
        Rect top = { bar_x - 1, bar_y - 1, width + 2, 1 };
        Rect bottom = { bar_x - 1, bar_y + height, width + 2, 1 };
        Rect left = { bar_x - 1, bar_y, 1, height };
        Rect right = { bar_x + width, bar_y, 1, height };
        Engine::getInstance()->renderSquareTexture(&top, color, alpha);
        Engine::getInstance()->renderSquareTexture(&bottom, color, alpha);
        Engine::getInstance()->renderSquareTexture(&left, color, alpha);
        Engine::getInstance()->renderSquareTexture(&right, color, alpha);
    };

    auto renderBar = [&](int bar_y, int cur, int max, Color background_color, Color shadow_color)
    {
        if (max <= 0)
        {
            return;
        }

        double perc = std::clamp(static_cast<double>(cur) / max, 0.0, 1.0);
        double alpha = 1;

        // Draw full background bar (max HP/MP) - shadow
        Rect r_bg = { barLeft, bar_y, ROLE_STATUS_BAR_WIDTH, ROLE_STATUS_BAR_HEIGHT };
        Engine::getInstance()->renderSquareTexture(&r_bg, shadow_color, 128 * alpha);

        // Draw current HP/MP bar on top (percentage of max)
        Rect r1 = { barLeft, bar_y, int(perc * ROLE_STATUS_BAR_WIDTH), ROLE_STATUS_BAR_HEIGHT };
        Engine::getInstance()->renderSquareTexture(&r1, background_color, 192 * alpha);

        // Draw outline
        renderOutline(barLeft, bar_y, ROLE_STATUS_BAR_WIDTH, ROLE_STATUS_BAR_HEIGHT, outline_color, 128 * alpha);
    };

    if (unit.feignedDeathFrames > 0)
    {
        const auto* runtime = activeRuntimeSession();
        assert(runtime);
        const auto& recovery = runtime->runtime().units.require(unit.id).damage.feignedDeath;
        assert(recovery && recovery->config.delayFrames > 0);
        renderBar(extraBarY, unit.feignedDeathFrames, recovery->config.delayFrames,
            KysChess::ChessUiStyle::ink, KysChess::ChessUiStyle::panelFill);
        return;
    }

    Color background_color = { 0, 255, 0, 128 };    // 我方綠色
    Color shadow_color = { 64, 64, 64, 128 };       // 背景陰影
    if (unit.team == 1)
    {
        // 敵方紅色
        background_color = { 255, 0, 0, 128 };
    }

    if (const auto* session = activeRuntimeSession(); session && unit.vitals.hp > 0)
    {
        const auto& effects = session->runtime().effectRules;
        for (const auto& bound : effects.rules())
        {
            if (bound.binding.ownerUnitId != unit.id
                || bound.rule().observation != KysChess::EffectObservationScope::ComboMemberEventSource)
                continue;
            const int count = effects.runtime(bound.binding, bound.rule().id).eligibleEventCount
                % bound.rule().everyNthEvent;
            const int spacing = ROLE_STATUS_BAR_WIDTH / bound.rule().everyNthEvent;
            for (int star = 0; star < bound.rule().everyNthEvent; ++star)
            {
                Rect point{barLeft + star * spacing, hpBarY - 6, 4, 4};
                Engine::getInstance()->renderSquareTexture(&point,
                    star < count ? Color{255, 225, 130, 255} : Color{75, 75, 90, 255}, 255);
            }
            break;
        }
    }

    renderBar(hpBarY, unit.vitals.hp, unit.vitals.maxHp, background_color, shadow_color);

    if (unit.vitals.maxHp > 0 && unit.vitals.hp > 0)
    {
        int bar_y = hpBarY;
        int hpFillWidth = std::clamp(
            static_cast<int>(std::round(ROLE_STATUS_BAR_WIDTH * (static_cast<double>(unit.vitals.hp) / unit.vitals.maxHp))),
            0,
            ROLE_STATUS_BAR_WIDTH);

        if (unit.shield > 0)
        {
            int shieldWidth = std::clamp(
            static_cast<int>(std::round(ROLE_STATUS_BAR_WIDTH * (static_cast<double>(unit.shield) / unit.vitals.maxHp))),
                1,
                ROLE_STATUS_BAR_WIDTH);
            int visibleShieldWidth = std::min(shieldWidth, hpFillWidth);
            Rect shieldRect = { barLeft, bar_y, visibleShieldWidth, ROLE_STATUS_BAR_HEIGHT };
            Engine::getInstance()->renderSquareTexture(&shieldRect, { 250, 200, 0, 255 }, 255);
        }

        const bool hasDamageBlocks = [&]()
        {
            const auto* runtime = activeRuntimeSession();
            if (!runtime)
            {
                return false;
            }
            const auto& record = runtime->runtime().units.require(unit.id);
            return record.damage.dualWieldBlocksRemaining > 0
                || std::ranges::any_of(record.status.effects.statuses, [](const auto& status)
                {
                    return status.kind == KysChess::BattleStatusKind::DamageBlockLayer && status.stacks > 0;
                });
        }();
        const bool hasDamageProtection = unit.invincible > 0 || hasDamageBlocks;
        if (hasDamageProtection)
        {
            Color protectionColor = hasDamageBlocks
                ? Color{ 135, 215, 255, 255 }
                : Color{ 255, 170, 95, 255 };
            renderOutline(barLeft, bar_y, ROLE_STATUS_BAR_WIDTH, ROLE_STATUS_BAR_HEIGHT, protectionColor, 220);
        }
    }

    Color mp_color = { 0, 0, 255, 128 };
    Color mp_shadow_color = { 64, 64, 64, 128 };
    renderBar(mpBarY, unit.vitals.mp, unit.vitals.maxMp, mp_color, mp_shadow_color);

    // Frozen / cooldown bar – frozen takes priority
    const auto frozen = runtimeFrozenStatusForUnit(activeRuntimeSession(), unit.id);
    if (frozen.frames > 0 && frozen.maxFrames > 0)
    {
        Color frozen_color = { 200, 220, 255, 192 };
        int bar_y = extraBarY;
        double perc = static_cast<double>(frozen.frames) / frozen.maxFrames;

        // Draw outline (same color as bar)
        renderOutline(barLeft, bar_y, ROLE_STATUS_BAR_WIDTH, ROLE_STATUS_BAR_HEIGHT, frozen_color, 128);

        // Draw current frozen bar
        Rect r_frozen = { barLeft, bar_y, int(perc * ROLE_STATUS_BAR_WIDTH), ROLE_STATUS_BAR_HEIGHT };
        Engine::getInstance()->renderSquareTexture(&r_frozen, frozen_color, 192);
    }
    else if (unit.animation.cooldown > 0 && unit.animation.cooldownMax > 0)
    {
        Color cd_color = { 255, 210, 140, 160 };
        int bar_y = extraBarY;
        double perc = static_cast<double>(unit.animation.cooldown) / unit.animation.cooldownMax;

        renderOutline(barLeft, bar_y, ROLE_STATUS_BAR_WIDTH, ROLE_STATUS_BAR_HEIGHT, cd_color, 100);

        Rect r_cd = { barLeft, bar_y, int(perc * ROLE_STATUS_BAR_WIDTH), ROLE_STATUS_BAR_HEIGHT };
        Engine::getInstance()->renderSquareTexture(&r_cd, cd_color, 160);
    }
}

void BattleSceneHades::updateCameraControls()
{
    if (active_paper_battle_view_)
    {
        auto engine = Engine::getInstance();
        float targetDistance = paper_camera_distance_;
        if (engine->checkKeyPress(K_Z))
        {
            targetDistance += PAPER_CAMERA_ZOOM_STEP;
        }
        if (engine->checkKeyPress(K_X))
        {
            targetDistance -= PAPER_CAMERA_ZOOM_STEP;
        }
        zoomPaperCameraKeepingPitch(paper_camera_distance_, paper_camera_height_, targetDistance);

        float cameraRotate = 0.0f;
        float cameraHeightDelta = 0.0f;
        Pointf cameraPan;
        if (engine->checkKeyPress(K_LEFT))
        {
            cameraRotate += 1.0f;
        }
        if (engine->checkKeyPress(K_RIGHT))
        {
            cameraRotate -= 1.0f;
        }
        if (engine->checkKeyPress(K_UP))
        {
            cameraHeightDelta -= 1.0f;
        }
        if (engine->checkKeyPress(K_DOWN))
        {
            cameraHeightDelta += 1.0f;
        }
        cameraPan = paperKeyboardPanVector(
            paper_camera_angle_,
            engine->checkKeyPress(K_W),
            engine->checkKeyPress(K_S),
            engine->checkKeyPress(K_A),
            engine->checkKeyPress(K_D));
        if (cameraPan.norm() != 0)
        {
            camera_auto_center_ = false;
            cameraPan.normTo(PAPER_FREE_CAMERA_PAN_SPEED);
            pos_ = clampPaperCameraCenter(pos_ + cameraPan);
        }
        paper_camera_angle_ += cameraRotate * PAPER_FREE_CAMERA_ROTATE_SPEED;
        paper_camera_height_ = std::clamp(
            paper_camera_height_ + cameraHeightDelta * PAPER_FREE_CAMERA_HEIGHT_SPEED,
            PAPER_CAMERA_MIN_HEIGHT,
            PAPER_CAMERA_MAX_HEIGHT);
    }
}

UiTask<int> BattleSceneHades::run(UiFlow& ui)
{
    auto& view = *this;
    UiScopeExit cleanup([&]
        {
            Engine::getInstance()->destroyTexture("whole_scene");
            view.use_whole_scene_ = false;
        });

    assert(view.session_transition_source_);
    view.battle_paused_ = false;
    view.active_paper_battle_view_ = battleSceneInitialPaperView(
        SystemSettings::getInstance()->data().paperBattleView,
        view.session_transition_source_->state().options.positionSwapEnabled);
    view.camera_auto_center_ = !SystemSettings::getInstance()->data().manualCamera;
    view.paper_sky_.reset();
    view.paper_sky_.generateClouds();

    Engine::getInstance()->getAssistTextureSize("scene", view.render_center_x_, view.render_center_y_);
    view.render_center_x_ /= 2;
    view.render_center_y_ /= 2;
    view.view_width_region_ = view.render_center_x_ / TILE_W / 2 + 3;
    view.view_sum_region_ = view.render_center_y_ / TILE_H + 2;
    view.battle_map_.makeEarthTexture(view.render_center_x_, view.render_center_y_);

    auto* engine = Engine::getInstance();
    const int wholeSceneWidth = view.COORD_COUNT * view.TILE_W * 2;
    const int wholeSceneHeight = view.COORD_COUNT * view.TILE_H * 2;
    const int maximumTextureSize = engine->getMaxTextureSize();
    const bool browserNeedsFallback = GameUtil::isLegacyBrowser();
    view.use_whole_scene_ = BattleSceneRenderMath::shouldUseWholeSceneTexture(
        browserNeedsFallback,
        maximumTextureSize,
        wholeSceneWidth,
        wholeSceneHeight);
    if (view.use_whole_scene_)
    {
        engine->createRenderedTexture("whole_scene", wholeSceneWidth, wholeSceneHeight);
    }
    else
    {
        LOG("whole_scene disabled: browser_fallback={}, required={}x{}, renderer max={}\n",
            browserNeedsFallback,
            wholeSceneWidth,
            wholeSceneHeight,
            maximumTextureSize);
    }

    if (view.session_transition_source_->state().phase == KysChess::ChessSessionPhase::BattlePreparation)
    {
        view.initializeFormationPreviewRuntime();
        {
            auto formation = ui.openWithoutInput(view);
            co_await view.runPreBattlePositionSwapIfEnabled(ui);
        }

        KysChess::ChessAction start;
        start.type = KysChess::ChessActionType::StartBattle;
        const auto started = view.session_transition_source_->beginAction(start);
        assert(started.accepted && started.transitionPending);
    }
    view.initializeSessionBattleRuntime();
    view.formation_preview_runtime_.reset();
    if (SystemSettings::getInstance()->data().paperBattleView && !view.active_paper_battle_view_)
    {
        view.switchBattleViewMode(true);
    }
    else if (auto angle = view.defaultPaperCameraAngleFromRuntimeUnits())
    {
        view.paper_camera_angle_ = *angle;
    }
    if (view.active_paper_battle_view_)
    {
        // Preserve the classic-view center selected during runtime initialization.
        view.camera_auto_center_ = battlePaperCameraAutoCenterAfterEntry();
    }
    const auto& prepared = *view.session_transition_source_->lastBattlePrepared();
    if (prepared.kind == KysChess::PreparedChessBattleKind::Standalone)
    {
        const auto map = view.session_transition_source_->content().battleMaps().find(view.battle_id_);
        assert(map != view.session_transition_source_->content().battleMaps().end());
        Audio::getInstance()->playMusic(map->second.musicId);
    }
    else
    {
        Audio::getInstance()->playMusic(KysChess::getRandomBattleMusic());
    }
    co_return co_await ui.run(view, playback(ui));
}

UiTask<void> BattleSceneHades::playback(UiFlow ui)
{
    // 測試場的死亡暫停也保留最後一名角色倒下的畫面，繼續後才結束。
    while (result_ < 0 || playback_pacing_.active() || battle_paused_)
    {
        co_await ui.nextFrame();
        if (ui.ownsInput(*this) && !actionRunning())
        {
            updateCameraControls();
        }
        co_await advanceBattlePlayback(ui);
    }
    // 戰鬥結束時保留已開啟的日誌或對話框，關閉後才離開戰場。
    while (!ui.ownsInput(*this) || actionRunning())
    {
        co_await ui.nextFrame();
    }
    completed_scene_run_ = true;
    co_await complete(result_);
}

UiTask<void> BattleSceneHades::refreshLog(UiFlow ui, BattleLogView& log)
{
    for (;;)
    {
        co_await ui.nextFrame();
        log.update(makeInBattleLogModel());
    }
}

Point BattleSceneHades::cellAtPoint(UiPoint point) const
{
    const auto* engine = Engine::getInstance();
    const double x = point.x * render_center_x_ * 2.0 / engine->getUIWidth() - render_center_x_;
    const double y = point.y * render_center_y_ * 2.0 / engine->getUIHeight() + TILE_H * 2 - render_center_y_;
    return { int((x / TILE_W + y / TILE_H) / 2 + man_x_),
        int((-x / TILE_W + y / TILE_H) / 2 + man_y_) };
}

BattleControlLayout BattleSceneHades::battleControlLayout() const
{
    auto layout = makeBattleControlLayout(Engine::getInstance()->getUIWidth());
    if (inspected_unit_id_ >= 0 && !formation_preview_runtime_)
        addBattleInspectorControls(layout, inspector_layout_);
    return layout;
}

void BattleSceneHades::selectPieceAtPoint(UiPoint point)
{
    const int selected = battleScenePieceAtPoint(piece_hit_targets_, point);
    if (selected < 0) { dismissPieceInspector(); return; }
    inspected_unit_id_ = selected;
    inspector_pinned_ = true;
    inspector_layout_.page = 0;
}

void BattleSceneHades::dismissPieceInspector()
{
    inspected_unit_id_ = -1;
    inspector_pinned_ = false;
    inspector_layout_.page = 0;
}

void BattleSceneHades::drawPieceInspector()
{
    if (inspected_unit_id_ >= 0)
    {
        const auto& unit = scene_units_.requireRuntimeUnit(inspected_unit_id_);
        if (!unitVisibleInFog(unit.id)) dismissPieceInspector();
    }
    const auto* session = activeRuntimeSession();
    if (!session || formation_preview_runtime_) return;
    drawBattleSceneInspector(session->runtime(), session_transition_source_->content(),
        getBattleReport(), piece_hit_targets_, inspected_unit_id_, inspector_layout_,
        Engine::getInstance()->getUIWidth());
}
