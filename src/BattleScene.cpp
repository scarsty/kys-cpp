#include "BattleScene.h"
#include "Audio.h"
#include "SpriteMetadata.h"
#include "MapEffects.h"
#include "BattleNetwork.h"    //必须在Audio之前
#include "DrawableOnCall.h"
#include "Event.h"
#include "Font.h"
#include "GameUtil.h"
#include "MainScene.h"
#include "Menu.h"
#include "Random.h"
#include "Save.h"
#include "ShowExp.h"
#include "ShowRoleDifference.h"
#include "TeamMenu.h"
#include "UIRenderer.h"
#include "Weather.h"
#include "strfunc.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <string>

static void drawEffectFrame(const std::string& path, int frame, int x, int y,
    const TextureRenderInfo& info = { { 255, 255, 255, 255 }, 224 })
{
    auto textures = TextureManager::getInstance();
    auto effect = textures->getTexture(path, frame);
    SpriteMetadata::effect(effect, x, y, info.alpha);
    textures->renderTexture(effect, x, y, info);
}

BattleScene::BattleScene()
{
    full_window_ = 1;
    COORD_COUNT = BATTLEMAP_COORD_COUNT;

    earth_layer_.resize(COORD_COUNT);
    building_layer_.resize(COORD_COUNT);
    select_layer_.resize(COORD_COUNT);
    effect_layer_.resize(COORD_COUNT);

    role_layer_.resize(COORD_COUNT);

    battle_menu_ = std::make_shared<BattleActionMenu>(this);
    battle_menu_->setPosition(160, 200);
    head_self_ = std::make_shared<Head>();
    addChild(head_self_);
    battle_cursor_ = std::make_shared<BattleCursor>(this);
    save_ = Save::getInstance();
    rand_.set_seed();
    prev_music_ = Audio::getInstance()->getCurrentMusic();
    easy_block_ = GameUtil::getInstance()->getInt("game", "easy_block", 0);

    // 战场不画云。
    //cloud_group_ = std::make_shared<CloudGroup>();
    //cloud_group_->init(10, COORD_COUNT * TILE_W * 2, COORD_COUNT * TILE_H * 2);
    //addChild(cloud_group_);
}

BattleScene::BattleScene(int id) :
    BattleScene()
{
    setID(id);
}

BattleScene::~BattleScene()
{
    Audio::getInstance()->playMusic(prev_music_);
}

void BattleScene::setID(int id)
{
    battle_id_ = id;
    info_ = BattleMap::getInstance()->getBattleInfo(id);

    BattleMap::getInstance()->copyLayerData(info_->BattleFieldID, 0, &earth_layer_);
    BattleMap::getInstance()->copyLayerData(info_->BattleFieldID, 1, &building_layer_);

    role_layer_.setAll(nullptr);
    select_layer_.setAll(-1);
    effect_layer_.setAll(-1);
}

int BattleScene::getTowardsByKey(Keycode key)
{
    if (!usePaperPresentation())
    {
        return Scene::getTowardsByKey(key);
    }
    FPoint screen_direction;
    switch (key)
    {
    case K_LEFT: screen_direction = { -1, 0 }; break;
    case K_RIGHT: screen_direction = { 1, 0 }; break;
    case K_UP: screen_direction = { 0, -1 }; break;
    case K_DOWN: screen_direction = { 0, 1 }; break;
    default: return Towards_None;
    }
    int ui_width = 0;
    int ui_height = 0;
    Engine::getInstance()->getUISize(ui_width, ui_height);
    return getTowardsByMouse(int((render_center_x_ + screen_direction.x * render_center_x_) * ui_width
                                 / (render_center_x_ * 2.0f)),
        int((render_center_y_ + screen_direction.y * render_center_y_) * ui_height
            / (render_center_y_ * 2.0f)));
}

int BattleScene::getTowardsByMouse(int mouse_x, int mouse_y)
{
    if (!usePaperPresentation())
    {
        return Scene::getTowardsByMouse(mouse_x, mouse_y);
    }
    int ui_width = 0;
    int ui_height = 0;
    Engine::getInstance()->getUISize(ui_width, ui_height);
    FPoint mouse = { mouse_x * render_center_x_ * 2.0f / ui_width, mouse_y * render_center_y_ * 2.0f / ui_height };
    Pointf origin = paperTileCenter(select_x_, select_y_);
    auto projected_origin = paper_camera_.getProj({ origin });
    if (projected_origin.empty())
    {
        return Towards_None;
    }
    FPoint target = { mouse.x - projected_origin[0].x, mouse.y - projected_origin[0].y };
    float target_length = std::hypot(target.x, target.y);
    if (target_length < 1.0f)
    {
        return Towards_None;
    }
    target.x /= target_length;
    target.y /= target_length;
    int best_towards = Towards_None;
    float best_dot = -2.0f;
    for (int towards = Towards_RightUp; towards <= Towards_LeftDown; towards++)
    {
        int x = select_x_;
        int y = select_y_;
        getTowardsPosition(select_x_, select_y_, towards, &x, &y);
        auto projected = paper_camera_.getProj({ paperTileCenter(x, y) });
        if (projected.empty())
        {
            continue;
        }
        FPoint direction = { projected[0].x - projected_origin[0].x, projected[0].y - projected_origin[0].y };
        float length = std::hypot(direction.x, direction.y);
        if (length < 1.0f)
        {
            continue;
        }
        float dot = (direction.x * target.x + direction.y * target.y) / length;
        if (dot > best_dot)
        {
            best_dot = dot;
            best_towards = towards;
        }
    }
    return best_towards;
}

Point BattleScene::getMousePosition(int mouse_x, int mouse_y, int view_x, int view_y)
{
    if (!usePaperPresentation())
    {
        return Scene::getMousePosition(mouse_x, mouse_y, view_x, view_y);
    }
    int ui_width = 0;
    int ui_height = 0;
    Engine::getInstance()->getUISize(ui_width, ui_height);
    FPoint mouse = { mouse_x * render_center_x_ * 2.0f / ui_width, mouse_y * render_center_y_ * 2.0f / ui_height };
    Point result = { view_x, view_y };
    float best_distance = std::numeric_limits<float>::max();
    for (int x = 0; x < COORD_COUNT; x++)
    {
        for (int y = 0; y < COORD_COUNT; y++)
        {
            Pointf point = paperTileCenter(x, y);
            if (paper_camera_.getDepth(point) <= paper_camera_.getNearPlane())
            {
                continue;
            }
            auto projected = paper_camera_.getProj({ point });
            if (projected.empty())
            {
                continue;
            }
            float dx = projected[0].x - mouse.x;
            float dy = projected[0].y - mouse.y;
            float distance = dx * dx + dy * dy;
            if (distance < best_distance)
            {
                best_distance = distance;
                result = { x, y };
            }
        }
    }
    return result;
}

bool BattleScene::usePaperPresentation() const
{
    return GameUtil::getInstance()->getInt("game", "battle_presentation", 0) != 0;
}

void BattleScene::initializePaperPresentation()
{
    paper_presentation_.initialize();
    paper_presentation_.initializeScene(Engine::getInstance(), {
                                                                   .earth_layer = &earth_layer_,
                                                                   .building_layer = &building_layer_,
                                                                   .battle_field_id = info_->BattleFieldID,
                                                                   .coordinate_count = COORD_COUNT,
                                                                   .tile_width = TILE_W,
                                                                   .tile_height = TILE_H,
                                                                   .to_world = [this](int x, int y)
                                                                   {
                                                                       return pos45To90(x, y);
                                                                   },
                                                               });
    auto focus = pos90To45(paper_presentation_.initialFocus().x, paper_presentation_.initialFocus().y);
    select_x_ = focus.x;
    select_y_ = focus.y;
    paper_camera_pitch_ = std::atan(paper_camera_height_ / paper_camera_distance_);
}

void BattleScene::drawPaperPresentation()
{
    Weather::getInstance()->setRenderedByMap(false);
    auto engine = Engine::getInstance();
    paper_camera_height_ = paper_camera_distance_ * std::tan(paper_camera_pitch_);

    Pointf focus = paper_camera_follow_role_ ? paperTileCenter(paper_camera_follow_role_->X(), paper_camera_follow_role_->Y()) : paperTileCenter(select_x_, select_y_);
    paper_camera_.center = focus;
    paper_camera_.pos = focus + paperCameraScale() * Pointf{ std::cos(paper_camera_angle_) * paper_camera_distance_,
        std::sin(paper_camera_angle_) * paper_camera_distance_, paper_camera_height_ };
    paper_camera_.setFov(PaperSky::CameraFov);
    paper_camera_.setViewport(float(render_center_x_ * 2), float(render_center_y_ * 2));

    Pointf view_direction = paper_camera_.center - paper_camera_.pos;
    view_direction.z = 0;
    if (view_direction.norm() == 0)
    {
        view_direction = { 0, 1, 0 };
    }
    view_direction.normTo(1);
    Pointf paper_right = { view_direction.y, -view_direction.x, 0 };
    auto calc_depth = [&](const Pointf& position)
    {
        Pointf offset = position - paper_camera_.pos;
        return offset.x * view_direction.x + offset.y * view_direction.y;
    };

    std::vector<PaperRenderSprite> sprites;
    sprites.reserve(battle_roles_.size());
    auto cal_paper_role_pic = [](Role* role, int visible_face)
    {
        int style = role->ActType;
        if (style < 0 || style >= 5 || role->FightFrame[style] <= 0)
        {
            for (int index = 0; index < 5; index++)
            {
                if (role->FightFrame[index] > 0)
                {
                    return role->FightFrame[index] * visible_face;
                }
            }
            return visible_face;
        }
        int total = 0;
        for (int index = 0; index < style; index++)
        {
            total += role->FightFrame[index] * 4;
        }
        return total + role->FightFrame[style] * visible_face + role->ActFrame;
    };
    for (auto role : battle_roles_)
    {
        if (!role)
        {
            continue;
        }
        PaperRenderSprite sprite;
        Pointf position = paperTileCenter(role->X(), role->Y());
        auto offset = block_role_offsets_.find(role);
        if (offset != block_role_offsets_.end())
        {
            position += paper_right * float(offset->second.x) + Pointf{ 0, 0, float(-offset->second.y) };
        }
        int facing_x = role->X();
        int facing_y = role->Y();
        getTowardsPosition(role->X(), role->Y(), role->FaceTowards, &facing_x, &facing_y);
        Pointf facing = paperTileCenter(facing_x, facing_y) - paperTileCenter(role->X(), role->Y());
        facing.z = 0;
        facing.normTo(1);
        float right = facing.x * paper_right.x + facing.y * paper_right.y;
        float forward = facing.x * view_direction.x + facing.y * view_direction.y;
        int visible_face;
        if (right >= 0)
        {
            visible_face = forward >= 0 ? Towards_RightUp : Towards_RightDown;
        }
        else
        {
            visible_face = forward >= 0 ? Towards_LeftUp : Towards_LeftDown;
        }
        sprite.tex = fighterTexture(role, cal_paper_role_pic(role, visible_face), visible_face);
        sprite.anchor = position;
        sprite.alpha = role->HP <= 0 ? dead_alpha_ : 255;
        if (battle_cursor_->isRunning() && acting_role_ && !acting_role_->isAuto())
        {
            sprite.color = inEffect(acting_role_, role) ? Color{ 255, 255, 255, 255 } : Color{ 128, 128, 128, 255 };
        }
        sprite.depth = calc_depth(position);
        sprites.push_back(std::move(sprite));
    }

    if (effect_id_ >= 0 && acting_role_)
    {
        std::string path = std::format("eft/eft{:03}", effect_id_);
        for (int x = 0; x < COORD_COUNT; x++)
        {
            for (int y = 0; y < COORD_COUNT; y++)
            {
                if (!haveEffect(x, y))
                {
                    continue;
                }
                PaperRenderSprite sprite;
                Pointf position = paperTileCenter(x, y);
                int distance = calDistance(acting_role_->X(), acting_role_->Y(), x, y);
                int texture_frame = effect_frame_ - distance;
                if (effect_attack_area_type_ == 3)
                {
                    texture_frame += rand_.rand_int(3) - rand_.rand_int(3);
                }
                sprite.tex = TextureManager::getInstance()->getTexture(path, texture_frame);
                if (!sprite.tex)
                {
                    continue;
                }
                sprite.anchor = position;
                sprite.alpha = 224;
                sprite.face_camera = true;
                sprite.depth = calc_depth(position);
                sprites.push_back(std::move(sprite));
            }
        }
    }

    PaperFrame frame;
    frame.camera = &paper_camera_;
    frame.sprites = std::move(sprites);
    if (battle_cursor_->isRunning() && acting_role_ && !acting_role_->isAuto())
    {
        frame.ground_overlays.reserve(COORD_COUNT * COORD_COUNT);
        for (int x = 0; x < COORD_COUNT; x++)
        {
            for (int y = 0; y < COORD_COUNT; y++)
            {
                int select_value = select_layer_.data(x, y);
                bool in_effect = battle_cursor_->getMode() == BattleCursor::Action && haveEffect(x, y);
                Color color = select_value < 0 ? Color{ 0, 0, 0, 128 } : Color{ 255, 255, 255, 64 };
                if (in_effect)
                {
                    color = canSelect(x, y) ? Color{ 255, 255, 255, 112 } : Color{ 255, 255, 255, 88 };
                }
                if (x == select_x_ && y == select_y_)
                {
                    color = { 255, 255, 255, 144 };
                }
                Pointf p00 = pos45To90(x, y);
                Pointf p10 = pos45To90(x + 1, y);
                Pointf p01 = pos45To90(x, y + 1);
                Pointf p11 = pos45To90(x + 1, y + 1);
                frame.ground_overlays.push_back({ { p00, p10, p11, p01 }, color });
            }
        }
    }
    frame.role_info_anchors.reserve(battle_roles_.size());
    for (auto role : battle_roles_)
    {
        if (role)
        {
            frame.role_info_anchors.push_back({ role, paperTileCenter(role->X(), role->Y()) });
        }
    }
    frame.current_frame = effect_frame_;
    frame.tile_width = TILE_W;
    frame.tile_width_base = TILE_W_0;
    frame.lock_texture_id = 201;
    frame.scene_width = render_center_x_ * 2;
    frame.scene_height = render_center_y_ * 2;
    frame.render_role_info = [this](Role* role, int x, int y)
    {
        renderExtraRoleInfo(role, x, y);
    };
    paper_presentation_.renderScene(engine, frame);
    renderBattleSceneOverlays();
    engine->renderTextureToMain("scene");
    if (result_ >= 0)
    {
        Engine::getInstance()->fillColor({ 0, 0, 0, 128 }, 0, 0, -1, -1);
    }
}

void BattleScene::handlePaperCameraEvent()
{
    if (!usePaperPresentation())
    {
        return;
    }

    auto engine = Engine::getInstance();
    float rotate = 0;
    float pitch_delta = 0;
    auto right_axis_x = engine->gameControllerGetAxis(GAMEPAD_AXIS_RIGHTX);
    auto right_axis_y = engine->gameControllerGetAxis(GAMEPAD_AXIS_RIGHTY);
    if (std::abs(right_axis_x) >= 6000) { rotate -= GameUtil::clamp(right_axis_x, -20000, 20000) / 20000.0f; }
    if (std::abs(right_axis_y) >= 6000) { pitch_delta += GameUtil::clamp(right_axis_y, -20000, 20000) / 20000.0f; }

    if (engine->checkKeyPress(K_Z)) { paper_camera_distance_ += PaperCameraZoomStep; }
    if (engine->checkKeyPress(K_X)) { paper_camera_distance_ -= PaperCameraZoomStep; }
    paper_camera_distance_ /= engine->consumeTouchPinchScale();
    auto pan = engine->consumeTouchCameraPan();
    pan.x += paper_camera_mouse_pan_.x;
    pan.y += paper_camera_mouse_pan_.y;
    paper_camera_mouse_pan_ = {};
    paper_camera_angle_ += pan.x / engine->getUIWidth() * M_PI;
    paper_camera_pitch_ = std::clamp(paper_camera_pitch_ - pan.y / engine->getUIHeight() * (PaperCameraMaxHeight - PaperCameraMinHeight) / paper_camera_distance_,
        std::atan(PaperCameraMinHeight / paper_camera_distance_),
        std::atan(PaperCameraMaxHeight / paper_camera_distance_));
    auto left_trigger = engine->gameControllerGetAxis(GAMEPAD_AXIS_LEFT_TRIGGER);
    auto right_trigger = engine->gameControllerGetAxis(GAMEPAD_AXIS_RIGHT_TRIGGER);
    if (left_trigger > 6000) { paper_camera_distance_ += PaperCameraZoomStep * GameUtil::clamp(left_trigger, 0, 20000) / 20000.0f; }
    if (right_trigger > 6000) { paper_camera_distance_ -= PaperCameraZoomStep * GameUtil::clamp(right_trigger, 0, 20000) / 20000.0f; }

    paper_camera_angle_ += rotate * PaperCameraRotateSpeed;
    paper_camera_distance_ = std::clamp(paper_camera_distance_, PaperCameraMinDistance, PaperCameraMaxDistance);
    paper_camera_pitch_ = std::clamp(paper_camera_pitch_ + pitch_delta * PaperCameraRotateSpeed,
        std::atan(PaperCameraMinHeight / paper_camera_distance_),
        std::atan(PaperCameraMaxHeight / paper_camera_distance_));
}

void BattleScene::handlePaperCameraInput(EngineEvent& e)
{
    if (!usePaperPresentation())
    {
        return;
    }

    if (e.type == EVENT_MOUSE_WHEEL && e.wheel.y != 0)
    {
        paper_camera_distance_ = std::clamp(paper_camera_distance_ - e.wheel.y * PaperCameraWheelZoomStep,
            PaperCameraMinDistance, PaperCameraMaxDistance);
    }
    if (e.type == EVENT_MOUSE_MOTION && (e.motion.state & SDL_BUTTON_RMASK))
    {
        paper_camera_mouse_pan_.x -= e.motion.xrel;
        paper_camera_mouse_pan_.y -= e.motion.yrel;
    }
}

void BattleScene::draw()
{
    if (usePaperPresentation())
    {
        drawPaperPresentation();
        return;
    }
    Engine::getInstance()->setRenderTarget("scene");
    Engine::getInstance()->fillColor({ 0, 0, 0, 255 }, 0, 0, render_center_x_ * 2, render_center_y_ * 2);

    //地面是否需要亮度的变化，自动人物或者选择位置部分没有运行
    bool need_change_earth_color_ = battle_cursor_->isRunning() && !acting_role_->isAuto();

    //一整块地面
    auto earth_texture = classic_ground_;
    auto origin = getPositionOnRender(0, 0, man_x_, man_y_);
    const bool enhanced = MapEffects::battle(earth_layer_, building_layer_, man_x_, man_y_, Point{ origin.x + x_, origin.y + y_ });
    if (enhanced && need_change_earth_color_)
    {
        Engine::getInstance()->fillColor({ 0, 0, 0, 90 }, 0, 0, -1, -1);
    }
    if (!enhanced && earth_texture)
    {
        Color c = { 255, 255, 255, 255 };
        if (need_change_earth_color_)
        {
            c = { 64, 64, 64, 255 };    //如果地面需要亮度变化，则以画最暗的为主
        }
        Engine::getInstance()->setColor(earth_texture, c);
        auto p = getPositionOnWholeEarth(man_x_, man_y_);
        int w = render_center_x_ * 2;
        int h = render_center_y_ * 2;
        //获取的是中心位置，如贴图应减掉屏幕尺寸的一半
        Rect rect0 = { p.x - render_center_x_ - x_, p.y - render_center_y_ - y_, w, h }, rect1 = { 0, 0, w, h };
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
        if (rect0.w + rect0.x > COORD_COUNT * TILE_W * 2)
        {
            rect0.w = COORD_COUNT * TILE_W * 2 - rect0.x;
            rect1.w = rect0.w;
        }
        if (rect0.h + rect0.y > COORD_COUNT * TILE_H * 2)
        {
            rect0.h = COORD_COUNT * TILE_H * 2 - rect0.y;
            rect1.h = rect0.h;
        }
        Engine::getInstance()->renderTextureLight(earth_texture, &rect0, &rect1, { c, c, c, c }, { 0.25f, 0, 0, 0 });
    }
    for (int sum = -view_sum_region_; (!enhanced || need_change_earth_color_) && sum <= view_sum_region_ + 15; sum++)
    {
        for (int i = -view_width_region_; i <= view_width_region_; i++)
        {
            int ix = man_x_ + i + (sum / 2);
            int iy = man_y_ - i + (sum - sum / 2);
            auto p = getPositionOnRender(ix, iy, man_x_, man_y_);
            p.x += x_;
            p.y += y_;
            if (!isOutLine(ix, iy))
            {
                int num = earth_layer_.data(ix, iy) / 2;
                Color color = { 255, 255, 255, 255 };
                bool need_draw = (earth_texture == nullptr);
                if (need_change_earth_color_)
                {
                    if (select_layer_.data(ix, iy) < 0)
                    {
                        color = { 64, 64, 64, 255 };
                        need_draw = (earth_texture == nullptr);
                    }
                    else
                    {
                        color = { 128, 128, 128, 255 };
                        need_draw = true;
                    }
                    if (battle_cursor_->getMode() == BattleCursor::Action)
                    {
                        if (haveEffect(ix, iy))
                        {
                            need_draw = true;
                            color = { 192, 192, 192, 255 };
                        }
                    }
                    if (ix == select_x_ && iy == select_y_)
                    {
                        color = { 255, 255, 255, 255 };
                    }
                }
                if (need_draw && num > 0)
                {
                    if (!enhanced)
                    {
                        auto textures = TextureManager::getInstance();
                        textures->renderTexture(textures->getBattleTile(num), p.x, p.y, { color });
                    }
                    else if (color.r > 64)
                    {
                        // Keep the actual lit tile, including its wet surface,
                        // under the turn-based movement and target highlights.
                        const float x = float(p.x + 4), y = float(p.y - TILE_H + 8);
                        const float dx = float(TILE_W), dy = float(TILE_H);
                        const SDL_FColor tint = color.r == 128 ? SDL_FColor{ .4f, .88f, 1, .25f }
                            : color.r == 192 ? SDL_FColor{ 1, .4f, .22f, .45f } : SDL_FColor{ 1, .87f, .44f, .65f };
                        SDL_Vertex v[] = { { { x, y - dy }, tint }, { { x + dx, y }, tint },
                            { { x, y + dy }, tint }, { { x - dx, y }, tint } };
                        const int indices[]{ 0, 1, 2, 2, 3, 0 };
                        SDL_RenderGeometry(Engine::getInstance()->getRenderer(), nullptr, v, 4, indices, 6);
                    }
                }
            }
        }
    }
    for (int sum = -view_sum_region_; sum <= view_sum_region_ + 15; sum++)
    {
        for (int i = -view_width_region_; i <= view_width_region_; i++)
        {
            int ix = man_x_ + i + (sum / 2);
            int iy = man_y_ - i + (sum - sum / 2);
            auto p = getPositionOnRender(ix, iy, man_x_, man_y_);
            p.x += x_;
            p.y += y_;
            if (!isOutLine(ix, iy))
            {
                int num = building_layer_.data(ix, iy) / 2;
                if (!enhanced && num > 0)
                {
                    std::vector<float> brightness = Scene::isWallTile(num) ? std::vector<float>{} : std::vector<float>{ 0.5f, 0, 0, 0 };
                    auto textures = TextureManager::getInstance();
                    textures->renderTexture(textures->getBattleTile(num), p.x, p.y,
                        { { 255, 255, 255, 255 }, 255, 1, 1, 0, 0, {}, brightness });
                }
                auto r = role_layer_.data(ix, iy);
                if (r)
                {
                    auto offset = block_role_offsets_.find(r);
                    Color color = { 255, 255, 255, 255 };
                    uint8_t alpha = 255;
                    if (battle_cursor_->isRunning() && !acting_role_->isAuto())
                    {
                        color = { 128, 128, 128, 255 };
                        if (inEffect(acting_role_, r))
                        {
                            color = { 255, 255, 255, 255 };
                        }
                    }
                    int pic = calRolePic(r, r->ActType, r->ActFrame);
                    if (r->HP <= 0)
                    {
                        alpha = dead_alpha_;
                    }
                    if (offset != block_role_offsets_.end())
                    {
                        p.x += offset->second.x;
                        p.y += offset->second.y;
                    }
                    std::vector<float> brightness = alpha == 255 ? std::vector<float>{ 0.5f, 0, 0, 0 } : std::vector<float>{};
                    auto fighter = fighterTexture(r, pic, r->FaceTowards);
                    TextureRenderInfo info{ color, alpha, 1, 1, 0, 0, {}, brightness };
                    if (!enhanced || !SpriteMetadata::drawFighter(fighter, p.x, p.y, info))
                    {
                        TextureManager::getInstance()->renderTexture(fighter, p.x, p.y, info);
                    }
                    renderExtraRoleInfo(r, p.x, p.y);
                }
                if (effect_id_ >= 0 && haveEffect(ix, iy))
                {
                    std::string path = std::format("eft/eft{:03}", effect_id_);
                    int dis = calDistance(acting_role_->X(), acting_role_->Y(), ix, iy);
                    num = effect_frame_ - dis;
                    if (effect_attack_area_type_ == 3)
                    {
                        num += rand_.rand_int(3) - rand_.rand_int(3);
                    }
                    drawEffectFrame(path, num, p.x, p.y,
                        { { 255, 255, 255, 255 }, 224, 1, 1, 0, 0, {}, { 0.5f, 0, 0, 0 } });
                }
            }
        }
    }
    Weather::getInstance()->setRenderedByMap(enhanced);
    renderBattleSceneOverlays();
    Engine::getInstance()->renderTextureToMain("scene");

    if (semi_real_)
    {
        int h = Engine::getInstance()->getWindowHeight();
        TextureManager::getInstance()->renderTexture("title", 202, 200, h - 100);
        for (auto r : battle_roles_)
        {
            int x = 300 + r->Progress / 2;
            uint8_t alpha = 255;
            if (r->HP <= 0)
            {
                alpha = dead_alpha_;
            }
            TextureManager::getInstance()->renderTexture(SpriteMetadata::portrait(r->ID, r->HeadID), x, h - 100, { { 255, 255, 255, 255 }, alpha, 0.25, 0.25 });
        }
    }

    if (result_ >= 0)
    {
        Engine::getInstance()->fillColor({ 0, 0, 0, 128 }, 0, 0, -1, -1);
    }

    //LOG("Battle scene drawn\n");
}

void BattleScene::dealEvent(EngineEvent& e)
{
    handlePaperCameraInput(e);
}

void BattleScene::updateFrame()
{
    if (battle_roles_.empty())
    {
        exitWithResult(0);
    }

    Role* role = nullptr;
    if (semi_real_ == 0)
    {
        //选择位于人物数组中的第一个人
        role = battle_roles_[0];

        //若第一个人已经行动过，说明所有人都行动了，则清除行动状态，重排人物
        if (role->Acted != 0)
        {
            resetRolesAct();
            sortRoles();
            role = battle_roles_[0];
        }
    }
    else
    {
        //首先试图选出一人
        for (auto r : battle_roles_)
        {
            if (r->Progress > 1000)
            {
                role = r;
                break;
            }
        }
        //无法选出人，增加所有人进度条，继续
        if (role == nullptr)
        {
            for (auto r : battle_roles_)
            {
                r->Progress += r->Speed / 4;
            }
            return;
        }
    }

    acting_role_ = role;

    //定位
    man_x_ = role->X();
    man_y_ = role->Y();
    select_x_ = role->X();
    select_y_ = role->Y();
    head_self_->setRole(role);
    head_self_->setState(RunNode::NodePass);

    //行动
    action(role);

    //如果此人成功行动过，则放到队尾
    if (role->Acted)
    {
        if (semi_real_ == 0)
        {
            battle_roles_.erase(battle_roles_.begin());
            battle_roles_.push_back(role);
        }
        else
        {
            role->Progress -= 1000;
            resetRolesAct();
        }
        if (role->HP > 0 && !role->Dead)
        {
            poisonEffect(role);
        }
    }

    //清除被击退的人物
    clearDead();

    //检测战斗结果
    int battle_result = checkResult();

    //我方胜
    if (battle_result >= 0)
    {
        result_ = battle_result;
        if (result_ == 0 || result_ == 1 && fail_exp_)
        {
            calExpGot();
        }
        setExit(true);
    }
}

void BattleScene::dealEvent2(EngineEvent& e)
{
    if (isPressCancel(e))
    {
        for (auto r : battle_roles_)
        {
            if (r->Team == 0 && r->Auto == 1)    //注意：auto为其他值的不能取消
            {
                r->Auto = 0;
            }
        }
    }
}

void BattleScene::onEntrance()
{
    paper_camera_mouse_pan_ = {};
    calViewRegion();

    Audio::getInstance()->playMusic(info_->Music);
    //注意此时才能得到窗口的大小，用来设置头像的位置
    head_self_->setPosition(80, 100);

    //RunElement::addOnRootTop(MainScene::getInstance()->getWeather());
    addChild(Weather::getInstance());

    if (usePaperPresentation())
    {
        initializePaperPresentation();
    }
    else
    {
        makeEarthTexture();    //先生成地面，可以减少一些画图次数，不使用
    }

    readBattleInfo();
    //初始状态
    for (auto r : battle_roles_)
    {
        setRoleInitState(r);
        r->Progress = 0;
    }
    //排序
    sortRoles();
    acting_role_ = battle_roles_[0];
}

void BattleScene::onExit()
{
    //清空全部角色的位置层
    for (auto r : Save::getInstance()->getRoles())
    {
        r->setRolePositionLayer(nullptr);
    }
    //RunElement::removeFromRoot(MainScene::getInstance()->getWeather());
}

void BattleScene::backRun()
{
    handlePaperCameraEvent();

    // 战场不画云。
    //if (cloud_group_)
    //{
    //    cloud_group_->setPositionOnScreen(man_x_, man_y_, render_center_x_, render_center_y_);
    //}
}

//读取战斗信息，确定是选人物还是自动人物
void BattleScene::readBattleInfo()
{
    man_x_ = COORD_COUNT / 2;
    man_y_ = COORD_COUNT / 2;

    if (network_)
    {
        // 网络处理
        unsigned int seed;
        int friends;
        std::vector<RoleSave> sandBoxRoles;
        network_->getResults(seed, friends, sandBoxRoles);
        rand_.set_seed(seed + 1);
        Save::getInstance()->resetRData(sandBoxRoles);
        //设置全部角色的位置层，避免今后出错
        for (auto r : Save::getInstance()->getRoles())
        {
            r->setRolePositionLayer(&role_layer_);
            r->Team = 2;    //先全部设置成不存在的阵营
            r->Auto = 1;
        }
        // 这里代码写的很差，不过先这样吧
        if (network_->isHost())
        {
            // friends_占据前几个
            for (int i = 0; i < friends; i++)
            {
                auto r = Save::getInstance()->getRole(i);
                setupRolePosition(r, 0, info_->TeamMateX[i], info_->TeamMateY[i]);
                friends_.push_back(r);
            }
            // 因为知道friends_大小，可得知几个敌人
            for (int i = 0; i < sandBoxRoles.size() - friends; i++)
            {
                auto r = Save::getInstance()->getRole(i + friends);
                setupRolePosition(r, 1, info_->EnemyX[i], info_->EnemyY[i]);
            }
        }
        else
        {
            // friends_占据后几个
            // 先对方
            for (int i = 0; i < sandBoxRoles.size() - friends; i++)
            {
                auto r = Save::getInstance()->getRole(i);
                // TeamMateX实际是对面的
                setupRolePosition(r, 1, info_->TeamMateX[i], info_->TeamMateY[i]);
            }
            // 然后是自己
            for (int i = 0; i < friends; i++)
            {
                int friend_idx = sandBoxRoles.size() - friends + i;
                auto r = Save::getInstance()->getRole(friend_idx);
                setupRolePosition(r, 0, info_->EnemyX[i], info_->EnemyY[i]);
                friends_.push_back(r);
            }
        }
    }
    else
    {
        // 正常战斗
        //设置全部角色的位置层，避免今后出错
        for (auto r : Save::getInstance()->getRoles())
        {
            r->setRolePositionLayer(&role_layer_);
            r->Team = 2;    //先全部设置成不存在的阵营
            r->Auto = 1;
            r->Dead = 0;
        }

        //首先设置位置和阵营，其他的后面统一处理
        //敌方
        for (int i = 0; i < BATTLE_ENEMY_COUNT; i++)
        {
            auto r = Save::getInstance()->getRole(info_->Enemy[i]);
            if (r)
            {
                battle_roles_.push_back(r);
                r->setPosition(info_->EnemyX[i], info_->EnemyY[i]);
                r->Team = 1;
                readFightFrame(r);
                r->FaceTowards = rand_.rand_int(4);
                man_x_ = r->X();
                man_y_ = r->Y();
            }
        }
        LOG("{}", battle_roles_.size());
        //判断是不是有自动战斗人物
        if (info_->AutoTeamMate[0] >= 0)
        {
            for (int i = 0; i < TEAMMATE_COUNT; i++)
            {
                auto r = Save::getInstance()->getRole(info_->AutoTeamMate[i]);
                if (r)
                {
                    friends_.push_back(r);
                    r->Auto = 2;    //由AI控制
                }
            }
        }
        else
        {
            auto team_menu = std::make_shared<TeamMenu>();
            team_menu->setMode(1);
            team_menu->run();
            friends_ = team_menu->getRoles();
        }
        //队友
        for (int i = 0; i < friends_.size(); i++)
        {
            auto r = friends_[i];
            if (r)
            {
                battle_roles_.push_back(r);
                r->setPosition(info_->TeamMateX[i], info_->TeamMateY[i]);
                r->Team = 0;
            }
        }
    }

    //视角转至第一个敌人
    if (battle_roles_.size() > 0)
    {
        man_x_ = battle_roles_[0]->X();
        man_y_ = battle_roles_[0]->Y();
    }
}

void BattleScene::setRoleInitState(Role* r)
{
    r->Acted = 0;
    r->ExpGot = 0;
    r->clearShowStrings();
    r->FightingFrame = 0;
    r->Moved = 0;
    r->AI_Action = -1;
    r->Show.Effect = -1;
    r->Show.BattleHurt = 0;
    r->Show.ProgressChange = 0;
    r->Progress = 0;
    r->ActType = -1;
    r->ActFrame = 0;

    GameUtil::clamp_int(r->HP, r->MaxHP / 10, r->MaxHP);
    GameUtil::clamp_int(r->MP, r->MaxMP / 10, r->MaxMP);
    r->Sheild = 0;
    if (r->Team == 1)
    {
        r->Sheild = r->Level / 10 + 1;
    }

    // 对方==1 则 自动
    r->Auto = r->Team;

    if (network_)
    {
        r->Competing = true;
        r->Networked = r->Team == 1;
        r->Auto = 0;
    }

    if (network_ || r->Team == 1)
    {
        // 联网，或者敌方都有回复状态的优待
        r->PhysicalPower = (std::max)(r->PhysicalPower, 90);
        r->HP = r->MaxHP;
        r->MP = r->MaxMP;
        r->Poison = 0;
        r->HurtThisFrame = 0;
    }

    //读取动作帧数
    readFightFrame(r);

    setFaceTowardsNearest(r);
    //r->FaceTowards = RandomClassical::rand(4);  //没头苍蝇随意选择面向
}

void BattleScene::setFaceTowardsNearest(Role* r, bool in_effect /*= false*/)
{
    //寻找离自己最近的敌方，设置面向
    int min_distance = COORD_COUNT * COORD_COUNT;
    Role* r_near = nullptr;
    for (auto r1 : battle_roles_)
    {
        if (!in_effect && r->Team != r1->Team || in_effect && inEffect(r, r1))
        {
            int dis = calRoleDistance(r, r1);
            if (dis < min_distance)
            {
                r_near = r1;
                min_distance = dis;
            }
        }
    }
    if (r_near)
    {
        auto tw = calTowards(r->X(), r->Y(), r_near->X(), r_near->Y());
        if (tw != Towards_None)
        {
            r->FaceTowards = tw;
        }
    }
}

void BattleScene::readFightFrame(Role* r)
{
    if (r->FightFrame[0] >= 0)
    {
        return;
    }
    for (int i = 0; i < 5; i++)
    {
        r->FightFrame[i] = 0;
    }
    std::string text_group = std::format("fight/fight{:03}", r->HeadID);
    auto group = TextureManager::getInstance()->getTextureGroup(text_group);
    std::string frame_txt = group->getFileContent("fightframe.txt");
    std::vector<int> frames;
    strfunc::findNumbers(frame_txt, &frames);
    for (int i = 0; i < frames.size() / 2; i++)
    {
        int style = frames[i * 2];
        if (style >= 0 && style < 5) { r->FightFrame[style] = (std::max)(0, frames[i * 2 + 1]); }
    }
    if (frames.empty())
    {
        auto bytes = group->getFileContent("fightframe.ka");
        if (bytes.size() == 10)
        {
            for (int i = 0; i < 5; ++i)
            {
                r->FightFrame[i] = uint8_t(bytes[2 * i]) | (uint8_t(bytes[2 * i + 1]) << 8);
            }
        }
    }
}

TextureWarpper* BattleScene::fighterTexture(Role* role, int frame, int face)
{
    auto textures = TextureManager::getInstance();
    auto fighter = textures->getTexture(std::format("fight/fight{:03}", role->HeadID), frame);
    if (fighter)
    {
        fighter->load();
        if (fighter->getTexture()) { return SpriteMetadata::fighter(fighter, role->ID, role->HeadID); }
    }
    // Non-combat NPCs may only have the four directional standing sprites.
    int first = GameUtil::getInstance()->getInt("constant", "begin_battle_role_pic", 2553);
    int stance = first + role->HeadID * 4 + face;
    if (auto pose = textures->getTexture("battle/stances", stance))
    {
        pose->load();
        if (pose->getTexture()) { return SpriteMetadata::fighter(pose, role->ID, role->HeadID); }
    }
    return textures->getTexture("smap", stance);
}

void BattleScene::sortRoles()
{
    if (semi_real_ == 0)
    {
        std::sort(battle_roles_.begin(), battle_roles_.end(), [](Role* r1, Role* r2)
            {
                return std::make_tuple(r1->Speed, r1->ID, r1->X(), r1->Y()) > std::make_tuple(r2->Speed, r2->ID, r2->X(), r2->Y());
            });
    }
    else
    {
        std::sort(battle_roles_.begin(), battle_roles_.end(), [](Role* r1, Role* r2)
            {
                return std::make_tuple(r1->Progress, r1->ID, r1->X(), r1->Y()) > std::make_tuple(r2->Progress, r2->ID, r2->X(), r2->Y());
            });
    }
}

void BattleScene::resetRolesAct()
{
    for (auto r : battle_roles_)
    {
        r->Acted = 0;
        r->Moved = 0;
        r->ActType = -1;
        r->setPosition(r->X(), r->Y());
    }
}

int BattleScene::calMoveStep(Role* r)
{
    if (r->Moved)
    {
        return 0;
    }
    int speed = r->Speed;
    if (r->Equip0 >= 0)
    {
        auto i = Save::getInstance()->getItem(r->Equip0);
        speed += i->AddSpeed;
    }
    if (r->Equip1 >= 0)
    {
        auto i = Save::getInstance()->getItem(r->Equip1);
        speed += i->AddSpeed;
    }
    return speed / 15 + 1;
}

int BattleScene::calRolePic(Role* r, int style, int frame)
{
    if (style < 0 || style >= 5 || r->FightFrame[style] <= 0)
    {
        style = -1;
    }
    if (style == -1)
    {
        for (int i = 0; i < 5; i++)
        {
            if (r->FightFrame[i] > 0)
            {
                return r->FightFrame[i] * r->FaceTowards;
            }
        }
    }
    else
    {
        int total = 0;
        for (int i = 0; i < 5; i++)
        {
            if (i == style)
            {
                return total + r->FightFrame[style] * r->FaceTowards + frame;
            }
            total += r->FightFrame[i] * 4;
        }
    }
    return r->FaceTowards;
}

void BattleScene::calSelectLayer(int x, int y, int team, int mode, int step /*= 0*/)
{
    if (mode == 0)
    {
        select_layer_.setAll(-1);
        std::vector<Point> cal_stack;
        select_layer_.data(x, y) = step;
        cal_stack.push_back({ x, y });
        int count = 0;
        while (step >= 0)
        {
            std::vector<Point> cal_stack_next;
            auto check_next = [&](Point p1) -> void
            {
                //未计算过且可以走的格子参与下一步的计算
                if (select_layer_.data(p1.x, p1.y) == -1 && canWalk(p1.x, p1.y))
                {
                    select_layer_.data(p1.x, p1.y) = step - 1;
                    cal_stack_next.push_back(p1);
                    count++;
                }
            };
            for (auto p : cal_stack)
            {
                //检测是否在敌方身旁，视情况打开此选项
                if (!isNearEnemy(team, p.x, p.y) || (p.x == x && p.y == y))
                {
                    //检测4个相邻点
                    check_next({ p.x - 1, p.y });
                    check_next({ p.x + 1, p.y });
                    check_next({ p.x, p.y - 1 });
                    check_next({ p.x, p.y + 1 });
                }
                if (count >= COORD_COUNT * COORD_COUNT)
                {
                    break;
                }    //最多计算次数，避免死掉
            }
            if (cal_stack_next.size() == 0)
            {
                break;
            }    //无新的点，结束
            cal_stack = cal_stack_next;
            step--;
        }
    }
    else if (mode == 1)
    {
        for (int ix = 0; ix < COORD_COUNT; ix++)
        {
            for (int iy = 0; iy < COORD_COUNT; iy++)
            {
                select_layer_.data(ix, iy) = step - calDistance(ix, iy, x, y);
            }
        }
    }
    else if (mode == 2)
    {
        select_layer_.setAll(0);
    }
    else if (mode == 3)
    {
        for (int ix = 0; ix < COORD_COUNT; ix++)
        {
            for (int iy = 0; iy < COORD_COUNT; iy++)
            {
                int dx = abs(ix - x);
                int dy = abs(iy - y);
                if (dx == 0 && dy <= step || dy == 0 && dx <= step)
                {
                    select_layer_.data(ix, iy) = 0;
                }
                else
                {
                    select_layer_.data(ix, iy) = -1;
                }
            }
        }
        select_layer_.data(x, y) = -1;
    }
    else
    {
        select_layer_.setAll(-1);
        select_layer_.data(x, y) = 0;
    }
}

void BattleScene::calSelectLayer(Role* r, int mode, int step /*= 0*/)
{
    calSelectLayer(r->X(), r->Y(), r->Team, mode, step);
}

void BattleScene::calSelectLayerByMagic(int x, int y, int team, Magic* magic, int level_index)
{
    if (magic->AttackAreaType == 0 || magic->AttackAreaType == 3)
    {
        calSelectLayer(x, y, team, 1, magic->SelectDistance[level_index]);
    }
    else if (magic->AttackAreaType == 1)
    {
        calSelectLayer(x, y, team, 3, magic->SelectDistance[level_index]);
    }
    else
    {
        calSelectLayer(x, y, team, 4);
    }
}

void BattleScene::calEffectLayer(int x, int y, int select_x, int select_y, Magic* m /*= nullptr*/, int level_index /*= 0*/)
{
    effect_layer_.setAll(-1);

    //若未指定武学，则认为只选择一个点
    if (m == nullptr || m->AttackAreaType == 0)
    {
        effect_layer_.data(select_x, select_y) = 0;
        return;
    }

    //此处比较累赘，就这样吧
    if (m->AttackAreaType == 1)
    {
        int tw = calTowards(x, y, select_x, select_y);
        int dis = m->SelectDistance[level_index];
        for (int ix = x - dis; ix <= x + dis; ix++)
        {
            for (int iy = y - dis; iy <= y + dis; iy++)
            {
                if (!isOutLine(ix, iy) && (x == ix || y == iy) && calTowards(x, y, ix, iy) == tw)
                {
                    effect_layer_.data(ix, iy) = 0;
                }
            }
        }
    }
    else if (m->AttackAreaType == 2)
    {
        int dis = m->SelectDistance[level_index];
        for (int ix = x - dis; ix <= x + dis; ix++)
        {
            for (int iy = y - dis; iy <= y + dis; iy++)
            {
                if (!isOutLine(ix, iy) && (x == ix || y == iy))
                {
                    effect_layer_.data(ix, iy) = 0;
                }
            }
        }
    }
    else if (m->AttackAreaType == 3)
    {
        int dis = m->AttackDistance[level_index];
        for (int ix = select_x - dis; ix <= select_x + dis; ix++)
        {
            for (int iy = select_y - dis; iy <= select_y + dis; iy++)
            {
                if (!isOutLine(ix, iy))
                {
                    effect_layer_.data(ix, iy) = 0;
                }
            }
        }
    }
}

bool BattleScene::inEffect(Role* r1, Role* r2)
{
    if (haveEffect(r2->X(), r2->Y()))
    {
        if (r1->ActTeam == 0 && r1->Team == r2->Team)
        {
            return true;
        }
        else if (r1->ActTeam != 0 && r1->Team != r2->Team)
        {
            return true;
        }
    }
    return false;
}

bool BattleScene::canSelect(int x, int y)
{
    return (!isOutLine(x, y) && select_layer_.data(x, y) >= 0);
}

void BattleScene::walk(Role* r, int x, int y, Towards t)
{
    if (canWalk(x, y))
    {
        r->setPosition(x, y);
    }
}

bool BattleScene::canWalk(int x, int y)
{
    if (isOutLine(x, y) || isBuilding(x, y) || isWater(x, y) || isRole(x, y))
    {
        return false;
    }
    else
    {
        return true;
    }
}

bool BattleScene::isBuilding(int x, int y)
{
    return building_layer_.data(x, y) > 0;
}

bool BattleScene::isWater(int x, int y)
{
    int num = earth_layer_.data(x, y) / 2;
    if (num >= 179 && num <= 181 || num == 261 || num == 511 || num >= 662 && num <= 665 || num == 674)
    {
        return true;
    }
    return false;
}

bool BattleScene::isRole(int x, int y)
{
    return role_layer_.data(x, y);
}

bool BattleScene::isOutScreen(int x, int y)
{
    return (abs(man_x_ - x) >= 16 || abs(man_y_ - y) >= 20);
}

bool BattleScene::isNearEnemy(int team, int x, int y)
{
    for (auto r1 : battle_roles_)
    {
        if (team != r1->Team && calDistance(r1->X(), r1->Y(), x, y) <= 1)
        {
            return true;
        }
    }
    return false;
}

void BattleScene::calDistanceLayer(int x, int y, MapSquareInt& distance_layer, int max_step)
{
    distance_layer.setAll(max_step + 1);
    std::vector<Point> cal_stack;
    distance_layer.data(x, y) = 0;
    cal_stack.push_back({ x, y });
    int count = 0;
    int step = 0;
    while (step <= 64)
    {
        std::vector<Point> cal_stack_next;
        auto check_next = [&](Point p1) -> void
        {
            //未计算过且可以走的格子参与下一步的计算
            if (isOutLine(p1.x, p1.y))
            {
                return;
            }
            if (distance_layer.data(p1.x, p1.y) == max_step + 1 && canWalk(p1.x, p1.y))
            {
                distance_layer.data(p1.x, p1.y) = step + 1;
                cal_stack_next.push_back(p1);
                count++;
            }
        };
        for (auto p : cal_stack)
        {
            distance_layer.data(p.x, p.y) = step;
            check_next({ p.x - 1, p.y });
            check_next({ p.x + 1, p.y });
            check_next({ p.x, p.y - 1 });
            check_next({ p.x, p.y + 1 });
            if (count >= distance_layer.squareSize())
            {
                break;
            }    //最多计算次数，避免死掉
        }
        if (cal_stack_next.size() == 0) { break; }    //无新的点，结束
        cal_stack = cal_stack_next;
        step++;
    }
}

Role* BattleScene::getSelectedRole()
{
    return role_layer_.data(select_x_, select_y_);
}

void BattleScene::action(Role* r)
{
    actionAnimation_ = nullptr;
    resetBattleAnimationState();

    if (network_ && r->Team == 1)
    {
        // 网络连接，并且是对方行动
        // 获取对方行动
        receiveAction(r);
        battle_menu_->setResult(r->Network_Action);
    }
    else
    {
        // 己方行动
        battle_menu_->runAsRole(r);
    }

    r->Network_Action = battle_menu_->getResult();
    std::string str = battle_menu_->getResultString();

    //这里如果用整型表示返回，添加新项就太复杂了
    if (str == "移動")
    {
        actMove(r);
    }
    else if (str == "武學")
    {
        actUseMagic(r);
    }
    else if (str == "用毒")
    {
        actUsePoison(r);
    }
    else if (str == "解毒")
    {
        actDetoxification(r);
    }
    else if (str == "醫療")
    {
        actMedicine(r);
    }
    else if (str == "暗器")
    {
        actUseHiddenWeapon(r);
    }
    else if (str == "藥品")
    {
        actUseDrug(r);
    }
    else if (str == "等待")
    {
        actWait(r);
    }
    else if (str == "狀態")
    {
        actStatus(r);
    }
    else if (str == "自動")
    {
        actAuto(r);
        // 定为废操作 不然对面也自动了
        r->Network_Action = -1;
    }
    else if (str == "結束")
    {
        actRest(r);
    }

    //下一个行动的，菜单项从第一个开始
    if (r->Acted)
    {
        battle_menu_->setStartItem(0);
    }

    // 己方行动，传输
    if (network_ && r->Team == 0)
    {
        sendAction(r);
    }

    // 跑动画
    if (actionAnimation_)
    {
        actionAnimation_();
    }

    // 播放完动画，清空显示
    // 需要手动清理一下其他人的显示效果
    for (auto r : battle_roles_)
    {
        r->Show.clear();
    }
    resetBattleAnimationState();
}

void BattleScene::actMove(Role* r)
{
    int step = calMoveStep(r);
    calSelectLayer(r, 0, step);
    battle_cursor_->setRoleAndMagic(r);
    battle_cursor_->setMode(BattleCursor::Move);
    if (battle_cursor_->run() == 0)
    {
        r->PhysicalPower = GameUtil::clamp(r->PhysicalPower - 2, 0, Role::getMaxValue()->PhysicalPower);
        r->setPrevPosition(r->X(), r->Y());
        r->Network_MoveX = select_x_;
        r->Network_MoveY = select_y_;
        r->ExpGot += 1;
        r->Moved = 1;
        int move_x = select_x_;
        int move_y = select_y_;
        int move_step = step;
        actionAnimation_ = [this, r, move_x, move_y, move_step]()
        {
            calSelectLayer(r, 0, move_step);
            moveAnimation(r, move_x, move_y);
        };
    }
}

void BattleScene::actUseMagic(Role* r)
{
    auto magic_menu = std::make_shared<BattleMagicMenu>();
    while (true)
    {
        Magic* magic = nullptr;
        if (r->Networked)
        {
            magic = r->Network_Magic;
        }
        else
        {
            magic_menu->setStartItem(r->SelectedMagic);
            if (r->isAuto())
            {
                magic = r->AI_Magic;
                r->SelectedMagic = r->getMagicOfRoleIndex(magic);
            }
            else
            {
                magic_menu->runAsRole(r);
                magic = magic_menu->getMagic();
                r->SelectedMagic = magic_menu->getResult();
            }
        }
        if (magic == nullptr)
        {
            break;
        }    //可能是退出游戏，或者是没有选武功
        r->ActTeam = 1;
        //level_index表示从0到9，而level从0到999
        int level_index = r->getMagicLevelIndex(magic->ID);
        calSelectLayerByMagic(r->X(), r->Y(), r->Team, magic, level_index);
        //选择目标
        battle_cursor_->setMode(BattleCursor::Action);
        battle_cursor_->setRoleAndMagic(r, magic, level_index);
        int selected = battle_cursor_->run();
        //取消选择目标则重新进入选武功
        if (selected < 0)
        {
            continue;
        }
        else
        {
            r->Network_ActionX = select_x_;
            r->Network_ActionY = select_y_;
            r->Network_Magic = magic;
            actUseMagicSub(r, magic);
            break;
        }
    }
}

void BattleScene::actUseMagicSub(Role* r, Magic* magic)
{
    // 每次攻击，每个人的文字动画数据
    std::vector<std::vector<Role::ActionShowInfo>> multi_shows;
    std::vector<std::vector<Role*>> show_roles;
    std::vector<std::vector<Role*>> block_roles;

    int attack_count = expedition33_ ? 1 : 1 + GameUtil::sign(r->AttackTwice);
    for (int i = 0; i < attack_count; i++)
    {
        int level_index = r->getMagicLevelIndex(magic->ID);
        //计算伤害
        r->PhysicalPower = GameUtil::clamp(r->PhysicalPower - 3, 0, Role::getMaxValue()->PhysicalPower);
        r->MP = GameUtil::clamp(r->MP - magic->calNeedMP(level_index), 0, r->MaxMP);
        calMagiclHurtAllEnemies(r, magic);

        // 做显示部分，由于多次攻击，并且数据动画分离，需要分开保存显示信息
        multi_shows.emplace_back();
        show_roles.emplace_back();
        block_roles.emplace_back();
        for (auto r : battle_roles_)
        {
            if (r->Show.BattleHurt != 0)
            {
                if (magic->HurtType == 0)
                {
                    r->addShowString(std::format("-{}", r->Show.BattleHurt), { 255, 20, 20, 255 });
                }
                else if (magic->HurtType == 1)
                {
                    r->addShowString(std::format("-{}", r->Show.BattleHurt), { 160, 32, 240, 255 });
                    // 吸内力不做渐变显示，麻烦
                    r->Show.BattleHurt = 0;
                }
                if (r->Show.BattleHurt != 0)
                {
                    block_roles.back().push_back(r);
                }
            }
            show_roles.back().push_back(r);
            multi_shows.back().push_back(r->Show);
            r->Show.clear();
        }

        //武学等级增加
        auto index = r->getMagicOfRoleIndex(magic);
        if (index >= 0)
        {
            r->MagicLevel[index] += 1 + rand_.rand_int(2);
            GameUtil::clamp_int(r->MagicLevel[index], 0, MAX_MAGIC_LEVEL);
        }
        LOG("{} {} level is {}\n", r->Name, magic->Name, r->MagicLevel[index]);
    }
    r->Acted = 1;

    // multi_shows需要复制，因为已经离开此栈
    actionAnimation_ = [this, r, magic, multi_shows, show_roles, block_roles]() mutable
    {
        for (int i = 0; i < multi_shows.size(); i++)
        {
            // 播放攻击画面
            showMagicName(magic->Name);
            std::vector<BlockCounterInfo> counters;
            for (auto r2 : block_roles[i])
            {
                std::vector<Magic*> counter_magics;
                for (int i_magic = 0; i_magic < ROLE_MAGIC_COUNT; i_magic++)
                {
                    auto counter_magic = Save::getInstance()->getMagic(r2->MagicID[i_magic]);
                    if (counter_magic)
                    {
                        counter_magics.push_back(counter_magic);
                    }
                }
                if (!counter_magics.empty())
                {
                    auto counter_magic = counter_magics[rand_.rand_int(counter_magics.size())];
                    counters.push_back({ r2, counter_magic });
                }
            }
            bool timing_success = false;
            bool blocked = useMagicAnimation(r, magic, &block_roles[i], &counters, &timing_success);
            if (expedition33_ && r->Team == 0 && timing_success && magic->HurtType == 0)
            {
                attackTimingSuccessAnimation(r, magic, block_roles[i]);
            }
            std::vector<int> base_hurts;
            base_hurts.reserve(multi_shows[i].size());
            for (const auto& show : multi_shows[i])
            {
                base_hurts.push_back(show.BattleHurt);
            }
            if (blocked)
            {
                int reflect_hurt = 0;
                for (int j = 0; j < show_roles[i].size(); j++)
                {
                    auto r2 = show_roles[i][j];
                    if (std::find(block_roles[i].begin(), block_roles[i].end(), r2) != block_roles[i].end())
                    {
                        reflect_hurt += multi_shows[i][j].BattleHurt;
                        multi_shows[i][j].clear();
                    }
                }
                for (auto r2 : block_roles[i])
                {
                    if (r2 != nullptr)
                    {
                        r2->Sheild++;
                    }
                }
                if (r->Sheild > 0)
                {
                    r->Sheild--;
                }
                else if (reflect_hurt > 0)
                {
                    int counter_hurt = 0;
                    for (auto counter : counters)
                    {
                        if (counter.role != nullptr && counter.magic != nullptr)
                        {
                            counter_hurt += calMagicHurt(counter.role, r, counter.magic);
                        }
                    }
                    if (counter_hurt > 0)
                    {
                        reflect_hurt = counter_hurt;
                    }
                    for (int j = 0; j < show_roles[i].size(); j++)
                    {
                        if (show_roles[i][j] == r)
                        {
                            multi_shows[i][j].BattleHurt += reflect_hurt;
                            multi_shows[i][j].ProgressChange -= reflect_hurt / 5;
                            show_roles[i][j]->Show = multi_shows[i][j];
                            show_roles[i][j]->addShowString(std::format("-{}", reflect_hurt), { 255, 20, 20, 255 });
                            multi_shows[i][j] = show_roles[i][j]->Show;
                            show_roles[i][j]->Show.clear();
                            break;
                        }
                    }
                }
            }
            else if (expedition33_ && magic->HurtType == 0)
            {
                for (int j = 0; j < show_roles[i].size(); j++)
                {
                    auto r2 = show_roles[i][j];
                    if (std::find(block_roles[i].begin(), block_roles[i].end(), r2) != block_roles[i].end()
                        && r2->Sheild > 0 && multi_shows[i][j].BattleHurt > 0)
                    {
                        r2->Sheild--;
                        multi_shows[i][j].clear();
                    }
                }
            }
            if (expedition33_ && r->Team == 0 && timing_success && magic->HurtType == 0)
            {
                int shield_count = r->Sheild;
                if (shield_count > 0)
                {
                    r->Sheild = 0;
                }
                std::vector<bool> shield_blocked(show_roles[i].size(), false);
                for (int j = 0; j < show_roles[i].size(); j++)
                {
                    auto r2 = show_roles[i][j];
                    int hurt = base_hurts[j];
                    if (r2 == nullptr || r2->Team == r->Team || hurt <= 0 || r2->Sheild <= 0)
                    {
                        continue;
                    }
                    int shield_used = (std::min)(r2->Sheild, shield_count);
                    r2->Sheild -= shield_used;
                    shield_count -= shield_used;
                    if (r2->Sheild > 0)
                    {
                        r2->Sheild--;
                        shield_blocked[j] = true;
                    }
                }
                int damage_multiplier = 1 + shield_count;
                for (int j = 0; j < show_roles[i].size(); j++)
                {
                    auto r2 = show_roles[i][j];
                    int hurt = base_hurts[j];
                    if (r2 == nullptr || r2->Team == r->Team || hurt <= 0 || shield_blocked[j])
                    {
                        continue;
                    }
                    if (r2->Sheild > 0)
                    {
                        continue;
                    }
                    int extra_hurt = hurt * damage_multiplier;
                    multi_shows[i][j].BattleHurt += extra_hurt;
                    multi_shows[i][j].ProgressChange -= extra_hurt / 5;
                    r2->Show = multi_shows[i][j];
                    r2->addShowString(std::format("-{}", extra_hurt), { 255, 20, 20, 255 });
                    multi_shows[i][j] = r2->Show;
                    r2->Show.clear();
                }
            }

            // 渐变效果
            std::vector<std::pair<int&, int>> animated_changes;
            for (int j = 0; j < multi_shows[i].size(); j++)
            {
                // 读取保存的文字动画数据
                auto r2 = show_roles[i][j];
                if (std::find(battle_roles_.begin(), battle_roles_.end(), r2) == battle_roles_.end())
                {
                    continue;
                }
                r2->Show = multi_shows[i][j];
                // 绑定，生命值和伤害值
                animated_changes.emplace_back(r2->HP, -r2->Show.BattleHurt);
                animated_changes.emplace_back(r2->Progress, r2->Show.ProgressChange);
            }
            showNumberAnimation(2, true, animated_changes);
            clearDead();
        }
    };
}

void BattleScene::actUsePoison(Role* r)
{
    calSelectLayer(r, 1, calActionStep(r->UsePoison));
    battle_cursor_->setMode(BattleCursor::Action);
    battle_cursor_->setRoleAndMagic(r);
    r->ActTeam = 1;
    int selected = battle_cursor_->run();
    if (selected >= 0)
    {
        r->Network_ActionX = select_x_;
        r->Network_ActionY = select_y_;
        auto r2 = getSelectedRole();
        if (r2)
        {
            int v = r->usePoison(r2);
            r2->addShowString(std::format("{:+}", v), { 20, 255, 20, 255 });
            r->ExpGot += v;
        }
        r->PhysicalPower = GameUtil::clamp(r->PhysicalPower - 3, 0, Role::getMaxValue()->PhysicalPower);
        r->Acted = 1;
        actionAnimation_ = [this, r]()
        {
            actionAnimation(r, 0, 30);
            showNumberAnimation();
        };
    }
}

void BattleScene::actDetoxification(Role* r)
{
    calSelectLayer(r, 1, calActionStep(r->Detoxification));
    battle_cursor_->setMode(BattleCursor::Action);
    battle_cursor_->setRoleAndMagic(r);
    r->ActTeam = 0;
    int selected = battle_cursor_->run();
    if (selected >= 0)
    {
        r->Network_ActionX = select_x_;
        r->Network_ActionY = select_y_;
        auto r2 = getSelectedRole();
        if (r2)
        {
            int v = r->detoxification(r2);
            r2->addShowString(std::format("-{}", -v), { 20, 200, 255, 255 });
            r->ExpGot += v;
        }
        r->PhysicalPower = GameUtil::clamp(r->PhysicalPower - 5, 0, Role::getMaxValue()->PhysicalPower);
        r->Acted = 1;
        actionAnimation_ = [this, r]()
        {
            actionAnimation(r, 0, 36);
            showNumberAnimation();
        };
    }
}

void BattleScene::actMedicine(Role* r)
{
    calSelectLayer(r, 1, calActionStep(r->Medicine));
    battle_cursor_->setMode(BattleCursor::Action);
    battle_cursor_->setRoleAndMagic(r);
    r->ActTeam = 0;
    int selected = battle_cursor_->run();
    if (selected >= 0)
    {
        r->Network_ActionX = select_x_;
        r->Network_ActionY = select_y_;
        auto r2 = getSelectedRole();
        if (r2)
        {
            int v = r->medicine(r2);
            r2->addShowString(std::format("-{}", abs(v)), { 255, 255, 200, 255 });
            r->ExpGot += v;
        }
        r->PhysicalPower = GameUtil::clamp(r->PhysicalPower - 5, 0, Role::getMaxValue()->PhysicalPower);
        r->Acted = 1;
        actionAnimation_ = [this, r]()
        {
            actionAnimation(r, 0, 0);
            showNumberAnimation();
        };
    }
}

void BattleScene::actUseHiddenWeapon(Role* r)
{
    // 网络交流，不管物品
    auto item_menu = std::make_shared<BattleItemMenu>();
    item_menu->setRole(r);
    item_menu->setForceItemType({ 4 });
    item_menu->runAtPosition(300, 0);
    auto item = item_menu->getCurrentItem();
    if (item)
    {
        calSelectLayer(r, 1, calActionStep(r->HiddenWeapon));
        battle_cursor_->setMode(BattleCursor::Action);
        battle_cursor_->setRoleAndMagic(r);
        r->ActTeam = 1;
        int selected = battle_cursor_->run();
        if (selected >= 0)
        {
            auto r2 = getSelectedRole();
            int v = 0;
            if (r2)
            {
                v = calHiddenWeaponHurt(r, r2, item);
                r2->Show.BattleHurt = v;
                r2->addShowString(std::format("-{}", v), { 255, 20, 20, 255 });
            }
            r->PhysicalPower = GameUtil::clamp(r->PhysicalPower - 5, 0, Role::getMaxValue()->PhysicalPower);
            item_menu->addItem(item, -1);
            r->ExpGot += v;
            r->Acted = 1;
            actionAnimation_ = [this, item, r, r2]()
            {
                showMagicName(item->Name);
                std::vector<Role*> block_roles;
                std::vector<BlockCounterInfo> counters;
                if (r2 != nullptr && r2->Show.BattleHurt > 0)
                {
                    block_roles.push_back(r2);
                    std::vector<Magic*> counter_magics;
                    for (int i_magic = 0; i_magic < ROLE_MAGIC_COUNT; i_magic++)
                    {
                        auto counter_magic = Save::getInstance()->getMagic(r2->MagicID[i_magic]);
                        if (counter_magic)
                        {
                            counter_magics.push_back(counter_magic);
                        }
                    }
                    if (!counter_magics.empty())
                    {
                        auto counter_magic = counter_magics[rand_.rand_int(counter_magics.size())];
                        counters.push_back({ r2, counter_magic });
                    }
                }
                bool blocked = actionAnimation(r, 0, item->HiddenWeaponEffectID, 0, &block_roles, &counters);
                if (blocked && r2 != nullptr)
                {
                    int reflect_hurt = r2->Show.BattleHurt;
                    r2->Show.clear();
                    for (auto blocked_role : block_roles)
                    {
                        if (blocked_role != nullptr)
                        {
                            blocked_role->Sheild++;
                        }
                    }
                    if (r->Sheild > 0)
                    {
                        r->Sheild--;
                    }
                    else if (reflect_hurt > 0)
                    {
                        int counter_hurt = 0;
                        for (auto counter : counters)
                        {
                            if (counter.role != nullptr && counter.magic != nullptr)
                            {
                                counter_hurt += calMagicHurt(counter.role, r, counter.magic);
                            }
                        }
                        if (counter_hurt > 0)
                        {
                            reflect_hurt = counter_hurt;
                        }
                        r->Show.BattleHurt += reflect_hurt;
                        r->Show.ProgressChange -= reflect_hurt / 5;
                        r->addShowString(std::format("-{}", reflect_hurt), { 255, 20, 20, 255 });
                    }
                }
                else if (expedition33_ && r2 != nullptr && r2->Sheild > 0 && r2->Show.BattleHurt > 0)
                {
                    r2->Sheild--;
                    r2->Show.clear();
                }
                std::vector<std::pair<int&, int>> animated_changes;
                if (r2)
                {
                    animated_changes.emplace_back(r2->HP, -r2->Show.BattleHurt);
                }
                if (r->Show.BattleHurt != 0)
                {
                    animated_changes.emplace_back(r->HP, -r->Show.BattleHurt);
                    animated_changes.emplace_back(r->Progress, r->Show.ProgressChange);
                }
                showNumberAnimation(2, true, animated_changes);
                clearDead();
            };
        }
    }
}

void BattleScene::actUseDrug(Role* r)
{
    // 网络交流，不管物品
    auto item_menu = std::make_shared<BattleItemMenu>();
    item_menu->setForceItemType({ 3 });
    item_menu->setRole(r);
    item_menu->runAtPosition(300, 0);
    auto item = item_menu->getCurrentItem();
    if (item)
    {
        Role r0 = *r;
        r->useItem(item);
        item_menu->addItem(item, -1);
        r->Acted = 1;
        actionAnimation_ = [this, r, r0, item]() mutable
        {
            auto df = std::make_shared<ShowRoleDifference>(&r0, r);
            df->setText(std::format("{}服用{}", r->Name, item->Name));
            df->setShowHead(false);
            df->setPosition(250, 220);
            df->setStayFrame(40);
            df->run();
        };
    }
}

void BattleScene::actWait(Role* r)
{
    //等待，将自己插入到最后一个没行动的人的后面
    for (int i = 1; i < battle_roles_.size(); i++)
    {
        if (battle_roles_[i]->Acted == 0)
        {
            battle_roles_.erase(battle_roles_.begin());
            battle_roles_.insert(battle_roles_.begin() + i, r);
        }
    }
}

void BattleScene::actStatus(Role* r)
{
    head_self_->setVisible(false);
    battle_cursor_->getHead()->setVisible(false);
    battle_cursor_->getUIStatus()->setVisible(true);

    calSelectLayer(r, 2, 0);
    battle_cursor_->setRoleAndMagic(r);
    battle_cursor_->setMode(BattleCursor::Check);
    battle_cursor_->run();

    head_self_->setVisible(true);
    battle_cursor_->getHead()->setVisible(true);
    battle_cursor_->getUIStatus()->setVisible(false);
}

void BattleScene::actAuto(Role* r)
{
    for (auto r : battle_roles_)
    {
        r->Auto = 1;
    }
}

void BattleScene::actRest(Role* r)
{
    r->PhysicalPower = GameUtil::clamp(r->PhysicalPower + 5, 0, Role::getMaxValue()->PhysicalPower);
    r->HP = GameUtil::clamp(r->HP + 0.05 * r->MaxHP, 0, r->MaxHP);
    r->MP = GameUtil::clamp(r->MP + 0.05 * r->MaxMP, 0, r->MaxMP);
    r->Acted = 1;
}

void BattleScene::moveAnimation(Role* r, int x, int y)
{
    struct CameraFollowGuard
    {
        BattleScene* scene;
        ~CameraFollowGuard() { scene->paper_camera_follow_role_ = nullptr; }
    } camera_follow_guard{ this };
    paper_camera_follow_role_ = r;

    //从目标往回找确定路线
    std::vector<Point> way;
    auto check_next = [&](Point p1, int step) -> bool
    {
        if (canSelect(p1.x, p1.y) && select_layer_.data(p1.x, p1.y) == step)
        {
            way.push_back(p1);
            return true;
        }
        return false;
    };

    way.push_back({ x, y });
    for (int i = select_layer_.data(x, y); i < select_layer_.data(r->X(), r->Y()); i++)
    {
        int x1 = way.back().x, y1 = way.back().y;
        if (check_next({ x1 - 1, y1 }, i + 1))
        {
            continue;
        }
        if (check_next({ x1 + 1, y1 }, i + 1))
        {
            continue;
        }
        if (check_next({ x1, y1 - 1 }, i + 1))
        {
            continue;
        }
        if (check_next({ x1, y1 + 1 }, i + 1))
        {
            continue;
        }
    }

    for (int i = way.size() - 2; i >= 0; i--)
    {
        if (exit_)
        {
            break;
        }
        r->FaceTowards = calTowards(r->X(), r->Y(), way[i].x, way[i].y);
        r->setPosition(way[i].x, way[i].y);
        man_x_ = r->X();
        man_y_ = r->Y();
        drawAndPresent(2);
    }
    r->setPosition(x, y);
    man_x_ = r->X();
    man_y_ = r->Y();
    r->Moved = 1;
    select_layer_.setAll(-1);
}

//使用武学动画
bool BattleScene::useMagicAnimation(Role* r, Magic* m, const std::vector<Role*>* block_roles, const std::vector<BlockCounterInfo>* counters, bool* timing_success)
{
    if (r && m)
    {
        Audio::getInstance()->playASound(m->SoundID);    //这里播放音效严格说不正确，不管了
        return actionAnimation(r, m->MagicType, m->EffectID, r->Attack / 20,
            block_roles, counters, timing_success, m->AttackAreaType);
    }
    return false;
}

bool BattleScene::actionAnimation(Role* r, int style, int effect_id, int shake /*= 0*/, const std::vector<Role*>* block_roles /*= nullptr*/, const std::vector<BlockCounterInfo>* counters /*= nullptr*/, bool* timing_success /*= nullptr*/, int attack_area_type /*= -1*/)
{
    bool blocked = false;
    if (timing_success != nullptr)
    {
        *timing_success = false;
    }
    if (r->X() != select_x_ || r->Y() != select_y_)
    {
        r->FaceTowards = calTowards(r->X(), r->Y(), select_x_, select_y_);
    }
    if (r->isAuto())
    {
        //自动的情況下面向一个敌人，否则看着很奇怪
        setFaceTowardsNearest(r, true);
    }
    if (style < 0 || style >= 5 || (expedition33_ && r->FightFrame[style] <= 0))
    {
        for (int i = 0; i < 5; i++)
        {
            if (r->FightFrame[i] > 0)
            {
                style = i;
                break;
            }
        }
    }
    auto frame_count = style >= 0 && style < 5 ? r->FightFrame[style] : 0;
    r->ActType = style;
    //Audio::getInstance()->playASound(style);

    effect_id_ = effect_id;
    effect_attack_area_type_ = attack_area_type;
    auto path = std::format("eft/eft{:03}", effect_id_);
    auto effect_count = TextureManager::getInstance()->getTextureGroupCount(path);
    //由近到远的动画效果
    int min_dis = 9999;
    int max_dis = 0;
    for (int ix = 0; ix < COORD_COUNT; ix++)
    {
        for (int iy = 0; iy < COORD_COUNT; iy++)
        {
            if (haveEffect(ix, iy))
            {
                int dis = calDistance(r->X(), r->Y(), ix, iy);
                min_dis = (std::min)(min_dis, dis);
                max_dis = (std::max)(max_dis, dis);
            }
        }
    }

    // 动作做到一半时，显示特效
    int cycles = frame_count / 2 + effect_count + max_dis - min_dis + 1;
    r->ActFrame = 0;
    auto drawSuccessPrompt = [this, frame_count, block_roles](int frame) -> void
    {
        auto drawSuccess = [this, frame, frame_count, block_roles](void*) -> void
        {
            renderAttackTimingCircle(frame + 1, frame_count, block_roles);
            renderBlockPrompt(TimingPromptState::Success);
        };
        constexpr int success_prompt_frames = 5;
        for (int j = 0; j < success_prompt_frames; j++)
        {
            drawAndPresent(animation_delay_, drawSuccess);
        }
    };
    for (int i = 0; i < cycles; i++)
    {
        r->ActFrame++;
        if (r->ActFrame >= frame_count)
        {
            r->ActFrame = frame_count - 1;
        }
        // 如果有特效动画，抬手1帧后运行
        if (r->ActFrame == 1)
        {
            Audio::getInstance()->playASound(r->ActType);
            if (r->Show.Effect != -1 || !r->Show.ShowStrings.empty())
            {
                showNumberAnimation(2, false);
                r->Show.clear();
                //r->ActFrame = 0;
                continue;
            }
        }
        if (i >= frame_count / 2)
        {
            if (i == frame_count / 2)
            {
                Audio::getInstance()->playESound(effect_id);
            }

            effect_frame_ = i - frame_count / 2 - min_dis;
            if (shake > 0)
            {
                x_ = rand_.rand_int(shake) - rand_.rand_int(shake);
                y_ = rand_.rand_int(shake) - rand_.rand_int(shake);
                //Engine::getInstance()->setWindowPosition(x0 + x_ * 10, y0 + y_ * 10);
            }
            effect_frame_++;
        }
        if (exit_)
        {
            break;
        }
        int timing_window = 7;
        if (expedition33_)
        {
            bool wider_timing = false;
            if (r->Team == 0 && timing_success != nullptr)
            {
                wider_timing = r->AttackTwice > 0;
            }
            else if (r->Team == 1 && block_roles != nullptr)
            {
                for (auto block_role : *block_roles)
                {
                    if (block_role != nullptr && block_role->Team != r->Team && block_role->AttackTwice > 0)
                    {
                        wider_timing = true;
                        break;
                    }
                }
            }
            if (wider_timing)
            {
                timing_window = 12;
            }
        }
        bool in_block_window = false;
        if (i >= frame_count - timing_window && i <= frame_count + timing_window)
        {
            in_block_window = true;
        }
        bool can_timing_action = (r->Team == 1 && !blocked)
            || (r->Team == 0 && timing_success != nullptr && !*timing_success);
        if (expedition33_ && can_timing_action && i <= frame_count + timing_window)
        {
            auto drawAttackCircle = [this, i, frame_count, block_roles, in_block_window](void*) -> void
            {
                renderAttackTimingCircle(i + 1, frame_count, block_roles);
                renderBlockPrompt(in_block_window ? TimingPromptState::Press : TimingPromptState::Ready);
            };
            drawAndPresent(animation_delay_, drawAttackCircle);
            if (!in_block_window)
            {
                checkEnemyAttackBlockInput();
            }
            else if (r->Team == 1 && !blocked && (easy_block_ || checkEnemyAttackBlockInput()))
            {
                drawSuccessPrompt(i);
                if (block_roles != nullptr)
                {
                    if (counters != nullptr)
                    {
                        blockAnimation(r, *block_roles, *counters);
                    }
                    else
                    {
                        blockAnimation(r, *block_roles);
                    }
                    blocked = true;
                }
                else
                {
                    blockAnimation(r, getBlockingRoles(r));
                    blocked = true;
                }
            }
            else if (r->Team == 0 && in_block_window && timing_success != nullptr && !*timing_success && (easy_block_ || checkEnemyAttackBlockInput()))
            {
                drawSuccessPrompt(i);
                *timing_success = true;
            }
        }
        else
        {
            drawAndPresent(animation_delay_);
            if (expedition33_ && r->Team == 1 && in_block_window && !blocked && (easy_block_ || checkEnemyAttackBlockInput()))
            {
                drawSuccessPrompt(i);
                if (block_roles != nullptr)
                {
                    if (counters != nullptr)
                    {
                        blockAnimation(r, *block_roles, *counters);
                    }
                    else
                    {
                        blockAnimation(r, *block_roles);
                    }
                    blocked = true;
                }
                else
                {
                    blockAnimation(r, getBlockingRoles(r));
                    blocked = true;
                }
            }
        }
    }

    r->ActFrame = 0;
    r->ActType = -1;
    effect_frame_ = 0;
    effect_id_ = -1;
    effect_attack_area_type_ = -1;
    x_ = 0;
    y_ = 0;
    return blocked;
}

void BattleScene::renderAttackTimingCircle(int frame, int frame_count, const std::vector<Role*>* target_roles)
{
    if (frame_count <= 0)
    {
        return;
    }
    constexpr int circle_pic = 204;
    auto tex = TextureManager::getInstance()->getTexture("title", circle_pic);
    if (tex == nullptr)
    {
        return;
    }
    tex->load();
    int tile_scale = (std::max)(1, TILE_W / TILE_W_0);
    int ui_w = Engine::getInstance()->getUIWidth();
    int ui_h = Engine::getInstance()->getUIHeight();
    double progress = double((std::max)(0, frame_count - frame)) / frame_count;
    int max_size = int(std::sqrt(ui_w * ui_w + ui_h * ui_h)) + 64 * tile_scale;
    int min_size = 6 * tile_scale;
    int size = int(min_size + (max_size - min_size) * progress);
    UIRenderer::getInstance()->drawTexture(tex, ui_w / 2 - size / 2, ui_h / 2 - size / 2,
        { { 255, 255, 255, 255 }, 192 }, size, size);
}

void BattleScene::renderBlockPrompt(TimingPromptState state)
{
    std::string prompt = "成功";
    if (state == TimingPromptState::Ready) { prompt = "准备"; }
    else if (state == TimingPromptState::Press) { prompt = "按E键"; }
    int font_size = 26;
    constexpr int button_pic = 300;
    int tile_scale = (std::max)(1, TILE_W / TILE_W_0);
    int ui_w = Engine::getInstance()->getUIWidth();
    int ui_h = Engine::getInstance()->getUIHeight();
    int text_w = Font::getTextDrawSize(prompt) * font_size / 2;
    auto button_tex = state == TimingPromptState::Press ? TextureManager::getInstance()->getTexture("title", button_pic) : nullptr;
    if (button_tex != nullptr)
    {
        button_tex->load();
    }
    int x = ui_w / 2 - text_w / 2;
    int y = ui_h / 2 + 60;
    Color color{ 255, 255, 255, 255 };
    if (state == TimingPromptState::Success) { color = { 255, 150, 40, 255 }; }
    else if (state == TimingPromptState::Press) { color = { 255, 40, 40, 255 }; }
    Font::getInstance()->draw(prompt, font_size, x, y, color, 255);
    if (button_tex != nullptr)
    {
        int icon_size = 36 * tile_scale;
        UIRenderer::getInstance()->drawTexture(button_tex,
            ui_w / 2 - icon_size / 2, ui_h / 2 - icon_size / 2,
            { { 255, 255, 255, 255 }, 160 }, icon_size, icon_size);
    }
}

void BattleScene::renderBattleSceneOverlays()
{
    if (block_light_overlay_.frame >= 0 && block_light_overlay_.total_frames > 0)
    {
        constexpr int block_pic = 203;
        auto tex = TextureManager::getInstance()->getTexture("title", block_pic);
        if (tex != nullptr)
        {
            int tile_scale = (std::max)(1, TILE_W / TILE_W_0);
            double light = block_light_overlay_.total_frames - block_light_overlay_.frame;
            double zoom_max = 1.0 * render_center_x_ * 2 / tex->w;
            double zoom = zoom_max * light / block_light_overlay_.total_frames;
            int w = int(tex->w * zoom);
            int h = int(tex->h * zoom);
            uint8_t alpha = uint8_t(192 + 63 * light / block_light_overlay_.total_frames);
            for (auto r : block_light_overlay_.roles)
            {
                if (r == nullptr)
                {
                    continue;
                }
                auto p = getPositionOnRender(r->X(), r->Y(), man_x_, man_y_);
                int x = p.x + x_ - w / 2;
                int y = p.y + y_ - 32 * tile_scale - h / 2;
                TextureManager::getInstance()->renderTexture("title", block_pic, x, y, { { 255, 255, 255, 255 }, alpha, zoom, zoom, 0, 0 });
            }
        }
    }
    if (point_magic_overlay_.frame >= 0 && point_magic_overlay_.total_frames > 0)
    {
        for (auto magic : point_magic_overlay_.magics)
        {
            if (magic == nullptr)
            {
                continue;
            }
            auto path = std::format("eft/eft{:03}", magic->EffectID);
            int effect_count = TextureManager::getInstance()->getTextureGroupCount(path);
            if (effect_count <= 0)
            {
                continue;
            }
            int effect_frame = point_magic_overlay_.frame * effect_count / point_magic_overlay_.total_frames;
            drawEffectFrame(path, effect_frame, point_magic_overlay_.position.x, point_magic_overlay_.position.y);
        }
    }
    if (layer_magic_overlay_.magic != nullptr && layer_magic_overlay_.frame >= 0 && layer_magic_overlay_.total_frames > 0)
    {
        auto path = std::format("eft/eft{:03}", layer_magic_overlay_.magic->EffectID);
        int effect_count = TextureManager::getInstance()->getTextureGroupCount(path);
        if (effect_count > 0)
        {
            int effect_frame = layer_magic_overlay_.frame * effect_count / layer_magic_overlay_.total_frames;
            for (int ix = 0; ix < COORD_COUNT; ix++)
            {
                for (int iy = 0; iy < COORD_COUNT; iy++)
                {
                    if (haveEffect(ix, iy))
                    {
                        auto p = getPositionOnRender(ix, iy, man_x_, man_y_);
                        drawEffectFrame(path, effect_frame, p.x, p.y);
                    }
                }
            }
        }
    }
}

bool BattleScene::checkEnemyAttackBlockInput()
{
    bool block_pressed = Engine::getInstance()->checkKeyPress(K_E)
        || Engine::getInstance()->gameControllerGetButton(GAMEPAD_BUTTON_SOUTH);
    bool pressed = block_pressed && !prev_block_pressed_;
    prev_block_pressed_ = block_pressed;
    return pressed;
}

std::vector<Role*> BattleScene::getBlockingRoles(Role* attacker)
{
    std::vector<Role*> roles;
    if (attacker == nullptr)
    {
        return roles;
    }
    for (auto r : battle_roles_)
    {
        if (r->Team != attacker->Team && haveEffect(r->X(), r->Y()))
        {
            roles.push_back(r);
        }
    }
    return roles;
}

void BattleScene::blockAnimation(Role* attacker, const std::vector<Role*>& roles, const std::vector<BlockCounterInfo>& counters)
{
    std::vector<Role*> valid_roles;
    for (auto r : roles)
    {
        if (r != nullptr && std::find(battle_roles_.begin(), battle_roles_.end(), r) != battle_roles_.end())
        {
            valid_roles.push_back(r);
        }
    }
    if (attacker == nullptr || valid_roles.empty() || std::find(battle_roles_.begin(), battle_roles_.end(), attacker) == battle_roles_.end())
    {
        return;
    }
    struct BlockOffsetGuard
    {
        BattleScene* scene = nullptr;
        ~BlockOffsetGuard()
        {
            if (scene != nullptr)
            {
                scene->block_role_offsets_.clear();
            }
        }
    } offset_guard{ this };
    constexpr int block_pic = 203;
    int tile_scale = (std::max)(1, TILE_W / TILE_W_0);
    auto tex = TextureManager::getInstance()->getTexture("title", block_pic);
    if (tex == nullptr)
    {
        return;
    }
    tex->load();
    Audio::getInstance()->playASound(10);
    int total_frames = 16;
    for (int frame = 0; frame < total_frames; frame++)
    {
        for (auto r : valid_roles)
        {
            int act_type = -1;
            for (int i = 0; i < 5; i++)
            {
                if (r->FightFrame[i] > 0)
                {
                    act_type = i;
                    break;
                }
            }
            r->ActType = act_type;
            if (act_type >= 0)
            {
                r->ActFrame = frame % r->FightFrame[act_type];
            }
            else
            {
                r->ActFrame = 0;
            }
            r->FaceTowards = calTowards(r->X(), r->Y(), attacker->X(), attacker->Y());
        }
        block_light_overlay_ = { valid_roles, frame, total_frames };
        drawAndPresent(1);
    }
    block_light_overlay_ = {};
    block_role_offsets_.clear();

    int dodge_frames = 8;
    int rush_frames = 8;
    int attack_frames = 8;
    for (auto counter : counters)
    {
        if (counter.magic == nullptr)
        {
            continue;
        }
        auto path = std::format("eft/eft{:03}", counter.magic->EffectID);
        attack_frames = (std::max)(attack_frames, TextureManager::getInstance()->getTextureGroupCount(path));
    }
    constexpr int counter_effect_delay = 2;
    int tile_scale2 = (std::max)(1, TILE_W / TILE_W_0);
    int dodge_dis = 48 * tile_scale2;
    int rush_dis = 64 * tile_scale2;
    for (int frame = 0; frame < dodge_frames; frame++)
    {
        double progress = double(frame + 1) / dodge_frames;
        for (auto r : valid_roles)
        {
            auto p1 = getPositionOnRender(r->X(), r->Y(), man_x_, man_y_);
            auto p2 = getPositionOnRender(attacker->X(), attacker->Y(), man_x_, man_y_);
            double dx = p1.x - p2.x;
            double dy = p1.y - p2.y;
            double length = std::sqrt(dx * dx + dy * dy);
            if (length < 1)
            {
                length = 1;
                dx = 0;
                dy = 1;
            }
            block_role_offsets_[r] = { int(dx / length * dodge_dis * progress), int(dy / length * dodge_dis * progress) };
            int frame_count = 1;
            if (r->ActType >= 0)
            {
                frame_count = (std::max)(1, r->FightFrame[r->ActType]);
            }
            r->ActFrame = frame % frame_count;
        }
        drawAndPresent(1);
    }
    for (int frame = 0; frame < rush_frames; frame++)
    {
        double progress = double(frame + 1) / rush_frames;
        for (auto r : valid_roles)
        {
            auto p1 = getPositionOnRender(r->X(), r->Y(), man_x_, man_y_);
            auto p2 = getPositionOnRender(attacker->X(), attacker->Y(), man_x_, man_y_);
            double dx = p2.x - p1.x;
            double dy = p2.y - p1.y;
            double length = std::sqrt(dx * dx + dy * dy);
            if (length < 1)
            {
                length = 1;
                dx = 0;
                dy = -1;
            }
            int back_x = 0;
            int back_y = 0;
            auto old_offset = block_role_offsets_.find(r);
            if (old_offset != block_role_offsets_.end())
            {
                back_x = old_offset->second.x;
                back_y = old_offset->second.y;
            }
            int target_x = int(dx / length * rush_dis);
            int target_y = int(dy / length * rush_dis);
            block_role_offsets_[r] = { int(back_x + (target_x - back_x) * progress), int(back_y + (target_y - back_y) * progress) };
            int frame_count = 1;
            if (r->ActType >= 0)
            {
                frame_count = (std::max)(1, r->FightFrame[r->ActType]);
            }
            r->ActFrame = frame % frame_count;
        }
        drawAndPresent(1);
    }
    for (int frame = 0; frame < attack_frames; frame++)
    {
        for (auto r : valid_roles)
        {
            if (r->ActType >= 0)
            {
                int role_frame_count = (std::max)(1, r->FightFrame[r->ActType]);
                r->ActFrame = frame * role_frame_count / attack_frames;
            }
        }
        point_magic_overlay_.position = getPositionOnRender(attacker->X(), attacker->Y(), man_x_, man_y_);
        point_magic_overlay_.magics.clear();
        for (auto counter : counters)
        {
            if (counter.magic != nullptr)
            {
                point_magic_overlay_.magics.push_back(counter.magic);
            }
        }
        point_magic_overlay_.frame = frame;
        point_magic_overlay_.total_frames = attack_frames;
        drawAndPresent(counter_effect_delay);
    }
    point_magic_overlay_ = {};
    block_role_offsets_.clear();
}

void BattleScene::attackTimingSuccessAnimation(Role* attacker, Magic* magic, const std::vector<Role*>& roles)
{
    if (attacker == nullptr || magic == nullptr || std::find(battle_roles_.begin(), battle_roles_.end(), attacker) == battle_roles_.end())
    {
        return;
    }
    std::vector<Role*> valid_roles;
    for (auto r : roles)
    {
        if (r != nullptr && std::find(battle_roles_.begin(), battle_roles_.end(), r) != battle_roles_.end())
        {
            valid_roles.push_back(r);
        }
    }
    struct OffsetGuard
    {
        BattleScene* scene = nullptr;
        ~OffsetGuard()
        {
            if (scene != nullptr)
            {
                scene->block_role_offsets_.clear();
            }
        }
    } offset_guard{ this };

    int act_type = magic->MagicType;
    if (act_type < 0 || act_type >= 5 || attacker->FightFrame[act_type] <= 0)
    {
        act_type = -1;
        for (int i = 0; i < 5; i++)
        {
            if (attacker->FightFrame[i] > 0)
            {
                act_type = i;
                break;
            }
        }
    }
    attacker->ActType = act_type;
    if (!valid_roles.empty())
    {
        attacker->FaceTowards = calTowards(attacker->X(), attacker->Y(), valid_roles.front()->X(), valid_roles.front()->Y());
    }

    auto getTargetPosition = [this, &valid_roles]() -> Point
    {
        if (valid_roles.empty())
        {
            return getPositionOnRender(select_x_, select_y_, man_x_, man_y_);
        }
        int sum_x = 0;
        int sum_y = 0;
        for (auto r : valid_roles)
        {
            auto p = getPositionOnRender(r->X(), r->Y(), man_x_, man_y_);
            sum_x += p.x;
            sum_y += p.y;
        }
        return { sum_x / int(valid_roles.size()), sum_y / int(valid_roles.size()) };
    };

    int tile_scale = (std::max)(1, TILE_W / TILE_W_0);
    int back_dis = 36 * tile_scale;
    int rush_dis = 72 * tile_scale;
    int back_frames = 6;
    int rush_frames = 6;
    Audio::getInstance()->playASound(10);
    for (int frame = 0; frame < back_frames; frame++)
    {
        double progress = double(frame + 1) / back_frames;
        auto p1 = getPositionOnRender(attacker->X(), attacker->Y(), man_x_, man_y_);
        auto p2 = getTargetPosition();
        double dx = p1.x - p2.x;
        double dy = p1.y - p2.y;
        double length = std::sqrt(dx * dx + dy * dy);
        if (length < 1)
        {
            length = 1;
            dx = 0;
            dy = 1;
        }
        block_role_offsets_[attacker] = { int(dx / length * back_dis * progress), int(dy / length * back_dis * progress) };
        int frame_count = act_type >= 0 ? (std::max)(1, attacker->FightFrame[act_type]) : 1;
        attacker->ActFrame = frame % frame_count;
        drawAndPresent(1);
    }
    for (int frame = 0; frame < rush_frames; frame++)
    {
        double progress = double(frame + 1) / rush_frames;
        auto p1 = getPositionOnRender(attacker->X(), attacker->Y(), man_x_, man_y_);
        auto p2 = getTargetPosition();
        double dx = p2.x - p1.x;
        double dy = p2.y - p1.y;
        double length = std::sqrt(dx * dx + dy * dy);
        if (length < 1)
        {
            length = 1;
            dx = 0;
            dy = -1;
        }
        auto old_offset = block_role_offsets_.find(attacker);
        int back_x = old_offset != block_role_offsets_.end() ? old_offset->second.x : 0;
        int back_y = old_offset != block_role_offsets_.end() ? old_offset->second.y : 0;
        int target_x = int(dx / length * rush_dis);
        int target_y = int(dy / length * rush_dis);
        block_role_offsets_[attacker] = { int(back_x + (target_x - back_x) * progress), int(back_y + (target_y - back_y) * progress) };
        int frame_count = act_type >= 0 ? (std::max)(1, attacker->FightFrame[act_type]) : 1;
        attacker->ActFrame = frame % frame_count;
        drawAndPresent(1);
    }
    auto path = std::format("eft/eft{:03}", magic->EffectID);
    int effect_count = TextureManager::getInstance()->getTextureGroupCount(path);
    int effect_frames = (std::max)(8, effect_count);
    for (int frame = 0; frame < effect_frames; frame++)
    {
        if (effect_count <= 0)
        {
            break;
        }
        if (act_type >= 0)
        {
            int role_frame_count = (std::max)(1, attacker->FightFrame[act_type]);
            attacker->ActFrame = frame * role_frame_count / effect_frames;
        }
        layer_magic_overlay_ = { magic, frame, effect_frames };
        drawAndPresent(1);
    }
    layer_magic_overlay_ = {};
    attacker->ActFrame = 0;
    attacker->ActType = -1;
    block_role_offsets_.clear();
}

void BattleScene::resetBattleAnimationState()
{
    block_role_offsets_.clear();
    block_light_overlay_ = {};
    point_magic_overlay_ = {};
    layer_magic_overlay_ = {};
    effect_frame_ = 0;
    effect_id_ = -1;
    effect_attack_area_type_ = -1;
    x_ = 0;
    y_ = 0;
    prev_block_pressed_ = false;
    for (auto r : battle_roles_)
    {
        if (r != nullptr)
        {
            r->ActType = -1;
            r->ActFrame = 0;
        }
    }
}

void BattleScene::syncBattleRolesFromLayer()
{
    std::vector<Role*> layer_roles;
    for (int x = 0; x < COORD_COUNT; x++)
    {
        for (int y = 0; y < COORD_COUNT; y++)
        {
            auto r = role_layer_.data(x, y);
            if (r != nullptr && r->HP > 0 && !r->Dead && std::find(layer_roles.begin(), layer_roles.end(), r) == layer_roles.end())
            {
                layer_roles.push_back(r);
            }
        }
    }

    std::vector<Role*> synced_roles;
    for (auto r : battle_roles_)
    {
        if (std::find(layer_roles.begin(), layer_roles.end(), r) != layer_roles.end()
            && std::find(synced_roles.begin(), synced_roles.end(), r) == synced_roles.end())
        {
            synced_roles.push_back(r);
        }
    }
    for (auto r : layer_roles)
    {
        if (std::find(synced_roles.begin(), synced_roles.end(), r) == synced_roles.end())
        {
            synced_roles.push_back(r);
        }
    }
    battle_roles_ = synced_roles;
}

//r1使用武功magic攻击r2的伤害，结果为一正数
int BattleScene::calMagicHurt(Role* r1, Role* r2, Magic* magic, int dis)
{
    int level_index = Save::getInstance()->getRoleLearnedMagicLevelIndex(r1, magic);
    level_index = magic->calMaxLevelIndexByMP(r1->MP, level_index);
    if (magic->HurtType == 0)
    {
        if (r1->MP <= 10)
        {
            return 1 + rand_.rand_int(10);
        }
        int attack = r1->Attack + magic->Attack[level_index] / 3;
        int defence = r2->Defence;

        //装备的效果
        if (r1->Equip0 >= 0)
        {
            auto i = Save::getInstance()->getItem(r1->Equip0);
            attack += i->AddAttack;
        }
        if (r1->Equip1 >= 0)
        {
            auto i = Save::getInstance()->getItem(r1->Equip1);
            attack += i->AddAttack;
        }
        if (r2->Equip0 >= 0)
        {
            auto i = Save::getInstance()->getItem(r2->Equip0);
            defence += i->AddDefence;
        }
        if (r2->Equip1 >= 0)
        {
            auto i = Save::getInstance()->getItem(r2->Equip1);
            defence += i->AddDefence;
        }

        int v = attack - defence;
        //距离衰减
        if (dis == -1)
        {
            dis = calRoleDistance(r1, r2);
        }
        if (dis > 1)
        {
            v /= exp((dis - 1) / 10.0);
        }
        v += rand_.rand_int(10) - rand_.rand_int(10);
        if (v < 10)
        {
            v = 1 + rand_.rand_int(10);
        }
        //v = 999;  //测试用
        return v;
    }
    else if (magic->HurtType == 1)
    {
        int v = magic->HurtMP[level_index];
        v += rand_.rand_int(10) - rand_.rand_int(10);
        if (v < 10)
        {
            v = 1 + rand_.rand_int(10);
        }
        return v;
    }
    return 0;
}

//计算全部人物的伤害
int BattleScene::calMagiclHurtAllEnemies(Role* r, Magic* m, bool simulation)
{
    int total = 0;
    for (auto r2 : battle_roles_)
    {
        //非我方且被击中（即所在位置的效果层非负）
        if (r2->Team != r->Team && haveEffect(r2->X(), r2->Y()))
        {
            int hurt = calMagicHurt(r, r2, m);
            if (!simulation)
            {
                r2->Show.BattleHurt = hurt;
                if (m->HurtType == 0)
                {
                    auto temp = GameUtil::clamp(r2->Show.BattleHurt, -(r2->MaxHP - r2->HP), r2->HP);
                    r->ExpGot += temp;
                    if (r2->HP == temp)
                    {
                        r->ExpGot += temp / 2;
                    }
                    r2->Show.ProgressChange = -hurt / 5;
                }
                else if (m->HurtType == 1)
                {
                    int prevMP = r2->MP;
                    r2->MP = GameUtil::clamp(r2->MP - hurt, 0, r2->MaxMP);
                    r->MP = GameUtil::clamp(r->MP + hurt, 0, r->MaxMP);
                    int hurt1 = prevMP - r2->MP;
                    r->ExpGot += hurt1 / 2;
                }
            }
            else
            {
                //这里是计算ai分数
                if (r->AttackTwice)
                {
                    hurt *= 2;
                }
                if (m->HurtType == 0)
                {
                    if (hurt >= r2->HP)
                    {
                        hurt = 1.25 * r2->HP;
                    }
                }
                else if (m->HurtType == 1)
                {
                    hurt /= 5;
                }
            }
            total += hurt;
        }
    }
    return total;
}

//返回值为一正数
int BattleScene::calHiddenWeaponHurt(Role* r1, Role* r2, Item* item, int dis)
{
    int v = r1->HiddenWeapon - item->AddHP;
    v += rand_.rand_int(10) - rand_.rand_int(10);
    if (dis == -1)
    {
        dis = calRoleDistance(r1, r2);
    }
    v = v / exp((dis - 1) / 10);
    if (v < 1)
    {
        v = 1;
    }
    return v;
}

void BattleScene::showMagicName(std::string name)
{
    auto magic_name = std::make_shared<TextBox>();
    magic_name->setText(name);
    int x = Engine::getInstance()->getUIWidth() / 2 - Font::getTextDrawSize(name) * 10 / 2 - 10;
    magic_name->setPosition(x, 150);
    magic_name->setFontSize(20);
    magic_name->setStayFrame(40);
    magic_name->run();
}

//显示数字，同时显示打退进度条
// delay: 延迟，默认2
// floating: 数字是否漂浮
// std::vector<std::pair<int&, int>> 渐变
// first为渐变对象，second为渐变数值
void BattleScene::showNumberAnimation(int delay, bool floating, const std::vector<std::pair<int&, int>>& animated_changes)
{
    //判断是否有需要显示的数字
    bool need_show = false;
    int single_loop_frames = 15;
    for (auto r : battle_roles_)
    {
        if (!animated_changes.empty() || !r->Show.ShowStrings.empty())
        {
            need_show = true;
        }
        if (r->Show.Effect != -1)
        {
            need_show = true;
            auto path = std::format("eft/eft{:03}", r->Show.Effect);
            auto effect_count = TextureManager::getInstance()->getTextureGroupCount(path);
            single_loop_frames = (std::max)(single_loop_frames, effect_count);
        }
    }
    if (!need_show)
    {
        return;
    }
    int total_frames = single_loop_frames * delay;
    for (int i_frame = 0; i_frame < single_loop_frames; i_frame++)
    {
        if (exit_)
        {
            break;
        }
        auto drawNumber = [&](void*) -> void
        {
            for (auto r : battle_roles_)
            {
                Point p;
                if (usePaperPresentation())
                {
                    Pointf world = pos45To90(r->X(), r->Y()) + Pointf{ 0, 0, TILE_W * 1.5f };
                    if (paper_camera_.getDepth(world) <= paper_camera_.getNearPlane())
                    {
                        continue;
                    }
                    auto projected = paper_camera_.getProj({ world });
                    if (projected.empty())
                    {
                        continue;
                    }
                    int ui_width = 0;
                    int ui_height = 0;
                    Engine::getInstance()->getUISize(ui_width, ui_height);
                    p = { int(projected[0].x * ui_width / (render_center_x_ * 2.0f)),
                        int(projected[0].y * ui_height / (render_center_y_ * 2.0f)) };
                }
                else
                {
                    p = getPositionOnWindow(r->X(), r->Y(), man_x_, man_y_);
                }
                // 有越界保护，直接显示就好了
                if (r->Show.Effect != -1)
                {
                    auto path = std::format("eft/eft{:03}", r->Show.Effect);
                    drawEffectFrame(path, i_frame, p.x, p.y);
                }
                if (!r->Show.ShowStrings.empty())
                {
                    int y_pos = -75;
                    for (int i_show = 0; i_show < r->Show.ShowStrings.size(); i_show++)
                    {
                        auto& show_string = r->Show.ShowStrings[i_show];
                        int x = p.x - show_string.Size * show_string.Text.size() / 4;
                        int y = p.y - i_frame * 2 + y_pos;
                        if (!floating)
                        {
                            // 调整一下
                            y = p.y - total_frames + y_pos;
                        }
                        Font::getInstance()->draw(show_string.Text, show_string.Size, x, y, *(Color*)&show_string.Color, 255 - 255 / total_frames * i_frame);
                        y_pos += show_string.Size + 2;
                    }
                }
            }
            // 渐变
            for (auto& change : animated_changes)
            {
                change.first += change.second / total_frames;
            }
        };
        drawAndPresent(delay, drawNumber);
    }

    // 渐变不能被整除，所以加回来，再重新算
    for (auto& change : animated_changes)
    {
        change.first += change.second - total_frames * (change.second / total_frames);
    }
}

void BattleScene::renderExtraRoleInfo(Role* r, int x, int y)
{
    if (r == nullptr)
    {
        return;
    }
    // 画个血条
    Color outline_color = { 0, 0, 0, 128 };
    Color background_color = { 0, 255, 0, 128 };    // 我方绿色
    if (r->Team == 1)
    {
        // 敌方红色
        background_color = { 255, 0, 0, 128 };
    }
    int tile_scale = (std::max)(1, TILE_W / TILE_W_0);
    int hp_max_w = 24 * tile_scale;
    int hp_x = x - hp_max_w / 2;
    int hp_y = y - 60 * tile_scale;
    int hp_h = 3 * tile_scale;
    double perc = ((double)r->HP / r->MaxHP);
    if (perc < 0)
    {
        perc = 0;
    }

    double alpha = 1;
    if (r->HP <= 0)
    {
        alpha = dead_alpha_ / 255.0;
    }
    Rect r0 = { hp_x, hp_y, hp_max_w, hp_h };
    Engine::getInstance()->renderSquareTexture(&r0, outline_color, 128 * alpha);
    Rect r1 = { hp_x, hp_y, int(perc * hp_max_w), hp_h };
    Engine::getInstance()->renderSquareTexture(&r1, background_color, 192 * alpha);
    renderShieldInfo(r, hp_x, hp_y, hp_max_w, alpha);

    //Engine::getInstance()->fillColor(background_color, hp_x, hp_y, perc * hp_max_w, hp_h);
    // 严禁吐槽，画框框
    //Engine::getInstance()->fillColor(outline_color, hp_x, hp_y, hp_max_w, 1);
    //Engine::getInstance()->fillColor(outline_color, hp_x, hp_y + hp_h, hp_max_w, 1);
    //Engine::getInstance()->fillColor(outline_color, hp_x, hp_y, 1, hp_h);
    //Engine::getInstance()->fillColor(outline_color, hp_x + hp_max_w, hp_y, 1, hp_h);
}

void BattleScene::renderShieldInfo(Role* r, int hp_x, int hp_y, int hp_max_w, double alpha)
{
    if (!expedition33_ || r == nullptr || r->Sheild <= 0)
    {
        return;
    }
    constexpr int shield_pic = 201;
    int tile_scale = (std::max)(1, TILE_W / TILE_W_0);
    int shield_size = 5 * tile_scale;
    int shield_gap = tile_scale;
    int shield_count = r->Sheild;
    int shield_x = hp_x;
    int shield_y = hp_y + 5 * tile_scale;
    for (int i = 0; i < shield_count; i++)
    {
        TextureManager::getInstance()->renderTexture("title", shield_pic, shield_x + i * (shield_size + shield_gap), shield_y,
            { { 255, 255, 255, 255 }, uint8_t(224 * alpha) }, shield_size, shield_size);
    }
}

void BattleScene::clearDead()
{
    resetBattleAnimationState();

    std::vector<Role*> roles_to_check = battle_roles_;
    for (int x = 0; x < COORD_COUNT; x++)
    {
        for (int y = 0; y < COORD_COUNT; y++)
        {
            auto r = role_layer_.data(x, y);
            if (r != nullptr && std::find(roles_to_check.begin(), roles_to_check.end(), r) == roles_to_check.end())
            {
                roles_to_check.push_back(r);
            }
        }
    }

    //判断是否有人应退场
    bool found_dead = false;
    for (auto r : roles_to_check)
    {
        if (r->HP <= 0 || r->Dead)
        {
            found_dead = true;
            break;
        }
    }
    if (!found_dead)
    {
        return;
    }

    for (auto r : roles_to_check)
    {
        if (r->HP <= 0 || r->Dead)
        {
            r->Dead = 1;
            r->ActType = -1;
            r->ActFrame = 0;
            r->Show.clear();
        }
    }

    //退场动画，清理人物
    while (dead_alpha_ > 0)
    {
        dead_alpha_ -= 25;
        if (dead_alpha_ < 0)
        {
            dead_alpha_ = 0;
        }
        drawAndPresent(animation_delay_);
    }
    dead_alpha_ = 255;

    for (auto r : roles_to_check)
    {
        if (r->HP <= 0 || r->Dead)
        {
            r->setPosition(-1, -1);
            r->HP = 0;
            r->Dead = 1;
        }
    }
    syncBattleRolesFromLayer();
    if (!battle_roles_.empty())
    {
        man_x_ = battle_roles_[0]->X();
        man_y_ = battle_roles_[0]->Y();
    }
    resetBattleAnimationState();
}

//中毒的效果
void BattleScene::poisonEffect(Role* r)
{
    if (r)
    {
        //抗毒高者会自动解毒
        r->Poison -= r->AntiPoison;
        GameUtil::clamp_int(r->Poison, 0, Role::getMaxValue()->Poison);
        r->HP -= r->Poison / 3;
        //最低扣到1点
        if (r->HP < 1)
        {
            r->HP = 1;
        }
    }
}

int BattleScene::getTeamMateCount(int team)
{
    int count = 0;
    for (auto r : battle_roles_)
    {
        if (r->Team == team && !r->Dead)
        {
            count++;
        }
    }
    return count;
}

//检查是否有一方全灭
//返回负值表示仍需持续，返回非负则为胜利方的team标记
//实际上只是检测我方人数与当前总人数是否相等或者为0
//更复杂的判断请使用set或者map
//0-我方胜，1-敌方胜，-1-胜负未分
int BattleScene::checkResult()
{
    syncBattleRolesFromLayer();
    int team0 = getTeamMateCount(0);
    if (team0 > 0 && team0 == battle_roles_.size())
    {
        return 0;
    }
    if (team0 == 0 && battle_roles_.size() > 0)
    {
        return 1;
    }
    return -1;
}

void BattleScene::calExpGot()
{
    head_self_->setVisible(false);

    std::vector<Role*> alive_teammate;

    if (result_ == 0)
    {
        for (auto r : battle_roles_)
        {
            if (r->Team == 0)
            {
                alive_teammate.push_back(r);
            }
        }
    }
    else
    {
        alive_teammate = friends_;
    }

    if (alive_teammate.empty())
    {
        //return;
    }
    //还在场的人获得经验
    for (auto r : alive_teammate)
    {
        r->ExpGot += info_->Exp / alive_teammate.size();
    }

    auto show_exp = std::make_shared<ShowExp>();
    if (result_ == 0)
    {
        show_exp->setText("勝利獲得經驗");
    }
    else
    {
        show_exp->setText("失敗也有經驗");
    }
    show_exp->setRoles(alive_teammate);
    Engine::flushEvent();
    show_exp->run();

    //升级，修炼物品
    auto diff = std::make_shared<ShowRoleDifference>();
    for (auto r : alive_teammate)
    {
        if (exit_)
        {
            break;
        }

        Role r0 = *r;    //用于比较的状态

        auto item = Save::getInstance()->getItem(r->PracticeItem);

        if (r->Level >= Role::getMaxValue()->Level)
        {
            //已满级，全加到物品经验
            r->ExpForItem += r->ExpGot;
        }
        else if (item)
        {
            //未满级，平分经验
            r->Exp += r->ExpGot / 2;
            r->ExpForItem += r->ExpGot / 2;
        }
        else
        {
            //其余情况全加到人物经验
            r->Exp += r->ExpGot;
        }
        r->ExpForMakeItem += r->ExpGot;

        //避免越界
        if (r->Exp < r0.Exp)
        {
            r->Exp = Role::getMaxValue()->Exp;
        }
        if (r->ExpForItem < r0.ExpForItem)
        {
            r->ExpForItem = Role::getMaxValue()->Exp;
        }

        //升级
        int change = 0;
        while (r->canLevelUp())
        {
            r->levelUp();
            change++;
        }
        if (change)
        {
            diff->setTwinRole(&r0, r);
            diff->setText("升級");
            diff->run();
        }

        //修炼秘笈
        if (item)
        {
            r0 = *r;
            change = 0;
            while (r->canFinishedItem())
            {
                r->useItem(item);
                change++;
            }
            if (change)
            {
                diff->setTwinRole(&r0, r);
                diff->setText(std::format("修煉{}成功", item->Name));
                diff->run();
            }
            if (item->MakeItem[0] >= 0 && r->ExpForMakeItem >= item->NeedExpForMakeItem && Event::getInstance()->haveItemBool(item->NeedMaterial))
            {
                std::vector<ItemList> make_item;
                for (int i = 0; i < 5; i++)
                {
                    if (item->MakeItem[i] >= 0)
                    {
                        make_item.push_back({ item->MakeItem[i], item->MakeItemCount[i] });
                    }
                }
                int index = rand_.rand_int(make_item.size());
                Event::getInstance()->addItemWithNotice(make_item[index].ItemID, make_item[index].Count,
                    std::format("{}修煉{}製藥成功", r->Name, item->Name));
                Event::getInstance()->addItemWithoutHint(item->NeedMaterial, -1);
                r->ExpForMakeItem = 0;
            }
        }
    }
}

void BattleScene::setupNetwork(std::unique_ptr<BattleNetwork> net, int battle_id)
{
    network_ = std::move(net);
    setID(battle_id);
}

void BattleScene::setupRolePosition(Role* r, int team, int x, int y)
{
    if (r == nullptr)
    {
        return;
    }
    r->setPosition(x, y);
    r->Team = team;
    readFightFrame(r);
    r->FaceTowards = rand_.rand_int(4);
    battle_roles_.push_back(r);
}

void BattleScene::receiveAction(Role* r)
{
    // 如果是敌人，则获取敌人行动，假装敌人是个AI
    // 己方行动的时候也要同时记录AI
    BattleNetwork::SerializableBattleAction action;
    auto f = [](DrawableOnCall* d)
    {
        Font::getInstance()->draw("等待对方玩家行动...", 40, 30, 30, { 200, 200, 50, 255 });
    };
    auto waitThis = std::make_shared<DrawableOnCall>(f);
    // getOpponentAction读取完毕会调用此函数关闭显示
    auto exit = [&waitThis, this](std::error_code err, std::size_t bytes)
    {
        LOG("recv {}\n", err.message());
        waitThis->setExit(true);
        if (err)
        {
            this->setExit(true);
        }
    };
    // 打开后既开始获取数据
    waitThis->setEntrance([this, &action, exit]()
        {
            network_->getOpponentAction(action, exit);
        });
    waitThis->run();
    // 这里返回后，就已经获得action
    action.print();
    r->Network_Action = action.Action;
    r->Network_ActionX = action.ActionX;
    r->Network_ActionY = action.ActionY;
    r->Network_Item = Save::getInstance()->getItem(action.itemID);
    r->Network_Magic = Save::getInstance()->getMagic(action.magicID);
    r->Network_MoveX = action.MoveX;
    r->Network_MoveY = action.MoveY;
    r->Networked = true;
}

void BattleScene::sendAction(Role* r)
{
    if (r->Network_Action == -1)
    {
        return;
    }
    BattleNetwork::SerializableBattleAction action;
    action.Action = r->Network_Action;
    action.ActionX = r->Network_ActionX;
    action.ActionY = r->Network_ActionY;
    if (r->Network_Item)
    {
        action.itemID = r->Network_Item->ID;
    }
    else
    {
        action.itemID = -1;
    }
    if (r->Network_Magic)
    {
        action.magicID = r->Network_Magic->ID;
    }
    else
    {
        action.magicID = 0;
    }
    action.MoveX = r->Network_MoveX;
    action.MoveY = r->Network_MoveY;
    action.print();
    network_->sendMyAction(action);
}

void BattleScene::makeEarthTexture()
{
    // A 64x64 map at 4x needs a 9216x4608 target, above many GPUs' limits.
    classic_ground_ = nullptr;
    if (TILE_W >= 4 * TILE_W_0) { return; }
    Engine::getInstance()->createRenderedTexture("earth", COORD_COUNT * TILE_W * 2, COORD_COUNT * TILE_H * 2);
    classic_ground_ = Engine::getInstance()->getTexture("earth");
    if (!classic_ground_) { return; }
    Engine::getInstance()->setRenderTarget("earth");
    Engine::getInstance()->fillColor({ 0, 0, 0, 255 }, 0, 0, COORD_COUNT * TILE_W * 2, COORD_COUNT * TILE_H * 2);

    if (TextureManager::getInstance()->getTextureGroup("battle-earth")->getTextureCount() > 0)
    {
        TextureManager::getInstance()->renderTexture("battle-earth", info_->BattleFieldID, 0, 0);
    }
    else
    {
        //二者之差是屏幕中心与大纹理的中心的距离
        for (int i1 = 0; i1 < COORD_COUNT; i1++)
        {
            for (int i2 = 0; i2 < COORD_COUNT; i2++)
            {
                auto p = getPositionOnWholeEarth(i1, i2);
                int num = earth_layer_.data(i1, i2) / 2;
                //无高度地面
                if (num > 0)
                {
                    auto textures = TextureManager::getInstance();
                    textures->renderTexture(textures->getBattleTile(num), p.x, p.y);
                }
            }
        }
    }
    Engine::getInstance()->resetRenderTarget();
}
