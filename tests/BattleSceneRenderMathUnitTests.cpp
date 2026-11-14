#include "BattleSceneRenderMath.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

TEST_CASE("Projectile orientation follows the projected screen direction", "[battle][scene_render_math]")
{
    using BattleSceneRenderMath::projectedProjectileAngle;
    CHECK(projectedProjectileAngle({20, 30}, {30, 30}) == Catch::Approx(0));
    CHECK(projectedProjectileAngle({20, 30}, {20, 40}) == Catch::Approx(1.57079632679));
    CHECK(projectedProjectileAngle({20, 30}, {30, 35}) == Catch::Approx(0.463647609));
    CHECK(std::abs(projectedProjectileAngle({20, 30}, {10, 30})) == Catch::Approx(3.14159265359));
}

TEST_CASE("Crowded battle numbers separate within the fixed logical canvas", "[battle][scene_render_math]")
{
    std::vector<UiRect> labels;
    for (int i = 0; i < 12; ++i)
    {
        const auto placed = BattleSceneRenderMath::placeFloatingText({610, 380, 60, 22}, labels, {1280, 720});
        for (const auto& previous : labels)
        {
            CHECK((placed.x + placed.w <= previous.x || previous.x + previous.w <= placed.x
                || placed.y + placed.h <= previous.y || previous.y + previous.h <= placed.y));
        }
        CHECK(placed.x >= 16);
        CHECK(placed.y >= 16);
        CHECK(placed.x + placed.w <= 1264);
        CHECK(placed.y + placed.h <= 704);
        labels.push_back(placed);
    }
}

TEST_CASE("Battle labels remain on screen at the edges", "[battle][scene_render_math]")
{
    for (const UiRect desired : {UiRect{-80, -20, 100, 24}, UiRect{1260, 710, 100, 24}})
    {
        const auto placed = BattleSceneRenderMath::placeFloatingText(desired, {}, {1280, 720});
        CHECK(placed.x >= 16);
        CHECK(placed.y >= 16);
        CHECK(placed.x + placed.w <= 1264);
        CHECK(placed.y + placed.h <= 704);
    }
}

TEST_CASE("BattleSceneRenderMath_ConvertsFaceTowardsToRenderVector", "[battle][scene_render_math]")
{
    CHECK(BattleSceneRenderMath::realTowardsFromFaceTowards(Towards_RightDown).x == 1);
    CHECK(BattleSceneRenderMath::realTowardsFromFaceTowards(Towards_RightDown).y == 1);
    CHECK(BattleSceneRenderMath::realTowardsFromFaceTowards(Towards_RightUp).x == 1);
    CHECK(BattleSceneRenderMath::realTowardsFromFaceTowards(Towards_RightUp).y == -1);
    CHECK(BattleSceneRenderMath::realTowardsFromFaceTowards(Towards_LeftDown).x == -1);
    CHECK(BattleSceneRenderMath::realTowardsFromFaceTowards(Towards_LeftDown).y == 1);
    CHECK(BattleSceneRenderMath::realTowardsFromFaceTowards(Towards_LeftUp).x == -1);
    CHECK(BattleSceneRenderMath::realTowardsFromFaceTowards(Towards_LeftUp).y == -1);
}

TEST_CASE("BattleSceneRenderMath_ResolvesFallbackFightStyle", "[battle][scene_render_math]")
{
    std::array<int, 5> frames{ 0, 0, 0, 6, 0 };

    CHECK(BattleSceneRenderMath::resolveRenderFightStyle(frames, 0) == 3);
    CHECK(BattleSceneRenderMath::resolveRenderFightStyle(frames, 2) == 3);
    CHECK(BattleSceneRenderMath::resolveRenderFightStyle(frames, -1) == 3);
}

TEST_CASE("BattleSceneRenderMath_CalculatesRenderPicFromFramesAndFacing", "[battle][scene_render_math]")
{
    std::array<int, 5> frames{ 4, 5, 6, 7, 8 };
    Pointf rightDown{ 1, 1, 0 };
    Pointf leftUp{ -1, -1, 0 };

    CHECK(BattleSceneRenderMath::calRenderUnitPic(frames, rightDown, -1, 0) == 4 * Towards_RightDown);
    CHECK(BattleSceneRenderMath::calRenderUnitPic(frames, leftUp, 2, 3) == 4 * 4 + 5 * 4 + 6 * Towards_LeftUp + 3);
}

TEST_CASE("BattleSceneRenderMath_ClampsPastActionEndToDeclaredLastFrame", "[battle][scene_render_math]")
{
    std::array<int, 5> frames{ 4, 5, 6, 7, 8 };
    Pointf leftUp{ -1, -1, 0 };
    const int style = 2;
    const int lastFrame = frames[style] - 1;
    const int lastPic = 4 * 4 + 5 * 4 + frames[style] * Towards_LeftUp + lastFrame;

    CHECK(BattleSceneRenderMath::calRenderUnitPic(frames, leftUp, style, lastFrame) == lastPic);
    CHECK(BattleSceneRenderMath::calRenderUnitPic(frames, leftUp, style, lastFrame + 20) == lastPic);
}

TEST_CASE("BattleSceneRenderMath_DecreasesValuesToZero", "[battle][scene_render_math]")
{
    int integerValue = 2;
    BattleSceneRenderMath::decreaseToZero(integerValue);
    CHECK(integerValue == 1);
    BattleSceneRenderMath::decreaseToZero(integerValue);
    CHECK(integerValue == 0);
    BattleSceneRenderMath::decreaseToZero(integerValue);
    CHECK(integerValue == 0);

    float floatValue = 0.25f;
    BattleSceneRenderMath::decreaseToZero(floatValue, 0.5f);
    CHECK(floatValue == 0.0f);
}

TEST_CASE("BattleSceneRenderMath_AppliesHurtFlashColorOnlyDuringActiveTimer", "[battle][scene_render_math]")
{
    Color base{ 10, 20, 30, 40 };

    CHECK(BattleSceneRenderMath::hurtFlashColor(0, base).r == 10);
    CHECK(BattleSceneRenderMath::hurtFlashColor(3, base).r == 255);
    CHECK(BattleSceneRenderMath::hurtFlashColor(3, base).a == 40);
}

TEST_CASE("BattleSceneRenderMath_ClampsPaperCameraWithoutClassicHalfY", "[battle][scene_render_math]")
{
    const Pointf inside{ 2000.0f, 4000.0f, 35.0f };
    const auto unchanged = BattleSceneRenderMath::clampPaperCameraCenter(inside, 4608.0f, 4608.0f);

    CHECK(unchanged.x == 2000.0f);
    CHECK(unchanged.y == 4000.0f);
    CHECK(unchanged.z == 0.0f);

    const Pointf outside{ -20.0f, 4700.0f, 9.0f };
    const auto clamped = BattleSceneRenderMath::clampPaperCameraCenter(outside, 4608.0f, 4608.0f);

    CHECK(clamped.x == 0.0f);
    CHECK(clamped.y == 4608.0f);
    CHECK(clamped.z == 0.0f);
}

TEST_CASE("BattleSceneRenderMath_AnchorsPaperRoleInfoAboveSpriteTop", "[battle][scene_render_math]")
{
    CHECK(BattleSceneRenderMath::paperRoleInfoAnchorZ(120) == 62.0f);
    CHECK(BattleSceneRenderMath::paperRoleInfoAnchorZ(-12) == 42.0f);
    CHECK(BattleSceneRenderMath::paperRoleInfoAnchorZ(300) == 64.0f);
}

TEST_CASE("BattleSceneRenderMath_UsesStablePaperFloatingTextHeight", "[battle][scene_render_math]")
{
    CHECK(BattleSceneRenderMath::paperFloatingTextAnchorZ() == 80.0f);
}

TEST_CASE("BattleSceneRenderMath_WholeSceneTextureRespectsBrowserAndRendererLimits", "[battle][scene_render_math]")
{
    CHECK_FALSE(BattleSceneRenderMath::shouldUseWholeSceneTexture(true, 8192, 4096, 4096));
    CHECK(BattleSceneRenderMath::shouldUseWholeSceneTexture(false, 0, 4096, 4096));
    CHECK(BattleSceneRenderMath::shouldUseWholeSceneTexture(false, 4096, 4096, 4096));
    CHECK_FALSE(BattleSceneRenderMath::shouldUseWholeSceneTexture(false, 4095, 4096, 4095));
    CHECK_FALSE(BattleSceneRenderMath::shouldUseWholeSceneTexture(false, 4095, 4095, 4096));
}
TEST_CASE("Scaled directional sprites keep the tip anchored in every direction", "[battle][scene_render_math]")
{
    const FPoint desired{640, 360};
    const FPoint size{192, 96};
    const FPoint anchor{168, 48};
    for (const float scaleX : {0.04f, 0.25f, 0.75f, 1.0f})
        for (int i = 0; i < 8; ++i)
        {
            const float angle = i * float(M_PI) / 4;
            const FPoint scale{scaleX, 1};
            const auto command = BattleSceneRenderMath::directionalSpriteRenderPosition(
                desired, size, anchor, scale, angle);
            const FPoint center{float(int(size.x * scale.x)) / 2, size.y / 2};
            const FPoint local{anchor.x * scale.x - center.x, anchor.y - center.y};
            const FPoint actual{command.x - anchor.x + center.x + local.x * std::cos(angle) - local.y * std::sin(angle),
                command.y - anchor.y + center.y + local.x * std::sin(angle) + local.y * std::cos(angle)};
            CHECK(actual.x == Catch::Approx(desired.x));
            CHECK(actual.y == Catch::Approx(desired.y));
        }
}
