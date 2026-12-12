#include "BattleSceneFrameApplier.h"
#include "BattleSceneTestRuntimeFixture.h"
#include "BattleStatusVfx.h"
#include "battle/BattlePresentationVisuals.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <deque>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

using namespace KysChess::Battle;
using KysChess::BattleDamageKind;

namespace
{
struct ApplierFixture
{
    BattleSceneTest::StoreFixture fixture;
    std::deque<BattleAttackEffect> attackEffects;
    std::deque<BattleRoleEchoEffect> roleEchoEffects;
    std::deque<BattleTextEffect> textEffects;
    BattleAreaEffectSnapshot areaEffects;
    std::unordered_map<int, int> hurtFlashTimers;
    RandomDouble random;
    BattleSceneCamera camera;
    BattleSceneCameraBounds cameraBounds{ 6400.0f, 6400.0f, 320.0f, 240.0f };
    bool manualCameraEnabled = false;
    Pointf cameraPosition{ 900.0f, 900.0f, 0.0f };
    int battleResult = -1;
    BattlePlaybackPacing playbackPacing;
    int cameraShakeUpdatesRemaining{};
    int jitterX = 0;
    int jitterY = 0;
    BattleSceneFrameApplier applier;

    struct TestEffects final : BattleSceneFrameEffects
    {
        std::vector<int> effectSounds;
        std::vector<int> attackSounds;
        std::vector<BattleFrameRumbleEvent> rumbles;

        void playEffectSound(int soundId) override
        {
            effectSounds.push_back(soundId);
        }

        void playAttackSound(int soundId) override
        {
            attackSounds.push_back(soundId);
        }

        void rumble(int lowFrequency, int highFrequency, int durationMs) override
        {
            rumbles.push_back({ lowFrequency, highFrequency, durationMs });
        }
    } effects;

    ApplierFixture()
        : fixture({
              namedUnit(0, 0, "段譽", { 0.0f, 0.0f, 0.0f }),
              namedUnit(1, 1, "岳不群", { 100.0f, 0.0f, 0.0f }),
          }),
          applier(makeBindings())
    {
        random.set_seed(1);
        clearBattleVfxCache();
        const auto addProfile = [](int id, bool signature, int castFrames = 10, int impactFrames = 16) {
            BattleVfxProfile profile;
            profile.id = id;
            profile.signature = signature;
            profile.color = {200, 210, 220, 255};
            profile.bodyLength = 150.0f;
            profile.cast = {0, castFrames, {0.62f, 0.62f}, 0.90f};
            profile.flight = {castFrames, 16, {0.54f, 0.46f}, 1.0f};
            profile.impact = {castFrames + 16, impactFrames, {0.74f, 0.74f}, 1.0f};
            profile.dissipate = {castFrames + 16 + impactFrames, 10, {0.78f, 0.78f}, 0.85f};
            registerBattleVfxProfile(profile);
        };
        addProfile(KysChess::EFT_QI_PROJECTILE, true, 6, 8);
        addProfile(KysChess::EFT_PALM_PROJECTILE, true, 6, 8);
        addProfile(KysChess::EFT_MERIDIAN_PROJECTILE, true, 6, 8);
        for (const int id : {241, 249, 261, 289, 297, 301, 338})
            addProfile(id, false);
        BattleCommonVfxPackage common;
        for (size_t i = 0; i < common.clips.size(); ++i)
            common.clips[i] = {static_cast<int>(i * 12), 12};
        registerBattleCommonVfxPackage(common);
    }

    ~ApplierFixture()
    {
        clearBattleVfxCache();
    }

    static BattleSetupUnitInput namedUnit(int id, int team, std::string name, Pointf position)
    {
        auto unit = BattleSceneTest::makeSetupUnit(id, team, id, 0, position);
        unit.realRoleId = 100 + id;
        unit.name = std::move(name);
        return unit;
    }

    void applyFrame(const BattlePresentationFrame& frame)
    {
        applier.apply(frame, effects, cameraBounds, manualCameraEnabled);
    }

    BattleSceneFrameApplier::Bindings makeBindings()
    {
        return {
            fixture.store,
            attackEffects,
            roleEchoEffects,
            textEffects,
            areaEffects,
            hurtFlashTimers,
            random,
            cameraPosition,
            battleResult,
            playbackPacing,
            cameraShakeUpdatesRemaining,
            jitterX,
            jitterY,
            camera,
        };
    }
};
}  // namespace

TEST_CASE("BattlePlaybackPacing_HitStopAndSlowMotionStartRelativeToTheEffect", "[battle][playback_pacing]")
{
    for (const int precedingUpdates : {0, 1, 2, 3, 99})
    {
        CAPTURE(precedingUpdates);
        BattlePlaybackPacing pacing;
        for (int update = 0; update < precedingUpdates; ++update)
            REQUIRE(pacing.advance() == BattlePlaybackStep::AdvanceCombat);

        pacing.startHitStop(3, 2);
        for (int update = 0; update < 3; ++update)
            CHECK(pacing.advance() == BattlePlaybackStep::HitStop);
        CHECK_FALSE(pacing.frozen());
        REQUIRE(pacing.slowMotionActive());
        for (int update = 1; update <= 8; ++update)
            CHECK(pacing.advance() == (update % 4 == 0
                ? BattlePlaybackStep::AdvanceCombat : BattlePlaybackStep::SlowMotionWait));
        CHECK_FALSE(pacing.active());
        CHECK(pacing.advance() == BattlePlaybackStep::AdvanceCombat);
    }
}

TEST_CASE("BattlePlaybackPacing_ASecondHitStopRestartsItsOwnSlowMotionInterval", "[battle][playback_pacing]")
{
    BattlePlaybackPacing pacing;
    pacing.startHitStop(0, 10);
    CHECK(pacing.advance() == BattlePlaybackStep::SlowMotionWait);
    CHECK(pacing.advance() == BattlePlaybackStep::SlowMotionWait);

    pacing.startHitStop(2, 1);
    CHECK(pacing.advance() == BattlePlaybackStep::HitStop);
    CHECK(pacing.advance() == BattlePlaybackStep::HitStop);
    for (int update = 0; update < 3; ++update)
        CHECK(pacing.advance() == BattlePlaybackStep::SlowMotionWait);
    CHECK(pacing.advance() == BattlePlaybackStep::AdvanceCombat);
    CHECK_FALSE(pacing.active());
    CHECK(pacing.advance() == BattlePlaybackStep::AdvanceCombat);
}

TEST_CASE("BattlePlaybackPacing_ClearingForSurrenderOrANewBattleResumesImmediately", "[battle][playback_pacing]")
{
    BattlePlaybackPacing pacing;
    pacing.startHitStop(60, 30);
    pacing = {};
    CHECK_FALSE(pacing.active());
    CHECK(pacing.advance() == BattlePlaybackStep::AdvanceCombat);

    pacing.startHitStop(2, 0);
    CHECK(pacing.advance() == BattlePlaybackStep::HitStop);
    CHECK(pacing.advance() == BattlePlaybackStep::HitStop);
    CHECK_FALSE(pacing.active());
    CHECK(pacing.advance() == BattlePlaybackStep::AdvanceCombat);
}

TEST_CASE("BattleSceneFrameApplier_DoesNotOwnBattleReportMutation", "[battle][scene_frame_applier]")
{
    ApplierFixture fixture;
    BattlePresentationFrame frame;
    frame.logEvents = {
        { BattleLogEventType::Damage, 221, 0, 1, 152, BattleLogCategory::Status, BattleLogPerspective::Targeted, {}, "六脈神劍" },
        { BattleLogEventType::UnitDied, 221, 0, 1 },
        { BattleLogEventType::BattleEnded, 221, -1, -1, 0 },
    };
    fixture.applyFrame(frame);

    CHECK(fixture.attackEffects.size() == 1);
    CHECK(fixture.hurtFlashTimers.at(1) == 4);
}

TEST_CASE("BattleSceneFrameApplier_CoalescesDamageSceneEffectsPerDamagedUnitPerFrame", "[battle][scene_frame_applier]")
{
    ApplierFixture fixture;
    BattlePresentationFrame frame;
    frame.logEvents = {
        { BattleLogEventType::Damage, 90, 0, 1, 4 },
        { BattleLogEventType::Damage, 90, 0, 1, 3 },
    };

    fixture.applyFrame(frame);

    REQUIRE(fixture.hurtFlashTimers.size() == 1);
    CHECK(fixture.hurtFlashTimers.at(1) == 4);
    REQUIRE(fixture.attackEffects.size() == 1);
    CHECK(fixture.attackEffects[0].FollowUnitId == -1);
    CHECK(fixture.attackEffects[0].TargetUnitId == 1);
    const auto& effect = fixture.attackEffects[0];
    REQUIRE(effect.WugongVfx);
    CHECK(effect.WugongPhase == BattleVfxPhase::Impact);
    CHECK_FALSE(effect.CommonVfx);
}

TEST_CASE("BattleSceneFrameApplier_AppliesUnitDeathCameraFreezeSlowShakeAndBattleEndState", "[battle][scene_frame_applier]")
{
    ApplierFixture fixture;
    BattlePresentationFrame frame;
    frame.gameplayEvents = {
        { BattleGameplayEventType::UnitDied, 100, 0, 1 },
        { BattleGameplayEventType::BattleEnded, 100, -1, -1, 0 },
    };

    fixture.applyFrame(frame);

    CHECK(fixture.battleResult == 0);
    CHECK(fixture.playbackPacing.frozen());
    CHECK(fixture.playbackPacing.slowMotionActive());
    CHECK(fixture.cameraShakeUpdatesRemaining == 6);
    CHECK(fixture.camera.closeUpFrames() == 30);

    for (int update = 0; update < 4; ++update)
        CHECK(fixture.playbackPacing.advance() == BattlePlaybackStep::HitStop);
    for (int update = 1; update <= 48; ++update)
        CHECK(fixture.playbackPacing.advance() == (update % 2 == 0
            ? BattlePlaybackStep::AdvanceCombat : BattlePlaybackStep::SlowMotionWait));
    REQUIRE(fixture.playbackPacing.active());
    for (int update = 0; update < 12; ++update)
        CHECK(fixture.playbackPacing.advance() == BattlePlaybackStep::HitStop);
    CHECK_FALSE(fixture.playbackPacing.active());
}

TEST_CASE("switching to free camera clears an active death zoom and suppresses later death focus",
          "[battle][scene_frame_applier][camera]")
{
    ApplierFixture fixture;
    BattlePresentationFrame frame;
    frame.gameplayEvents = {{BattleGameplayEventType::UnitDied, 100, 0, 1}};
    fixture.applyFrame(frame);
    REQUIRE(fixture.camera.closeUpActive());

    fixture.camera.reset(fixture.cameraPosition);
    fixture.manualCameraEnabled = true;
    CHECK_FALSE(fixture.camera.closeUpActive());
    CHECK(fixture.camera.closeUpTotalFrames() == 0);
    fixture.applyFrame(frame);
    CHECK_FALSE(fixture.camera.closeUpActive());
    CHECK(fixture.playbackPacing.slowMotionActive());
}

TEST_CASE("BattleSceneFrameApplier_AppliesProjectileVisualEventsToSceneAttackEffects", "[battle][scene_frame_applier]")
{
    ApplierFixture fixture;
    BattlePresentationFrame frame;
    BattleVisualEvent spawned;
    spawned.type = BattleVisualEventType::ProjectileSpawned;
    spawned.sourceUnitId = 0;
    spawned.targetUnitId = 1;
    spawned.effectId = 10;
    spawned.position = { 10.0f, 12.0f, 0.0f };
    spawned.velocity = { 2.0f, 0.0f, 0.0f };
    spawned.durationFrames = 30;
    spawned.visualEffectId = KysChess::EFT_DEFAULT_WUGONG;
    spawned.through = true;
    frame.visualEvents.push_back(spawned);

    BattleVisualEvent moved = spawned;
    moved.type = BattleVisualEventType::ProjectileMoved;
    moved.position = { 12.0f, 12.0f, 0.0f };
    moved.durationFrames = 40;
    frame.visualEvents.push_back(moved);

    BattleVisualEvent hit = moved;
    hit.type = BattleVisualEventType::ProjectileHit;
    hit.through = false;
    frame.visualEvents.push_back(hit);

    fixture.applyFrame(frame);

    REQUIRE(fixture.attackEffects.size() == 2);
    const auto& effect = fixture.attackEffects.front();
    CHECK(effect.VisualAttackId == 10);
    CHECK(effect.VisualTeam == 0);
    CHECK(effect.Pos.x == 12.0f);
    CHECK(effect.Velocity.x == 2.0f);
    CHECK(effect.TotalFrame == 40);
    CHECK(effect.Frame == 37);
    CHECK(effect.Tint.r == 255);
    CHECK(effect.Tint.g == 255);
    CHECK(effect.Tint.b == 255);
    const auto& contact = fixture.attackEffects.back();
    REQUIRE(contact.WugongVfx.has_value());
    CHECK(contact.WugongPhase == BattleVfxPhase::Impact);
    CHECK(contact.FollowUnitId == -1);
    CHECK(contact.ImpactFrames == BattleImpactLightFrames);
}

TEST_CASE("Semantic feedback merges repeats and keeps simultaneous healing independent", "[battle][scene_frame_applier][effect_cue]")
{
    BattleStatusVfx feedback;
    BattleStatusVfxUnit unit;
    unit.unitId = 1;
    const std::array units{unit};
    BattleVisualEvent cue;
    cue.type = BattleVisualEventType::RoleEffect;
    cue.targetUnitId = 1;
    cue.effectId = KysChess::EFT_CUE_POSITIVE;
    const std::array repeated{cue, cue};
    feedback.synchronize(0, units, {}, repeated);
    REQUIRE(feedback.sprites(1).size() == 1);
    feedback.synchronize(9, units, {}, repeated);
    CHECK(feedback.sprites(1).front().frame == 9);

    cue.effectId = KysChess::EFT_HEAL;
    const std::array healing{cue};
    feedback.synchronize(10, units, {}, healing);
    REQUIRE(feedback.sprites(1).size() == 2);
    CHECK(feedback.sprites(1).front().frame == 10);
    CHECK(feedback.sprites(1).back().clip == BattleCommonVfx::CueHeal);
    CHECK(feedback.sprites(1).back().alpha == 1);
    feedback.synchronize(10, units, {}, healing);
    CHECK(feedback.sprites(1).back().frame == 0);
    feedback.synchronize(34, units, {}, {});
    CHECK(feedback.sprites(1).empty());
}

TEST_CASE("Death keeps fixed contacts and removes attached cues and hurt flashes", "[battle][scene_frame_applier]")
{
    ApplierFixture fixture;
    BattleAttackEffect cue;
    cue.FollowUnitId = 1;
    cue.VisualEffectId = KysChess::EFT_CUE_POSITIVE;
    cue.TotalFrame = 24;
    fixture.attackEffects.push_back(cue);
    cue.FollowUnitId = 0;
    fixture.attackEffects.push_back(cue);
    BattleAttackEffect contact;
    contact.TargetUnitId = 1;
    contact.Pos = {100, 0};
    contact.WugongVfx = battleWugongVfxProfile(KysChess::EFT_MERIDIAN_PROJECTILE);
    contact.WugongPhase = BattleVfxPhase::Impact;
    fixture.attackEffects.push_back(contact);
    BattleAttackEffect block;
    block.FollowUnitId = 1;
    block.VisualEffectId = KysChess::EFT_BLOCK;
    fixture.attackEffects.push_back(block);
    fixture.hurtFlashTimers[1] = 15;
    BattlePresentationFrame frame;
    frame.gameplayEvents.push_back({.type = BattleGameplayEventType::UnitDied, .targetUnitId = 1});
    BattleVisualEvent lateCue;
    lateCue.type = BattleVisualEventType::RoleEffect;
    lateCue.targetUnitId = 1;
    lateCue.effectId = KysChess::EFT_CUE_CLEANSE;
    lateCue.roleEffectType = BattleRoleEffectType::StatusCue;
    frame.visualEvents.push_back(lateCue);
    fixture.applyFrame(frame);
    REQUIRE(fixture.attackEffects.size() == 2);
    CHECK(fixture.attackEffects[0].FollowUnitId == 0);
    CHECK(fixture.attackEffects[1].FollowUnitId == -1);
    CHECK(fixture.attackEffects[1].TargetUnitId == 1);
    CHECK(fixture.attackEffects[1].Pos.x == 100);
    CHECK_FALSE(fixture.hurtFlashTimers.contains(1));
}

TEST_CASE("Immediate contact preserves the opening of a melee strike or conduction link", "[battle][scene_frame_applier]")
{
    for (bool melee : {true, false})
    {
        ApplierFixture fixture;
        BattleVisualEvent attack;
        attack.effectId = 42;
        attack.sourceUnitId = 0;
        attack.targetUnitId = 1;
        attack.skillId = 28;
        attack.visualEffectId = 338;
        attack.position = attack.travelTarget = {180, 120};
        attack.travelOrigin = {80, 100};
        attack.durationFrames = melee ? 30 : 2;
        attack.attackForm = melee ? BattleAttackForm::Melee : BattleAttackForm::Chain;
        BattlePresentationFrame frame;
        for (const auto type : {BattleVisualEventType::ProjectileSpawned, BattleVisualEventType::ProjectileHit,
            BattleVisualEventType::ProjectileExpired})
        {
            attack.type = type;
            frame.visualEvents.push_back(attack);
        }
        fixture.applyFrame(frame);
        const auto effect = std::ranges::find(fixture.attackEffects, attack.effectId, &BattleAttackEffect::VisualAttackId);
        REQUIRE(effect != fixture.attackEffects.end());
        CHECK(effect->Frame == 0);
        CHECK(effect->TotalFrame == (melee ? BattleMeleeStrikeFrames : BattleConductionFadeFrames));
        CHECK(battleAttackRenderAlpha(*effect) == 255);
        if (melee)
        {
            CHECK(battleAttackSpriteSamples(*effect, effect->Pos).back().position.x == attack.position.x);
            std::vector<BattleFogLight> lights;
            appendBattleAttackLights(lights, *effect, effect->Pos);
            REQUIRE_FALSE(lights.empty());
            CHECK(lights.front().position.x == attack.position.x);
            effect->ImpactFrames = 0;
            CHECK(battleAttackSpriteSamples(*effect, effect->Pos).back().position.x == effect->LaunchMuzzle.x);
            effect->Frame = 2;
            const auto halfway = battleAttackSpriteSamples(*effect, effect->Pos).back().position;
            CHECK(halfway.x == std::lerp(effect->LaunchMuzzle.x, effect->Pos.x, .5f));
            lights.clear();
            appendBattleAttackLights(lights, *effect, effect->Pos);
            REQUIRE_FALSE(lights.empty());
            CHECK(lights.front().position.x == halfway.x);
            effect->Frame = 4;
            CHECK(battleAttackSpriteSamples(*effect, effect->Pos).back().position.x == attack.position.x);
        }
        else
        {
            CHECK(effect->TravelOrigin.x == attack.travelOrigin.x);
            CHECK(effect->TravelTarget.x == attack.travelTarget.x);
        }
    }
}

TEST_CASE("A chain carries its own final contact and never lights a cancelled hop", "[battle][scene_frame_applier][vfx]")
{
    ApplierFixture fixture;
    auto profile = battleWugongVfxProfile(KysChess::EFT_THUNDER_SWORD).value();
    profile.link = BattleVfxClip{52, 1};
    profile.spark = BattleVfxClip{53, 1};
    registerBattleVfxProfile(profile);
    BattleVisualEvent hop;
    hop.effectId = 40;
    hop.sourceUnitId = 0;
    hop.targetUnitId = 1;
    hop.attackForm = BattleAttackForm::Chain;
    hop.visualEffectId = profile.id;
    hop.durationFrames = BattleChainTravelFrames;
    hop.travelTarget = {100, 0};
    hop.position = {50, 0};
    hop.type = BattleVisualEventType::ProjectileMoved;
    BattlePresentationFrame frame;
    frame.visualEvents.push_back(hop);
    fixture.applyFrame(frame);
    SECTION("The winning hit stays visible for its contact frames")
    {
        hop.type = BattleVisualEventType::ProjectileHit;
        hop.position = hop.travelTarget;
        frame.visualEvents = {hop};
        frame.gameplayEvents.push_back({BattleGameplayEventType::BattleEnded, 100, -1, -1, 0});
        fixture.applyFrame(frame);
        REQUIRE(fixture.attackEffects.size() == 1);
        const auto& effect = fixture.attackEffects.front();
        CHECK(isBattleConductionLink(effect));
        CHECK(battleConductionPath(effect).head == 1);
        CHECK(effect.ImpactFrames == BattleImpactLightFrames);
        for (int i = 0; i < BattleConductionFadeFrames; ++i)
            advanceBattlePresentationEffects(fixture.attackEffects, true);
        CHECK(fixture.attackEffects.empty());
    }
    SECTION("Interception extinguishes the moving light and preserves the dissipate sprite")
    {
        hop.type = BattleVisualEventType::ProjectileCleared;
        frame.visualEvents = {hop};
        fixture.applyFrame(frame);
        REQUIRE(fixture.attackEffects.size() == 2);
        std::vector<BattleFogLight> lights;
        appendBattleAttackLights(lights, fixture.attackEffects.front(), hop.position);
        CHECK(lights.empty());
        CHECK(fixture.attackEffects.back().WugongPhase == BattleVfxPhase::Dissipate);
        CHECK(battleAttackRenderAlpha(fixture.attackEffects.back()) > 0);
    }
}

TEST_CASE("Only the first chain link releases from the caster", "[battle][scene_frame_applier][vfx]")
{
    ApplierFixture fixture;
    BattleVisualEvent spawn;
    spawn.type = BattleVisualEventType::ProjectileSpawned;
    spawn.sourceUnitId = 0;
    spawn.targetUnitId = 1;
    spawn.effectId = 40;
    spawn.skillId = 28;
    spawn.visualEffectId = KysChess::EFT_THUNDER_SWORD;
    spawn.attackForm = BattleAttackForm::Chain;
    spawn.durationFrames = 2;
    spawn.travelOrigin = {72, 0};
    spawn.travelTarget = {180, 0};
    spawn.velocity = {54, 0};
    BattlePresentationFrame frame;
    frame.visualEvents.push_back(spawn);
    fixture.applyFrame(frame);
    REQUIRE(fixture.attackEffects.size() == 2);
    CHECK(fixture.attackEffects.front().HasLaunchPose);
    CHECK(fixture.attackEffects.back().WugongPhase == BattleVfxPhase::Cast);
    advanceBattlePresentationEffects(fixture.attackEffects, true);
    advanceBattlePresentationEffects(fixture.attackEffects, true);

    auto& hop = frame.visualEvents.front();
    hop.bounceSpawn = true;
    hop.effectId++;
    hop.travelOrigin = spawn.travelTarget;
    hop.travelTarget = {288, 0};
    fixture.applyFrame(frame);
    REQUIRE(fixture.attackEffects.size() == 3);
    const auto& next = fixture.attackEffects.back();
    CHECK(next.WugongPhase == BattleVfxPhase::Flight);
    CHECK_FALSE(next.HasLaunchPose);
    CHECK(battleConductionPath(next).from.x == spawn.travelTarget.x);
}

TEST_CASE("Trial attacks use modern projectiles and independent contact glints", "[battle][scene_frame_applier]")
{
    for (const int skillId : {17, 49, 22})
    {
        CAPTURE(skillId);
        ApplierFixture fixture;
        BattleVisualEvent event;
        event.type = BattleVisualEventType::ProjectileSpawned;
        event.effectId = 10;
        event.sourceUnitId = 0;
        event.targetUnitId = 1;
        event.skillId = skillId;
        event.visualEffectId = skillId == 22 ? KysChess::EFT_PALM_PROJECTILE
            : skillId == 17 ? KysChess::EFT_QI_PROJECTILE : KysChess::EFT_MERIDIAN_PROJECTILE;
        event.position = {40, 0};
        event.velocity = {10, 2};
        event.durationFrames = 60;
        event.through = true;
        BattlePresentationFrame frame;
        frame.visualEvents = {event};
        fixture.applyFrame(frame);
        REQUIRE(fixture.attackEffects.size() == 2);
        const int expectedId = skillId == 22 ? KysChess::EFT_PALM_PROJECTILE
            : skillId == 49 ? KysChess::EFT_MERIDIAN_PROJECTILE : KysChess::EFT_QI_PROJECTILE;
        CHECK(fixture.attackEffects.front().VisualEffectId == expectedId);
        CHECK_FALSE(fixture.attackEffects.front().CommonVfx);
        CHECK(fixture.attackEffects.back().FollowUnitId == 0);
        CHECK(fixture.attackEffects.back().VisualEffectId == expectedId);
        CHECK(fixture.attackEffects.back().WugongPhase == BattleVfxPhase::Cast);

        event.type = BattleVisualEventType::ProjectileHit;
        frame.visualEvents = {event};
        frame.logEvents = {{BattleLogEventType::Damage, 1, 0, 1, 10}};
        fixture.applyFrame(frame);
        // 命中不疊加舊隨機爆發，也不消耗貫穿彈體。
        REQUIRE(fixture.attackEffects.size() == 3);
        CHECK(fixture.attackEffects.front().Frame == 0);
        const auto& impact = fixture.attackEffects.back();
        CHECK_FALSE(impact.CommonVfx);
        CHECK(impact.VisualEffectId == expectedId);
        CHECK(impact.WugongPhase == BattleVfxPhase::Impact);
        CHECK(impact.TotalFrame == 8);
        CHECK(impact.FollowUnitId == -1);
        CHECK(impact.VisualAttackId == -1);
        CHECK(impact.VisualTeam == 0);
        const auto hitPosition = event.position;
        CHECK(impact.Pos.x == hitPosition.x);
        CHECK(impact.RenderDirection.x == 10);
        CHECK(impact.Tint.a == 255);
        CHECK(fixture.attackEffects.front().ImpactFrames == BattleImpactLightFrames);

        event.type = BattleVisualEventType::ProjectileMoved;
        event.position = {150, 20};
        frame.visualEvents = {event};
        frame.logEvents.clear();
        fixture.applyFrame(frame);
        CHECK(fixture.attackEffects.front().Pos.x == 150);
        CHECK(impact.Pos.x == hitPosition.x);
        advanceBattlePresentationEffects(fixture.attackEffects, false);
        CHECK(impact.Frame == 0);
        for (int i = 0; i < 8; ++i) advanceBattlePresentationEffects(fixture.attackEffects, true);
        REQUIRE(fixture.attackEffects.size() == 1);
        CHECK(fixture.attackEffects.front().VisualAttackId == 10);
    }
}

TEST_CASE("A piercing tip, contact flash and light coincide on either half of a double-speed tick", "[battle][scene_frame_applier]")
{
    for (bool firstStep : {true, false})
    {
        ApplierFixture fixture;
        BattleVisualEvent event;
        event.sourceUnitId = 0;
        event.targetUnitId = 1;
        event.effectId = 42;
        event.visualEffectId = KysChess::EFT_MERIDIAN_PROJECTILE;
        event.velocity = {24, 0};
        event.durationFrames = 20;
        event.through = true;
        event.type = BattleVisualEventType::ProjectileHit;
        event.position = {81, 15};
        BattlePresentationFrame frame;
        frame.visualEvents = {event};
        fixture.applyFrame(frame);
        REQUIRE(fixture.attackEffects.size() == 2);
        event.type = BattleVisualEventType::ProjectileMoved;
        event.position = {120, 15};
        frame.visualEvents = {event};
        if (firstStep)
        {
            advanceBattlePresentationEffects(fixture.attackEffects, true, true);
            fixture.applyFrame(frame);
        }
        const auto& shot = fixture.attackEffects.front();
        const auto& burst = fixture.attackEffects.back();
        CHECK(shot.Pos.x == 81);
        CHECK(burst.Pos.x == shot.Pos.x);
        CHECK(burst.Pos.y == shot.Pos.y);
        std::vector<BattleFogLight> lights;
        appendBattleAttackLights(lights, burst, burst.Pos);
        REQUIRE_FALSE(lights.empty());
        CHECK(lights.front().position.x == shot.Pos.x);
        advanceBattlePresentationEffects(fixture.attackEffects, true);
        fixture.applyFrame(frame);
        CHECK(shot.Pos.x == 120);
        CHECK(burst.Pos.x == 81);
    }
}

TEST_CASE("Inventory projectiles keep their family through piercing contact and path clearing", "[battle][scene_frame_applier]")
{
    ApplierFixture fixture;
    BattleVisualEvent event;
    event.sourceUnitId = 0;
    event.targetUnitId = 1;
    event.skillId = 40;
    event.skillMagicType = 2;
    event.visualEffectId = 261;
    event.velocity = {10, 2};
    event.position = {40, 0};
    event.durationFrames = 60;
    event.through = true;
    const auto apply = [&] {
        BattlePresentationFrame frame;
        frame.visualEvents = {event};
        fixture.applyFrame(frame);
    };
    event.type = BattleVisualEventType::RoleEffect;
    event.targetUnitId = 0;
    apply();
    REQUIRE(fixture.attackEffects.size() == 1);
    REQUIRE(fixture.attackEffects.front().WugongVfx);
    CHECK(fixture.attackEffects.front().WugongPhase == BattleVfxPhase::Cast);
    CHECK(fixture.attackEffects.front().TotalFrame == 10);

    event.type = BattleVisualEventType::ProjectileSpawned;
    event.targetUnitId = 1;
    event.effectId = 42;
    apply();
    REQUIRE(fixture.attackEffects.size() == 2);
    const auto& projectile = fixture.attackEffects[1];
    REQUIRE(projectile.WugongVfx);
    CHECK(projectile.WugongVfx->id == 261);
    CHECK_FALSE(projectile.CommonVfx);
    CHECK(projectile.HasLaunchPose);

    event.type = BattleVisualEventType::ProjectileHit;
    apply();
    REQUIRE(fixture.attackEffects.size() == 3);
    const auto& contact = fixture.attackEffects.back();
    REQUIRE(contact.WugongVfx);
    CHECK(contact.WugongPhase == BattleVfxPhase::Impact);
    CHECK(contact.Through == 1);
    CHECK(contact.FollowUnitId == -1);
    CHECK_FALSE(contact.CommonVfx);
    CHECK(projectile.Frame == 0);
    CHECK(projectile.TotalFrame == 60);

    event.type = BattleVisualEventType::ProjectileCleared;
    apply();
    REQUIRE(fixture.attackEffects.size() == 4);
    const auto& dissipate = fixture.attackEffects.back();
    CHECK(dissipate.WugongPhase == BattleVfxPhase::Dissipate);
    CHECK(dissipate.VisualAttackId == -1);
    CHECK_FALSE(dissipate.HasLaunchPose);
    CHECK(dissipate.Trail.empty());
    for (int i = 0; i < 20; ++i) advanceBattlePresentationEffects(fixture.attackEffects, true);
    CHECK(fixture.attackEffects.empty());
}

TEST_CASE("Direct area damage uses contact art while ongoing damage stays quiet", "[battle][scene_frame_applier]")
{
    for (const auto kind : {BattleDamageKind::Pure, BattleDamageKind::Poison, BattleDamageKind::Bleed})
    {
        ApplierFixture fixture;
        BattleLogEvent damage;
        damage.type = BattleLogEventType::Damage;
        damage.sourceUnitId = 0;
        damage.targetUnitId = 1;
        damage.amount = 25;
        damage.skillId = 103;
        damage.visualEffectId = 289;
        damage.damageKind = kind;
        BattlePresentationFrame frame;
        frame.logEvents = {damage, damage};
        fixture.applyFrame(frame);
        if (kind == BattleDamageKind::Pure)
        {
            REQUIRE(fixture.attackEffects.size() == 1);
            const auto& hit = fixture.attackEffects.front();
            REQUIRE(hit.WugongVfx);
            CHECK(hit.WugongVfx->id == 289);
            CHECK(hit.WugongPhase == BattleVfxPhase::Impact);
            CHECK(hit.FollowUnitId == -1);
            CHECK(hit.ImpactFrames > 0);
        }
        else CHECK(fixture.attackEffects.empty());
    }
}

TEST_CASE("Secondary projectiles and melee contacts choose generated art for their delivery", "[battle][scene_frame_applier]")
{
    for (const bool melee : {false, true})
    {
        ApplierFixture fixture;
        BattleVisualEvent event;
        event.type = BattleVisualEventType::ProjectileSpawned;
        event.sourceUnitId = 0;
        event.targetUnitId = 1;
        event.effectId = 50;
        event.skillId = -1;
        event.visualEffectId = KysChess::EFT_SHIELD_BLAST;
        event.velocity = {10, 0};
        event.durationFrames = 60;
        event.attackForm = melee ? BattleAttackForm::Melee : BattleAttackForm::Ranged;
        BattlePresentationFrame frame;
        frame.visualEvents = {event};
        fixture.applyFrame(frame);
        REQUIRE(fixture.attackEffects.size() == 1);
        const auto& flight = fixture.attackEffects.front();
        REQUIRE(flight.WugongVfx);
        CHECK(flight.WugongVfx->id == KysChess::EFT_SHIELD_BLAST_VFX);
        CHECK(flight.WugongPhase == (melee ? BattleVfxPhase::Strike : BattleVfxPhase::Flight));
        CHECK(flight.HasLaunchPose == !melee);
        event.type = BattleVisualEventType::ProjectileHit;
        frame.visualEvents = {event};
        fixture.applyFrame(frame);
        REQUIRE(fixture.attackEffects.size() == 2);
        CHECK(fixture.attackEffects.back().WugongPhase == BattleVfxPhase::Impact);
        CHECK(fixture.attackEffects.back().FollowUnitId == -1);
    }
}

TEST_CASE("Path clearing dissipates only the projectile that was cleared", "[battle][scene_frame_applier]")
{
    ApplierFixture fixture;
    BattleVisualEvent event;
    event.type = BattleVisualEventType::ProjectileSpawned;
    event.sourceUnitId = 0;
    event.targetUnitId = 1;
    event.skillId = 40;
    event.skillMagicType = 2;
    event.visualEffectId = 261;
    event.durationFrames = 60;
    event.velocity = {10, 0};
    event.effectId = 50;
    BattlePresentationFrame frame;
    frame.visualEvents = {event};
    event.effectId = 51;
    frame.visualEvents.push_back(event);
    fixture.applyFrame(frame);
    event.type = BattleVisualEventType::ProjectileCleared;
    frame.visualEvents = {event};
    fixture.applyFrame(frame);
    REQUIRE(fixture.attackEffects.size() == 4);
    CHECK(fixture.attackEffects[0].Frame == 0);
    CHECK(fixture.attackEffects[0].TotalFrame == 60);
    CHECK(fixture.attackEffects[0].WugongPhase == BattleVfxPhase::Flight);
    CHECK(fixture.attackEffects.back().WugongPhase == BattleVfxPhase::Dissipate);
}

TEST_CASE("A volley shares one contact flash without consuming its piercing projectiles", "[battle][scene_frame_applier]")
{
    ApplierFixture fixture;
    BattlePresentationFrame frame;
    for (int i = 0; i < 6; ++i)
    {
        BattleVisualEvent hit;
        hit.type = BattleVisualEventType::ProjectileHit;
        hit.effectId = 100 + i;
        hit.sourceUnitId = 0;
        hit.targetUnitId = 1;
        hit.skillId = 49;
        hit.visualEffectId = KysChess::EFT_MERIDIAN_PROJECTILE;
        hit.durationFrames = 60;
        hit.through = true;
        frame.visualEvents.push_back(hit);
    }
    fixture.applyFrame(frame);
    CHECK(std::ranges::count_if(fixture.attackEffects, [](const auto& effect)
        { return effect.VisualAttackId >= 100 && effect.Frame == 0; }) == 6);
    CHECK(std::ranges::count_if(fixture.attackEffects, [](const auto& effect)
        { return effect.TargetUnitId == 1 && effect.FollowUnitId == -1
            && effect.WugongPhase == BattleVfxPhase::Impact; }) == 1);
}

TEST_CASE("Ranged contact plays the packed sequence and a later hit replaces its tail", "[battle][scene_frame_applier]")
{
    ApplierFixture fixture;
    BattleVisualEvent hit;
    hit.type = BattleVisualEventType::ProjectileHit;
    hit.sourceUnitId = 0;
    hit.targetUnitId = 1;
    hit.effectId = 60;
    hit.visualEffectId = 301;
    hit.durationFrames = 30;
    BattlePresentationFrame frame;
    frame.visualEvents = {hit};
    fixture.applyFrame(frame);
    REQUIRE(fixture.attackEffects.back().WugongPhase == BattleVfxPhase::Impact);
    CHECK(fixture.attackEffects.back().TotalFrame == 16);
    for (int i = 0; i < 9; ++i) advanceBattlePresentationEffects(fixture.attackEffects, true);
    hit.effectId++;
    frame.visualEvents = {hit};
    fixture.applyFrame(frame);
    const auto isContact = [](const auto& effect) {
        return effect.WugongPhase == BattleVfxPhase::Impact;
    };
    REQUIRE(std::ranges::count_if(fixture.attackEffects, isContact) == 1);
    CHECK(std::ranges::find_if(fixture.attackEffects, isContact)->Frame == 0);
}

TEST_CASE("Trial caster cues replace legacy columns and clouds without looping", "[battle][scene_frame_applier]")
{
    for (const int skillId : {17, 49, 22})
    {
        CAPTURE(skillId);
        ApplierFixture fixture;
        BattleVisualEvent cast;
        cast.type = BattleVisualEventType::RoleEffect;
        cast.sourceUnitId = 0;
        cast.targetUnitId = 0;
        cast.skillId = skillId;
        cast.effectId = skillId == 22 ? KysChess::EFT_PALM_PROJECTILE
            : skillId == 17 ? KysChess::EFT_QI_PROJECTILE : KysChess::EFT_MERIDIAN_PROJECTILE;
        cast.visualEffectId = cast.effectId;
        cast.velocity = {0, -1};
        cast.durationFrames = 25;
        BattlePresentationFrame frame;
        frame.visualEvents = {cast};
        fixture.applyFrame(frame);
        REQUIRE(fixture.attackEffects.size() == 1);
        const auto& effect = fixture.attackEffects.front();
        CHECK_FALSE(effect.CommonVfx);
        CHECK(effect.VisualEffectId == (skillId == 22 ? KysChess::EFT_PALM_PROJECTILE
            : skillId == 49 ? KysChess::EFT_MERIDIAN_PROJECTILE : KysChess::EFT_QI_PROJECTILE));
        CHECK(effect.WugongPhase == BattleVfxPhase::Cast);
        CHECK(effect.TotalFrame == 6);
        CHECK(effect.FollowUnitId == 0);
        CHECK(effect.Pos.y == -40);
        CHECK(effect.Pos.z == 0);
        CHECK(effect.RenderDirection.y == -1);
        const auto samples = battleAttackSpriteSamples(effect, effect.Pos);
        REQUIRE(samples.size() == 1);
        CHECK(samples.front().position.z == 78);
        for (int i = 0; i < 6; ++i) advanceBattlePresentationEffects(fixture.attackEffects, true);
        CHECK(fixture.attackEffects.empty());
    }
}

TEST_CASE("Stationary palm attacks retain the caster facing", "[battle][scene_frame_applier]")
{
    ApplierFixture fixture;
    BattleVisualEvent event;
    event.type = BattleVisualEventType::ProjectileSpawned;
    event.sourceUnitId = 0;
    event.targetUnitId = 1;
    event.effectId = 10;
    event.skillId = 22;
    event.visualEffectId = KysChess::EFT_PALM_PROJECTILE;
    event.position = {100, 0};
    BattlePresentationFrame frame;
    frame.visualEvents = {event};
    fixture.applyFrame(frame);
    REQUIRE(fixture.attackEffects.size() == 2);
    CHECK(fixture.attackEffects.front().RenderDirection.x
        == fixture.fixture.store.requireRuntimeUnit(0).motion.facing.x);
}

TEST_CASE("Other inventory skills replace legacy EFT and random blood with their family contact", "[battle][scene_frame_applier]")
{
    ApplierFixture fixture;
    BattleVisualEvent event;
    event.type = BattleVisualEventType::ProjectileHit;
    event.effectId = 10;
    event.sourceUnitId = 0;
    event.targetUnitId = 1;
    event.skillId = 119;
    event.visualEffectId = 249;
    event.durationFrames = 60;
    BattlePresentationFrame frame;
    frame.visualEvents = {event};
    frame.logEvents = {{BattleLogEventType::Damage, 1, 0, 1, 10}};
    fixture.applyFrame(frame);
    REQUIRE(fixture.attackEffects.size() == 2);
    const auto& projectile = fixture.attackEffects.front();
    REQUIRE(projectile.WugongVfx);
    CHECK(projectile.FollowUnitId == -1);
    CHECK_FALSE(projectile.CommonVfx);
    CHECK(projectile.Frame == 57);
    const auto& contact = fixture.attackEffects.back();
    REQUIRE(contact.WugongVfx);
    CHECK(contact.WugongVfx->id == 249);
    CHECK(contact.WugongPhase == BattleVfxPhase::Impact);
    CHECK(contact.FollowUnitId == -1);
    CHECK_FALSE(contact.CommonVfx);
    CHECK(contact.Frame == 0);
}

TEST_CASE("BattleSceneFrameApplier_DelegatesFeedbackAndPreservesBlockAndMiss", "[battle][scene_frame_applier][effect_cue]")
{
    for (const int id : {0, 216, 217, 218, 219, 220})
    {
        ApplierFixture fixture;
        BattleVisualEvent cue;
        cue.type = BattleVisualEventType::RoleEffect;
        cue.targetUnitId = 1;
        cue.effectId = id;
        BattlePresentationFrame frame;
        frame.visualEvents = {cue, cue};
        fixture.applyFrame(frame);
        CHECK(fixture.attackEffects.empty());
        BattleStatusVfx feedback;
        BattleStatusVfxUnit unit;
        unit.unitId = 1;
        const std::array units{unit};
        feedback.synchronize(0, units, {}, frame.visualEvents);
        REQUIRE(feedback.sprites(1).size() == 1);
        CHECK(feedback.sprites(1).front().clip == *battleCommonVfxForEft(id));
        CHECK(feedback.sprites(1).front().alpha == 1);
    }
    for (const int id : {KysChess::EFT_BLOCK, KysChess::EFT_EVADE, KysChess::EFT_RESCUE_COUNTER, KysChess::EFT_FIVE_WHEEL, KysChess::EFT_POISON_SPREAD})
    {
        ApplierFixture fixture;
        BattleVisualEvent cue;
        cue.type = BattleVisualEventType::RoleEffect;
        cue.targetUnitId = 1;
        cue.effectId = id;
        BattlePresentationFrame frame;
        frame.visualEvents = {cue};
        fixture.applyFrame(frame);
        REQUIRE(fixture.attackEffects.size() == 1);
        CHECK(fixture.attackEffects.front().CommonVfx == battleCommonVfxForEft(id));
    }
}

TEST_CASE("Contact spawning never dereferences missing fallback package 241", "[battle][scene_frame_applier]")
{
    ApplierFixture fixture;
    clearBattleVfxCache();
    BattleVfxProfile custom;
    custom.id = 301;
    custom.cast = {0, 10};
    custom.flight = {10, 16};
    custom.impact = {26, 16};
    custom.dissipate = {42, 10};
    registerBattleVfxProfile(custom);

    BattleVisualEvent hit;
    hit.type = BattleVisualEventType::ProjectileHit;
    hit.sourceUnitId = 0;
    hit.targetUnitId = 1;
    hit.effectId = 80;
    hit.visualEffectId = 301;
    hit.durationFrames = 30;
    BattlePresentationFrame frame;
    frame.visualEvents = {hit};
    fixture.applyFrame(frame);
    REQUIRE(fixture.attackEffects.size() == 2);
    CHECK(fixture.attackEffects.back().VisualEffectId == 301);

    // Without 241 registered, an unmapped contact degrades cleanly instead of crashing.
    BattlePresentationFrame missingFallback;
    missingFallback.logEvents = {{BattleLogEventType::Damage, 90, 0, 1, 10}};
    fixture.applyFrame(missingFallback);
    CHECK(fixture.attackEffects.size() == 2);

    // Without common.zip registered, a common role effect is skipped rather than adopting archive-wide frame count.
    BattleVisualEvent blockCue;
    blockCue.type = BattleVisualEventType::RoleEffect;
    blockCue.targetUnitId = 1;
    blockCue.effectId = KysChess::EFT_BLOCK;
    BattlePresentationFrame missingCommon;
    missingCommon.visualEvents = {blockCue};
    fixture.applyFrame(missingCommon);
    CHECK(fixture.attackEffects.size() == 2);

    // A projectile referencing an unavailable common effect keeps its own duration instead of taking 402 frames.
    BattleVisualEvent rescueShot;
    rescueShot.type = BattleVisualEventType::ProjectileSpawned;
    rescueShot.sourceUnitId = 0;
    rescueShot.targetUnitId = 1;
    rescueShot.effectId = 81;
    rescueShot.visualEffectId = KysChess::EFT_RESCUE_COUNTER;
    rescueShot.durationFrames = 20;
    missingCommon.visualEvents = {rescueShot};
    fixture.applyFrame(missingCommon);
    REQUIRE(fixture.attackEffects.size() == 3);
    CHECK_FALSE(fixture.attackEffects.back().CommonVfx);
    CHECK(fixture.attackEffects.back().TotalFrame == 20);
}

TEST_CASE("BattleSceneFrameApplier_DelegatesSemanticCueAndAppliesAreaSnapshot", "[battle][scene_frame_applier][effect_cue][area]")
{
    ApplierFixture fixture;
    BattlePresentationFrame frame;
    frame.frame = 10;
    BattleVisualEvent cue;
    cue.type = BattleVisualEventType::RoleEffect;
    cue.targetUnitId = 1;
    cue.effectId = KysChess::EFT_CUE_POSITIVE;
    cue.color = { 112, 224, 255, 235 };
    cue.durationFrames = 15;
    frame.visualEvents.push_back(cue);
    frame.areas.push_back({
        .areaId = 7,
        .sourceUnitId = 0,
        .sourceTeam = 0,
        .center = { 90.0f, 120.0f, 0.0f },
        .radiusTiles = 6,
        .tileWidth = 36.0,
        .style = BattleAreaVisualStyle::Sand,
        .createdFrame = 10,
        .expiresFrameExclusive = 110,
    });

    fixture.applyFrame(frame);

    CHECK(fixture.attackEffects.empty());
    CHECK(fixture.areaEffects.frame == 10);
    REQUIRE(fixture.areaEffects.areas.size() == 1);
    CHECK(fixture.areaEffects.areas.front().areaId == 7);

    fixture.applyFrame(BattlePresentationFrame{});
    CHECK(fixture.areaEffects.areas.empty());
}

TEST_CASE("BattleSceneFrameApplier_KeepsLaterFireAreasOnSimulationTimeAfterDeathFreeze", "[battle][scene_frame_applier][area]")
{
    ApplierFixture fixture;
    BattlePresentationFrame frame;
    frame.frame = 46;
    frame.areas.push_back({
        .areaId = 1,
        .sourceUnitId = 0,
        .style = BattleAreaVisualStyle::Fire,
        .createdFrame = 40,
        .expiresFrameExclusive = 100,
        .pulseIntervalFrames = 20,
    });
    frame.gameplayEvents.push_back({.type = BattleGameplayEventType::UnitDied, .targetUnitId = 1});
    fixture.applyFrame(frame);
    REQUIRE(fixture.playbackPacing.frozen());
    REQUIRE(fixture.playbackPacing.slowMotionActive());

    // 死亡停格與慢動作期間，場景繼續更新，但區域快照仍停在最後的模擬幀。
    for (int update = 0; update < 5; ++update)
    {
        CHECK(fixture.playbackPacing.advance() == BattlePlaybackStep::HitStop);
        CHECK(fixture.areaEffects.frame == 46);
        CHECK(battleAreaVisualAlpha(fixture.areaEffects.areas.front(), fixture.areaEffects.frame) == 110);
    }
    frame.gameplayEvents.clear();
    for (int update = 0; update < 40; ++update)
    {
        if (fixture.playbackPacing.advance() == BattlePlaybackStep::AdvanceCombat)
        {
            ++frame.frame;
            fixture.applyFrame(frame);
        }
        CHECK(fixture.areaEffects.frame == frame.frame);
        CHECK(battleAreaVisualAlpha(fixture.areaEffects.areas.front(), fixture.areaEffects.frame) > 0);
    }
    CHECK(fixture.areaEffects.frame == 56);
    CHECK_FALSE(fixture.playbackPacing.active());

    frame.frame = 306;
    frame.gameplayEvents.clear();
    frame.areas.front().areaId = 2;
    frame.areas.front().createdFrame = 300;
    frame.areas.front().expiresFrameExclusive = 360;
    fixture.applyFrame(frame);

    REQUIRE(fixture.areaEffects.areas.size() == 1);
    CHECK(fixture.areaEffects.areas.front().areaId == 2);
    CHECK(fixture.areaEffects.frame == 306);
    CHECK(battleAreaVisualAlpha(fixture.areaEffects.areas.front(), fixture.areaEffects.frame) == 110);

    frame.frame = 360;
    frame.areas.clear();
    fixture.applyFrame(frame);
    CHECK(fixture.areaEffects.areas.empty());
}

TEST_CASE("BattleSceneFrameApplier_StoresRoleAttackEchoWithoutChangingRuntimeAnimation", "[battle][scene_frame_applier]")
{
    ApplierFixture fixture;
    fixture.fixture.store.setFightFrames(0, { 4, 5, 0, 7, 8 });
    const auto before = fixture.fixture.store.requireRuntimeUnit(0).animation;
    BattlePresentationFrame frame;
    BattleVisualEvent echo;
    echo.type = BattleVisualEventType::RoleAttackEcho;
    echo.sourceUnitId = 0;
    echo.targetUnitId = 1;
    echo.animationActType = 2;
    frame.visualEvents.push_back(echo);

    fixture.applyFrame(frame);

    REQUIRE(fixture.roleEchoEffects.size() == 1);
    CHECK(fixture.roleEchoEffects[0].SourceUnitId == 0);
    CHECK(fixture.roleEchoEffects[0].TargetUnitId == 1);
    CHECK(fixture.roleEchoEffects[0].ActType == 3);
    CHECK(fixture.roleEchoEffects[0].TotalFrame
        == fixture.fixture.store.requirePresentation(0).fightFrames[3]
        + BattleRoleEchoLingeringFrames);
    const auto after = fixture.fixture.store.requireRuntimeUnit(0).animation;
    CHECK(after.actType == before.actType);
    CHECK(after.actFrame == before.actFrame);
    CHECK(after.cooldown == before.cooldown);
}

TEST_CASE("BattleSceneFrameApplier_AppliesVisualImpactShakeSoundAndRumble", "[battle][scene_frame_applier]")
{
    ApplierFixture fixture;
    BattlePresentationFrame frame;
    BattleVisualEvent hit;
    hit.type = BattleVisualEventType::ProjectileHit;
    hit.targetUnitId = 1;
    hit.effectId = 10;
    hit.impactUnitShake = 7;
    hit.impactSceneShake = 9;
    hit.impactEffectSoundId = 33;
    hit.impactRumble = true;
    frame.visualEvents.push_back(hit);

    fixture.applyFrame(frame);

    CHECK(fixture.fixture.store.requirePresentation(1).shake == 7);
    CHECK(fixture.cameraShakeUpdatesRemaining == 9);
    REQUIRE(fixture.effects.effectSounds.size() == 1);
    CHECK(fixture.effects.effectSounds[0] == 33);
    REQUIRE(fixture.effects.rumbles.size() == 1);
    CHECK(fixture.effects.rumbles[0].lowFrequency == 100);
    CHECK(fixture.effects.rumbles[0].highFrequency == 100);
    CHECK(fixture.effects.rumbles[0].durationMs == 50);
}

TEST_CASE("BattleSceneFrameApplier_TargetedTextKeepsAWorldAnchorForBothViews", "[battle][scene_frame_applier]")
{
    ApplierFixture fixture;
    BattlePresentationFrame frame;
    BattleVisualEvent number;
    number.type = BattleVisualEventType::DamageNumber;
    number.targetUnitId = 1;
    number.amount = 50;
    number.textSize = 24;
    frame.visualEvents.push_back(number);

    fixture.applyFrame(frame);

    REQUIRE(fixture.textEffects.size() == 1);
    const auto& effect = fixture.textEffects.front();
    CHECK(effect.Text == "-50");
    CHECK(effect.Pos.x == 100.0f);
    CHECK(effect.Pos.y == 0.0f);
    CHECK(effect.Pos.z == 0.0f);
    CHECK(effect.FollowUnitId == 1);
}

TEST_CASE("Projectile trails follow sampled turns and impact light stays at the hit", "[battle][scene_frame_applier]")
{
    ApplierFixture fixture;
    BattleVisualEvent event;
    event.type = BattleVisualEventType::ProjectileSpawned;
    event.effectId = 42;
    event.sourceUnitId = 0;
    event.targetUnitId = 1;
    event.position = {50, 60};
    event.durationFrames = 60;
    event.through = true;
    const auto apply = [&] {
        BattlePresentationFrame frame;
        frame.visualEvents = {event};
        fixture.applyFrame(frame);
    };
    apply();
    REQUIRE(fixture.attackEffects.front().Trail.empty());
    event.type = BattleVisualEventType::ProjectileMoved;
    event.position = {70, 60};
    apply();
    event.position = {70, 90};
    apply();
    auto& projectile = fixture.attackEffects.front();
    REQUIRE(projectile.Trail.size() == 2);
    CHECK(projectile.Trail[0].position.x == 70);
    CHECK(projectile.Trail[0].position.y == 60);
    CHECK(projectile.Trail[1].position.x == 50);
    CHECK(projectile.Trail[1].position.y == 60);
    apply();
    CHECK(projectile.Trail.size() == 2);
    event.type = BattleVisualEventType::ProjectileHit;
    apply();
    const auto hit = projectile.ImpactPosition;
    CHECK(projectile.ImpactFrames > 0);
    event.type = BattleVisualEventType::ProjectileMoved;
    event.position = {120, 100};
    apply();
    CHECK(projectile.ImpactPosition.x == hit.x);
    CHECK(projectile.ImpactPosition.y == hit.y);
    advanceBattlePresentationEffects(fixture.attackEffects, false);
    CHECK(projectile.ImpactFrames == BattleImpactLightFrames);
    CHECK(projectile.Trail.front().age == 0);
    for (int i = 0; i < BattleProjectileTrailFrames; ++i)
        advanceBattlePresentationEffects(fixture.attackEffects, true);
    CHECK(projectile.Trail.empty());
    CHECK(projectile.ImpactFrames == BattleImpactLightFrames - BattleProjectileTrailFrames);
    for (int i = BattleProjectileTrailFrames; i < BattleImpactLightFrames; ++i)
        advanceBattlePresentationEffects(fixture.attackEffects, true);
    CHECK(projectile.ImpactFrames == 0);
}

TEST_CASE("BattleSceneFrameApplier_DamageNumberDisplaysCriticalMultiplier", "[battle][scene_frame_applier]")
{
    ApplierFixture fixture;
    BattlePresentationFrame frame;
    BattleVisualEvent number;
    number.type = BattleVisualEventType::DamageNumber;
    number.targetUnitId = 1;
    number.amount = 125;
    number.criticalMultiplier = 150;
    number.textSize = 24;
    frame.visualEvents.push_back(number);

    fixture.applyFrame(frame);

    REQUIRE(fixture.textEffects.size() == 1);
    CHECK(fixture.textEffects.front().Text == "-125 (x1.5)");
    CHECK(fixture.textEffects.front().CriticalMultiplier == 150);
    CHECK(fixture.textEffects.front().Size == BattleSceneFrameApplierDetail::damageTextSize(
        24, 125, fixture.fixture.store.requireRuntimeUnit(1).vitals.maxHp) + 3);
}

TEST_CASE("Critical multipliers remain distinct when ordinary and critical hits overlap", "[battle][scene_frame_applier]")
{
    ApplierFixture fixture;
    BattlePresentationFrame frame;
    BattleVisualEvent number;
    number.type = BattleVisualEventType::DamageNumber;
    number.targetUnitId = 1;
    number.amount = 125;
    number.criticalMultiplier = 150;
    const auto apply = [&] {
        frame.visualEvents = {number};
        fixture.applyFrame(frame);
    };
    apply();
    fixture.textEffects.front().Frame = 5;

    number.amount = 20;
    number.criticalMultiplier = 0;
    apply();
    REQUIRE(fixture.textEffects.size() == 2);
    CHECK(fixture.textEffects[0].Text == "-125 (x1.5)");
    CHECK(fixture.textEffects[1].Text == "-20");

    number.amount = 25;
    number.criticalMultiplier = 150;
    apply();
    REQUIRE(fixture.textEffects.size() == 2);
    CHECK(fixture.textEffects[0].Text == "-150 (x1.5)");
    CHECK(fixture.textEffects[0].Frame == 5);
    CHECK(fixture.textEffects[1].Text == "-20");

    number.amount = 30;
    number.criticalMultiplier = 200;
    apply();
    REQUIRE(fixture.textEffects.size() == 2);
    CHECK(fixture.textEffects[0].Text == "-150 (x1.5)");
    CHECK(fixture.textEffects[1].Text == "-30 (x2)");

    number.amount = 40;
    number.criticalMultiplier = 0;
    apply();
    number.amount = 10;
    apply();
    REQUIRE(fixture.textEffects.size() == 2);
    CHECK(fixture.textEffects[0].Text == "-30 (x2)");
    CHECK(fixture.textEffects[1].Text == "-50");
}

TEST_CASE("Mixed skills share the contact cue while an ultimate upgrades it without restarting", "[battle][scene_frame_applier]")
{
    ApplierFixture fixture;
    BattleVisualEvent hit;
    hit.type = BattleVisualEventType::ProjectileHit;
    hit.effectId = 70;
    hit.sourceUnitId = 0;
    hit.targetUnitId = 1;
    hit.position = {100, 0};
    hit.durationFrames = 60;
    hit.through = true;
    hit.visualEffectId = 249;
    BattlePresentationFrame frame;
    frame.visualEvents = {hit};
    fixture.applyFrame(frame);
    for (int i = 0; i < 2; ++i) advanceBattlePresentationEffects(fixture.attackEffects, true);
    hit.effectId = 71;
    hit.visualEffectId = KysChess::EFT_MERIDIAN_PROJECTILE;
    frame.visualEvents = {hit};
    fixture.applyFrame(frame);
    const auto contacts = [&] {
        return std::ranges::count_if(fixture.attackEffects, [](const auto& effect)
            { return effect.WugongPhase == BattleVfxPhase::Impact; });
    };
    REQUIRE(contacts() == 1);
    CHECK(std::ranges::count_if(fixture.attackEffects, [](const auto& effect)
        { return effect.WugongPhase == BattleVfxPhase::Flight; }) == 2);
    hit.ultimateCast = true;
    frame.visualEvents = {hit};
    fixture.applyFrame(frame);
    REQUIRE(contacts() == 1);
    const auto impact = std::ranges::find_if(fixture.attackEffects, [](const auto& effect)
        { return effect.WugongPhase == BattleVfxPhase::Impact; });
    REQUIRE(impact != fixture.attackEffects.end());
    CHECK(impact->UltimateCast);
    CHECK(impact->VisualEffectId == KysChess::EFT_MERIDIAN_PROJECTILE);
    CHECK(impact->WugongPhase == BattleVfxPhase::Impact);
    CHECK(impact->Frame == 2);
    CHECK(impact->Pos.x == 100);
    CHECK(impact->FollowUnitId == -1);
}

TEST_CASE("Battle ending keeps final damage and stationary contact but drops travelling and attached cues", "[battle][scene_frame_applier]")
{
    ApplierFixture fixture;
    for (const auto phase : {BattleVfxPhase::Flight, BattleVfxPhase::Cast,
        BattleVfxPhase::Impact, BattleVfxPhase::Strike, BattleVfxPhase::Dissipate})
    {
        BattleAttackEffect effect;
        effect.WugongPhase = phase;
        effect.FollowUnitId = phase == BattleVfxPhase::Cast ? 0 : -1;
        fixture.attackEffects.push_back(effect);
    }
    BattlePresentationFrame frame;
    BattleVisualEvent damage;
    damage.type = BattleVisualEventType::DamageNumber;
    damage.targetUnitId = 1;
    damage.amount = 20;
    frame.visualEvents.push_back(damage);
    frame.gameplayEvents.push_back({BattleGameplayEventType::BattleEnded, 100, -1, -1, 0});
    fixture.applyFrame(frame);
    REQUIRE(fixture.attackEffects.size() == 2);
    CHECK(fixture.attackEffects[0].WugongPhase == BattleVfxPhase::Impact);
    CHECK(fixture.attackEffects[1].WugongPhase == BattleVfxPhase::Strike);
    REQUIRE(fixture.textEffects.size() == 1);
    CHECK(fixture.textEffects[0].Text == "-20");
    CHECK(fixture.playbackPacing.ending());
}

TEST_CASE("Ordinary damage merges across attackers and replaces stale text without resetting its age", "[battle][scene_frame_applier]")
{
    ApplierFixture fixture;
    BattleVisualEvent damage;
    damage.type = BattleVisualEventType::DamageNumber;
    damage.targetUnitId = 1;
    damage.sourceUnitId = 0;
    damage.amount = 1;
    damage.textSize = 30;
    damage.color.a = 255;
    BattlePresentationFrame frame;
    frame.visualEvents = {damage};
    fixture.applyFrame(frame);
    fixture.textEffects[0].Frame = 9;
    frame.visualEvents[0].sourceUnitId = 1;
    fixture.applyFrame(frame);
    REQUIRE(fixture.textEffects.size() == 1);
    CHECK(fixture.textEffects[0].DamageAmount == 2);
    CHECK(fixture.textEffects[0].Frame == 9);
    fixture.textEffects[0].Frame = 18;
    fixture.applyFrame(frame);
    REQUIRE(fixture.textEffects.size() == 1);
    CHECK(fixture.textEffects[0].DamageAmount == 1);
    CHECK(fixture.textEffects[0].Frame == 0);
}

TEST_CASE("Bouncing waves stay on their current frame while non-wave projectiles finish", "[battle][scene_frame_applier][wave][bounce]")
{
    ApplierFixture fixture;
    BattleVisualEvent waveSpawn;
    waveSpawn.type = BattleVisualEventType::ProjectileSpawned;
    waveSpawn.effectId = 200;
    waveSpawn.sourceUnitId = 0;
    waveSpawn.targetUnitId = 1;
    waveSpawn.attackForm = BattleAttackForm::Ring;
    waveSpawn.through = true;
    waveSpawn.durationFrames = 40;
    waveSpawn.position = { 0, 0 };
    waveSpawn.velocity = { 10, 0 };

    BattleVisualEvent chainSpawn = waveSpawn;
    chainSpawn.effectId = 201;
    chainSpawn.attackForm = BattleAttackForm::Chain;
    chainSpawn.through = false;

    BattlePresentationFrame frame;
    frame.visualEvents = { waveSpawn, chainSpawn };
    fixture.applyFrame(frame);
    for (int i = 0; i < 2; ++i)
    {
        advanceBattlePresentationEffects(fixture.attackEffects, true);
    }

    BattleVisualEvent waveBounce = waveSpawn;
    waveBounce.type = BattleVisualEventType::ProjectileBounced;
    BattleVisualEvent chainBounce = chainSpawn;
    chainBounce.type = BattleVisualEventType::ProjectileBounced;
    frame.visualEvents = { waveBounce, chainBounce };
    fixture.applyFrame(frame);

    const auto findById = [&](int id) {
        return std::ranges::find_if(fixture.attackEffects, [id](const auto& effect) {
            return effect.VisualAttackId == id;
        });
    };
    const auto waveIt = findById(200);
    const auto chainIt = findById(201);
    REQUIRE(waveIt != fixture.attackEffects.end());
    REQUIRE(chainIt != fixture.attackEffects.end());
    CHECK(waveIt->Frame == 2);
    CHECK(waveIt->TotalFrame == 40);
    CHECK(chainIt->Frame == 2);
    CHECK(chainIt->TotalFrame == 2 + BattleConductionFadeFrames);
}
