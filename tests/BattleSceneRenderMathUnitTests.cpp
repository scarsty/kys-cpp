#include "BattleSceneRenderMath.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

TEST_CASE("Additive lighting retains every triangle connected to a lit vertex", "[battle][scene_render_math][lighting]")
{
    std::array colors{Color{0, 0, 0, 255}, Color{0, 0, 0, 255}, Color{0, 0, 0, 255}, Color{24, 18, 6, 255}};
    constexpr std::array indices{0, 1, 2, 2, 1, 3, 0, 2, 3};
    std::vector<int> visible;
    BattleSceneRenderMath::collectLitTriangles(colors, indices, visible);
    CHECK((visible == std::vector{2, 1, 3, 0, 2, 3}));
    colors.back().r = colors.back().g = colors.back().b = 0;
    BattleSceneRenderMath::collectLitTriangles(colors, indices, visible);
    CHECK(visible.empty());
}

TEST_CASE("Actor lighting covers extended poses beyond the old body rectangle", "[battle][scene_render_math][lighting]")
{
    BattleSceneRenderMath::SpriteSurfaceMesh mesh;
    mesh.build({300, 256}, {110, 210}, 8);
    REQUIRE(mesh.local.size() == mesh.source.size());
    REQUIRE_FALSE(mesh.local.empty());
    CHECK(mesh.local.front().x == Catch::Approx(-110));
    CHECK(mesh.local.front().z == Catch::Approx(210));
    CHECK(mesh.local.back().x == Catch::Approx(190));
    CHECK(mesh.local.back().z == Catch::Approx(-46));
    CHECK(mesh.source.front().x == 0);
    CHECK(mesh.source.front().y == 0);
    CHECK(mesh.source.back().x == 300);
    CHECK(mesh.source.back().y == 256);
}

TEST_CASE("Actor lighting clips transparent padding at the original mesh boundaries", "[battle][scene_render_math][lighting]")
{
    BattleSceneRenderMath::SpriteSurfaceMesh full, clipped;
    full.build({45, 31}, {24, 26}, 8);
    clipped.build({45, 31}, {24, 26}, 8, Rect{16, 9, 13, 12});
    REQUIRE(clipped.source.size() == 9);
    for (int y = 0; y < 3; ++y)
        for (int x = 0; x < 3; ++x)
        {
            CHECK(clipped.source[y * 3 + x].x == full.source[(y + 1) * 7 + x + 2].x);
            CHECK(clipped.source[y * 3 + x].y == full.source[(y + 1) * 7 + x + 2].y);
        }
    CHECK(clipped.indices.size() == 24);
    clipped.build({45, 31}, {24, 26}, 8, Rect{});
    CHECK(clipped.indices.empty());
}

TEST_CASE("Projectile orientation follows the projected screen direction", "[battle][scene_render_math]")
{
    using BattleSceneRenderMath::projectedProjectileAngle;
    CHECK(projectedProjectileAngle({20, 30}, {30, 30}) == Catch::Approx(0));
    CHECK(projectedProjectileAngle({20, 30}, {20, 40}) == Catch::Approx(1.57079632679));
    CHECK(projectedProjectileAngle({20, 30}, {30, 35}) == Catch::Approx(0.463647609));
    CHECK(std::abs(projectedProjectileAngle({20, 30}, {10, 30})) == Catch::Approx(3.14159265359));
}

TEST_CASE("Launching sprites reveal full sized artwork without moving the tip or squeezing the core", "[battle][scene_render_math]")
{
    for (const float angle : {0.0f, .7f, 3.14159265f})
        for (const float reveal : {.05f, .25f, .75f, 1.0f})
        for (const float thickness : {.25f, 1.0f, 1.5f})
        {
            CAPTURE(angle, reveal, thickness);
            const auto mesh = BattleSceneRenderMath::revealedDirectionalSprite(
                {400, 300}, {208, 104}, {183, 52}, {1.5f, thickness}, angle, reveal);
            const auto complete = BattleSceneRenderMath::revealedDirectionalSprite(
                {400, 300}, {208, 104}, {183, 52}, {1.5f, thickness}, angle, 1);
            CHECK(mesh.positions[4].x == Catch::Approx(complete.positions[4].x));
            CHECK(mesh.positions[4].y == Catch::Approx(complete.positions[4].y));
            // 裁線位於手部平面；貼圖距離與畫面距離保持固定比例，含任意旋轉。
            CHECK(mesh.source[0].x == Catch::Approx(183 * (1 - reveal)));
            for (const int i : {0, 2, 4})
                CHECK(std::hypot(mesh.positions[i + 1].x - mesh.positions[i].x,
                    mesh.positions[i + 1].y - mesh.positions[i].y) == Catch::Approx(104 * thickness));
            CHECK(std::hypot(mesh.positions[4].x - mesh.positions[2].x,
                mesh.positions[4].y - mesh.positions[2].y)
                == Catch::Approx((mesh.source[4].x - mesh.source[2].x) * 1.5f));
            CHECK(mesh.opacity[0] == (reveal < 1 ? 0 : 1));
            CHECK(mesh.opacity[2] == 1);
        }
}

TEST_CASE("Crowded battle numbers stay at their character anchor", "[battle][scene_render_math]")
{
    for (int i = 0; i < 12; ++i)
    {
        const auto placed = BattleSceneRenderMath::placeFloatingText({610, 380, 60, 22}, {1280, 720});
        CHECK(placed.x == 610);
        CHECK(placed.y == 380);
    }
}

TEST_CASE("Battle labels remain on screen at the edges", "[battle][scene_render_math]")
{
    for (const UiRect desired : {UiRect{-80, -20, 100, 24}, UiRect{1260, 710, 100, 24}})
    {
        const auto placed = BattleSceneRenderMath::placeFloatingText(desired, {1280, 720});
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
    const auto hit = BattleSceneRenderMath::hurtFlashColor(3, base);
    CHECK(hit.r > base.r);
    CHECK(hit.r < 70);
    CHECK(hit.g > base.g);
    CHECK(hit.b > base.b);
    CHECK(BattleSceneRenderMath::hurtFlashColor(2, base).r < hit.r);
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
    CHECK(BattleSceneRenderMath::paperRoleInfoAnchorZ(120, std::nullopt) == 120.0f);
    CHECK(BattleSceneRenderMath::paperRoleInfoAnchorZ(-12, std::nullopt) == 0.0f);
    CHECK(BattleSceneRenderMath::paperRoleInfoAnchorZ(300, Rect{0, 15, 50, 68}) == 68.0f);
}

TEST_CASE("BattleSceneRenderMath_UsesStablePaperFloatingTextHeight", "[battle][scene_render_math]")
{
    CHECK(BattleSceneRenderMath::paperFloatingTextAnchorZ() == 80.0f);
}

TEST_CASE("BattleSceneRenderMath_MapsClassicZoomSubRectIntoSceneTexture", "[battle][scene_render_math]")
{
    const Rect base{500, 300, 1280, 720};
    const Rect zoomed{820, 460, 640, 360};
    const Rect dest{0, 0, 1280, 720};
    const auto src = BattleSceneRenderMath::classicZoomSourceRect(base, zoomed, dest, 1280, 720);
    CHECK(src.x == 320);
    CHECK(src.y == 160);
    CHECK(src.w == 640);
    CHECK(src.h == 360);

    const auto clamped = BattleSceneRenderMath::classicZoomSourceRect(base, {400, 200, 1500, 900}, dest, 1280, 720);
    CHECK(clamped.x == 0);
    CHECK(clamped.y == 0);
    CHECK(clamped.w == 1280);
    CHECK(clamped.h == 720);
}

TEST_CASE("BattleSceneRenderMath_ClassicOverlayMatchesSpriteAtMapEdgesAndDuringZoom", "[battle][scene_render_math]")
{
    // When camera shake clips the left map edge (baseWorld.x=0, baseWorld.w=1250, sceneDest.x=30) without zoom, overlays must stay 1:1 aligned with sprites.
    const Rect baseWorld{0, 0, 1250, 700};
    const Rect sceneDest{30, 20, 1280, 720};
    const auto noZoom = BattleSceneRenderMath::makeClassicOverlayTransform(baseWorld, sceneDest, {0, 0, 1280, 720}, 1280, 720);
    const auto uiAtOrigin = noZoom.worldToUi(0.0, 0.0);
    CHECK(uiAtOrigin.x == Catch::Approx(30.0f));
    CHECK(uiAtOrigin.y == Catch::Approx(20.0f));
    const auto uiAtUnit = noZoom.worldToUi(400.0, 200.0);
    CHECK(uiAtUnit.x == Catch::Approx(430.0f));
    CHECK(uiAtUnit.y == Catch::Approx(220.0f));
    CHECK(noZoom.scale.x == Catch::Approx(1.0f));

    // During death-camera zoom, the cropped sceneSource stretches to fill the UI canvas, so a sprite at sceneSource's top-left must map to UI (0, 0).
    const Rect zoomedWorld{200, 100, 640, 360};
    const Rect zoomSrc = BattleSceneRenderMath::classicZoomSourceRect(baseWorld, zoomedWorld, sceneDest, 1280, 720);
    CHECK(zoomSrc.x == 230);
    CHECK(zoomSrc.y == 120);
    const auto zoomed = BattleSceneRenderMath::makeClassicOverlayTransform(baseWorld, sceneDest, zoomSrc, 1280, 720);
    const auto zoomedTopLeft = zoomed.worldToUi(200.0, 100.0);
    CHECK(zoomedTopLeft.x == Catch::Approx(0.0f));
    CHECK(zoomedTopLeft.y == Catch::Approx(0.0f));
    const auto zoomedCenter = zoomed.worldToUi(520.0, 280.0);
    CHECK(zoomedCenter.x == Catch::Approx(640.0f));
    CHECK(zoomedCenter.y == Catch::Approx(360.0f));
    CHECK(zoomed.scale.x == Catch::Approx(2.0f));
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
