#include "BattleSceneHades.h"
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
#include "UiGestures.h"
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
#include <cstring>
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
constexpr int ROLE_STATUS_BAR_MP_Y = ROLE_STATUS_BAR_Y + 8;
constexpr int ROLE_STATUS_BAR_FROZEN_Y = ROLE_STATUS_BAR_Y + 16;
constexpr double BATTLE_FRAME_PROFILE_SLOW_MS = 4.0;

void renderRefractedBattleScene(std::span<const BattleAirTearingRing> rings, BattleAirTearingMesh& mesh,
    std::pmr::memory_resource* frameMemory, std::optional<Rect> sceneSource = std::nullopt)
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

struct BattleFloatingTextDraw
{
    const BattleTextEffect* effect{ };
    UiPoint anchor;
    int size{ };
};

void drawBattleFloatingTexts(std::span<BattleFloatingTextDraw> labels)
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
constexpr int PAPER_GROUND_MESH_TARGET_DIVISIONS = 112;
constexpr int PAPER_GROUND_MESH_EXTENSION_DIVISIONS_PER_SIDE = 8;
constexpr int PAPER_GROUND_MESH_ORIGINAL_EDGE_DIVISIONS_PER_SIDE = 12;
constexpr float PAPER_GROUND_EDGE_FADE_TILE_COUNT = 16.0f;
constexpr float PAPER_GROUND_HORIZON_FADE_START_RATIO = 0.72f;
constexpr float PAPER_GROUND_HORIZON_FADE_END_RATIO = 1.35f;
constexpr float PAPER_GROUND_RADIAL_FADE_START_RATIO = 0.34f;
constexpr float PAPER_GROUND_RADIAL_FADE_END_RATIO = 0.48f;
constexpr uint8_t PAPER_GROUND_EDGE_MIN_ALPHA = 0;

void projectVisibleGroundTiles(const Camera& camera, std::span<const Pointf> grid, int stride,
    std::vector<FPoint>& destination, std::vector<int>& indices, auto appendVertex)
{
    constexpr int TileCells = 8;
    destination.clear();
    indices.clear();
    const int columns = stride - 1;
    const int rows = static_cast<int>(grid.size()) / stride - 1;
    for (int y = 0; y < rows; y += TileCells)
        for (int x = 0; x < columns; x += TileCells)
        {
            const int right = std::min(x + TileCells, columns), bottom = std::min(y + TileCells, rows);
            if (!camera.groundRectMayBeVisible(grid[y * stride + x], grid[bottom * stride + right])) continue;

            const int base = static_cast<int>(destination.size());
            const int tileStride = right - x + 1;
            std::array<bool, (TileCells + 1) * (TileCells + 1)> inFront;
            int next{};
            for (int row = y; row <= bottom; ++row)
                for (int col = x; col <= right; ++col)
                {
                    const int vertex = row * stride + col;
                    const auto projected = camera.project(grid[vertex]);
                    inFront[next++] = projected.z > camera.getNearPlane();
                    destination.push_back({projected.x, projected.y});
                    appendVertex(vertex, projected.z);
                }

            for (int row = 0; row < bottom - y; ++row)
                for (int col = 0; col < right - x; ++col)
                {
                    const int a = row * tileStride + col;
                    const int b = a + 1, c = b + tileStride, d = a + tileStride;
                    if (inFront[a] && inFront[b] && inFront[c] && inFront[d])
                        indices.insert(indices.end(), {base + a, base + b, base + c, base + c, base + d, base + a});
                }
        }
}

void zoomPaperCameraKeepingPitch(float& distance, float& height, float targetDistance)
{
    assert(distance > 0.0f);
    const float heightPerDistance = height / distance;
    const float minDistance = std::max(PAPER_CAMERA_MIN_DISTANCE, PAPER_CAMERA_MIN_HEIGHT / heightPerDistance);
    const float maxDistance = std::min(PAPER_CAMERA_MAX_DISTANCE, PAPER_CAMERA_MAX_HEIGHT / heightPerDistance);
    distance = std::clamp(targetDistance, minDistance, maxDistance);
    height = distance * heightPerDistance;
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

std::array<int, 5> readBattleFightFramesForGroup(TextureGroup* group)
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

TextureWarpper* fightGroupTexture(TextureGroup* group, int index)
{
    if (!group || index < 0 || index >= group->getTextureCount()) return nullptr;
    return group->group_[index];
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
    onShortcut(K_SPACE, [this]
        {
            if (!formation_preview_runtime_)
            {
                toggleBattlePause();
            }
        });
    onShortcut(K_F, [this]
        {
            if (!formation_preview_runtime_)
            {
                cycleBattleSpeed();
            }
        });
    onShortcut(K_L, [this](UiFlow ui) -> UiTask<void>
        {
            if (!formation_preview_runtime_)
            {
                co_await openBattleLog(std::move(ui));
            }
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
    battle_atmosphere_.configure(battlefieldId);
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
    status_vfx_units_.clear();
    for (const auto& record : runtime.runtime().units.all()) status_vfx_units_.push_back(snapshotBattleStatusVfx(record));
    status_vfx_.synchronize(runtime.runtime().movement.frame, status_vfx_units_, {}, {});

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
    auto* textures = TextureManager::getInstance();
    for (const int unitId : unitIds)
    {
        const auto& unit = scene_units_.requireRuntimeUnit(unitId);
        auto* group = textures->getTextureGroup(std::format("fight/fight{:03}", unit.headId));
        auto& presentation = scene_units_.requirePresentation(unitId);
        presentation.fightGroup = group;
        scene_units_.setFightFrames(unitId, readBattleFightFramesForGroup(group));
        auto* idle = fightGroupTexture(group, 0);
        assert(idle);
        idle->load();
        presentation.roleInfoAnchorZ = BattleSceneRenderMath::paperRoleInfoAnchorZ(idle->dy);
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
    const auto legalActions = session_transition_source_->legalActions();
    const auto swap = std::ranges::find(legalActions, ChessActionType::SwapPositions, &ChessLegalActionDescriptor::type);
    assert(swap != legalActions.end());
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
            co_await runMapBasedSwap(ui, swap->candidateIds);
        }
        else if (choice == 1)
        {
            co_await runListBasedSwap(ui, swap->candidateIds);
        }
    }
}

void BattleSceneHades::drawBackground()
{
    piece_hit_targets_.clear();
    status_bar_draws_.clear();
    updateFogOfWar();
    // Persistent 128 KiB per-frame monotonic arena to avoid upstream heap spills during heavy VFX frames.
    constexpr std::size_t FrameMemoryBytes = 128 * 1024;
    if (frame_memory_storage_.size() < FrameMemoryBytes)
    {
        frame_memory_storage_.resize(FrameMemoryBytes);
    }
    std::pmr::monotonic_buffer_resource frameMemory(frame_memory_storage_.data(), frame_memory_storage_.size());
    if (active_paper_battle_view_) drawPaperView(&frameMemory);
    else drawClassicView(&frameMemory);
    Weather::getInstance()->draw();
}

void BattleSceneHades::draw()
{
    if (!formation_preview_runtime_)
    {
        using namespace KysChess::ChessUiStyle;
        const int frame = activeRuntimeSession()->runtime().movement.frame;
        const double fps = Engine::getInstance()->presentedFps();
        const std::string timeText = KysChess::BattleTerms::formatBattleSecondsFixed2(frame);
        const std::string frameText = KysChess::BattleTerms::formatBattleFrames(frame);
        const std::string fpsText = std::format("{:.0f} FPS", fps);
        const int timeX = 98;
        const int frameX = std::max(162, timeX + KysChess::displayTextAdvance(timeText, Type::metadata) + 12);
        const int fpsX = std::max(frameX + 64, frameX + KysChess::displayTextAdvance(frameText, Type::metadata) + 12);
        const int panelW = fpsX + KysChess::displayTextAdvance(fpsText, Type::metadata) - Spacing::gutter + 12;
        panel(Spacing::gutter, battleClockTop, panelW, battleClockHeight);
        auto* font = Font::getInstance();
        const int textY = battleClockTop + (battleClockHeight - Type::metadata) / 2;
        font->draw("戰鬥時間", Type::metadata, 26, textY, ink);
        font->draw(timeText, Type::metadata, timeX, textY, ink);
        font->draw(frameText, Type::metadata, frameX, textY, muted);
        font->draw(fpsText, Type::metadata, fpsX, textY, muted);
    }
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
        if (battle_map_.ensurePaperEarthTexture(render_center_x_, render_center_y_))
        {
            paper_ground_grid_.positions.clear();
            paper_ground_projection_.reset();
            paper_ground_layer_ready_ = false;
        }
        // Paper view requires the baked earth_base terrain texture; stay in Classic when the renderer cannot allocate it.
        if (!Engine::getInstance()->getTexture("earth_base"))
        {
            active_paper_battle_view_ = false;
        }
    }
    if (active_paper_battle_view_)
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
        if (battle_map_.ensureClassicEarthTexture(render_center_x_, render_center_y_))
        {
            classic_building_center_.reset();
        }
        camera_.reset(pos_);
    }
    updateFrameApplierContext();
}

bool BattleSceneHades::fogOfWarActive() const
{
    return SystemSettings::getInstance()->data().battleFogOfWar;
}

void BattleSceneHades::drawGroundSlams(const std::function<std::optional<Pointf>(Pointf)>& project,
    std::pmr::memory_resource* frameMemory) const
{
    BattleWaveRenderer waveRenderer(frameMemory);
    for (const auto& effect : attack_effects_)
    {
        if (!effect.WugongVfx || !KysChess::Battle::isBattleWave(effect.AttackForm)
            || effect.WugongPhase != BattleVfxPhase::Flight
            || !effectVisibleInFog(effect, effect.Pos)) continue;
        waveRenderer.draw(effect, project);
    }
    for (const auto& wave : ground_slams_.waves())
    {
        if (!visibleInFog(wave.position)
            && (wave.sourceUnitId < 0 || !unitVisibleInFog(wave.sourceUnitId))
            && (wave.targetUnitId < 0 || !unitVisibleInFog(wave.targetUnitId))) continue;
        drawBattleGroundSlam(wave, project);
    }
}

void BattleSceneHades::drawWugongEffects(
    const std::function<std::optional<BattleVfxProjection>(Pointf, Pointf)>& project,
    const std::function<std::optional<Pointf>(Pointf)>& projectPoint,
    std::pmr::memory_resource* frameMemory) const
{
    for (const auto& unit : scene_units_.runtimeUnits())
    {
        if (!unit.alive || !unitVisibleInFog(unit.id)) continue;
        const auto sprites = status_vfx_.sprites(unit.id);
        if (sprites.empty()) continue;
        if (const auto projected = project(unit.motion.position, {1, 0}))
            drawBattleVfxSprites(sprites, projected->anchor, projected->scale);
    }
    for (const auto& effect : attack_effects_)
    {
        if (!battleAttackUsesDirectionalSprite(effect)) continue;
        if (KysChess::Battle::isBattleWave(effect.AttackForm) && effect.WugongPhase == BattleVfxPhase::Flight) continue;
        Pointf position = effect.Pos;
        if (effect.FollowUnitId >= 0)
            position += scene_units_.requireRuntimeUnit(effect.FollowUnitId).motion.position;
        if (effectVisibleInFog(effect, position))
            drawBattleAttackEffect(effect, position, project, projectPoint, frameMemory);
    }
}

bool BattleSceneHades::visibleInFog(Pointf position) const
{
    // Keep enemy positions visible during deployment while shading them with fog-of-war lighting.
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
    bool sightChanged{};
    if (fogOfWarActive())
    {
        fog_allies_.clear();
        for (const auto& unit : scene_units_.runtimeUnits())
            if (unit.team == 0 && unit.alive) fog_allies_.push_back(unit.motion.position);
        // Compute this frame's shared vision first before deciding which effects can illuminate the ground.
        constexpr float FogPositionTolerance = 4.0f;
        sightChanged = fog_.updateVisibility(fog_allies_, sightRadius, FogPositionTolerance);
    }
    battle_lights_.clear();
    for (const auto& effect : attack_effects_)
    {
        Pointf position = effect.Pos;
        if (effect.FollowUnitId >= 0)
            position += scene_units_.requireRuntimeUnit(effect.FollowUnitId).motion.position;
        if (!effectVisibleInFog(effect, position)) continue;
        appendBattleAttackLights(battle_lights_, effect, position);
    }
    for (const auto& wave : ground_slams_.waves())
    {
        if (!visibleInFog(wave.position)) continue;
        const float fade = 1 - float(wave.ageFrames) / wave.durationFrames;
        battle_lights_.push_back({wave.position + Pointf{0, 0, 20}, wave.ultimate ? 150.0f : 115.0f,
            {wave.color.r, wave.color.g, wave.color.b, 255}, (wave.ultimate ? .35f : .20f) * fade, .65f * fade});
    }
    for (const auto& area : area_effects_.areas)
    {
        if (area.style == KysChess::Battle::BattleAreaVisualStyle::Fire && visibleInFog(area.center))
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
            SDL_TEXTUREACCESS_STREAMING, size, size));
        if (!fog_texture_) throw std::runtime_error(SDL_GetError());
        SDL_SetTextureBlendMode(fog_texture_.get(), SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(fog_texture_.get(), SDL_SCALEMODE_LINEAR);
    }
    fog_.writeTerrainShades(fog_shades_);
    void* lockedPixels{};
    int lockedPitch{};
    if (SDL_LockTexture(fog_texture_.get(), nullptr, &lockedPixels, &lockedPitch))
    {
        const auto rowBytes = static_cast<std::size_t>(size) * sizeof(Color);
        auto* dst = static_cast<std::uint8_t*>(lockedPixels);
        const auto* src = reinterpret_cast<const std::uint8_t*>(fog_shades_.data());
        for (int row = 0; row < size; ++row)
            std::memcpy(dst + row * lockedPitch, src + row * rowBytes, rowBytes);
        SDL_UnlockTexture(fog_texture_.get());
    }
    else if (!SDL_UpdateTexture(fog_texture_.get(), nullptr, fog_shades_.data(), size * sizeof(Color)))
    {
        throw std::runtime_error(SDL_GetError());
    }
}

void BattleSceneHades::drawClassicFog(const Rect& source, const Rect& destination)
{
    const float extent = fog_.extent();
    auto project = [&](float x, float y) -> FPoint
    {
        return {destination.x + (x - source.x), destination.y + (y * 0.5f - source.y)};
    };
    const float left = static_cast<float>(source.x), right = static_cast<float>(source.x + source.w);
    const float top = source.y * 2.0f, bottom = (source.y + source.h) * 2.0f;
    if (fogOfWarActive())
    {
        const std::array vertices{project(left, top), project(right, top), project(right, bottom), project(left, bottom)};
        auto texel = [&](float x, float y) -> FPoint
        {
            return {0.5f + x / extent * (fog_.textureSize() - 1), 0.5f + y / extent * (fog_.textureSize() - 1)};
        };
        const std::array uv{texel(left, top), texel(right, top), texel(right, bottom), texel(left, bottom)};
        Engine::getInstance()->renderTextureMesh(fog_texture_.get(), vertices, uv, Color{255, 255, 255, 255}, std::array{0, 1, 2, 2, 3, 0});
    }
    auto* earth = Engine::getInstance()->getTexture("earth_base");
    if (!earth) return;
    int width{}, height{};
    Engine::getTextureSize(earth, width, height);
    const float offsetX = std::max(0.0f, (width - extent) * .5f);
    const float offsetY = std::max(0.0f, (height - extent * .5f) * .5f) + TILE_H * 2;
    const float x0 = std::max(0.0f, left), x1 = std::min(extent, right);
    const float y0 = std::max(-float(TILE_H * 4), top), y1 = std::min(extent - TILE_H * 4, bottom);
    if (x1 <= x0 || y1 <= y0) return;
    if (!fog_.hasLightInBounds({x0, y0, 0}, {x1, y1, 0}, true)) return;
    const int columns = std::max(1, int(std::ceil((x1 - x0) / 32)));
    const int rows = std::max(1, int(std::ceil((y1 - y0) / 32)));
    const int vertexCount = (columns + 1) * (rows + 1);
    auto& world = classic_ground_light_world_;
    auto& screen = classic_ground_light_screen_;
    auto& sourceUv = classic_ground_light_uv_;
    auto& indices = classic_ground_light_indices_;
    world.resize(vertexCount);
    screen.resize(vertexCount);
    sourceUv.resize(vertexCount);
    const std::array gridSize{columns, rows};
    if (classic_ground_light_grid_size_ != gridSize)
    {
        indices.resize(columns * rows * 6);
        BattleSceneRenderMath::writeGridIndices(columns, rows, indices);
        classic_ground_light_grid_size_ = gridSize;
    }
    for (int row = 0; row <= rows; ++row)
    {
        const float y = std::lerp(y0, y1, float(row) / rows);
        for (int column = 0; column <= columns; ++column)
        {
            const int index = row * (columns + 1) + column;
            const float x = std::lerp(x0, x1, float(column) / columns);
            world[index] = {x, y, 0};
            screen[index] = project(x, y);
            sourceUv[index] = {x + offsetX, y * .5f + offsetY};
        }
    }
    battle_lighting_renderer_.drawSurface(earth, fog_, world, screen, sourceUv, indices, true);
}

void BattleSceneHades::drawPaperFog(const Camera& camera)
{
    const bool showFog = fogOfWarActive();
    const bool hasGroundLight = fog_.hasLightInBounds({0, 0, .5f}, {fog_.extent(), fog_.extent(), .5f}, true);
    if (!showFog && !hasGroundLight) return;
    constexpr int divisions = 64;
    constexpr int stride = divisions + 1;
    if (paper_fog_grid_.empty())
    {
        paper_fog_grid_.reserve(stride * stride);
        for (int y = 0; y <= divisions; ++y)
            for (int x = 0; x <= divisions; ++x)
                paper_fog_grid_.push_back({float(x) / divisions * fog_.extent(),
                    float(y) / divisions * fog_.extent(), .5f});
    }
    auto& uv = paper_mesh_uv_;
    auto& world = paper_fog_visible_vertices_;
    uv.clear();
    world.clear();
    const float fogTexelsPerCell = float(fog_.textureSize() - 1) / divisions;
    projectVisibleGroundTiles(camera, paper_fog_grid_, stride, paper_mesh_destination_, paper_mesh_indices_,
        [&](int index, float) {
            if (showFog) uv.push_back({.5f + index % stride * fogTexelsPerCell, .5f + index / stride * fogTexelsPerCell});
            if (hasGroundLight) world.push_back(paper_fog_grid_[index]);
        });
    if (showFog)
        Engine::getInstance()->renderTextureMesh(fog_texture_.get(), paper_mesh_destination_, uv, Color{255, 255, 255, 255}, paper_mesh_indices_);
    if (!hasGroundLight) return;
    auto* earth = Engine::getInstance()->getTexture("earth_base");
    if (!earth) return;
    int width{}, height{};
    Engine::getTextureSize(earth, width, height);
    const float offsetX = std::max(0.0f, (width - fog_.extent()) * .5f);
    const float offsetY = std::max(0.0f, (height - fog_.extent() * .5f) * .5f);
    uv.resize(world.size());
    for (size_t i = 0; i < world.size(); ++i)
        uv[i] = {world[i].x + offsetX, world[i].y * .5f + offsetY};
    battle_lighting_renderer_.drawSurface(earth, fog_, world, paper_mesh_destination_, uv, paper_mesh_indices_, true);
}

void BattleSceneHades::updateClassicBuildings()
{
    if (classic_building_center_ && classic_building_center_->x == man_x_ && classic_building_center_->y == man_y_) return;
    classic_building_center_ = Point{man_x_, man_y_};
    classic_buildings_.clear();
    auto* textures = TextureManager::getInstance();
    const auto* kitPlan = battle_map_.biomeKitPlan();
    for (int sum = -view_sum_region_ - 4; sum <= view_sum_region_ + 15; ++sum)
        for (int i = -view_width_region_ - 2; i <= view_width_region_ + 2; ++i)
        {
            const int x = man_x_ + i + sum / 2;
            const int y = man_y_ - i + sum - sum / 2;
            if (battle_map_.isOutLine(x, y)) continue;
            const auto position = battle_map_.pos45To90(x, y);
            const int animPhase = x * 3 + y * 5;
            if (kitPlan)
            {
                const auto& cell = kitPlan->at(x, y);
                bool pushedKit = false;
                if (auto* primary = BattleSceneMapState::resolveBiomeKitTexture(cell.foregroundPrimary))
                {
                    classic_buildings_.push_back({
                        .tex = primary,
                        .p = {float(position.x), float(position.y)},
                        .scale = KysChess::kBiomeKitSpriteScale,
                        .animationPhase = animPhase,
                        .castsSilhouette = KysChess::BattleAtmosphere::castsSilhouetteShadow(cell.foregroundPrimary),
                    });
                    pushedKit = true;
                }
                if (auto* secondary = BattleSceneMapState::resolveBiomeKitTexture(cell.foregroundSecondary))
                {
                    classic_buildings_.push_back({
                        .tex = secondary,
                        .p = {float(position.x), float(position.y)},
                        .scale = KysChess::kBiomeKitSpriteScale,
                        .animationPhase = animPhase,
                        .castsSilhouette = KysChess::BattleAtmosphere::castsSilhouetteShadow(cell.foregroundSecondary),
                    });
                    pushedKit = true;
                }
                const bool replacementReady = cell.classicReplacement.valid()
                    && BattleSceneMapState::resolveBiomeKitTexture(cell.classicReplacement) != nullptr;
                if (!pushedKit && !replacementReady)
                {
                    const int tile = battle_map_.buildingLayer().data(x, y) / 2;
                    if (tile > 0)
                    {
                        if (auto* fallback = textures->getTexture("smap", tile))
                        {
                            classic_buildings_.push_back({.tex = fallback, .p = {float(position.x), float(position.y)}});
                        }
                    }
                }
                continue;
            }
            const int tile = battle_map_.buildingLayer().data(x, y) / 2;
            if (tile <= 0) continue;
            if (auto* texture = textures->getTexture("smap", tile))
            {
                classic_buildings_.push_back({.tex = texture, .p = {float(position.x), float(position.y)}});
            }
        }
}

void BattleSceneHades::drawClassicView(std::pmr::memory_resource* frameMemory)
{
    constexpr int kCullMargin = 96;

    auto* engine = Engine::getInstance();
    int w = render_center_x_ * 2;
    int h = render_center_y_ * 2;

    // Render directly into the scene target at 1:1 world offset, avoiding the 4608x2304 intermediate target.
    engine->setRenderTarget("scene");
    engine->fillColor({ 0, 0, 0, 255 }, 0, 0, w, h, BLENDMODE_NONE);

    {
        auto p = battle_map_.pos90To45(pos_.x, pos_.y);
        man_x_ = p.x;
        man_y_ = p.y;
    }

    Rect baseRect0 = { int(pos_.x - render_center_x_ - x_), int(pos_.y / 2 - render_center_y_ - y_), w, h };
    Rect rect1 = { 0, 0, w, h };
    if (baseRect0.x < 0)
    {
        rect1.x = -baseRect0.x;
        baseRect0.x = 0;
        baseRect0.w = w - rect1.x;
    }
    if (baseRect0.y < 0)
    {
        rect1.y = -baseRect0.y;
        baseRect0.y = 0;
        baseRect0.h = h - rect1.y;
    }
    baseRect0.w = std::min(baseRect0.w, COORD_COUNT * TILE_W * 2 - baseRect0.x);
    baseRect0.h = std::min(baseRect0.h, COORD_COUNT * TILE_H * 2 - baseRect0.y);

    Rect rect0 = baseRect0;
    const float zoomBlend = cameraZoomBlend(camera_.closeUpFrames(), camera_.closeUpTotalFrames());
    if (zoomBlend > 0.0f)
    {
        const float zoomScale = 1.0f + (CAMERA_DEATH_ZOOM_SCALE - 1.0f) * zoomBlend;
        const int zoomedW = std::max(1, int(rect0.w * zoomScale + 0.5f));
        const int zoomedH = std::max(1, int(rect0.h * zoomScale + 0.5f));
        rect0.x += (rect0.w - zoomedW) / 2;
        rect0.y += (rect0.h - zoomedH) / 2 - int(20.0f * zoomBlend);
        rect0.w = zoomedW;
        rect0.h = zoomedH;
        rect0.x = std::max(0, std::min(rect0.x, COORD_COUNT * TILE_W * 2 - rect0.w));
        rect0.y = std::max(0, std::min(rect0.y, COORD_COUNT * TILE_H * 2 - rect0.h));
    }

    Rect clear_rect = {
        baseRect0.x - kCullMargin,
        baseRect0.y - kCullMargin,
        baseRect0.w + kCullMargin * 2,
        baseRect0.h + kCullMargin * 2
    };
    clear_rect.x = std::max(0, clear_rect.x);
    clear_rect.y = std::max(0, clear_rect.y);
    clear_rect.w = std::min(clear_rect.w, COORD_COUNT * TILE_W * 2 - clear_rect.x);
    clear_rect.h = std::min(clear_rect.h, COORD_COUNT * TILE_H * 2 - clear_rect.y);

    auto is_visible_world = [&](double world_x, double world_y) -> bool
    {
        return world_x >= clear_rect.x && world_x <= clear_rect.x + clear_rect.w
            && world_y >= clear_rect.y && world_y <= clear_rect.y + clear_rect.h;
    };
    auto renderWorldX = [&](double world_x) -> int
    {
        return rect1.x + int(world_x - baseRect0.x);
    };
    auto renderWorldY = [&](double world_y) -> int
    {
        return rect1.y + int(world_y - baseRect0.y);
    };
    if (const auto* kitPlan = battle_map_.biomeKitPlan())
    {
        // Render 2x HiDPI modular biome ground tiles directly for crisp supersampling without a 4608x2304 target.
        auto* textures = TextureManager::getInstance();
        TextureManager::RenderInfo info{};
        info.zoom_x = KysChess::kBiomeKitSpriteScale;
        info.zoom_y = KysChess::kBiomeKitSpriteScale;
        auto drawKitGround = [&](KysChess::BiomeKitSpriteRef ref, int screenX, int screenY) {
            if (auto* tex = BattleSceneMapState::resolveBiomeKitTexture(ref))
            {
                textures->renderTexture(tex, screenX, screenY, info);
            }
        };
        for (int sum = -view_sum_region_ - 4; sum <= view_sum_region_ + 15; ++sum)
            for (int i = -view_width_region_ - 2; i <= view_width_region_ + 2; ++i)
            {
                const int ix = man_x_ + i + (sum / 2);
                const int iy = man_y_ - i + (sum - sum / 2);
                if (battle_map_.isOutLine(ix, iy)) continue;
                const auto& cell = kitPlan->at(ix, iy);
                if (!cell.ground.valid()) continue;
                const auto p = battle_map_.pos45To90(ix, iy);
                const int sx = renderWorldX(p.x);
                const int sy = renderWorldY(p.y / 2.0);
                drawKitGround(cell.ground, sx, sy);
                drawKitGround(cell.groundOverlay, sx, sy);
                drawKitGround(cell.groundSecondaryOverlay, sx, sy);
            }
        info.animationPhase = 0;
        for (const auto& tile : kitPlan->groundAnimations)
        {
            const auto p = battle_map_.pos45To90(tile.cell.x, tile.cell.y);
            if (is_visible_world(p.x, p.y / 2.0))
            {
                drawKitGround(tile.sprite, renderWorldX(p.x), renderWorldY(p.y / 2.0));
            }
        }
    }
    else if (auto earth_tex = engine->getTexture("earth_base"))
    {
        SDL_SetTextureScaleMode(earth_tex, SDL_SCALEMODE_PIXELART);
        Color c = { 255, 255, 255, 255 };
        engine->setColor(earth_tex, c);
        int earthTextureW = COORD_COUNT * TILE_W * 2;
        int earthTextureH = COORD_COUNT * TILE_H * 2;
        Engine::getTextureSize(earth_tex, earthTextureW, earthTextureH);
        const int earthOffsetX = std::max(0, (earthTextureW - COORD_COUNT * TILE_W * 2) / 2);
        const int earthOffsetY = std::max(0, (earthTextureH - COORD_COUNT * TILE_H * 2) / 2);
        Rect earth_src = baseRect0;
        Rect earth_dst = { rect1.x, rect1.y, baseRect0.w, baseRect0.h };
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
            constexpr std::array<Color, 4> whiteCorners{
                Color{255, 255, 255, 255}, Color{255, 255, 255, 255},
                Color{255, 255, 255, 255}, Color{255, 255, 255, 255}
            };
            constexpr std::array<float, 4> cornerLight{0.25f, 0.0f, 0.0f, 0.0f};
            engine->renderTextureLight(earth_tex, &earth_src, &earth_dst, whiteCorners, cornerLight);
        }
    }
    else
    {
        for (int sum = -view_sum_region_; sum <= view_sum_region_ + 15; ++sum)
        for (int i = -view_width_region_; i <= view_width_region_; ++i)
        {
            int ix = man_x_ + i + (sum / 2);
            int iy = man_y_ - i + (sum - sum / 2);
            auto p = battle_map_.pos45To90(ix, iy);
            if (!battle_map_.isOutLine(ix, iy))
            {
                int num = battle_map_.earthLayer().data(ix, iy) / 2;
                if (num > 0)
                {
                    TextureManager::getInstance()->renderTexture("smap", num, renderWorldX(p.x), renderWorldY(p.y / 2.0));
                }
            }
        }
    }

    const double atmosphereTimeSec = static_cast<double>(SDL_GetTicks()) * 0.001;
    const double animTimeSec = static_cast<double>(engine->presentedTicks()) * 0.001;
    updateClassicBuildings();
    classic_shadow_casters_.clear();
    auto appendClassicCaster = [&](TextureWarpper* tex, float footX, float footY, float scale, float opacity,
        std::optional<int> phase) {
        if (!tex || opacity <= 0.0f) return;
        tex->load();
        const int frameIdx = phase
            ? TextureManager::cyclicFrameIndex(*tex, animTimeSec, *phase)
            : 0;
        auto* rawTex = tex->getTexture(frameIdx);
        if (!rawTex) return;
        const Rect src = tex->sourceRect(frameIdx);
        classic_shadow_casters_.push_back({
            .texture = rawTex,
            .srcRect = SDL_Rect{ src.x, src.y, src.w, src.h },
            .footX = footX,
            .footY = footY,
            .dx = static_cast<float>(tex->dx),
            .dy = static_cast<float>(tex->dy),
            .scaledW = static_cast<float>(tex->w) * scale,
            .scaledH = static_cast<float>(tex->h) * scale,
            .opacity = opacity,
        });
    };
    for (const auto& b : classic_buildings_)
    {
        if (!b.castsSilhouette || !b.tex) continue;
        appendClassicCaster(
            b.tex,
            static_cast<float>(renderWorldX(b.p.x)),
            static_cast<float>(renderWorldY(b.p.y / 2.0)),
            b.scale,
            static_cast<float>(b.alpha) / 255.0f,
            b.animationPhase);
    }
    for (const auto& unit : scene_units_.runtimeUnits())
    {
        if ((!unit.alive && unit.feignedDeathFrames == 0) || !unitVisibleInFog(unit.id)) continue;
        const auto& presentation = scene_units_.requirePresentation(unit.id);
        Pointf unitPos = scene_units_.presentationPosition(unit.id);
        if (result_ == -1 && presentation.shake)
        {
            unitPos.x += BattleSceneRenderMath::unitShakeOffset(presentation.shake, unit.id);
        }
        const int renderActType = unit.alive ? unit.animation.actType : -1;
        const int renderActFrame = unit.alive ? unit.animation.actFrame : 0;
        auto* unitTex = fightGroupTexture(
            presentation.fightGroup,
            BattleSceneRenderMath::calRenderUnitPic(
                presentation.fightFrames,
                unit.motion.facing,
                renderActType,
                renderActFrame));
        const uint8_t unitAlpha = unit.feignedDeathFrames > 0
            ? 255
            : static_cast<uint8_t>(presentation.attention ? 255 - presentation.attention * 4 : 255);
        appendClassicCaster(
            unitTex,
            static_cast<float>(renderWorldX(unitPos.x)),
            static_cast<float>(renderWorldY(renderGroundY(unitPos))),
            1.0f,
            static_cast<float>(unitAlpha) / 255.0f,
            std::nullopt);
    }
    battle_atmosphere_.updateCastShadows(
        battle_map_.biomeKitPlan(), Point{man_x_, man_y_}, view_width_region_, view_sum_region_);
    battle_atmosphere_.drawClassicGroundLighting(
        engine, battle_map_.biomeKitPlan(), baseRect0, rect1, w, h, atmosphereTimeSec, classic_shadow_casters_);

    for (const auto& area : area_effects_.areas)
    {
        auto* texture = battleCommonVfxTexture(battleAreaCommonVfx(area.style),
            std::max(0, area_effects_.frame - area.createdFrame));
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

    drawClassicFog(baseRect0, rect1);
    drawGroundSlams([&](Pointf p) -> std::optional<Pointf> {
        return Pointf{float(renderWorldX(p.x)), float(renderWorldY(renderGroundY(p)))};
    }, frameMemory);

    auto& draw_infos = classic_draw_infos_;
    draw_infos = classic_buildings_;
    for (const auto& unit : scene_units_.runtimeUnits())
    {
        if (!unitVisibleInFog(unit.id)) continue;
        ClassicDrawInfo info;
        const auto& presentation = scene_units_.requirePresentation(unit.id);
        info.unitId = unit.alive || unit.feignedDeathFrames > 0 ? unit.id : -1;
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
        info.tex = fightGroupTexture(
            presentation.fightGroup,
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

        // Apply hit flash tint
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
        ClassicDrawInfo info;
        info.p = render->position;
        info.tex = fightGroupTexture(
            presentation.fightGroup,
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
            if (battleAttackUsesDirectionalSprite(ae) || !ae.CommonVfx) continue;
            auto* texture = battleCommonVfxTexture(*ae.CommonVfx, frame);
            if (!texture)
            {
                continue;
            }
            for (const auto& sample : battleAttackSpriteSamples(ae, effect_pos))
            {
                if (!effectVisibleInFog(ae, sample.position)) continue;
                ClassicDrawInfo info;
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

    auto sort_building = [](const ClassicDrawInfo& d1, const ClassicDrawInfo& d2)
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

    // Shadows (corpses and software-renderer fallback when the silhouette shadow buffer is unavailable)
    for (auto& d : draw_infos)
    {
        if (d.shadow && (d.corpse || !battle_atmosphere_.usesSilhouetteShadows()))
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
        d.tex->load();
        if (!d.tex->getTexture())
        {
            continue;
        }

        double scaley = 1;
        if (fogOfWarActive() && d.shadow == 0 && d.unitId < 0 && !d.emissive)
            d.color = fog_.spriteLight(d.p, d.color);
        if (d.rot)
        {
            scaley = CORPSE_BODY_SCALE_X;
        }
        const double scalex = scaley * d.scale;
        const double zoomY = (d.rot ? CORPSE_BODY_SCALE_Y : 1.0) * d.scale;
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
            TextureManager::RenderInfo{
                .c = d.color,
                .alpha = d.alpha,
                .zoom_x = scalex,
                .zoom_y = zoomY,
                .angle = static_cast<double>(d.rot),
                .white = d.white,
                .animationPhase = d.animationPhase,
            });
        if (!d.emissive && !d.corpse && d.white == 0)
        {
            const int litFrame = d.animationPhase
                ? TextureManager::cyclicFrameIndex(*d.tex, animTimeSec, *d.animationPhase)
                : 0;
            battle_lighting_renderer_.drawClassicActor(*d.tex, fog_, d.p,
                {float(renderPosition.x), float(renderPosition.y)}, d.alpha, d.scale, litFrame);
        }
    }

    battle_atmosphere_.drawSceneOverlay(
        engine,
        w,
        h,
        static_cast<float>(baseRect0.x - rect1.x),
        static_cast<float>(baseRect0.y - rect1.y),
        atmosphereTimeSec,
        Rect{ rect1.x, rect1.y, baseRect0.w, baseRect0.h });

    for (const auto& unit : scene_units_.runtimeUnits())
    {
        if (unitVisibleInFog(unit.id)
            && is_visible_world(unit.motion.position.x, unit.motion.position.y / 2.0))
        {
            collectRoleStatusBars(
                unit,
                renderWorldX(unit.motion.position.x),
                renderWorldY(unit.motion.position.y / 2.0) + ROLE_STATUS_BAR_Y);
        }
    }
    engine->renderSquareTextures(status_bar_draws_);

    const int ui_w = engine->getUIWidth();
    const int ui_h = engine->getUIHeight();
    const std::optional<Rect> zoomSource = zoomBlend > 0.0f
        ? std::optional{BattleSceneRenderMath::classicZoomSourceRect(baseRect0, rect0, rect1, w, h)}
        : std::nullopt;
    const Rect activeSceneSource = zoomSource.value_or(Rect{0, 0, w, h});
    const auto overlay = BattleSceneRenderMath::makeClassicOverlayTransform(
        baseRect0, rect1, activeSceneSource, ui_w, ui_h);
    const float sizeScale = overlay.scale.x;

    std::pmr::vector<BattleAirTearingRing> rings(frameMemory);
    rings.reserve(air_tearing_.waves().size());
    for (const auto& wave : air_tearing_.waves())
    {
        if (!visibleInFog(wave.position) && (wave.targetUnitId < 0 || !unitVisibleInFog(wave.targetUnitId))) continue;
        const auto center = overlay.worldToUi(wave.position.x, renderGroundY(wave.position));
        rings.push_back(BattleAirTearing::project(wave, {center.x, center.y}, sizeScale));
    }
    renderRefractedBattleScene(rings, air_tearing_mesh_, frameMemory, zoomSource);

    const auto projectUiPoint = [&](Pointf position) -> Pointf
    {
        const auto p = overlay.worldToUi(position.x, renderGroundY(position));
        return {p.x, p.y};
    };
    drawWugongEffects([&](Pointf position, Pointf direction) -> std::optional<BattleVfxProjection>
    {
        return BattleVfxProjection{projectUiPoint(position),
            BattleSceneRenderMath::projectedProjectileAngle({0, 0}, {direction.x, direction.y * .5f}), sizeScale};
    }, projectUiPoint, frameMemory);

    for (const auto& info : draw_infos)
    {
        if (info.unitId < 0) continue;
        const auto anchor = overlay.worldToUi(info.p.x, renderGroundY(info.p));
        // Action sprites contain large transparent margins and weapon VFX; hit bounds cover only the unit body.
        const float height = std::min(128.0f, float(info.tex->dy));
        piece_hit_targets_.push_back({info.unitId,
            {anchor.x - 36 * overlay.scale.x,
                anchor.y - height * overlay.scale.y,
                72 * overlay.scale.x, (height + 8) * overlay.scale.y}});
    }

    // Text effects (damage numbers etc.) - deferred for crisp rendering
    std::pmr::vector<BattleFloatingTextDraw> textLabels(frameMemory);
    textLabels.reserve(text_effects_.size());
    for (auto it = text_effects_.rbegin(); it != text_effects_.rend(); ++it)
    {
        const auto& text = *it;
        const auto position = text.FollowUnitId >= 0 && scene_units_.requireRuntimeUnit(text.FollowUnitId).alive
            ? scene_units_.presentationPosition(text.FollowUnitId) : text.Pos;
        if (text.FollowUnitId >= 0 ? !unitVisibleInFog(text.FollowUnitId) : !visibleInFog(position)) continue;
        const int rise = text.Type == 0 ? text.Frame : 0;
        const auto anchor = overlay.worldToUi(position.x,
            renderGroundY(position) - BattleSceneRenderMath::paperFloatingTextAnchorZ());
        textLabels.push_back({&text, {anchor.x, anchor.y - float(rise)}, text.Size});
    }
    drawBattleFloatingTexts(textLabels);

}

void BattleSceneHades::drawPaperGround(const Camera& camera, Texture* texture)
{
    auto* renderer = Engine::getInstance()->getRenderer();
    SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
    Engine::setColor(texture, {255, 255, 255, 255});
    if (!paper_ground_projection_ || !camera.sameProjection(*paper_ground_projection_))
    {
        // Draw only the current frame's mesh while the camera moves; build the ground cache once the view settles.
        paper_ground_projection_ = camera;
        paper_ground_layer_ready_ = false;
        renderPaperGroundMesh(camera, texture);
        return;
    }
    if (!paper_ground_layer_ready_)
    {
        if (!paper_ground_layer_)
        {
            paper_ground_layer_.reset(SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32,
                SDL_TEXTUREACCESS_TARGET, render_center_x_ * 2, render_center_y_ * 2));
            if (!paper_ground_layer_ || !SDL_SetTextureBlendMode(paper_ground_layer_.get(), SDL_BLENDMODE_BLEND)
                || !SDL_SetTextureScaleMode(paper_ground_layer_.get(), SDL_SCALEMODE_NEAREST))
            {
                paper_ground_layer_.reset();
                renderPaperGroundMesh(camera, texture);
                return;
            }
        }
        auto* target = SDL_GetRenderTarget(renderer);
        if (!SDL_SetRenderTarget(renderer, paper_ground_layer_.get()))
        {
            renderPaperGroundMesh(camera, texture);
            return;
        }
        Color drawColor;
        SDL_GetRenderDrawColor(renderer, &drawColor.r, &drawColor.g, &drawColor.b, &drawColor.a);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0);
        SDL_RenderClear(renderer);
        SDL_SetRenderDrawColor(renderer, drawColor.r, drawColor.g, drawColor.b, drawColor.a);

        // Store unblended ground RGBA and composite it over this frame's sky and clouds when blitting to the scene.
        SDL_BlendMode previousBlend;
        SDL_GetTextureBlendMode(texture, &previousBlend);
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_NONE);
        renderPaperGroundMesh(camera, texture);
        SDL_SetTextureBlendMode(texture, previousBlend);
        SDL_SetRenderTarget(renderer, target);
        paper_ground_layer_ready_ = true;
    }
    SDL_RenderTexture(renderer, paper_ground_layer_.get(), nullptr, nullptr);
}

void BattleSceneHades::drawPaperGroundAnimations(const Camera& camera, double timeSeconds)
{
    const auto* plan = battle_map_.biomeKitPlan();
    if (!plan || plan->groundAnimations.empty()) return;

    constexpr float extent = static_cast<float>(TILE_W);
    KysChess::BiomeKitSpriteRef previous;
    Texture* rawTexture = nullptr;
    std::array<FPoint, 4> source{};
    for (const auto& tile : plan->groundAnimations)
    {
        if (tile.sprite != previous)
        {
            previous = tile.sprite;
            rawTexture = nullptr;
            if (auto* tex = BattleSceneMapState::resolveBiomeKitTexture(tile.sprite))
            {
                const int frame = TextureManager::cyclicFrameIndex(*tex, timeSeconds);
                rawTexture = tex->getTexture(frame);
                const auto rect = tex->sourceRect(frame);
                const float left = static_cast<float>(rect.x);
                const float top = static_cast<float>(rect.y);
                const float right = left + rect.w;
                const float bottom = top + rect.h;
                source = {FPoint{left, top}, FPoint{right, top}, FPoint{right, bottom}, FPoint{left, bottom}};
            }
        }
        if (!rawTexture) continue;

        const auto p = battle_map_.pos45To90(tile.cell.x, tile.cell.y);
        const std::array world{
            Pointf{p.x - extent, p.y - extent, 0.0f}, Pointf{p.x + extent, p.y - extent, 0.0f},
            Pointf{p.x + extent, p.y + extent, 0.0f}, Pointf{p.x - extent, p.y + extent, 0.0f},
        };
        renderPaperProjectedPlane(camera, rawTexture, world, source, 2, 2, {255, 255, 255, 255});
    }
    flushPaperMeshBatch();
}

void BattleSceneHades::renderPaperGroundMesh(const Camera& camera, Texture* texture)
{
    auto& grid = paper_ground_grid_;
    if (grid.positions.empty())
    {
        int earthBaseW = 0;
        int earthBaseH = 0;
        Engine::getTextureSize(texture, earthBaseW, earthBaseH);
        // earth_base is stored at 2:1 isometric scale; sample directly with V * 0.5 to avoid a 13824x13824 copy.
        const float originalW = static_cast<float>(BATTLE_COORD_COUNT * TILE_W * 2);
        const float originalH = static_cast<float>(BATTLE_COORD_COUNT * TILE_W * 2);
        const float textureW = static_cast<float>(std::max(1, earthBaseW));
        const float textureH = static_cast<float>(std::max(1, earthBaseH * 2));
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
        grid.stride = static_cast<int>(meshXLines.size());
        const float groundEdgeFadeDistance = static_cast<float>(TILE_W) * PAPER_GROUND_EDGE_FADE_TILE_COUNT;
        grid.horizonFadeStart = std::max(groundEdgeFadeDistance, originalW * PAPER_GROUND_HORIZON_FADE_START_RATIO);
        grid.horizonFadeEnd = std::max(grid.horizonFadeStart + groundEdgeFadeDistance, originalW * PAPER_GROUND_HORIZON_FADE_END_RATIO);
        const float groundCenterX = textureW * 0.5f;
        const float groundCenterY = textureH * 0.5f;
        const float groundRadialBase = std::min(textureW, textureH);
        const float groundRadialFadeStart = groundRadialBase * PAPER_GROUND_RADIAL_FADE_START_RATIO;
        const float groundRadialFadeEnd = groundRadialBase * PAPER_GROUND_RADIAL_FADE_END_RATIO;

        const auto vertexCount = meshXLines.size() * meshYLines.size();
        grid.positions.reserve(vertexCount);
        grid.uv.reserve(vertexCount);
        grid.alpha.reserve(vertexCount);

        const float invEarthW = 1.0f / std::max(1.0f, static_cast<float>(earthBaseW));
        const float invEarthH = 1.0f / std::max(1.0f, static_cast<float>(earthBaseH));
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

                grid.positions.push_back({sourceX, sourceY, 0});
                grid.uv.push_back({clampedSourceX * invEarthW, clampedSourceY * 0.5f * invEarthH});
                grid.alpha.push_back(std::clamp(alpha, 0.0f, 255.0f) / 255.0f);
            }
        }
    }
    auto& vertices = paper_mesh_batch_.vertices;
    vertices.clear();
    projectVisibleGroundTiles(camera, grid.positions, grid.stride, paper_mesh_destination_, paper_mesh_indices_,
        [&](int index, float depth) {
            const float fade = smoothStep(grid.horizonFadeStart, grid.horizonFadeEnd, depth);
            const float a = std::min(grid.alpha[index], 1.0f - fade);
            vertices.push_back({paper_mesh_destination_.back(), {1.0f, 1.0f, 1.0f, a}, grid.uv[index]});
        });
    Engine::getInstance()->renderTexturedGeometry(texture, vertices, paper_mesh_indices_);
    vertices.clear();
}

void BattleSceneHades::bindPaperMeshTexture(Texture* texture)
{
    if (paper_mesh_batch_.texture == texture) return;
    flushPaperMeshBatch();
    float tw = 1.0f, th = 1.0f;
    SDL_GetTextureSize(texture, &tw, &th);
    paper_mesh_batch_.texture = texture;
    paper_mesh_batch_.invTexW = 1.0f / std::max(1.0f, tw);
    paper_mesh_batch_.invTexH = 1.0f / std::max(1.0f, th);
}

void BattleSceneHades::flushPaperMeshBatch()
{
    if (!paper_mesh_batch_.indices.empty())
    {
        Engine::getInstance()->renderTexturedGeometry(
            paper_mesh_batch_.texture, paper_mesh_batch_.vertices, paper_mesh_batch_.indices);
        paper_mesh_batch_.vertices.clear();
        paper_mesh_batch_.indices.clear();
    }
    paper_mesh_batch_.texture = nullptr;
}

bool BattleSceneHades::renderPaperProjectedPlane(const Camera& camera, Texture* texture,
    std::span<const Pointf> world, std::span<const FPoint> source, int columns, int rows,
    Color color, const BattleFogOfWar* lighting, bool capturePlaneForOverlay)
{
    if (!texture || world.size() != 4 || source.size() != 4)
    {
        return false;
    }

    // Check linear depths against the near plane: reject only when all 4 corners are behind,
    // keep the fast grid path when all 4 are in front, and clip sub-quads when straddling the near plane.
    const float clipDepth = camera.getNearPlane() + 1e-3f;
    std::array<float, 4> cornerDepths{};
    int insideCount = 0;
    for (std::size_t i = 0; i < 4; ++i)
    {
        cornerDepths[i] = camera.getDepth(world[i]);
        if (cornerDepths[i] >= clipDepth)
        {
            ++insideCount;
        }
    }
    if (insideCount == 0)
    {
        return false;
    }

    std::array<FPoint, 4> cornerProj{};
    if (insideCount == 4)
    {
        float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f;
        for (std::size_t i = 0; i < 4; ++i)
        {
            const auto p = camera.project(world[i]);
            cornerProj[i] = { p.x, p.y };
            minX = std::min(minX, p.x);
            maxX = std::max(maxX, p.x);
            minY = std::min(minY, p.y);
            maxY = std::max(maxY, p.y);
        }
        if (maxX < 0.0f || minX > camera.viewportWidth() || maxY < 0.0f || minY > camera.viewportHeight())
        {
            return false;
        }
    }

    bool needsSurfaceLight = false;
    if (lighting && lighting->hasLights())
    {
        Pointf minW = world[0], maxW = world[0];
        for (std::size_t i = 1; i < 4; ++i)
        {
            minW.x = std::min(minW.x, world[i].x);
            minW.y = std::min(minW.y, world[i].y);
            minW.z = std::min(minW.z, world[i].z);
            maxW.x = std::max(maxW.x, world[i].x);
            maxW.y = std::max(maxW.y, world[i].y);
            maxW.z = std::max(maxW.z, world[i].z);
        }
        needsSurfaceLight = lighting->hasLightInBounds(minW, maxW, false);
    }

    columns = std::clamp(columns, 1, 32);
    rows = std::clamp(rows, 1, 32);
    bindPaperMeshTexture(texture);
    auto& batch = paper_mesh_batch_;
    const float invTexW = batch.invTexW;
    const float invTexH = batch.invTexH;
    const SDL_FColor fcolor{
        color.r / 255.0f,
        color.g / 255.0f,
        color.b / 255.0f,
        color.a / 255.0f,
    };

    if (insideCount < 4)
    {
        const int subCols = std::max(columns, 2);
        const int subRows = std::max(rows, 2);
        const float invCols = 1.0f / static_cast<float>(subCols);
        const float invRows = 1.0f / static_cast<float>(subRows);
        const float viewW = camera.viewportWidth();
        const float viewH = camera.viewportHeight();

        if (needsSurfaceLight) paper_plane_world_.clear();
        if (needsSurfaceLight || capturePlaneForOverlay)
        {
            paper_plane_destination_.clear();
            paper_plane_source_.clear();
            paper_plane_indices_.clear();
            paper_plane_grid_size_ = { 0, 0 };
        }

        auto evalVertex = [&](int col, int row) -> KysChess::PaperClipVertex {
            const float s = static_cast<float>(col) * invCols;
            const float t = static_cast<float>(row) * invRows;
            const Pointf top = world[0] + (world[1] - world[0]) * s;
            const Pointf bot = world[3] + (world[2] - world[3]) * s;
            const Pointf wp = top + (bot - top) * t;
            const float uTop = source[0].x + (source[1].x - source[0].x) * s;
            const float uBot = source[3].x + (source[2].x - source[3].x) * s;
            const float vTop = source[0].y + (source[1].y - source[0].y) * s;
            const float vBot = source[3].y + (source[2].y - source[3].y) * s;
            return { wp, uTop + (uBot - uTop) * t, vTop + (vBot - vTop) * t, camera.getDepth(wp) };
        };

        bool anyEmitted = false;
        std::array<KysChess::PaperClipVertex, 6> clipped{};
        std::array<FPoint, 6> screen{};
        for (int row = 0; row < subRows; ++row)
        {
            for (int col = 0; col < subCols; ++col)
            {
                const std::array<KysChess::PaperClipVertex, 4> subQuad{
                    evalVertex(col, row),
                    evalVertex(col + 1, row),
                    evalVertex(col + 1, row + 1),
                    evalVertex(col, row + 1),
                };
                const std::size_t outCount = KysChess::clipQuadToNearPlane(subQuad, clipDepth, clipped);
                if (outCount == 0)
                {
                    continue;
                }
                float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f;
                for (std::size_t k = 0; k < outCount; ++k)
                {
                    const auto p = camera.project(clipped[k].world);
                    screen[k] = { p.x, p.y };
                    minX = std::min(minX, p.x);
                    maxX = std::max(maxX, p.x);
                    minY = std::min(minY, p.y);
                    maxY = std::max(maxY, p.y);
                }
                if (maxX < 0.0f || minX > viewW || maxY < 0.0f || minY > viewH)
                {
                    continue;
                }
                const int batchBase = static_cast<int>(batch.vertices.size());
                const int planeBase = static_cast<int>(paper_plane_destination_.size());
                for (std::size_t k = 0; k < outCount; ++k)
                {
                    batch.vertices.push_back({
                        screen[k], fcolor, { clipped[k].u * invTexW, clipped[k].v * invTexH }
                    });
                    if (needsSurfaceLight) paper_plane_world_.push_back(clipped[k].world);
                    if (needsSurfaceLight || capturePlaneForOverlay)
                    {
                        paper_plane_destination_.push_back(screen[k]);
                        paper_plane_source_.push_back({ clipped[k].u, clipped[k].v });
                    }
                }
                for (std::size_t k = 1; k + 1 < outCount; ++k)
                {
                    batch.indices.push_back(batchBase);
                    batch.indices.push_back(batchBase + static_cast<int>(k));
                    batch.indices.push_back(batchBase + static_cast<int>(k + 1));
                    if (needsSurfaceLight || capturePlaneForOverlay)
                    {
                        paper_plane_indices_.push_back(planeBase);
                        paper_plane_indices_.push_back(planeBase + static_cast<int>(k));
                        paper_plane_indices_.push_back(planeBase + static_cast<int>(k + 1));
                    }
                }
                anyEmitted = true;
            }
        }
        if (anyEmitted && needsSurfaceLight)
        {
            flushPaperMeshBatch();
            battle_lighting_renderer_.drawSurface(texture, *lighting, paper_plane_world_,
                paper_plane_destination_, paper_plane_source_, paper_plane_indices_, false, color.a);
        }
        return anyEmitted;
    }

    const int baseVertex = static_cast<int>(batch.vertices.size());

    if (!needsSurfaceLight && !capturePlaneForOverlay)
    {
        if (columns == 1 && rows == 1)
        {
            batch.vertices.push_back({cornerProj[0], fcolor, {source[0].x * invTexW, source[0].y * invTexH}});
            batch.vertices.push_back({cornerProj[1], fcolor, {source[1].x * invTexW, source[1].y * invTexH}});
            batch.vertices.push_back({cornerProj[2], fcolor, {source[2].x * invTexW, source[2].y * invTexH}});
            batch.vertices.push_back({cornerProj[3], fcolor, {source[3].x * invTexW, source[3].y * invTexH}});
            batch.indices.insert(batch.indices.end(), {
                baseVertex, baseVertex + 1, baseVertex + 2,
                baseVertex + 2, baseVertex + 3, baseVertex,
            });
            return true;
        }

        const float invCols = 1.0f / columns;
        const float invRows = 1.0f / rows;
        for (int row = 0; row <= rows; ++row)
        {
            const float v = row * invRows;
            const Pointf rowLeft = world[0] + (world[3] - world[0]) * v;
            const Pointf rowRight = world[1] + (world[2] - world[1]) * v;
            const Pointf rowStep = (rowRight - rowLeft) * invCols;
            const FPoint srcLeft{
                source[0].x + (source[3].x - source[0].x) * v,
                source[0].y + (source[3].y - source[0].y) * v,
            };
            const FPoint srcRight{
                source[1].x + (source[2].x - source[1].x) * v,
                source[1].y + (source[2].y - source[1].y) * v,
            };
            const FPoint srcStep{ (srcRight.x - srcLeft.x) * invCols, (srcRight.y - srcLeft.y) * invCols };
            for (int column = 0; column <= columns; ++column)
            {
                const auto projected = camera.project(rowLeft + rowStep * static_cast<float>(column));
                batch.vertices.push_back({
                    {projected.x, projected.y},
                    fcolor,
                    {(srcLeft.x + srcStep.x * column) * invTexW, (srcLeft.y + srcStep.y * column) * invTexH},
                });
            }
        }
        const int stride = columns + 1;
        for (int row = 0; row < rows; ++row)
        {
            for (int column = 0; column < columns; ++column)
            {
                const int topLeft = baseVertex + row * stride + column;
                const int topRight = topLeft + 1;
                const int bottomLeft = topLeft + stride;
                const int bottomRight = bottomLeft + 1;
                batch.indices.insert(batch.indices.end(), {
                    topLeft, topRight, bottomRight,
                    bottomRight, bottomLeft, topLeft,
                });
            }
        }
        return true;
    }

    const std::size_t vertexCount = static_cast<std::size_t>(columns + 1) * (rows + 1);
    if (needsSurfaceLight) paper_plane_world_.resize(vertexCount);
    paper_plane_destination_.resize(vertexCount);
    paper_plane_source_.resize(vertexCount);

    const float invCols = 1.0f / columns;
    const float invRows = 1.0f / rows;
    std::size_t next = 0;
    for (int row = 0; row <= rows; ++row)
    {
        const float v = row * invRows;
        const Pointf rowLeft = world[0] + (world[3] - world[0]) * v;
        const Pointf rowRight = world[1] + (world[2] - world[1]) * v;
        const Pointf rowStep = (rowRight - rowLeft) * invCols;
        const FPoint srcLeft{
            source[0].x + (source[3].x - source[0].x) * v,
            source[0].y + (source[3].y - source[0].y) * v,
        };
        const FPoint srcRight{
            source[1].x + (source[2].x - source[1].x) * v,
            source[1].y + (source[2].y - source[1].y) * v,
        };
        const FPoint srcStep{ (srcRight.x - srcLeft.x) * invCols, (srcRight.y - srcLeft.y) * invCols };
        for (int column = 0; column <= columns; ++column)
        {
            const Pointf position = rowLeft + rowStep * static_cast<float>(column);
            if (needsSurfaceLight) paper_plane_world_[next] = position;
            const auto projected = camera.project(position);
            const FPoint dst{ projected.x, projected.y };
            const FPoint uv{ srcLeft.x + srcStep.x * column, srcLeft.y + srcStep.y * column };
            paper_plane_destination_[next] = dst;
            paper_plane_source_[next] = uv;
            batch.vertices.push_back({dst, fcolor, {uv.x * invTexW, uv.y * invTexH}});
            ++next;
        }
    }

    const std::array gridSize{columns, rows};
    if (paper_plane_grid_size_ != gridSize)
    {
        paper_plane_indices_.resize(static_cast<std::size_t>(columns) * rows * 6);
        BattleSceneRenderMath::writeGridIndices(columns, rows, paper_plane_indices_);
        paper_plane_grid_size_ = gridSize;
    }
    for (const int idx : paper_plane_indices_)
    {
        batch.indices.push_back(baseVertex + idx);
    }

    if (needsSurfaceLight)
    {
        flushPaperMeshBatch();
        battle_lighting_renderer_.drawSurface(texture, *lighting, paper_plane_world_,
            paper_plane_destination_, paper_plane_source_, paper_plane_indices_, false, color.a);
    }
    return true;
}

namespace
{
TextureWarpper* tryLoadReadyTexture(TextureManager* textures, const char* groupName, int id, bool& stillLoading)
{
    const auto readiness = textures->prepareTexture(groupName, id, false);
    if (readiness == TextureManager::Availability::Loading)
    {
        stillLoading = true;
        return nullptr;
    }
    if (readiness == TextureManager::Availability::Failed)
    {
        return nullptr;
    }
    TextureWarpper* tex = textures->getTexture(groupName, id);
    if (!tex || !tex->hasImage)
    {
        return nullptr;
    }
    const auto tileReadiness = textures->prepareTexture(*tex, false);
    if (tileReadiness == TextureManager::Availability::Loading)
    {
        stillLoading = true;
        return nullptr;
    }
    if (tileReadiness == TextureManager::Availability::Ready)
    {
        tex->load();
    }
    return tex->getTexture() ? tex : nullptr;
}
}    // namespace

TextureWarpper* BattleSceneHades::getPaperWallTexture(int tile)
{
    auto it = paper_wall_texture_cache_.find(tile);
    if (it != paper_wall_texture_cache_.end())
    {
        return it->second;
    }

    auto* textures = TextureManager::getInstance();
    bool stillLoading = false;
    if (auto* hdTex = tryLoadReadyTexture(textures, "paper-wall-hd", tile, stillLoading))
    {
        paper_wall_texture_cache_[tile] = hdTex;
        return hdTex;
    }
    if (stillLoading)
    {
        return nullptr;
    }
    auto* tex = tryLoadReadyTexture(textures, "paper-wall-texture", tile, stillLoading);
    if (stillLoading)
    {
        return nullptr;
    }
    paper_wall_texture_cache_[tile] = tex;
    return tex;
}

void BattleSceneHades::updatePaperBuildings(Point cameraCell)
{
    auto* engine = Engine::getInstance();
    auto* wallTexture = engine->getTexture("paper-wall-edge");
    if (!paper_wall_edge_ready_ || !wallTexture)
    {
        engine->createRenderedTexture("paper-wall-edge", 16, 16);
        wallTexture = engine->getTexture("paper-wall-edge");
        if (wallTexture)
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
            paper_wall_edge_ready_ = true;
        }
    }

    auto* caveWallTexture = engine->getTexture("paper-cave-wall-edge");
    if (!paper_cave_wall_edge_ready_ || !caveWallTexture)
    {
        engine->createRenderedTexture("paper-cave-wall-edge", 16, 16);
        caveWallTexture = engine->getTexture("paper-cave-wall-edge");
        if (caveWallTexture)
        {
            auto previousTarget = engine->getRenderTarget();
            engine->setRenderTarget(caveWallTexture);
            engine->fillColor({ 36, 38, 46, 255 }, 0, 0, 16, 16, BLENDMODE_NONE);
            engine->fillColor({ 56, 60, 72, 255 }, 0, 0, 16, 2, BLENDMODE_NONE);
            engine->fillColor({ 26, 28, 34, 255 }, 0, 4, 16, 2, BLENDMODE_NONE);
            engine->fillColor({ 48, 51, 62, 255 }, 0, 8, 16, 2, BLENDMODE_NONE);
            engine->fillColor({ 22, 24, 30, 255 }, 0, 12, 16, 2, BLENDMODE_NONE);
            engine->fillColor({ 42, 45, 54, 255 }, 0, 14, 16, 2, BLENDMODE_NONE);
            engine->setRenderTarget(previousTarget);
            paper_cave_wall_edge_ready_ = true;
        }
    }

    if (paper_building_center_ && paper_building_center_->x == cameraCell.x && paper_building_center_->y == cameraCell.y)
    {
        return;
    }
    paper_building_center_ = cameraCell;
    paper_static_sprites_.clear();

    const int buildingMargin = 8;
    const auto* kitPlan = battle_map_.biomeKitPlan();
    auto paperBuildingTileAt = [&](int x, int y) -> int
    {
        if (battle_map_.isOutLine(x, y))
        {
            return 0;
        }
        const int rawTile = battle_map_.buildingLayer().data(x, y) / 2;
        if (kitPlan)
        {
            const auto& cell = kitPlan->at(x, y);
            // Extrude BiomeKit-closed stone balustrade/wood fence corners and filled cave voids so Paper matches collision.
            if (rawTile <= 0 && cell.foregroundPrimary.pack == KysChess::BiomeKitPack::PalaceEstate
                && cell.foregroundPrimary.spriteId >= KysChess::PalaceKitSprite::kBalustradeBase
                && cell.foregroundPrimary.spriteId <= KysChess::PalaceKitSprite::kBalustradeEwSpan)
            {
                return 1412;
            }
            if (rawTile <= 0 && cell.foregroundPrimary.pack == KysChess::BiomeKitPack::MountainSect
                && cell.foregroundPrimary.spriteId >= KysChess::SectKitSprite::kWoodFenceBase
                && cell.foregroundPrimary.spriteId < KysChess::SectKitSprite::kWoodFenceBase + 16)
            {
                return 1429;
            }
            // Skip ground-only replacements (e.g. stairs 1807) only when the baked overlay replaces the building.
            if (rawTile > 0 && !cell.foregroundPrimary.valid() && cell.groundOverlay.valid()
                && cell.classicReplacement == cell.groundOverlay
                && battle_map_.hasBakedGroundOverlay(x, y))
            {
                return 0;
            }
        }
        return rawTile;
    };
    auto kitCellAt = [&](int x, int y) -> const KysChess::BiomeKitCellLayers*
    {
        if (battle_map_.isOutLine(x, y)) return nullptr;
        const auto* kitPlan = battle_map_.biomeKitPlan();
        return kitPlan ? &kitPlan->at(x, y) : nullptr;
    };
    auto wallHeightAt = [&](int x, int y) -> float
    {
        return BattleSceneRenderMath::paperCellWallHeight(paperBuildingTileAt(x, y), kitCellAt(x, y));
    };
    bool anyWallLoading = false;
    auto populateWallSource = [&](PaperSprite& sprite, int tile, bool isCaveRock, bool topCap, float exposedRatio)
    {
        if (isCaveRock)
        {
            const float sampleH = topCap ? 16.0f : 16.0f * exposedRatio;
            sprite.texture = caveWallTexture ? caveWallTexture : wallTexture;
            sprite.source = { FPoint{ 0, 0 }, FPoint{ 16, 0 }, FPoint{ 16, sampleH }, FPoint{ 0, sampleH } };
            return;
        }
        if (auto* tex = getPaperWallTexture(tile))
        {
            const auto origin = tex->sourceOrigin();
            const float sampleH = topCap
                ? std::max(2.0f, static_cast<float>(tex->h) * 0.04f)
                : static_cast<float>(tex->h) * exposedRatio;
            sprite.texture = tex->getTexture();
            sprite.source = {
                FPoint{ origin.x, origin.y },
                FPoint{ origin.x + static_cast<float>(tex->w), origin.y },
                FPoint{ origin.x + static_cast<float>(tex->w), origin.y + sampleH },
                FPoint{ origin.x, origin.y + sampleH },
            };
        }
        else
        {
            if (!paper_wall_texture_cache_.contains(tile)) anyWallLoading = true;
            const float sampleH = topCap ? 16.0f : 16.0f * exposedRatio;
            sprite.texture = wallTexture;
            sprite.source = { FPoint{ 0, 0 }, FPoint{ 16, 0 }, FPoint{ 16, sampleH }, FPoint{ 0, sampleH } };
        }
    };
    auto addWallEdge = [&](const Pointf& a, const Pointf& b, int tile, bool isCaveRock, float neighborHeight, float wallHeight)
    {
        const auto slice = BattleSceneRenderMath::computePaperWallEdgeSlice(neighborHeight, wallHeight, 1.0f);
        PaperSprite sprite;
        populateWallSource(sprite, tile, isCaveRock, false, slice.uvBottomY);
        sprite.world = {
            Pointf{ a.x, a.y, slice.topZ },
            Pointf{ b.x, b.y, slice.topZ },
            Pointf{ b.x, b.y, slice.bottomZ },
            Pointf{ a.x, a.y, slice.bottomZ },
        };
        sprite.hasQuad = true;
        sprite.sortAnchor = { (a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, slice.sortZ };
        sprite.usePerspectiveMesh = true;
        paper_static_sprites_.push_back(sprite);
    };
    auto addWallTopCap = [&](const Pointf& p00, const Pointf& p10, const Pointf& p11, const Pointf& p01, int tile, bool isCaveRock, float wallHeight)
    {
        PaperSprite sprite;
        populateWallSource(sprite, tile, isCaveRock, true, 1.0f);
        sprite.world = {
            Pointf{ p00.x, p00.y, wallHeight },
            Pointf{ p10.x, p10.y, wallHeight },
            Pointf{ p11.x, p11.y, wallHeight },
            Pointf{ p01.x, p01.y, wallHeight },
        };
        sprite.hasQuad = true;
        sprite.color = isCaveRock ? Color{ 168, 174, 190, 255 } : Color{ 230, 224, 214, 255 };
        sprite.sortAnchor = {
            (p00.x + p10.x + p11.x + p01.x) * 0.25f,
            (p00.y + p10.y + p11.y + p01.y) * 0.25f,
            wallHeight
        };
        sprite.usePerspectiveMesh = true;
        paper_static_sprites_.push_back(sprite);
    };

    auto* textures = TextureManager::getInstance();
    for (int sum = -view_sum_region_ - buildingMargin; sum <= view_sum_region_ + 15 + buildingMargin; ++sum)
    {
        for (int i = -view_width_region_ - buildingMargin; i <= view_width_region_ + buildingMargin; ++i)
        {
            const int ix = cameraCell.x + i + (sum / 2);
            const int iy = cameraCell.y - i + (sum - sum / 2);
            if (battle_map_.isOutLine(ix, iy)) continue;
            const int tile = paperBuildingTileAt(ix, iy);
            const auto* kitCell = kitCellAt(ix, iy);
            if (kitCell && kitCell->paperRail.valid())
            {
                const auto& ref = kitCell->paperRail;
                if (auto* tex = tryLoadReadyTexture(
                        textures, KysChess::biomeKitTextureGroup(ref.pack).data(), ref.spriteId, anyWallLoading))
                {
                    const auto center = battle_map_.pos45To90(ix, iy);
                    const Pointf halfSpan{ TILE_W * 0.5f, TILE_W * 0.5f, 0.0f };
                    const Pointf height{ 0.0f, 0.0f, tex->h * KysChess::kBiomeKitSpriteScale };
                    const auto origin = tex->sourceOrigin();
                    const float right = origin.x + tex->w;
                    const float bottom = origin.y + tex->h;
                    PaperSprite sprite;
                    sprite.texture = tex->getTexture();
                    sprite.world = { center - halfSpan + height, center + halfSpan + height,
                        center + halfSpan, center - halfSpan };
                    sprite.source = { origin, FPoint{right, origin.y}, FPoint{right, bottom}, FPoint{origin.x, bottom} };
                    sprite.sortAnchor = center + height * 0.5f;
                    sprite.hasQuad = true;
                    sprite.usePerspectiveMesh = true;
                    paper_static_sprites_.push_back(sprite);
                }
                continue;
            }
            const bool isCaveRock = kitCell && BattleSceneRenderMath::isBiomeKitCaveRock(*kitCell);
            const float wallHeight = BattleSceneRenderMath::paperCellWallHeight(tile, kitCell);
            if (wallHeight > 0.0f)
            {
                Pointf p00{}, p10{}, p11{}, p01{};
                if (isCaveRock)
                {
                    const auto corners = BattleSceneRenderMath::paperCaveCellCorners(
                        ix, iy, COORD_COUNT, static_cast<float>(TILE_W));
                    p00 = corners[0];
                    p10 = corners[1];
                    p11 = corners[2];
                    p01 = corners[3];
                }
                else
                {
                    p00 = battle_map_.pos45To90(ix, iy);
                    p10 = battle_map_.pos45To90(ix + 1, iy);
                    p01 = battle_map_.pos45To90(ix, iy + 1);
                    p11 = battle_map_.pos45To90(ix + 1, iy + 1);
                }
                if (const float nh = wallHeightAt(ix, iy - 1); nh < wallHeight) addWallEdge(p00, p10, tile, isCaveRock, nh, wallHeight);
                if (const float nh = wallHeightAt(ix + 1, iy); nh < wallHeight) addWallEdge(p10, p11, tile, isCaveRock, nh, wallHeight);
                if (const float nh = wallHeightAt(ix, iy + 1); nh < wallHeight) addWallEdge(p11, p01, tile, isCaveRock, nh, wallHeight);
                if (const float nh = wallHeightAt(ix - 1, iy); nh < wallHeight) addWallEdge(p01, p00, tile, isCaveRock, nh, wallHeight);
                addWallTopCap(p00, p10, p11, p01, tile, isCaveRock, wallHeight);
                continue;
            }
            if (tile <= 0) continue;
            TextureWarpper* tex = nullptr;
            float spriteScale = 1.0f;
            if (kitCell)
            {
                if (kitCell->foregroundPrimary.valid())
                {
                    const auto& ref = kitCell->foregroundPrimary;
                    tex = tryLoadReadyTexture(
                        textures, KysChess::biomeKitTextureGroup(ref.pack).data(), ref.spriteId, anyWallLoading);
                    if (tex)
                    {
                        spriteScale = KysChess::kBiomeKitSpriteScale;
                    }
                }
                else if (kitCell->classicReplacement.valid())
                {
                    // Suppress secondary classic fragments of uncut multi-tile BiomeKit props when the replacement is drawable.
                    const auto& rep = kitCell->classicReplacement;
                    if (tryLoadReadyTexture(
                            textures, KysChess::biomeKitTextureGroup(rep.pack).data(), rep.spriteId, anyWallLoading))
                    {
                        continue;
                    }
                }
            }
            if (!tex)
            {
                tex = tryLoadReadyTexture(textures, "paper-props-hd", tile, anyWallLoading);
            }
            if (!tex)
            {
                tex = textures->getTexture("smap", tile);
            }
            if (tex)
            {
                const auto anchor = battle_map_.pos45To90(ix, iy);
                PaperSprite sprite;
                sprite.tex = tex;
                sprite.spriteScale = spriteScale;
                sprite.anchor = anchor;
                sprite.sortAnchor = anchor + Pointf{ 0, 18, 0 };
                sprite.usePerspectiveMesh = true;
                if (kitCell && kitCell->foregroundPrimary.valid())
                {
                    sprite.animationPhase = ix * 3 + iy * 5;
                    sprite.castsSilhouette = KysChess::BattleAtmosphere::castsSilhouetteShadow(kitCell->foregroundPrimary);
                }
                paper_static_sprites_.push_back(sprite);
            }
        }
    }
    if (anyWallLoading)
    {
        // Re-evaluate wall textures on a later frame once transient Loading completes.
        paper_building_center_.reset();
    }
}

void BattleSceneHades::drawPaperView(std::pmr::memory_resource* frameMemory)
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

    Pointf cameraCenter = { pos_.x, pos_.y, 0.0f };
    paper_camera_distance_ = std::clamp(paper_camera_distance_, PAPER_CAMERA_MIN_DISTANCE, PAPER_CAMERA_MAX_DISTANCE);
    paper_camera_height_ = std::clamp(paper_camera_height_, PAPER_CAMERA_MIN_HEIGHT, PAPER_CAMERA_MAX_HEIGHT);
    Pointf cameraPosition = {
        pos_.x + std::cos(paper_camera_angle_) * paper_camera_distance_,
        pos_.y + std::sin(paper_camera_angle_) * paper_camera_distance_,
        paper_camera_height_
    };

    if (camera_shake_updates_remaining_ > 0)
    {
        Pointf viewDir = cameraCenter - cameraPosition;
        viewDir.z = 0;
        viewDir = normalizeOr(viewDir, { 0, 1, 0 });
        const Pointf paperRight = normalizeOr({ viewDir.y, -viewDir.x, 0 }, { 1, 0, 0 });
        const Pointf shakeOffset = paperRight * static_cast<float>(x_ * 2) + viewDir * static_cast<float>(y_ * 2);
        cameraCenter += shakeOffset;
        cameraPosition += shakeOffset;
    }

    const Camera camera(cameraPosition, cameraCenter, float(sceneW), float(sceneH), PAPER_CAMERA_FOV, 8.0f);
    paper_sky_.render(engine, sceneW, sceneH, cameraPosition, cameraCenter);

    Pointf viewDir = cameraCenter - cameraPosition;
    viewDir.z = 0;
    viewDir = normalizeOr(viewDir, { 0, 1, 0 });
    const Pointf paperRight = normalizeOr({ viewDir.y, -viewDir.x, 0 }, { 1, 0, 0 });
    const Pointf cameraForward = normalizeOr(cameraCenter - cameraPosition, { 0, 1, 0 });
    const Pointf cameraUp = normalizeOr(
        {
            paperRight.y * cameraForward.z - paperRight.z * cameraForward.y,
            paperRight.z * cameraForward.x - paperRight.x * cameraForward.z,
            paperRight.x * cameraForward.y - paperRight.y * cameraForward.x,
        },
        { 0, 0, 1 });

    if (auto* earth = engine->getTexture("earth_base")) drawPaperGround(camera, earth);

    const double atmosphereTimeSec = static_cast<double>(SDL_GetTicks()) * 0.001;
    const double animTimeSec = static_cast<double>(engine->presentedTicks()) * 0.001;
    drawPaperGroundAnimations(camera, animTimeSec);
    const auto cameraCell = battle_map_.pos90To45(pos_.x, pos_.y);
    updatePaperBuildings(cameraCell);
    paper_shadow_casters_.clear();
    auto appendPaperCaster = [&](TextureWarpper* tex, Pointf anchor, float scale, float opacity,
        std::optional<int> phase) {
        if (!tex || opacity <= 0.0f) return;
        tex->load();
        const int frameIdx = phase
            ? TextureManager::cyclicFrameIndex(*tex, animTimeSec, *phase)
            : 0;
        auto* rawTex = tex->getTexture(frameIdx);
        if (!rawTex) return;
        const Rect src = tex->sourceRect(frameIdx);
        const float scaledW = static_cast<float>(tex->w) * scale;
        const float scaledH = static_cast<float>(tex->h) * scale;
        paper_shadow_casters_.push_back({
            .texture = rawTex,
            .srcRect = SDL_Rect{ src.x, src.y, src.w, src.h },
            .anchor = anchor,
            .paperRight = paperRight,
            .left = -static_cast<float>(tex->dx),
            .right = scaledW - static_cast<float>(tex->dx),
            .top = static_cast<float>(tex->dy),
            .bottom = static_cast<float>(tex->dy) - scaledH,
            .opacity = opacity,
        });
    };
    for (const auto& sprite : paper_static_sprites_)
    {
        if (!sprite.castsSilhouette || !sprite.tex) continue;
        appendPaperCaster(
            sprite.tex,
            sprite.anchor,
            sprite.spriteScale,
            static_cast<float>(sprite.alpha) / 255.0f,
            sprite.animationPhase);
    }
    for (const auto& unit : scene_units_.runtimeUnits())
    {
        if ((!unit.alive && unit.feignedDeathFrames == 0) || !unitVisibleInFog(unit.id)) continue;
        const auto& presentation = scene_units_.requirePresentation(unit.id);
        const int faceTowards = realTowardsToPaperFaceTowards(
            unit.motion.facing,
            viewDir,
            paperRight,
            realTowardsToFaceTowards(unit.motion.facing));
        const int renderActType = unit.alive ? unit.animation.actType : -1;
        const int renderActFrame = unit.alive ? unit.animation.actFrame : 0;
        auto* unitTex = fightGroupTexture(
            presentation.fightGroup,
            BattleSceneRenderMath::calRenderUnitPic(
                presentation.fightFrames,
                BattleSceneRenderMath::realTowardsFromFaceTowards(faceTowards),
                renderActType,
                renderActFrame));
        Pointf unitAnchor = scene_units_.presentationPosition(unit.id);
        if (result_ == -1 && presentation.shake)
        {
            unitAnchor.x += BattleSceneRenderMath::unitShakeOffset(presentation.shake, unit.id);
        }
        const uint8_t unitAlpha = unit.feignedDeathFrames > 0
            ? 255
            : static_cast<uint8_t>(presentation.attention ? 255 - presentation.attention * 4 : 255);
        appendPaperCaster(unitTex, unitAnchor, 1.0f, static_cast<float>(unitAlpha) / 255.0f, std::nullopt);
    }
    battle_atmosphere_.updateCastShadows(
        battle_map_.biomeKitPlan(), cameraCell, view_width_region_ + 8, view_sum_region_ + 8, {}, 0, KysChess::BattleShadowLayout::Paper25D);
    battle_atmosphere_.drawPaperGroundLighting(
        engine, battle_map_.biomeKitPlan(), camera, sceneW, sceneH, atmosphereTimeSec, paper_shadow_casters_);

    for (const auto& area : area_effects_.areas)
    {
        auto* texture = battleCommonVfxTexture(battleAreaCommonVfx(area.style),
            std::max(0, area_effects_.frame - area.createdFrame));
        if (!texture) continue;
        texture->load();
        auto* rawTexture = texture->getTexture();
        if (!rawTexture) continue;
        const float radius = static_cast<float>(area.radiusTiles * area.tileWidth);
        constexpr float GroundOffset = 1.25f;
        const std::array<Pointf, 4> world{
            Pointf{ area.center.x - radius, area.center.y - radius, GroundOffset },
            Pointf{ area.center.x + radius, area.center.y - radius, GroundOffset },
            Pointf{ area.center.x + radius, area.center.y + radius, GroundOffset },
            Pointf{ area.center.x - radius, area.center.y + radius, GroundOffset },
        };
        const auto origin = texture->sourceOrigin();
        const std::array<FPoint, 4> source{
            FPoint{ origin.x, origin.y },
            FPoint{ origin.x + static_cast<float>(texture->w), origin.y },
            FPoint{ origin.x + static_cast<float>(texture->w), origin.y + static_cast<float>(texture->h) },
            FPoint{ origin.x, origin.y + static_cast<float>(texture->h) },
        };
        renderPaperProjectedPlane(camera, rawTexture, world, source, 4, 4,
            {255, 255, 255, KysChess::Battle::battleAreaVisualAlpha(area, area_effects_.frame)});
    }
    flushPaperMeshBatch();

    drawPaperFog(camera);
    drawGroundSlams([&](Pointf p) -> std::optional<Pointf> {
        const auto point = camera.project(p);
        if (point.z <= camera.getNearPlane()) return {};
        return Pointf{point.x, point.y};
    }, frameMemory);

    auto& sprites = paper_sprites_;
    sprites = paper_static_sprites_;
    using RuntimeUnit = std::remove_cvref_t<decltype(*scene_units_.runtimeUnits().begin())>;
    struct PaperRoleBarAnchor
    {
        const RuntimeUnit* unit{};
        float anchorZ{};
    };
    std::pmr::vector<PaperRoleBarAnchor> roleBarAnchors(frameMemory);
    roleBarAnchors.reserve(scene_units_.runtimeUnits().size());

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
        auto* tex = fightGroupTexture(
            presentation.fightGroup,
            BattleSceneRenderMath::calRenderUnitPic(
                presentation.fightFrames,
                BattleSceneRenderMath::realTowardsFromFaceTowards(faceTowards),
                renderActType,
                renderActFrame));
        if (!tex) continue;
        tex->load();
        if (!tex->getTexture()) continue;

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
        if (unit.alive || unit.feignedDeathFrames > 0)
        {
            roleBarAnchors.push_back({&unit, presentation.roleInfoAnchorZ});
        }
        if (result_ == -1 && presentation.shake)
        {
            sprite.anchor.x += BattleSceneRenderMath::unitShakeOffset(presentation.shake, unit.id);
        }
        if (!unit.alive && unit.feignedDeathFrames == 0)
        {
            sprite.rot = faceTowards >= 2 ? 90 : 270;
            sprite.turn = 0;
        }
        sprites.push_back(sprite);
    }

    for (const auto& echo : role_echo_effects_)
    {
        const auto render = roleEchoRenderState(scene_units_, echo);
        if (!render || !unitVisibleInFog(echo.SourceUnitId)) continue;
        const auto& presentation = scene_units_.requirePresentation(echo.SourceUnitId);
        const int faceTowards = realTowardsToPaperFaceTowards(
            render->facing,
            viewDir,
            paperRight,
            realTowardsToFaceTowards(render->facing));
        auto* tex = fightGroupTexture(
            presentation.fightGroup,
            BattleSceneRenderMath::calRenderUnitPic(
                presentation.fightFrames,
                BattleSceneRenderMath::realTowardsFromFaceTowards(faceTowards),
                echo.ActType,
                echo.Frame));
        if (!tex) continue;
        tex->load();
        if (!tex->getTexture()) continue;

        PaperSprite sprite;
        sprite.tex = tex;
        sprite.anchor = render->position;
        sprite.sortAnchor = render->position;
        sprite.alpha = static_cast<uint8_t>(std::clamp(battleRoleEchoRenderAlpha(echo), 0, 255));
        sprite.color = battleRoleEchoTint();
        sprites.push_back(sprite);
    }

    for (const auto& effect : attack_effects_)
    {
        if (battleAttackUsesDirectionalSprite(effect) || !effect.CommonVfx) continue;
        const int frame = effect.TotalEffectFrame > 0 ? effect.Frame % effect.TotalEffectFrame : 0;
        auto* tex = battleCommonVfxTexture(*effect.CommonVfx, frame);
        if (!tex) continue;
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
            sprites.push_back(sprite);
        }
    }

    for (auto& sprite : sprites)
    {
        sprite.sortDepth = camera.getDepth(sprite.sortAnchor);
    }
    std::stable_sort(sprites.begin(), sprites.end(), [](const PaperSprite& lhs, const PaperSprite& rhs)
        {
            if (lhs.sortDepth != rhs.sortDepth)
            {
                return lhs.sortDepth > rhs.sortDepth;
            }
            return lhs.turn < rhs.turn;
        });

    auto renderPaperTexture = [&](const PaperSprite& sprite)
    {
        if (sprite.texture && sprite.hasQuad)
        {
            if (sprite.usePerspectiveMesh)
            {
                // A single tile wall face is 48 px wide; 2x2 subdivision is finer than the 64 px building threshold.
                renderPaperProjectedPlane(camera, sprite.texture, sprite.world, sprite.source, 2, 2,
                    sprite.color, &fog_);
            }
            else
            {
                renderPaperProjectedPlane(camera, sprite.texture, sprite.world, sprite.source, 1, 1, sprite.color);
            }
            return;
        }
        if (!sprite.tex) return;
        sprite.tex->load();
        const int frameIdx = sprite.animationPhase
            ? TextureManager::cyclicFrameIndex(*sprite.tex, animTimeSec, *sprite.animationPhase)
            : 0;
        auto* texture = sprite.tex->getTexture(frameIdx);
        if (!texture) return;
        const float scaledW = static_cast<float>(sprite.tex->w) * sprite.spriteScale;
        const float scaledH = static_cast<float>(sprite.tex->h) * sprite.spriteScale;
        const float left = -static_cast<float>(sprite.tex->dx);
        const float right = scaledW - static_cast<float>(sprite.tex->dx);
        const float top = static_cast<float>(sprite.tex->dy);
        const float bottom = static_cast<float>(sprite.tex->dy) - scaledH;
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
        const std::array<Pointf, 4> world{
            localPoint(left, top),
            localPoint(right, top),
            localPoint(right, bottom),
            localPoint(left, bottom),
        };
        const auto colorOrigin = sprite.tex->sourceOrigin(frameIdx);
        const std::array<FPoint, 4> source{
            FPoint{ colorOrigin.x, colorOrigin.y },
            FPoint{ colorOrigin.x + static_cast<float>(sprite.tex->w), colorOrigin.y },
            FPoint{ colorOrigin.x + static_cast<float>(sprite.tex->w), colorOrigin.y + static_cast<float>(sprite.tex->h) },
            FPoint{ colorOrigin.x, colorOrigin.y + static_cast<float>(sprite.tex->h) },
        };
        Color color = sprite.color;
        color.a = sprite.alpha;
        if (sprite.debugRoleTexture || sprite.usePerspectiveMesh)
        {
            constexpr int maxCellSize = 64;
            const int columnCount = std::clamp((sprite.tex->w + maxCellSize - 1) / maxCellSize, 1, 16);
            const int rowCount = std::clamp((sprite.tex->h + maxCellSize - 1) / maxCellSize, 1, 16);
            const BattleFogOfWar* surfaceLighting = (!sprite.faceCamera && !sprite.debugRoleTexture && sprite.rot == 0)
                ? &fog_ : nullptr;
            const bool needsWhiteMask = sprite.white > 0;
            const bool rendered = renderPaperProjectedPlane(camera, texture, world, source, columnCount, rowCount,
                color, surfaceLighting, needsWhiteMask);
            if (!rendered) return;
            if (sprite.unitId >= 0)
            {
                // Share the 2D body bounds, excluding transparent margins, and clip against the near plane before projecting.
                const float bodyTop = std::min(128.0f, top);
                const std::array<Pointf, 4> corners{
                    localPoint(-36, bodyTop), localPoint(36, bodyTop),
                    localPoint(36, -8), localPoint(-36, -8)
                };
                if (const auto bounds = KysChess::projectClippedPaperQuadBounds(
                        corners,
                        camera.getNearPlane(),
                        camera.viewportWidth(),
                        camera.viewportHeight(),
                        [&](Pointf p) { return camera.getDepth(p); },
                        [&](Pointf p) { return camera.project(p); }))
                {
                    const float scaleX = float(engine->getUIWidth()) / sceneW;
                    const float scaleY = float(engine->getUIHeight()) / sceneH;
                    piece_hit_targets_.push_back({ sprite.unitId,
                        { bounds->minX * scaleX, bounds->minY * scaleY,
                          (bounds->maxX - bounds->minX) * scaleX, (bounds->maxY - bounds->minY) * scaleY } });
                }
            }
            if (sprite.unitId >= 0 && sprite.white == 0 && fog_.hasLights())
            {
                // Flush the Paper batch only when the actor is actually lit and about to draw an additive layer.
                battle_lighting_renderer_.drawPaperActor(
                    *sprite.tex, fog_, sprite.anchor, paperRight, camera, sprite.alpha,
                    [this] { flushPaperMeshBatch(); });
            }
            if (needsWhiteMask)
            {
                flushPaperMeshBatch();
                sprite.tex->createWhiteTexture();
                if (sprite.tex->tex_white)
                {
                    const auto whiteOrigin = sprite.tex->whiteSourceOrigin();
                    const float shiftX = whiteOrigin.x - colorOrigin.x;
                    const float shiftY = whiteOrigin.y - colorOrigin.y;
                    if (shiftX != 0.0f || shiftY != 0.0f)
                    {
                        for (auto& uv : paper_plane_source_)
                        {
                            uv.x += shiftX;
                            uv.y += shiftY;
                        }
                    }
                    engine->renderTextureMesh(sprite.tex->tex_white, paper_plane_destination_, paper_plane_source_,
                        Color{255, 255, 255, sprite.white}, paper_plane_indices_);
                }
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
                const std::array<Pointf, 4> segmentWorld{
                    localPoint(left, z0),
                    localPoint(right, z0),
                    localPoint(right, z1),
                    localPoint(left, z1),
                };
                const std::array<FPoint, 4> segmentSource{
                    FPoint{ colorOrigin.x, colorOrigin.y + static_cast<float>(sprite.tex->h) * t0 },
                    FPoint{ colorOrigin.x + static_cast<float>(sprite.tex->w), colorOrigin.y + static_cast<float>(sprite.tex->h) * t0 },
                    FPoint{ colorOrigin.x + static_cast<float>(sprite.tex->w), colorOrigin.y + static_cast<float>(sprite.tex->h) * t1 },
                    FPoint{ colorOrigin.x, colorOrigin.y + static_cast<float>(sprite.tex->h) * t1 },
                };
                renderPaperProjectedPlane(camera, texture, segmentWorld, segmentSource, 1, 1, color);
                if (sprite.white > 0)
                {
                    flushPaperMeshBatch();
                    sprite.tex->createWhiteTexture();
                    if (sprite.tex->tex_white)
                    {
                        const auto whiteOrigin = sprite.tex->whiteSourceOrigin();
                        const std::array<FPoint, 4> whiteSource{
                            FPoint{ whiteOrigin.x, whiteOrigin.y + static_cast<float>(sprite.tex->h) * t0 },
                            FPoint{ whiteOrigin.x + static_cast<float>(sprite.tex->w), whiteOrigin.y + static_cast<float>(sprite.tex->h) * t0 },
                            FPoint{ whiteOrigin.x + static_cast<float>(sprite.tex->w), whiteOrigin.y + static_cast<float>(sprite.tex->h) * t1 },
                            FPoint{ whiteOrigin.x, whiteOrigin.y + static_cast<float>(sprite.tex->h) * t1 },
                        };
                        renderPaperProjectedPlane(camera, sprite.tex->tex_white, segmentWorld, whiteSource, 1, 1,
                            {255, 255, 255, sprite.white});
                    }
                }
            }
        }
        else
        {
            renderPaperProjectedPlane(camera, texture, world, source, 1, 1, color);
            if (sprite.white > 0)
            {
                flushPaperMeshBatch();
                sprite.tex->createWhiteTexture();
                if (sprite.tex->tex_white)
                {
                    const auto whiteOrigin = sprite.tex->whiteSourceOrigin();
                    const std::array<FPoint, 4> whiteSource{
                        FPoint{ whiteOrigin.x, whiteOrigin.y },
                        FPoint{ whiteOrigin.x + static_cast<float>(sprite.tex->w), whiteOrigin.y },
                        FPoint{ whiteOrigin.x + static_cast<float>(sprite.tex->w), whiteOrigin.y + static_cast<float>(sprite.tex->h) },
                        FPoint{ whiteOrigin.x, whiteOrigin.y + static_cast<float>(sprite.tex->h) },
                    };
                    renderPaperProjectedPlane(camera, sprite.tex->tex_white, world, whiteSource, 1, 1,
                        {255, 255, 255, sprite.white});
                }
            }
        }
    };

    for (auto& sprite : sprites)
    {
        if (fogOfWarActive() && sprite.unitId < 0 && !sprite.faceCamera)
            sprite.color = fog_.spriteLight(sprite.sortAnchor, sprite.color);
        renderPaperTexture(sprite);
    }
    flushPaperMeshBatch();

    battle_atmosphere_.drawSceneOverlay(
        engine, sceneW, sceneH, pos_.x, pos_.y * 0.5f, atmosphereTimeSec);

    for (const auto& entry : roleBarAnchors)
    {
        Pointf barWorld = entry.unit->motion.position;
        barWorld.z += entry.anchorZ;
        const auto projected = camera.project(barWorld);
        if (projected.z <= camera.getNearPlane()) continue;
        // Status bars are drawn in screen pixels, so use screen-space padding to avoid overlapping the head when zoomed out.
        collectRoleStatusBars(*entry.unit, projected.x, projected.y - 26);
    }
    engine->renderSquareTextures(status_bar_draws_);

    std::pmr::vector<BattleAirTearingRing> rings(frameMemory);
    rings.reserve(air_tearing_.waves().size());
    const Pointf scale{float(engine->getUIWidth()) / sceneW, float(engine->getUIHeight()) / sceneH};
    for (const auto& wave : air_tearing_.waves())
    {
        if ((!visibleInFog(wave.position) && (wave.targetUnitId < 0 || !unitVisibleInFog(wave.targetUnitId)))
            || camera.getDepth(wave.position) <= camera.getNearPlane()) continue;
        const auto p0 = camera.project(wave.position);
        const auto p1 = camera.project(wave.position + paperRight * 24.0f);
        const float worldToScreen = std::hypot((p1.x - p0.x) * scale.x, (p1.y - p0.y) * scale.y) / 24.0f;
        rings.push_back(BattleAirTearing::project(wave, {p0.x * scale.x, p0.y * scale.y}, worldToScreen));
    }
    renderRefractedBattleScene(rings, air_tearing_mesh_, frameMemory);

    const Pointf uiScale{float(engine->getUIWidth()) / sceneW, float(engine->getUIHeight()) / sceneH};
    drawWugongEffects([&](Pointf position, Pointf direction) -> std::optional<BattleVfxProjection>
    {
        const auto anchor = camera.project(position);
        if (anchor.z <= camera.getNearPlane()) return {};
        const auto tip = camera.project(position + direction * 24);
        const auto edge = camera.project(position + paperRight * 24);
        const float x = (edge.x - anchor.x) * uiScale.x, y = (edge.y - anchor.y) * uiScale.y;
        return BattleVfxProjection{{anchor.x * uiScale.x, anchor.y * uiScale.y},
            std::atan2((tip.y - anchor.y) * uiScale.y, (tip.x - anchor.x) * uiScale.x), std::sqrt(x * x + y * y) / 24};
    }, [&](Pointf position) -> std::optional<Pointf> {
        const auto projected = camera.project(position);
        if (projected.z <= camera.getNearPlane()) return {};
        return Pointf{projected.x * uiScale.x, projected.y * uiScale.y};
    }, frameMemory);

    /* Temporarily disabled companion labels for the texture-placement diagnostics above.
    for (const auto& [position, label] : roleTextureDebugLabels)
    {
        Font::getInstance()->draw(label, 12, position.x, position.y, { 255, 240, 255, 255 }, 255);
    }
    */

    std::pmr::vector<BattleFloatingTextDraw> textLabels(frameMemory);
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
        const auto projected = camera.project(textWorld);
        if (projected.z <= camera.getNearPlane()) continue;
        const float scaleX = float(engine->getUIWidth()) / sceneW;
        const float scaleY = float(engine->getUIHeight()) / sceneH;
        textLabels.push_back({&text,
            {projected.x * scaleX, projected.y * scaleY + float(screenYOffset)}, text.Size});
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
            battle_control_press_position_ = event.uiPosition;
            return PointerResult::Captured;
        }
    }
    if (battle_control_capture_.owns(pointer))
    {
        if (event.phase == PointerPhase::ButtonUp)
        {
            const auto control = battle_control_capture_.onUp(pointer, event.uiPosition, controls);
            activate(
                [this, control, press = battle_control_press_position_, release = event.uiPosition](UiFlow ui)
                {
                    return activateBattleControl(std::move(ui), control, press, release);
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

    // Drags started on the battlefield must still receive mouse-up events so moving into a panel does not stick the camera.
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
                [this, control = action.control, press = action.pressPosition, release = sample.uiPosition](UiFlow ui)
                {
                    return activateBattleControl(std::move(ui), control, press, release);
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
    switchBattleViewMode(nextPaperView);
    auto* settings = SystemSettings::getInstance();
    auto updated = settings->snapshot();
    if (updated.paperBattleView != active_paper_battle_view_)
    {
        updated.paperBattleView = active_paper_battle_view_;
        settings->update(updated);
    }
}

UiTask<void> BattleSceneHades::openBattleLog(UiFlow ui)
{
    BattleLogView log(makeInBattleLogModel());
    log.pauseButton().onClick([this, &log]
        {
            toggleBattlePause();
            log.update(makeInBattleLogModel());
        });
    co_await ui.run(log, refreshLog(ui, log));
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

UiTask<void> BattleSceneHades::activateBattleControl(UiFlow ui, BattleControlId control, UiPoint press, UiPoint release)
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
        if (const auto* mark = inspectorDurationAt(release); mark && mark->frame.contains(press))
            co_await KysChess::chessGlossaryAction(*this, mark->frame, mark->topic)(ui);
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
        co_await openBattleLog(std::move(ui));
        break;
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
    enum class ControlTier { Primary, Secondary, Destructive };
    const auto drawControl = [&](BattleControlId id, const std::string& caption, Icon symbol,
        bool enabled = true, ControlTier tier = ControlTier::Primary) {
        const auto rect = *layout.rect(id);
        const bool hovered = enabled && layout.hitTest(pointer) == id;
        const Color bg = !hovered ? panelFill : tier == ControlTier::Destructive ? destructiveFill : activeFill;
        UIRenderer::getInstance()->fillRoundedRect(bg, rect.x, rect.y, rect.w, rect.h, 6);
        const auto color = !enabled ? muted
            : tier == ControlTier::Destructive ? negative
            : tier == ControlTier::Secondary ? (hovered ? ink : muted)
            : gold;
        asset("chess-preparation", iconId(symbol), {rect.x + 18, rect.y + 7, 28, 28}, false, color);
        const int textWidth = Font::getTextDrawSize(caption) * 16 / 2;
        label(caption, 16, rect.x + (rect.w - textWidth) / 2, rect.y + 42, color, rect.w - 8);
    };
    drawControl(BattleControlId::Speed, speedText, Icon::Speed);
    drawControl(BattleControlId::PaperView, paperViewText, active_paper_battle_view_ ? Icon::View3D : Icon::View2D, true, ControlTier::Secondary);
    drawControl(BattleControlId::CameraMode, cameraModeText, camera_auto_center_ ? Icon::CameraFollow : Icon::CameraFree, true, ControlTier::Secondary);
    drawControl(BattleControlId::Log, "日誌", Icon::List);
    drawControl(BattleControlId::Pause, battle_paused_ ? "繼續" : "暫停", battle_paused_ ? Icon::Play : Icon::Pause, pauseEnabled || battle_paused_);
    drawControl(BattleControlId::Surrender, "投降", Icon::Flag, result_ < 0, ControlTier::Destructive);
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
    const auto step = playback_pacing_.advance();
    // Settle advances corpses, numbers, impacts, and camera on the same presentation frame; everything freezes on the final hold.
    if (result_ >= 0 && step != BattlePlaybackStep::AdvanceCombat) co_return;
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

    if (step == BattlePlaybackStep::AdvanceCombat)
    {
        ageHurtFlashTimers();
        co_await advanceBattleSimulation(ui);
    }
}

BattlePostBattleSummary BattleSceneHades::makePostBattleSummary() const
{
    return scene_units_.makePostBattleSummary(result_);
}

class PositionSwapNode : public UiScreen<bool>
{
public:
    PositionSwapNode(BattleSceneHades& battle, std::span<const int> allies)
        : battle_(battle), allies_(allies)
    {
        namespace Ui = KysChess::ChessUiStyle;
        setBackgroundPolicy(UiBackground::PreviousScreen);
        auto* back = addChild<Button>();
        back->setText("返回佈陣選單")
            .setFontSize(Ui::Type::body)
            .setFlatStyle(208, 48)
            .setFlatIcon(Ui::Icon::Left)
            .setPosition(guideFrame_.x + guideFrame_.w - 216, guideFrame_.y + 8);
        auto close = resultAction(true);
        back->onClick(close);
        onBack(std::move(close));
        back->focus();
    }

    void draw() override
    {
        namespace Ui = KysChess::ChessUiStyle;
        if (allies_.size() >= 2)
        {
            targets_.clear();
            for (const auto& target : battle_.piece_hit_targets_)
            {
                if (std::ranges::find(allies_, target.unitId) != allies_.end())
                    targets_.push_back(target);
            }
            const auto& pointer = PointerInput::instance();
            const int hovered = pointer.hasMouseHover() ? pieceAt(pointer.logicalPointerUiPosition()) : -1;
            auto* renderer = UIRenderer::getInstance();
            for (const auto& target : targets_)
            {
                const bool selected = target.unitId == selectedUnitId_;
                const auto color = selected ? Ui::gold : Ui::context;
                const auto [x, y, w, h] = markerFrame(target.frame);
                renderer->fillRoundedRect(Ui::darkLabel, x, y, w, h, 3);
                renderer->fillRoundedRect(color, x + 2, y + 2, w - 4, h - 4, 1);
                if (selected || target.unitId == hovered)
                    drawBattleScenePieceOutline(target.frame, color);
            }
        }

        const auto [x, y, w, h] = guideFrame_;
        Ui::panel(x, y, w, h);
        Ui::asset("chess-preparation", Ui::iconId(Ui::Icon::Formation), {x + 12, y + 12, 24, 24});
        Ui::label("地圖佈陣", Ui::Type::sectionTitle, x + 44, y + 8, Ui::ink, 180);
        std::string prompt = "點選有藍色標記的我方棋子，再點另一枚交換位置";
        Color promptColor = Ui::context;
        if (allies_.size() < 2)
        {
            prompt = "至少需要兩枚我方棋子才能交換位置";
            promptColor = Ui::muted;
        }
        else if (selectedUnitId_ >= 0)
        {
            prompt = std::format("已選 {}　點另一枚我方棋子交換，或再點已選棋子取消", pieceName(selectedUnitId_));
            promptColor = Ui::gold;
        }
        else if (!lastSwap_.empty())
        {
            prompt = lastSwap_;
            promptColor = Ui::positive;
        }
        Ui::label(prompt, Ui::Type::body, x + 44, y + 36, promptColor, w - 272);
    }

    PointerResult onPointerEvent(const PointerEvent& event) override
    {
        const int unitId = event.insidePresent ? pieceAt(event.uiPosition) : -1;
        const UiPressTarget target{.key = unitId >= 0 ? std::to_string(unitId) : std::string{}};
        if (event.phase == PointerPhase::Motion && press_.pressed() != target.key)
        {
            press_.cancelPress();
        }
        const auto gesture = press_.process(event, target, static_cast<double>(event.timestamp));
        if (gesture.action == UiPressResult::Pressed && unitId >= 0)
        {
            return PointerResult::Captured;
        }
        if (gesture.action == UiPressResult::Click)
        {
            selectPiece(unitId);
            return PointerResult::Handled;
        }
        return PointerResult::Ignored;
    }

private:
    static UiRect markerFrame(UiFloatRect frame)
    {
        return {int(frame.x + frame.w / 2) - 11, int(frame.y + frame.h) - 7, 22, 7};
    }

    int pieceAt(UiPoint point) const
    {
        if (guideFrame_.contains(point)) return -1;
        // A marker sits at its piece's feet and can overlap a different piece's body.
        const auto marker = std::ranges::find_if(targets_, [point](const BattleScenePieceHitTarget& target) {
            return markerFrame(target.frame).contains(point);
        });
        if (marker != targets_.end()) return marker->unitId;
        return battleScenePieceAtPoint(targets_, point);
    }

    const std::string& pieceName(int unitId) const
    {
        return battle_.scene_units_.requireRuntimeUnit(unitId).name;
    }

    void selectPiece(int unitId)
    {
        if (unitId == selectedUnitId_)
        {
            selectedUnitId_ = -1;
        }
        else if (selectedUnitId_ < 0)
        {
            selectedUnitId_ = unitId;
            lastSwap_.clear();
        }
        else
        {
            activate([this, first = selectedUnitId_, second = unitId]() -> UiTask<void> {
                battle_.swapFormationPositions(first, second);
                targets_.clear();
                lastSwap_ = std::format("已交換 {} 與 {} 的位置　可繼續點選棋子", pieceName(first), pieceName(second));
                selectedUnitId_ = -1;
                co_return;
            });
        }
    }

    static constexpr UiRect guideFrame_{16, 16, 1248, 64};
    BattleSceneHades& battle_;
    std::span<const int> allies_;
    std::vector<BattleScenePieceHitTarget> targets_;
    int selectedUnitId_ = -1;
    std::string lastSwap_;
    UiPressGesture press_;
};

UiTask<void> BattleSceneHades::runMapBasedSwap(UiFlow& ui, std::span<const int> allies)
{
    PositionSwapNode node(*this, allies);
    co_await ui.run(node);
}

void BattleSceneHades::swapFormationPositions(int firstUnitId, int secondUnitId)
{
    const auto result = session_transition_source_->beginAction({
        .type = KysChess::ChessActionType::SwapPositions,
        .chessInstanceId = firstUnitId,
        .targetChessInstanceId = secondUnitId,
    });
    assert(result.accepted);
    formation_preview_runtime_->swapSetupUnitPositions(firstUnitId, secondUnitId);
}

UiTask<void> BattleSceneHades::runListBasedSwap(UiFlow& ui, std::span<const int> allies)
{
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

        swapFormationPositions(allies[first], allies[second]);
    }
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
        // Only impacts, knockdowns, and damage numbers continue settling; feigned-death timers, ground, and battle state stay frozen.
        scene_units_.advancePostBattleMotion();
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
        status_vfx_units_.clear();
        for (const auto& record : runtime->runtime().units.all()) status_vfx_units_.push_back(snapshotBattleStatusVfx(record));
        status_vfx_.synchronize(frame.frame, status_vfx_units_, frame.logEvents, frame.visualEvents);
    }
    BattleSceneRuntimeFrameEffects effects;
    updateFrameApplierContext();
    frame_applier_.apply(frame, effects);
    if (result_ >= 0) status_vfx_.clear();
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
    // Update hit flash timers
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

    // Update floating text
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

void BattleSceneHades::collectRoleStatusBars(
    const KysChess::Battle::BattleRuntimeUnit& unit,
    double x,
    double statusBarY)
{
    if (!unit.alive && unit.feignedDeathFrames == 0)
    {
        return;
    }

    // Draw health and status bars
    Color outline_color = { 0, 0, 0, 128 };
    const int barLeft = int(std::round(x - ROLE_STATUS_BAR_WIDTH / 2.0));
    const int hpBarY = static_cast<int>(std::round(statusBarY));
    const int mpBarY = hpBarY + (ROLE_STATUS_BAR_MP_Y - ROLE_STATUS_BAR_Y);
    const int extraBarY = hpBarY + (ROLE_STATUS_BAR_FROZEN_Y - ROLE_STATUS_BAR_Y);

    const auto addRectangle = [&](Rect rect, Color color, std::uint8_t alpha)
    {
        if (rect.w <= 0) return;
        color.a = alpha;
        status_bar_draws_.push_back({rect, color});
    };
    const auto addOutline = [&](int bar_x, int bar_y, int width, int height, Color color, std::uint8_t alpha)
    {
        addRectangle({bar_x - 1, bar_y - 1, width + 2, 1}, color, alpha);
        addRectangle({bar_x - 1, bar_y + height, width + 2, 1}, color, alpha);
        addRectangle({bar_x - 1, bar_y, 1, height}, color, alpha);
        addRectangle({bar_x + width, bar_y, 1, height}, color, alpha);
    };

    auto renderBar = [&](int bar_y, int cur, int max, Color background_color, Color shadow_color,
        int height = ROLE_STATUS_BAR_HEIGHT, std::uint8_t fillAlpha = 192)
    {
        if (max <= 0)
        {
            return;
        }

        const double fraction = std::clamp(static_cast<double>(cur) / max, 0.0, 1.0);
        addRectangle({barLeft, bar_y, ROLE_STATUS_BAR_WIDTH, height}, shadow_color, 128);
        addRectangle({barLeft, bar_y, int(fraction * ROLE_STATUS_BAR_WIDTH), height}, background_color, fillAlpha);
        if (height > 2) addOutline(barLeft, bar_y, ROLE_STATUS_BAR_WIDTH, height, outline_color, 128);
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

    Color background_color = KysChess::ChessUiStyle::allyHealth;
    Color shadow_color = KysChess::ChessUiStyle::panelFill;
    if (unit.team == 1)
    {
        // Red for enemy team
        background_color = KysChess::ChessUiStyle::enemyHealth;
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
            if (count == 0) break;
            const int spacing = ROLE_STATUS_BAR_WIDTH / bound.rule().everyNthEvent;
            for (int star = 0; star < bound.rule().everyNthEvent; ++star)
            {
                addRectangle({barLeft + star * spacing, hpBarY - 3, 3, 2},
                    star < count ? Color{255, 225, 130, 255} : Color{75, 75, 90, 255}, 255);
            }
            break;
        }
    }

    renderBar(hpBarY, unit.vitals.hp, unit.vitals.maxHp, background_color, shadow_color,
        ROLE_STATUS_BAR_HEIGHT, 255);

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
            // Translucent gold overlay spans the health bar while keeping the underlying team color recognizable.
            addRectangle({barLeft, bar_y, visibleShieldWidth, ROLE_STATUS_BAR_HEIGHT}, {250, 200, 0, 255}, 136);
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
            addOutline(barLeft, bar_y, ROLE_STATUS_BAR_WIDTH, ROLE_STATUS_BAR_HEIGHT, protectionColor, 220);
        }
    }

    renderBar(mpBarY, unit.vitals.mp, unit.vitals.maxMp,
        KysChess::ChessUiStyle::mana, shadow_color, ROLE_STATUS_BAR_HEIGHT, 255);

    // Crowd control takes priority, otherwise show action readiness progress; reuse the shared size and anchor.
    const auto frozen = runtimeFrozenStatusForUnit(activeRuntimeSession(), unit.id);
    if (frozen.frames > 0 && frozen.maxFrames > 0)
    {
        renderBar(extraBarY, frozen.frames, frozen.maxFrames, {200, 220, 255, 255}, shadow_color);
    }
    else if (unit.animation.cooldown > 0 && unit.animation.cooldownMax > 0)
    {
        const int progress = std::clamp(
            unit.animation.cooldownMax - unit.animation.cooldown, 0, unit.animation.cooldownMax);
        renderBar(extraBarY, progress, unit.animation.cooldownMax,
            {255, 210, 140, 255}, shadow_color);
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

UiTask<int> BattleSceneHades::run(UiFlow& ui, std::optional<int> battleMusicId)
{
    auto& view = *this;
    UiScopeExit cleanup([&]
        {
            Engine::getInstance()->destroyTexture("earth_base");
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
    view.battle_map_.makeEarthTexture(view.render_center_x_, view.render_center_y_, view.active_paper_battle_view_);
    if (view.active_paper_battle_view_ && !Engine::getInstance()->getTexture("earth_base"))
    {
        view.active_paper_battle_view_ = false;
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
    if (battleMusicId)
    {
        Audio::getInstance()->playMusic(*battleMusicId);
    }
    else
    {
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
    }
    co_return co_await ui.run(view, playback(ui));
}

UiTask<void> BattleSceneHades::playback(UiFlow ui)
{
    // Arena death-pause also holds on the final fallen unit and finishes only after resuming.
    while (result_ < 0 || playback_pacing_.active() || battle_paused_)
    {
        co_await ui.nextAnimationTick();
        if (ui.ownsInput(*this) && !actionRunning())
        {
            updateCameraControls();
        }
        co_await advanceBattlePlayback(ui);
    }
    // Keep any open battle log or dialog after combat ends; exit the battlefield once it closes.
    while (!ui.ownsInput(*this) || actionRunning())
    {
        co_await ui.nextAnimationTick();
    }
    completed_scene_run_ = true;
    co_await complete(result_);
}

UiTask<void> BattleSceneHades::refreshLog(UiFlow ui, BattleLogView& log)
{
    for (;;)
    {
        co_await ui.nextAnimationTick();
        log.update(makeInBattleLogModel());
    }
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
        inspector_hint_seen_ = true;
        const auto& unit = scene_units_.requireRuntimeUnit(inspected_unit_id_);
        if (!unitVisibleInFog(unit.id)) dismissPieceInspector();
    }
    const auto* session = activeRuntimeSession();
    if (!session || formation_preview_runtime_)
    {
        inspector_durations_.clear();
        return;
    }
    inspector_durations_ = drawBattleSceneInspector(session->runtime(), session_transition_source_->content(),
        getBattleReport(), piece_hit_targets_, inspected_unit_id_, inspector_layout_,
        Engine::getInstance()->getUIWidth(), !inspector_hint_seen_);
}

const KysChess::ChessTermMark* BattleSceneHades::inspectorDurationAt(UiPoint position) const
{
    const auto found = std::ranges::find_if(inspector_durations_, [position](const auto& mark)
    {
        return mark.frame.contains(position);
    });
    return found == inspector_durations_.end() ? nullptr : &*found;
}

void BattleSceneHades::drawTopmostOverlay()
{
    auto& pointer = PointerInput::instance();
    if (!isInputOwner() || !pointer.hasMouseHover()) return;
    if (const auto* mark = inspectorDurationAt(pointer.logicalPointerUiPosition()))
        KysChess::drawChessGlossaryPreview(mark->topic, mark->frame);
}
