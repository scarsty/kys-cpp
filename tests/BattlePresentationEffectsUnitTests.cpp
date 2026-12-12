#include "BattlePresentationEffects.h"
#include "battle/BattlePresentationVisuals.h"

#include <catch2/catch_test_macros.hpp>

#include <deque>

using namespace KysChess::Battle;

TEST_CASE("Projectile cores stay readable and trails fade without extending lifetime", "[battle][presentation]")
{
    BattleAttackEffect effect;
    effect.TotalFrame = 60;
    effect.Tint.a = 200;
    effect.Frame = 45;
    effect.Pos = {80, 40};
    effect.Trail = {{{60, 40}, 1}, {{40, 40}, 4}};
    auto samples = battleAttackSpriteSamples(effect, effect.Pos);
    REQUIRE(samples.size() == 3);
    CHECK(samples.back().alpha == 200);
    CHECK_FALSE(samples.back().trail);
    CHECK(samples[0].alpha > samples[1].alpha);
    CHECK(samples[0].alpha < samples.back().alpha);
    effect.Frame = 59;
    CHECK(battleAttackRenderAlpha(effect) < 50);
    effect.Frame = 60;
    CHECK(battleAttackRenderAlpha(effect) == 0);
}

TEST_CASE("Battle text retains semantic opacity and fades out at the end", "[battle][presentation]")
{
    BattleTextEffect text;
    text.color.a = 192;
    CHECK(battleTextRenderAlpha(text) == 192);
    text.Frame = 26;
    CHECK(battleTextRenderAlpha(text) == 96);
    text.Frame = BattleTextLifetimeFrames;
    CHECK(battleTextRenderAlpha(text) == 0);
}

TEST_CASE("BattleAttackEffect_RenderTeamUsesVisualTeamOnly", "[battle][presentation][unit]")
{
    BattleAttackEffect effect;
    CHECK(effect.renderTeam() == -1);

    effect.VisualTeam = 1;

    CHECK(effect.renderTeam() == 1);
}

TEST_CASE("BattleAttackEffect_ProjectileFadeAdvancesToExpiry", "[battle][presentation][unit]")
{
    std::deque<BattleAttackEffect> effects;

    BattleAttackEffect impactedProjectile;
    impactedProjectile.TotalFrame = 30;
    impactedProjectile.Frame = 28;
    effects.push_back(impactedProjectile);

    advanceBattlePresentationEffects(effects, true);
    REQUIRE(effects.size() == 1);
    CHECK(effects.front().Frame == 29);

    advanceBattlePresentationEffects(effects, true);
    CHECK(effects.empty());
}

TEST_CASE("BattleAttackEffect_PresentationLifetimeAdvancesOnlyOnBattleFrameTicks", "[battle][presentation][unit]")
{
    std::deque<BattleAttackEffect> effects;

    BattleAttackEffect expiringEffect;
    expiringEffect.TotalFrame = 2;
    expiringEffect.Frame = 1;
    effects.push_back(expiringEffect);

    BattleAttackEffect activeEffect;
    activeEffect.TotalFrame = 3;
    activeEffect.Frame = 1;
    effects.push_back(activeEffect);

    advanceBattlePresentationEffects(effects, false);

    REQUIRE(effects.size() == 2);
    CHECK(effects[0].Frame == 1);
    CHECK(effects[1].Frame == 1);

    advanceBattlePresentationEffects(effects, true);

    REQUIRE(effects.size() == 1);
    CHECK(effects.front().TotalFrame == 3);
    CHECK(effects.front().Frame == 2);
}

TEST_CASE("BattleRoleEchoEffect_FadesLinearlyToTransparentAcrossAnimation", "[battle][presentation][unit]")
{
    BattleRoleEchoEffect effect;
    effect.TotalFrame = 5;
    effect.Alpha = 200;

    CHECK(battleRoleEchoRenderAlpha(effect) == 200);

    effect.Frame = 2;
    CHECK(battleRoleEchoRenderAlpha(effect) == 100);

    effect.Frame = 4;
    CHECK(battleRoleEchoRenderAlpha(effect) == 0);
}

TEST_CASE("Directional qi trails keep their old direction and a stable sprite height", "[battle][presentation][unit]")
{
    BattleAttackEffect effect;
    effect.VisualEffectId = KysChess::EFT_QI_PROJECTILE;
    effect.TotalFrame = 60;
    effect.Pos = {10, 20, 0};
    effect.RenderDirection = {5, 0, 0};
    recordBattleProjectilePosition(effect, {20, 20, 0});
    effect.Pos = {20, 20, 0};
    effect.RenderDirection = {0, 5, 0};
    const auto samples = battleAttackSpriteSamples(effect, effect.Pos);
    REQUIRE(samples.size() == 2);
    CHECK(samples[0].direction.x == 5);
    CHECK(samples[0].direction.y == 0);
    CHECK(samples[1].direction.x == 0);
    CHECK(samples[1].direction.y == 5);
    CHECK(samples[0].position.z == 78);
    CHECK(samples[1].position.z == 78);
    CHECK(samples[0].alpha <= 46);
    CHECK(effect.Pos.z == 0);
}

TEST_CASE("Authored projectile tails draw one actual core and retain local coloured actor light", "[battle][presentation][lighting]")
{
    BattleAttackEffect effect;
    effect.WugongVfx = BattleVfxProfile{
        .id = KysChess::EFT_MERIDIAN_PROJECTILE,
        .signature = true,
        .color = {218, 225, 221, 255},
        .bodyLength = 180.0f,
        .flight = {8, 8, {0.54f, 0.48f}, 1.0f},
    };
    effect.TotalFrame = 60;
    effect.Frame = 10;
    effect.Pos = {100, 100};
    effect.RenderDirection = {1, 0};
    recordBattleProjectilePosition(effect, {120, 100});
    CHECK(effect.Trail.empty());
    effect.Trail.push_back({{80, 100}, 1});
    const auto samples = battleAttackSpriteSamples(effect, effect.Pos);
    REQUIRE(samples.size() == 1);
    CHECK_FALSE(samples[0].trail);
    CHECK(samples[0].alpha == 255);
    std::vector<BattleFogLight> lights;
    appendBattleAttackLights(lights, effect, effect.Pos);
    REQUIRE(lights.size() == 1);
    CHECK(lights[0].actorStrength > lights[0].strength);
    CHECK(lights[0].position.z == BattleQiHeight);
    CHECK(lights[0].color.g > lights[0].color.r);
}

TEST_CASE("A dark painted projectile illuminates surfaces through fog without granting sight", "[battle][lighting]")
{
    BattleAttackEffect shot;
    shot.AttackForm = BattleAttackForm::Ranged;
    shot.WugongVfx = BattleVfxProfile{.id = KysChess::EFT_HU_BLADE, .color = {22, 56, 112, 255}};
    shot.TotalFrame = 40;
    shot.Frame = 6;
    shot.Pos = {100, 100};
    std::vector<BattleFogLight> lights;
    appendBattleAttackLights(lights, shot, shot.Pos);
    REQUIRE(lights.size() == 1);
    BattleFogOfWar fog;
    std::vector<std::uint8_t> blockers(41 * 41);
    blockers[10 * 41 + 12] = 1;
    fog.reset(40, 10, std::move(blockers));
    fog.setLights(lights);
    const auto floor = fog.surfaceLight(shot.Pos, true).diffuse;
    CHECK(floor.b > 70);
    CHECK(floor.b > floor.g);
    CHECK(fog.surfaceLight({115, 100, 70}).diffuse.b > floor.b);
    CHECK(fog.surfaceLight({140, 100}, true).diffuse.b == 0);
    CHECK_FALSE(fog.visible(shot.Pos));
    lights.clear();
    shot.Pos.x += 180;
    appendBattleAttackLights(lights, shot, shot.Pos);
    fog.setLights(lights);
    CHECK(fog.surfaceLight({100, 100}, true).diffuse.b == 0);
    CHECK(fog.surfaceLight(shot.Pos, true).diffuse.b == floor.b);
    CHECK_FALSE(fog.visible(shot.Pos));
}

TEST_CASE("Solid projectile shadows follow the exposed body and disappear on contact", "[battle][vfx]")
{
    BattleAttackEffect shot;
    shot.AttackForm = BattleAttackForm::Ranged;
    shot.WugongVfx = BattleVfxProfile{.bodyLength = 80, .shadow = BattleVfxShadow::Shaft};
    shot.TotalFrame = 40;
    shot.RenderDirection = {0, 12};
    shot.HasLaunchPose = true;
    shot.LaunchMuzzle = shot.Pos = {64, 64};
    CHECK_FALSE(battleProjectileShadow(shot));
    shot.Pos.y += 40;
    const auto launching = battleProjectileShadow(shot);
    REQUIRE(launching);
    CHECK(launching->center.y == 84);
    shot.Pos.y += 60;
    const auto staff = battleProjectileShadow(shot);
    REQUIRE(staff);
    CHECK(staff->center.y == 124);
    CHECK(staff->opacity > launching->opacity);
    CHECK(staff->along.norm() > staff->across.norm());
    shot.WugongVfx->shadow = BattleVfxShadow::Blade;
    REQUIRE(battleProjectileShadow(shot));
    CHECK(battleProjectileShadow(shot)->across.norm() > staff->across.norm());
    shot.ImpactFrames = BattleImpactLightFrames;
    CHECK_FALSE(battleProjectileShadow(shot));
    shot.ImpactFrames = 0;
    shot.WugongVfx->shadow = BattleVfxShadow::None;
    CHECK_FALSE(battleProjectileShadow(shot));
}

TEST_CASE("A projectile contact lights the ground at the hit until its timer expires", "[battle][presentation][lighting]")
{
    BattleAttackEffect contact;
    contact.WugongVfx = BattleVfxProfile{
        .id = KysChess::EFT_MERIDIAN_PROJECTILE,
        .signature = true,
        .color = {218, 225, 221, 255},
        .bodyLength = 180.0f,
        .impact = {16, 10, {0.72f, 0.72f}, 1.0f},
    };
    contact.WugongPhase = BattleVfxPhase::Impact;
    contact.ImpactPosition = contact.Pos = {200, 160};
    contact.TotalFrame = 14;
    contact.ImpactFrames = BattleImpactLightFrames;
    std::deque effects{contact};
    BattleFogOfWar fog;
    fog.reset(32, 10, std::vector<std::uint8_t>(33 * 33));
    const auto updateLights = [&] {
        const auto& effect = effects.front();
        std::vector<BattleFogLight> lights;
        appendBattleAttackLights(lights, effect, effect.Pos);
        fog.setLights(lights);
    };
    updateLights();
    const auto first = fog.surfaceLight(contact.Pos, true).diffuse;
    CHECK(first.g > first.r);
    CHECK(first.g > 0);
    CHECK(fog.surfaceLight({0, 0}, true).diffuse.g == 0);
    CHECK_FALSE(fog.visible(contact.Pos));
    for (int i = 0; i < BattleImpactLightFrames / 2; ++i) advanceBattlePresentationEffects(effects, true);
    updateLights();
    const auto fading = fog.surfaceLight(contact.Pos, true).diffuse;
    CHECK(fading.g < first.g);
    CHECK(fading.g > 0);
    for (int i = 0; i < BattleImpactLightFrames / 2; ++i) advanceBattlePresentationEffects(effects, true);
    updateLights();
    CHECK(fog.surfaceLight(contact.Pos, true).diffuse.g == 0);
    CHECK(fog.surfaceLight(contact.Pos + Pointf{0, 0, BattleQiHeight}).diffuse.g > 0);
}

TEST_CASE("Qi is revealed from the hand while its tip keeps the simulated hit position", "[battle][presentation]")
{
    BattleAttackEffect effect;
    effect.VisualEffectId = KysChess::EFT_QI_PROJECTILE;
    effect.HasLaunchPose = true;
    effect.LaunchMuzzle = {40, 0};
    effect.Pos = {72, 0};
    effect.TotalFrame = 60;
    effect.RenderDirection = {1, 0};
    auto launch = battleAttackSpriteSamples(effect, effect.Pos).back();
    CHECK(launch.position.x == 72);
    CHECK(launch.reveal < 0.25f);
    CHECK(launch.reveal > 0.2f);
    effect.Pos = {240, 0};
    effect.Frame = 8;
    auto flight = battleAttackSpriteSamples(effect, effect.Pos).back();
    CHECK(flight.position.x == 240);
    CHECK(flight.reveal == 1.0f);
    CHECK(effect.Pos.z == 0);
}

TEST_CASE("Short ranged flights reveal a solid head and hand off to a single contact", "[battle][presentation]")
{
    BattleAttackEffect effect;
    effect.WugongVfx = BattleVfxProfile{
        .id = 301,
        .signature = false,
        .color = {192, 201, 214, 255},
        .bodyLength = 101.0f,
        .flight = {10, 16, {0.54f, 0.46f}, 1.0f},
    };
    effect.AttackForm = BattleAttackForm::Ranged;
    effect.HasLaunchPose = true;
    effect.RenderDirection = {1, 0};
    effect.TotalFrame = 6;
    const auto shot = battleAttackSpriteSamples(effect, {15, 0}).back();
    CHECK(shot.reveal > 0);
    CHECK(shot.reveal < 1);
    CHECK(shot.alpha == 255);
    effect.ImpactFrames = BattleImpactLightFrames;
    CHECK(battleAttackRenderAlpha(effect) == 0);
    effect.Through = 1;
    CHECK(battleAttackRenderAlpha(effect) == 255);
}

TEST_CASE("Flank qi cannot reveal its tail behind the shared hand plane", "[battle][presentation]")
{
    BattleAttackEffect effect;
    effect.VisualEffectId = KysChess::EFT_MERIDIAN_PROJECTILE;
    effect.HasLaunchPose = true;
    effect.LaunchMuzzle = {40, 0};
    effect.RenderDirection = {0, 10};
    CHECK(battleProjectileReveal(effect, {72, 0}) == 0.0f);
    CHECK(battleProjectileReveal(effect, {72, 90}) == 0.5f);
    CHECK(battleProjectileReveal(effect, {72, 180}) == 1.0f);
}

TEST_CASE("BattleAreaPresentation_FadesInAndOutAcrossExclusiveLifetime", "[battle][presentation][area]")
{
    BattleAreaPresentation area;
    area.style = BattleAreaVisualStyle::Sand;
    area.createdFrame = 10;
    area.expiresFrameExclusive = 30;

    CHECK(battleAreaVisualAlpha(area, 9) == 0);
    CHECK(battleAreaVisualAlpha(area, 10) == 27);
    CHECK(battleAreaVisualAlpha(area, 15) == 166);
    CHECK(battleAreaVisualAlpha(area, 24) == 166);
    CHECK(battleAreaVisualAlpha(area, 25) == 138);
    CHECK(battleAreaVisualAlpha(area, 29) == 27);
    CHECK(battleAreaVisualAlpha(area, 30) == 0);
}

TEST_CASE("BattleAreaPresentation_FirePulseFollowsConfiguredDamageInterval", "[battle][presentation][ultimate]")
{
    BattleAreaPresentation area;
    area.style = BattleAreaVisualStyle::Fire;
    area.createdFrame = 10;
    area.expiresFrameExclusive = 130;
    area.pulseIntervalFrames = 20;
    CHECK(battleAreaEffectId(area.style) == KysChess::EFT_AREA_FIRE);
    CHECK(battleAreaVisualAlpha(area, 30) == 180);
    CHECK(battleAreaVisualAlpha(area, 36) == 110);
    area.pulseIntervalFrames = 30;
    CHECK(battleAreaVisualAlpha(area, 30) == 110);
    CHECK(battleAreaVisualAlpha(area, 40) == 180);
    CHECK(battleAreaVisualAlpha(area, 130) == 0);
}
