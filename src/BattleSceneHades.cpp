#include "BattleSceneHades.h"
#include "ChessProgressionPlan.h"
#include "GameUtil.h"
#include "Audio.h"
#include "BattleLogPresenter.h"
#include "BattleLogView.h"
#include "BattlePositionSwap.h"
#include "BattleSceneHud.h"
#include "BattleScenePauseControl.h"
#include "BattleSetupFactory.h"
#include "ChessGameSession.h"
#include "ChessGuiBattleFlow.h"
#include "ChessPvp.h"
#include "ChessUiCommon.h"
#include "Engine.h"
#include "SystemSettings.h"
#include "TextureManager.h"
#include "UiFlow.h"
#include "Weather.h"
#include "battle/BattlePresentationVisuals.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <memory_resource>
#include <utility>

namespace
{
constexpr int BATTLE_COORD_COUNT = BATTLEMAP_COORD_COUNT;

bool supportsPaperBattleView()
{
    return KysChess::supportsFullMapEarthCanvas(Engine::getInstance()->getMaxTextureSize(), GameUtil::isLegacyBrowser());
}

struct BattleSceneRuntimeFrameEffects final : BattleSceneFrameEffects
{
    void playEffectSound(int effectSoundId) override
    {
        Audio::getInstance()->playESound(effectSoundId);
    }

    void playAttackSound(int attackSoundId) override
    {
        Audio::getInstance()->playASound(attackSoundId);
    }

    void rumble(int lowFrequency, int highFrequency, int durationMs) override
    {
        Engine::getInstance()->gameControllerRumble(lowFrequency, highFrequency, durationMs);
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
    const auto visualTheme = KysChess::chessBattleThemeForSession(
        session_transition_source_->state(), content);
    battle_map_.loadBattlefield(battlefield->second, visualTheme.biomeTheme);
    battle_atmosphere_.configure(battlefield->second, visualTheme.biomeTheme, visualTheme.milestone);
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

Pointf BattleSceneHades::clampCameraCenterForActiveView(Pointf center) const
{
    return active_paper_battle_view_
        ? BattleScenePaperRenderer::clampCameraCenter(center)
        : BattleSceneCamera::clampCenter(center, makeCameraBounds());
}

void BattleSceneHades::initializeSceneRuntime(
    const KysChess::Battle::BattleRuntimeSession& runtime)
{
    inspected_unit_id_ = -1;
    inspector_pinned_ = false;
    inspector_layout_.page = 0;
    piece_hit_targets_.clear();
    initializeScenePresentationUnits(scene_units_.initialize(runtime));
    render_common_.resetFogOfWar(battle_map_, COORD_COUNT, TILE_W);
    air_tearing_mesh_.reserve();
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
        scene_units_.setFightFrames(unitId, BattleSceneRenderCommon::readBattleFightFramesForGroup(group));
        for (int facing = 0; facing < 4; ++facing)
        {
            const int pic = BattleSceneRenderMath::calRenderUnitPic(presentation.fightFrames,
                BattleSceneRenderMath::realTowardsFromFaceTowards(facing), -1, 0);
            if (auto* idle = BattleSceneRenderCommon::fightGroupTexture(group, pic))
            {
                idle->load();
                presentation.roleInfoAnchorZ = std::max(presentation.roleInfoAnchorZ,
                    BattleSceneRenderMath::paperRoleInfoAnchorZ(idle->dy, idle->alphaBounds()));
            }
        }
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
        frame_applier_.apply(frame, effects, makeCameraBounds(), isManualCameraEnabled());
    }

}

void BattleSceneHades::drawBackground()
{
    piece_hit_targets_.clear();
    status_bar_draws_.clear();
    const bool isFormationPreview = formation_preview_runtime_.has_value();
    render_common_.updateFogOfWar(
        scene_units_, attack_effects_, ground_slams_, area_effects_, isFormationPreview);
    // Persistent 128 KiB per-frame monotonic arena to avoid upstream heap spills during heavy VFX frames.
    constexpr std::size_t FrameMemoryBytes = 128 * 1024;
    if (frame_memory_storage_.size() < FrameMemoryBytes)
    {
        frame_memory_storage_.resize(FrameMemoryBytes);
    }
    std::pmr::monotonic_buffer_resource frameMemory(frame_memory_storage_.data(), frame_memory_storage_.size());
    if (active_paper_battle_view_)
    {
        paper_renderer_.draw(
            {
                .common = render_common_,
                .battleMap = battle_map_,
                .sceneUnits = scene_units_,
                .lightingRenderer = battle_lighting_renderer_,
                .atmosphere = battle_atmosphere_,
                .areaEffects = area_effects_,
                .groundSlams = ground_slams_,
                .airTearing = air_tearing_,
                .airTearingMesh = air_tearing_mesh_,
                .statusVfx = status_vfx_,
                .attackEffects = attack_effects_,
                .roleEchoEffects = role_echo_effects_,
                .textEffects = text_effects_,
                .hurtFlashTimers = hurt_flash_timers_,
                .activeRuntimeSession = activeRuntimeSession(),
                .cameraPos = pos_,
                .jitterX = x_,
                .jitterY = y_,
                .renderCenterX = render_center_x_,
                .renderCenterY = render_center_y_,
                .viewWidthRegion = view_width_region_,
                .viewSumRegion = view_sum_region_,
                .cameraShakeUpdatesRemaining = camera_shake_updates_remaining_,
                .cameraAutoCenter = camera_auto_center_,
                .battlePaused = battle_paused_,
                .isFormationPreview = isFormationPreview,
                .battleEnded = result_ >= 0,
                .pieceHitTargets = piece_hit_targets_,
                .statusBarDraws = status_bar_draws_,
            },
            &frameMemory);
    }
    else
    {
        classic_renderer_.draw(
            {
                .common = render_common_,
                .battleMap = battle_map_,
                .sceneUnits = scene_units_,
                .lightingRenderer = battle_lighting_renderer_,
                .atmosphere = battle_atmosphere_,
                .areaEffects = area_effects_,
                .groundSlams = ground_slams_,
                .airTearing = air_tearing_,
                .airTearingMesh = air_tearing_mesh_,
                .statusVfx = status_vfx_,
                .attackEffects = attack_effects_,
                .roleEchoEffects = role_echo_effects_,
                .textEffects = text_effects_,
                .hurtFlashTimers = hurt_flash_timers_,
                .activeRuntimeSession = activeRuntimeSession(),
                .cameraPos = pos_,
                .jitterX = x_,
                .jitterY = y_,
                .renderCenterX = render_center_x_,
                .renderCenterY = render_center_y_,
                .viewWidthRegion = view_width_region_,
                .viewSumRegion = view_sum_region_,
                .closeUpActive = camera_.closeUpActive(),
                .isFormationPreview = isFormationPreview,
                .battleEnded = result_ >= 0,
                .pieceHitTargets = piece_hit_targets_,
                .statusBarDraws = status_bar_draws_,
            },
            &frameMemory);
    }
    Weather::getInstance()->draw();
}

void BattleSceneHades::draw()
{
    if (!formation_preview_runtime_)
    {
        BattleSceneHud::drawBattleClockPanel(
            activeRuntimeSession()->runtime().movement.frame,
            Engine::getInstance()->presentedFps());
    }
    BattleSceneHud::drawBattleControls({
        .isFormationPreview = formation_preview_runtime_.has_value(),
        .playbackSpeed = playback_speed_override_.value_or(SystemSettings::getInstance()->data().battleSpeed),
        .paperView = active_paper_battle_view_,
        .canPaperView = supportsPaperBattleView(),
        .cameraAutoCenter = camera_auto_center_,
        .paused = battle_paused_,
        .canPause = canToggleBattlePause(),
        .battleEnded = result_ >= 0,
    });
    drawPieceInspector();
}

void BattleSceneHades::switchBattleViewMode(bool paperView)
{
    scene_units_.resetPaperFacing();
    paper_renderer_.resetTouch();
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
            paper_renderer_.invalidateGroundCache();
        }
        if (!Engine::getInstance()->getTexture("earth_base"))
        {
            active_paper_battle_view_ = false;
        }
    }
    if (active_paper_battle_view_)
    {
        paper_renderer_.onViewActivated();
    }
    else
    {
        if (battle_map_.ensureClassicEarthTexture(render_center_x_, render_center_y_))
        {
            classic_renderer_.invalidateBuildings();
        }
        camera_.reset(pos_);
    }
}

Widget::PointerResult BattleSceneHades::onPointerEvent(const PointerEvent& event)
{
    if (event.phase == PointerPhase::Cancel)
    {
        piece_pointer_.reset();
        paper_renderer_.resetTouch();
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
        paper_renderer_.handleOrbitDrag(event.uiDelta.x, event.uiDelta.y, uiW, uiH);
        return PointerResult::Handled;
    }

    if (active_paper_battle_view_
        && event.source == PointerSource::Mouse
        && event.phase == PointerPhase::Wheel)
    {
        paper_renderer_.handleMouseWheel(event.wheel.y);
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
        paper_renderer_.resetTouch();
        return;
    }

    int uiW = 0;
    int uiH = 0;
    Engine::getInstance()->getUISize(uiW, uiH);
    const auto controls = battleControlLayout();
    paper_renderer_.handleTouchSample(
        sample,
        controls,
        uiW,
        uiH,
        pos_,
        camera_auto_center_,
        {
            .onTap = [this](UiPoint point) { selectPieceAtPoint(point); },
            .onControlActivated = [this](BattleControlId control, UiPoint press, UiPoint release) {
                activate([this, control, press, release](UiFlow ui) {
                    return activateBattleControl(std::move(ui), control, press, release);
                });
            },
        });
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
    if (!supportsPaperBattleView()) return;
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
        paper_renderer_.updateAutoCenter(pos_, scene_units_, true);
    }
    else if (camera_auto_center_)
    {
        pos_ = camera_.updateAuto(pos_, scene_units_, makeCameraBounds());
    }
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
        co_await advanceBattleStep(ui, step > 0 && !playback_pacing_.active());
    }
}

UiTask<void> BattleSceneHades::advanceBattleStep(UiFlow& ui, bool extraPlaybackStep)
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
        co_await advanceBattleSimulation(ui, extraPlaybackStep);
    }
}

BattlePostBattleSummary BattleSceneHades::makePostBattleSummary() const
{
    return scene_units_.makePostBattleSummary(result_);
}

UiTask<void> BattleSceneHades::advanceBattleSimulation(UiFlow& ui, bool extraPlaybackStep)
{
    advanceBattlePresentationEffects(attack_effects_, true, extraPlaybackStep);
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
    frame_applier_.apply(frame, effects, makeCameraBounds(), isManualCameraEnabled());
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
            const auto contact = BattleSceneFrameApplierDetail::impactPosition(event, scene_units_);
            air_tearing_.addImpact(event, contact);
            ground_slams_.addImpact(event, contact);
        }
    }
    if (active_paper_battle_view_)
    {
        for (const auto& event : frame.gameplayEvents)
        {
            if (event.type == KysChess::Battle::BattleGameplayEventType::UnitDied)
            {
                constexpr int PAPER_DEATH_SHAKE_FRAMES = 60;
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

void BattleSceneHades::updateCameraControls()
{
    if (active_paper_battle_view_)
    {
        paper_renderer_.handleKeyboardControls(pos_, camera_auto_center_);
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
    view.paper_renderer_.resetSky();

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
            co_await BattlePositionSwap::runIfEnabled(
                ui,
                *view.session_transition_source_,
                view.scene_units_,
                [&view]() -> std::span<const BattleScenePieceHitTarget> { return view.piece_hit_targets_; },
                [&view](int firstUnitId, int secondUnitId) {
                    const auto result = view.session_transition_source_->beginAction({
                        .type = KysChess::ChessActionType::SwapPositions,
                        .chessInstanceId = firstUnitId,
                        .targetChessInstanceId = secondUnitId,
                    });
                    assert(result.accepted);
                    view.formation_preview_runtime_->swapSetupUnitPositions(firstUnitId, secondUnitId);
                });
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
    else
    {
        view.paper_renderer_.onViewActivated();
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
        if (!render_common_.unitVisibleInFog(scene_units_, unit.id, formation_preview_runtime_.has_value())) dismissPieceInspector();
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
