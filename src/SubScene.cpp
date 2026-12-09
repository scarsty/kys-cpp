#include "SubScene.h"
#include "Audio.h"
#include "ChessApplicationSessionHost.h"
#include "ChessModHook.h"
#include "ChessUiCommon.h"
#include "ChessUiStyle.h"
#include "GameUtil.h"
#include "MainScene.h"
#include "Random.h"
#include "TextureManager.h"
#include "UiFlow.h"
#include "Weather.h"
#include <algorithm>
#include <vector>

SubScene::SubScene(SceneEntry entry)
{
    COORD_COUNT = SUBMAP_COORD_COUNT;
    const UiAction console = [](UiFlow ui)
    {
        return openConsole(std::move(ui));
    };
    onShortcut(K_TAB, console);
    onShortcut(GAMEPAD_BUTTON_BACK, console);
    onContextMenu(
        [this](UiFlow ui)
        {
            return openSystemMenu(std::move(ui));
        });
    const UiAction quickMenu = [this](UiFlow ui) -> UiTask<void>
    {
        co_await openQuickChessMenu(ui);
    };
    onDismiss(quickMenu);
    onShortcut(GAMEPAD_BUTTON_START, quickMenu);
    onClick(
            [this](UiFlow ui)
            {
                return interact(std::move(ui));
            });
    onOpen(
        [this](UiFlow ui)
        {
            return initialize(std::move(ui));
        });
    onShortcut(K_Q,
        [this](UiFlow ui) -> UiTask<void>
        {
            if (submap_id_ == 53)
            {
                co_await openQuickChessMenu(ui);
            }
        });
    chess_mod_ = std::make_unique<KysChess::ChessMod>(KysChess::applicationChessSession());
    cloud_group_ = addChild<CloudGroup>();
    cloud_group_->init(2, COORD_COUNT * TILE_W * 2, COORD_COUNT * TILE_H * 2);
    setID(entry.mapId);
    setManViewPosition(entry.position.x, entry.position.y);
    setTowards(entry.facing);
}

SubScene::~SubScene()
{
}

void SubScene::setID(int id)
{
    submap_id_ = id;
    submap_info_ = Save::getInstance()->getSubMapInfo(submap_id_);
    assert(submap_info_);
    //submap_info_->ID = submap_id_;    // Workaround for potential ID mismatch in save data
    exit_music_ = submap_info_->ExitMusic;
    Audio::getInstance()->playMusic(KysChess::getRandomChessMusic());
    constexpr std::size_t kLayerCells = static_cast<std::size_t>(SUBMAP_COORD_COUNT) * SUBMAP_COORD_COUNT;
    biome_kit_plan_ = KysChess::resolveSubMapBiomeKit(
        submap_id_,
        { &submap_info_->LayerData(0, 0, 0), kLayerCells },
        { &submap_info_->LayerData(1, 0, 0), kLayerCells },
        { &submap_info_->LayerData(2, 0, 0), kLayerCells });
    if (biome_kit_plan_)
    {
        atmosphere_.configureSubMap(submap_id_);
    }
    LOG("Sub Scene {}, {}\n", submap_id_, submap_info_->Name);
}

void SubScene::drawBackground()
{
    //int k = 0;
    struct DrawInfo
    {
        int i;
        Point p;
    };

    //std::map<int, DrawInfo> map;

    Engine::getInstance()->setRenderTarget("scene");
    int sceneW{}, sceneH{};
    Engine::getInstance()->getAssistTextureSize("scene", sceneW, sceneH);
    Engine::getInstance()->fillColor({ 0, 0, 0, 255 }, 0, 0, sceneW, sceneH);

    auto* textures = TextureManager::getInstance();
    auto resolveKitTexture = [&](const KysChess::BiomeKitSpriteRef& ref) -> TextureWarpper* {
        if (!ref.valid())
        {
            return nullptr;
        }
        const std::string group(KysChess::biomeKitTextureGroup(ref.pack));
        if (textures->prepareTexture(group, ref.spriteId, false) != TextureManager::Availability::Ready)
        {
            return nullptr;
        }
        auto* tex = textures->getTexture(group, ref.spriteId);
        if (!tex || !tex->hasImage
            || textures->prepareTexture(*tex, false) != TextureManager::Availability::Ready)
        {
            return nullptr;
        }
        tex->load();
        return tex->getTexture() ? tex : nullptr;
    };
    auto renderKitSprite = [&](TextureWarpper* tex, int sx, int sy, const TextureManager::RenderInfo& baseInfo) {
        TextureManager::RenderInfo info = baseInfo;
        info.zoom_x *= KysChess::kBiomeKitSpriteScale;
        info.zoom_y *= KysChess::kBiomeKitSpriteScale;
        textures->renderTexture(tex, sx, sy, info);
    };

    const double atmosphereTimeSec = static_cast<double>(SDL_GetTicks()) * 0.001;
    const double animTimeSec = static_cast<double>(Engine::getInstance()->presentedTicks()) * 0.001;
    const Rect atmosBaseRect{
        (-view_y_ + view_x_ + COORD_COUNT) * TILE_W - render_center_x_ - x_,
        (view_y_ + view_x_) * TILE_H - render_center_y_ - y_,
        sceneW,
        sceneH,
    };
    const Rect atmosDstRect{ 0, 0, sceneW, sceneH };

    auto earth_texture = Engine::getInstance()->getTexture("searth");
    if (biome_kit_plan_)
    {
        const TextureManager::RenderInfo groundInfo{};
        const int rate = TILE_W / 18;
        for (int sum = -view_sum_region_; sum <= view_sum_region_ + 20; sum++)
        {
            for (int i = -view_width_region_; i <= view_width_region_; i++)
            {
                const int ix = view_x_ + i + (sum / 2);
                const int iy = view_y_ - i + (sum - sum / 2);
                if (isOutLine(ix, iy))
                {
                    continue;
                }
                auto p = getPositionOnRender(ix, iy, view_x_, view_y_);
                p.x += x_;
                p.y += y_;
                const int bh = submap_info_->BuildingHeight(ix, iy) * rate;
                const int groundY = (bh > 2) ? (p.y - bh) : p.y;
                const auto& cell = biome_kit_plan_->at(ix, iy);
                if (auto* gTex = resolveKitTexture(cell.ground))
                {
                    if (bh > 2)
                    {
                        // Fill the grass skirt and extrude a dark 3D vertical platform riser beneath elevated cabin decks.
                        const int periodic = (ix % 4) + (iy % 4) * 4;
                        if (auto* baseGrass = resolveKitTexture({ KysChess::BiomeKitPack::SharedNature, KysChess::NatureKitSprite::kGroundGrassBase + periodic }))
                        {
                            renderKitSprite(baseGrass, p.x, p.y, groundInfo);
                        }
                        TextureManager::RenderInfo riserInfo = groundInfo;
                        riserInfo.c = { 56, 48, 42, 255 };
                        renderKitSprite(gTex, p.x, p.y - 2, riserInfo);
                        riserInfo.c = { 76, 66, 58, 255 };
                        renderKitSprite(gTex, p.x, p.y - (bh / 2) - 1, riserInfo);
                    }
                    renderKitSprite(gTex, p.x, groundY, groundInfo);
                    if (auto* ovTex = resolveKitTexture(cell.groundOverlay))
                    {
                        renderKitSprite(ovTex, p.x, groundY, groundInfo);
                    }
                    if (auto* ov2Tex = resolveKitTexture(cell.groundSecondaryOverlay))
                    {
                        renderKitSprite(ov2Tex, p.x, groundY, groundInfo);
                    }
                }
                else
                {
                    const int num = submap_info_->Earth(ix, iy) / 2;
                    if (num > 0)
                    {
                        textures->renderTexture("smap", num, p.x, p.y);
                    }
                }
            }
        }
        shadow_casters_.clear();
        auto appendSubCaster = [&](TextureWarpper* tex, int footX, int footY, float scale, std::optional<int> phase) {
            if (!tex) return;
            tex->load();
            const int frameIdx = phase
                ? TextureManager::cyclicFrameIndex(*tex, animTimeSec, *phase)
                : 0;
            auto* rawTex = tex->getTexture(frameIdx);
            if (!rawTex) return;
            const Rect src = tex->sourceRect(frameIdx);
            shadow_casters_.push_back({
                .texture = rawTex,
                .srcRect = SDL_Rect{ src.x, src.y, src.w, src.h },
                .footX = static_cast<float>(footX),
                .footY = static_cast<float>(footY),
                .dx = static_cast<float>(tex->dx),
                .dy = static_cast<float>(tex->dy),
                .scaledW = static_cast<float>(tex->w) * scale,
                .scaledH = static_cast<float>(tex->h) * scale,
                .opacity = 1.0f,
            });
        };
        for (int sum = -view_sum_region_ - 4; sum <= view_sum_region_ + 20; sum++)
        {
            for (int i = -view_width_region_ - 2; i <= view_width_region_ + 2; i++)
            {
                const int ix = view_x_ + i + (sum / 2);
                const int iy = view_y_ - i + (sum - sum / 2);
                if (isOutLine(ix, iy))
                {
                    continue;
                }
                auto p = getPositionOnRender(ix, iy, view_x_, view_y_);
                p.x += x_;
                p.y += y_;
                const int bh = submap_info_->BuildingHeight(ix, iy) * rate;
                const int footY = p.y - bh;
                const int animPhase = ix * 3 + iy * 5;
                const auto* event = submap_info_->Event(ix, iy);
                const int eventNum = event ? (event->CurrentPic / 2) : 0;
                const auto eventKitRef = (eventNum > 0)
                    ? KysChess::resolveSubMapEventBiomeKitSprite(submap_id_, eventNum)
                    : KysChess::BiomeKitSpriteRef{};
                TextureWarpper* kitEventTex = resolveKitTexture(eventKitRef);
                const int bldgNum = submap_info_->Building(ix, iy) / 2;
                const bool eventReplacesBuilding = kitEventTex && (bldgNum == 1233 || bldgNum == 1234);

                const auto& cell = biome_kit_plan_->at(ix, iy);
                if (!eventReplacesBuilding)
                {
                    if (KysChess::BattleAtmosphere::castsSilhouetteShadow(cell.foregroundPrimary))
                    {
                        appendSubCaster(
                            resolveKitTexture(cell.foregroundPrimary), p.x, footY, KysChess::kBiomeKitSpriteScale, animPhase);
                    }
                    if (KysChess::BattleAtmosphere::castsSilhouetteShadow(cell.foregroundSecondary))
                    {
                        appendSubCaster(
                            resolveKitTexture(cell.foregroundSecondary), p.x, footY, KysChess::kBiomeKitSpriteScale, animPhase);
                    }
                }
                if (ix == man_x_ && iy == man_y_)
                {
                    appendSubCaster(textures->getTexture("smap", calManPic()), p.x, footY, 1.0f, std::nullopt);
                }
                if (eventNum > 0)
                {
                    if (kitEventTex)
                    {
                        appendSubCaster(kitEventTex, p.x, footY, KysChess::kBiomeKitSpriteScale, animPhase);
                    }
                    else
                    {
                        appendSubCaster(textures->getTexture("smap", eventNum), p.x, footY, 1.0f, std::nullopt);
                    }
                }
            }
        }
        constexpr std::size_t kLayerCells = static_cast<std::size_t>(SUBMAP_COORD_COUNT) * SUBMAP_COORD_COUNT;
        atmosphere_.updateCastShadows(
            &*biome_kit_plan_,
            { view_x_, view_y_ },
            view_width_region_ + 2,
            view_sum_region_ + 4,
            { &submap_info_->LayerData(4, 0, 0), kLayerCells },
            rate);
        atmosphere_.drawClassicGroundLighting(
            Engine::getInstance(), &*biome_kit_plan_, atmosBaseRect, atmosDstRect, sceneW, sceneH, atmosphereTimeSec, shadow_casters_);
    }
    else if (earth_texture)
    {
        auto p = getPositionOnWholeEarth(view_x_, view_y_);
        int w = render_center_x_ * 2;
        int h = render_center_y_ * 2;
        // Position is the center; subtract half the viewport size for blitting.
        Rect rect0 = { p.x - render_center_x_, p.y - render_center_y_, w, h }, rect1 = { 0, 0, w, h };
        if (rect0.x < 0)
        {
            rect1.x = -rect0.x;
            rect0.x = 0;
        }
        if (rect0.y < 0)
        {
            rect1.y = -rect0.y;
            rect0.y = 0;
        }
        constexpr std::array<Color, 4> color_v{
            Color{ 255, 255, 255, 255 }, Color{ 255, 255, 255, 255 },
            Color{ 255, 255, 255, 255 }, Color{ 255, 255, 255, 255 }
        };
        constexpr std::array<float, 4> brightness_v{ 0.25f, 0.0f, 0.0f, 0.0f };
        Engine::getInstance()->renderTextureLight(earth_texture, &rect0, &rect1, color_v, brightness_v);
    }
    else
    {
        for (int sum = -view_sum_region_; sum <= view_sum_region_ + 15; sum++)
        {
            for (int i = -view_width_region_; i <= view_width_region_; i++)
            {
                int ix = view_x_ + i + (sum / 2);
                int iy = view_y_ - i + (sum - sum / 2);
                auto p = getPositionOnRender(ix, iy, view_x_, view_y_);
                p.x += x_;
                p.y += y_;
                if (!isOutLine(ix, iy))
                {
                    int bh = submap_info_->BuildingHeight(ix, iy);
                    int num = submap_info_->Earth(ix, iy) / 2;
                    if (num > 0 && bh <= 2)
                    {
                        textures->renderTexture("smap", num, p.x, p.y);
                    }
                }
            }
        }
    }

    for (int sum = -view_sum_region_; sum <= view_sum_region_ + 20; sum++)
    {
        for (int i = -view_width_region_; i <= view_width_region_; i++)
        {
            int ix = view_x_ + i + (sum / 2);
            int iy = view_y_ - i + (sum - sum / 2);
            auto p = getPositionOnRender(ix, iy, view_x_, view_y_);
            p.x += x_;
            p.y += y_;
            if (!isOutLine(ix, iy))
            {
                int rate = TILE_W / 18;
                int bh = submap_info_->BuildingHeight(ix, iy) * rate;
                int num = submap_info_->Earth(ix, iy) / 2;
                if (!biome_kit_plan_ && (GameUtil::isLegacyBrowser() || (num > 0 && bh > 2 && !earth_texture)))
                {
                    textures->renderTexture("smap", num, p.x, p.y);
                }
                if (ix == cursor_x_ && iy == cursor_y_)
                {
                    renderMouseCursorFloor(p.x, p.y - bh);
                }
                std::vector<Color> color_v(4, { 255, 255, 255, 255 });
                std::vector<float> brightness_v = { 0.0f, 0.0f, 0.0f, 0.0f };
                const TextureManager::RenderInfo litInfo{
                    .c = { 255, 255, 255, 255 },
                    .alpha = 255,
                    .zoom_x = 1,
                    .zoom_y = 1,
                    .angle = 0,
                    .white = 0,
                    .color_v = color_v,
                    .brightness_v = brightness_v,
                };
                TextureManager::RenderInfo kitLitInfo = litInfo;
                kitLitInfo.animationPhase = ix * 3 + iy * 5;

                auto event = submap_info_->Event(ix, iy);
                const int event_num = event ? (event->CurrentPic / 2) : 0;
                const auto eventKitRef = (event_num > 0)
                    ? KysChess::resolveSubMapEventBiomeKitSprite(submap_id_, event_num)
                    : KysChess::BiomeKitSpriteRef{};
                TextureWarpper* kitEventTex = resolveKitTexture(eventKitRef);

                num = submap_info_->Building(ix, iy) / 2;
                const bool eventReplacesBuilding = kitEventTex && (num == 1233 || num == 1234);
                bool drewKitBuilding = false;
                bool suppressedClassic = false;
                if (biome_kit_plan_ && !eventReplacesBuilding)
                {
                    const auto& cell = biome_kit_plan_->at(ix, iy);
                    if (auto* fg1 = resolveKitTexture(cell.foregroundPrimary))
                    {
                        renderKitSprite(fg1, p.x, p.y - bh, kitLitInfo);
                        drewKitBuilding = true;
                        if (auto* fg2 = resolveKitTexture(cell.foregroundSecondary))
                        {
                            renderKitSprite(fg2, p.x, p.y - bh, kitLitInfo);
                        }
                    }
                    else if (cell.classicReplacement.valid() && resolveKitTexture(cell.classicReplacement))
                    {
                        suppressedClassic = true;
                    }
                }
                if (num > 0 && !eventReplacesBuilding && !drewKitBuilding && !suppressedClassic)
                {
                    textures->renderTexture("smap", num, p.x, p.y - bh, litInfo);
                }
                if (ix == man_x_ && iy == man_y_)
                {
                    man_pic_ = calManPic();
                    textures->renderTexture("smap", man_pic_, p.x, p.y - bh, litInfo);
                }
                if (event_num > 0)
                {
                    if (kitEventTex)
                    {
                        renderKitSprite(kitEventTex, p.x, p.y - bh, kitLitInfo);
                    }
                    else
                    {
                        textures->renderTexture("smap", event_num, p.x, p.y - bh, litInfo);
                    }
                }
                // Decorations always render after actors and events to preserve original depth ordering.
                num = submap_info_->Decoration(ix, iy) / 2;
                if (num > 0)
                {
                    const int decoY = p.y - submap_info_->DecorationHeight(ix, iy) * rate;
                    TextureWarpper* decoKitTex = biome_kit_plan_
                        ? resolveKitTexture(biome_kit_plan_->at(ix, iy).decoration)
                        : nullptr;
                    if (decoKitTex)
                    {
                        renderKitSprite(decoKitTex, p.x, decoY, kitLitInfo);
                    }
                    else
                    {
                        textures->renderTexture("smap", num, p.x, decoY, litInfo);
                    }
                }
            }
        }
    }
    if (biome_kit_plan_)
    {
        atmosphere_.drawSceneOverlay(
            Engine::getInstance(),
            sceneW,
            sceneH,
            static_cast<float>(atmosBaseRect.x),
            static_cast<float>(atmosBaseRect.y),
            atmosphereTimeSec);
    }
    Engine::getInstance()->renderTextureToMain("scene");
    Weather::getInstance()->draw();

    if (submap_id_ == 53 && isInputOwner())
    {
        using namespace KysChess::ChessUiStyle;
        const auto pointer = PointerInput::instance().logicalPointerUiPosition();
        const auto& frame = preparation_button_;
        const bool hovered = pointer.x >= frame.x && pointer.x < frame.x + frame.w
            && pointer.y >= frame.y && pointer.y < frame.y + frame.h;
        panel(frame.x, frame.y, frame.w, frame.h);
        controlSurface(frame, { .hovered = hovered });
        asset("chess-preparation", iconId(Icon::Formation), { frame.x + 16, frame.y + 14, 28, 28 });
        label("整備  [Q]", 22, frame.x + 60, frame.y + 17, gold, frame.w - 72);
    }
}

Widget::PointerResult SubScene::onPointerEvent(const PointerEvent& event)
{
    if (event.button != SDL_BUTTON_LEFT)
    {
        return PointerResult::Ignored;
    }
    if (event.phase == PointerPhase::ButtonDown)
    {
        return event.insidePresent ? PointerResult::Captured : PointerResult::Ignored;
    }
    if (event.phase != PointerPhase::ButtonUp)
    {
        return PointerResult::Handled;
    }
    if (GameUtil::isMobileDevice()
        && Engine::getTicks() - GameUtil::lastDialogDismissTime() < GameUtil::DIALOG_DISMISS_DELAY_MS)
    {
        return PointerResult::Handled;
    }

    if (submap_id_ == 53 && isInputOwner()
        && event.uiPosition.x >= preparation_button_.x && event.uiPosition.x < preparation_button_.x + preparation_button_.w
        && event.uiPosition.y >= preparation_button_.y && event.uiPosition.y < preparation_button_.y + preparation_button_.h)
    {
        activate(
            [this](UiFlow ui) -> UiTask<void>
            {
                co_await openQuickChessMenu(ui);
            });
        return PointerResult::Handled;
    }

    const int x = man_x_;
    const int y = man_y_;
    setMouseEventPoint(-1, -1);
    const Point p = getMousePosition(event.uiPosition.x, event.uiPosition.y, x, y);
    way_que_.clear();
    if (isCannotPassEvent(p.x, p.y))
    {
        FindWay(x, y, p.x, p.y);
        if (!way_que_.empty())
        {
            way_que_ = std::vector<Point>(way_que_.begin() + 1, way_que_.end());
            setMouseEventPoint(p.x, p.y);
        }
    }
    else if (isCanPassEvent1(p.x, p.y) && calDistance(p.x, p.y, x, y) == 1)
    {
        FindWay(x, y, x, y);
        setMouseEventPoint(p.x, p.y);
    }
    else if (canWalk(p.x, p.y))
    {
        FindWay(x, y, p.x, p.y);
    }
    return PointerResult::Handled;
}

UiTask<void> SubScene::openQuickChessMenu(UiFlow& ui)
{
    // Preparation is an overlay layer; preserve character, camera, and scene animations when reopening.
    way_que_.clear();
    setMouseEventPoint(-1, -1);
    co_await chess_mod_->showContextMenu(ui);
}

UiTask<void> SubScene::animate(UiFlow ui)
{
    auto nextSprite = Engine::getTicks();
    for (;;)
    {
        co_await ui.nextAnimationTick();
        ++rest_time_;
        if (rest_time_ > 50)
        {
            step_ = 0;
        }
        const auto now = Engine::getTicks();
        if (now >= nextSprite)
        {
            nextSprite = now + 200;
            for (int index = 0; index < SUBMAP_EVENT_COUNT; ++index)
            {
                auto* event = submap_info_->Event(index);
                if (event->BeginPic < event->EndPic)
                {
                    ++event->CurrentPic;
                    if (event->CurrentPic > event->EndPic)
                    {
                        event->CurrentPic = event->BeginPic;
                    }
                }
            }
        }
        cloud_group_->advance(man_x_, man_y_, render_center_x_, render_center_y_);
    }
}

void SubScene::tryWalk(int x, int y)
{
    if (canWalk(x, y))
    {
        man_x_ = x;
        man_y_ = y;
        view_x_ = x;
        view_y_ = y;
    }
    step_++;
    if (step_ >= MAN_PIC_COUNT)
    {
        step_ = 1;
    }
    rest_time_ = 0;
}

UiTask<bool> SubScene::checkEvent(UiFlow& ui, int x, int y, int tw)
{
    getTowardsPosition(man_x_, man_y_, tw, &x, &y);
    int event_index_submap = submap_info_->EventIndex(x, y);
    if (event_index_submap >= 0)
    {
        int id = 0;
        if (tw != Towards_None)
        {
            id = submap_info_->Event(x, y)->Event1;
            if (id > 0)
            {
                step_ = 0;
            }
        }
        else
        {
            id = submap_info_->Event(x, y)->Event3;
        }
        if (id > 0)
        {
            co_return co_await chess_mod_->interact(ui, submap_info_->ID);
        }
    }
    co_return false;
}

bool SubScene::isBuilding(int x, int y)
{
    return submap_info_->Building(x, y) > 0 && submap_info_->Building(x, y) < 9999;
    //if (current_submap_->Building(x, y) >= -2 && current_submap_->Building(x, y) <= 0)
    //{
    //    return false;
    //}
    //else
    //{
    //    return true;
    //}
}

bool SubScene::isWater(int x, int y)
{
    int num = submap_info_->Earth(x, y) / 2;
    if (num >= 179 && num <= 181 || num == 261 || num == 511 || num >= 662 && num <= 665 || num == 674)
    {
        return true;
    }
    return false;
}

bool SubScene::isCanPassEvent1(int x, int y)
{
    const auto* event = submap_info_->Event(x, y);
    return event && !event->CannotWalk && event->Event1 > 0;
}

bool SubScene::isCannotPassEvent(int x, int y)
{
    auto e = submap_info_->Event(x, y);
    if (e && (e->CannotWalk || isBuilding(x, y)))    // Checking isBuilding here might not be right.
    {
        return true;
    }
    return false;
}

bool SubScene::isExit(int x, int y)
{
    if (chess_mod_->blockExit(submap_info_->ID)) { return false; }
    if (submap_info_->ExitX[0] == x && submap_info_->ExitY[0] == y || submap_info_->ExitX[1] == x && submap_info_->ExitY[1] == y || submap_info_->ExitX[2] == x && submap_info_->ExitY[2] == y)
    {
        completed_ = true;
        //Save::getInstance()->InSubMap = 1;
        return true;
    }
    return false;
}

bool SubScene::isJumpSubScene(int x, int y)
{
    if (submap_info_->JumpSubMap >= 0 && man_x_ == submap_info_->JumpX && man_y_ == submap_info_->JumpY)
    {
        int x, y;
        auto new_submap = Save::getInstance()->getSubMapInfo(submap_info_->JumpSubMap);
        if (submap_info_->MainEntranceX1 != 0)
        {
            // If the previous scene has a normal main-map entrance, place the player at the new scene's entrance.
            x = new_submap->EntranceX;
            y = new_submap->EntranceY;
        }
        else
        {
            // If the previous scene cannot be entered from the main map, place the player at the jump-return position.
            x = new_submap->JumpReturnX;
            y = new_submap->JumpReturnY;
        }
        forceJumpSubScene(submap_info_->JumpSubMap, x, y);
        return true;
    }
    return false;
}

bool SubScene::canWalk(int x, int y)
{
    return !isOutLine(x, y) && !isBuilding(x, y) && !isWater(x, y) && !isCannotPassEvent(x, y);
}

void SubScene::forceExit()
{
    setVisible(false);
    completed_ = true;
}

void SubScene::forceJumpSubScene(int submap_id, int x, int y)
{
    setID(submap_id);
    setManViewPosition(x, y);
    reDrawEarthTexture();
}

void SubScene::reDrawEarthTexture()
{
    if (biome_kit_plan_)
    {
        return;
    }
    auto earth_texture = Engine::getInstance()->getTexture("searth");
    if (earth_texture == nullptr)
    {
        return;
    }
    Engine::getInstance()->setRenderTarget(earth_texture);
    Engine::getInstance()->fillColor({ 0, 0, 0, 255 }, 0, 0, COORD_COUNT * TILE_W * 2, COORD_COUNT * TILE_H * 2);

    auto* textures = TextureManager::getInstance();
    // The difference is the offset between the screen center and the full-map texture center.
    for (int i1 = 0; i1 < COORD_COUNT; i1++)
    {
        for (int i2 = 0; i2 < COORD_COUNT; i2++)
        {
            auto p = getPositionOnWholeEarth(i1, i2);
            int h = submap_info_->BuildingHeight(i1, i2);
            int num = submap_info_->Earth(i1, i2) / 2;
            // Flat ground
            if (num > 0 && h <= 2)
            {
                textures->renderTexture("smap", num, p.x, p.y);
            }
        }
    }
    Engine::getInstance()->resetRenderTarget();
}

UiTask<void> SubScene::interact(UiFlow ui)
{
    co_await checkEvent(ui, man_x_, man_y_, towards_);
}

UiTask<void> SubScene::openSystemMenu(UiFlow ui)
{
    if (submap_id_ == 53)
        co_await openQuickChessMenu(ui);
    else
        co_await chess_mod_->showSystemMenu(ui);
}

UiTask<void> SubScene::advance(UiFlow ui)
{
    auto& view = *this;
    auto engine = Engine::getInstance();
    int x = view.man_x_, y = view.man_y_;

    co_await view.checkEvent(ui, x, y);
    if (view.isExit(x, y) || view.isJumpSubScene(x, y))
    {
        view.way_que_.clear();
        view.total_step_ = 0;
    }
    // Keyboard movement: check the 4 directional keys.
    if (engine->getTicks() - view.pre_pressed_ticks_ > view.key_walk_delay_)
    {
        view.pre_pressed_ticks_ = engine->getTicks();
        const auto pressed = view.readMovementKey();

        if (pressed)
        {
            if (view.total_step_ < 1 || view.total_step_ >= view.first_step_delay_)
            {
                view.changeTowardsByKey(pressed);
                view.getTowardsPosition(view.man_x_, view.man_y_, view.towards_, &x, &y);
                view.tryWalk(x, y);
            }
            view.total_step_++;
        }
        else
        {
            if (view.rest_time_ > 2)
            {
                view.total_step_ = 0;
            }
        }
        if (!view.way_que_.empty())
        {
            Point p = view.way_que_.back();
            x = p.x;
            y = p.y;
            if (view.calDistance(view.man_x_, view.man_y_, x, y) <= 1)
            {
                auto tw = view.calTowards(view.man_x_, view.man_y_, x, y);
                if (tw != Towards_None)
                {
                    view.towards_ = tw;
                }
                view.tryWalk(x, y);
                view.way_que_.pop_back();
                if (view.way_que_.empty() && view.mouse_event_x_ >= 0 && view.mouse_event_y_ >= 0)
                {
                    auto tw = view.calTowards(view.man_x_, view.man_y_, view.mouse_event_x_, view.mouse_event_y_);
                    if (tw != Towards_None)
                    {
                        view.towards_ = tw;
                    }
                    co_await view.checkEvent(ui, view.man_x_, view.man_y_, view.towards_);
                    view.setMouseEventPoint(-1, -1);
                }
            }
            else
            {
                view.way_que_.clear();
            }
            //if (isExit(x, y)) { way_que_.clear(); }
        }
    }
    view.calCursorPosition(view.view_x_, view.view_y_);
}

UiTask<int> SubScene::run(UiFlow& ui)
{
    completed_ = false;
    auto& view = *this;
    UiFlow::LocationScope location(ui, view);
    UiScopeExit cleanup([&]
                        {
                            Audio::getInstance()->playMusic(view.exit_music_);
                        });

    co_return co_await ui.run(view, runScene(ui, animate(ui)));
}

UiTask<void> SubScene::initialize(UiFlow ui)
{
    auto& view = *this;
    view.calViewRegion();

    for (int i = 0; i < SUBMAP_EVENT_COUNT; i++)
    {
        auto e = view.submap_info_->Event(i);
        if (e->BeginPic < e->EndPic)
        {
            e->CurrentPic = e->BeginPic + e->PicDelay * 2 % (e->EndPic - e->BeginPic);
        }
    }

    // Pre-bake the entire ground into one texture to reduce draw calls on classic non-BiomeKit maps
    // (skipped when BiomeKit renders directly, or on legacy/4096-capped renderers).
    if (view.biome_kit_plan_
        || !KysChess::supportsFullMapEarthCanvas(
            Engine::getInstance()->getMaxTextureSize(), GameUtil::isLegacyBrowser()))
    {
        Engine::getInstance()->destroyTexture("searth");
    }
    else
    {
        Engine::getInstance()->createRenderedTexture("searth", view.COORD_COUNT * view.TILE_W * 2, view.COORD_COUNT * view.TILE_H * 2);
        view.reDrawEarthTexture();
    }
    //Engine::getInstance()->saveTexture(earth_texture, std::format("{}.bmp", submap_id_).c_str());

    // scene_name->setFontSize(24);
    // scene_name->setText(submap_info_->Name);
    // scene_name->setPosition(Engine::getInstance()->getUIWidth() / 2 -
    // Font::getTextDrawSize(submap_info_->Name) / 2 * 12, 100);

    const bool newChessGame = co_await view.chess_mod_->onSubSceneEntrance(ui, view.submap_id_);
    if (view.submap_id_ == 53)
    {
        if (newChessGame)
        {
            // Event 0 on Leigu Mountain is Su Xinghe; walk next to him via existing pathfinding, then open preparation.
            const auto* host = view.submap_info_->Event(0);
            assert(host && host->Event1 > 0);
            const int hostX = view.submap_info_->Event(0)->X(), hostY = view.submap_info_->Event(0)->Y();
            view.FindWay(view.man_x_, view.man_y_, hostX, hostY);
            std::erase_if(view.way_que_, [=](const Point& point)
                          {
                              return point.x == hostX && point.y == hostY;
                          });
            assert(!view.way_que_.empty());
            view.setMouseEventPoint(hostX, hostY);
        }
        else
        {
            co_await view.openQuickChessMenu(ui);
        }
    }
}
