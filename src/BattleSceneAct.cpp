#include "BattleSceneAct.h"
#include "GameUtil.h"
#include "SpriteMetadata.h"
#include "MapEffects.h"
#include "Menu.h"
#include "Weather.h"
#include "filefunc.h"
#include <algorithm>
#include <limits>

void BattleSceneAct::drawClassicPresentation()
{
    Engine::getInstance()->setRenderTarget("scene");
    Engine::getInstance()->fillColor({ 0, 0, 0, 255 }, 0, 0, render_center_x_ * 2, render_center_y_ * 2);

    {
        auto p = pos90To45(pos_.x, pos_.y);
        man_x_ = p.x;
        man_y_ = p.y;
    }

    // Project into a camera-sized buffer. The full 4x field is wider than 8192 pixels.
    int w = render_center_x_ * 2, h = render_center_y_ * 2;
    int left = int(pos_.x - render_center_x_ - x_);
    int top = int(pos_.y / 2 - render_center_y_ - y_);
    Engine::getInstance()->createRenderedTexture("whole_scene", w, h);
    auto whole_scene = Engine::getInstance()->getTexture("whole_scene");
    if (!whole_scene)
    {
        Engine::getInstance()->renderTextureToMain("scene");
        drawClassicExtraEffects();
        return;
    }
    Engine::getInstance()->setRenderTarget(whole_scene);
    Engine::getInstance()->fillColor({ 0, 0, 0, 255 }, 0, 0, w, h);
    auto earth_tex = classic_ground_;
    const bool enhanced = MapEffects::battle(earth_layer_, building_layer_, man_x_, man_y_,
        Point{ COORD_COUNT * TILE_W - left, -top });
    if (!enhanced && earth_tex)
    {
        Color c = { 255, 255, 255, 255 };
        Engine::getInstance()->setColor(earth_tex, c);
        Rect view{ left, top + 2 * TILE_H, w, h };
        Rect bounds{ 0, 0, earth_tex->w, earth_tex->h }, src;
        if (SDL_GetRectIntersection(&view, &bounds, &src))
        {
            Rect dst{ src.x - view.x, src.y - view.y, src.w, src.h };
            Engine::getInstance()->renderTextureLight(earth_tex, &src, &dst, { c, c, c, c }, { 0.25f, 0, 0, 0 });
        }
    }
    else if (!enhanced)
    {
        for (int sum = -view_sum_region_; sum <= view_sum_region_ + 15; sum++)
        {
            for (int i = -view_width_region_; i <= view_width_region_; i++)
            {
                int ix = man_x_ + i + (sum / 2);
                int iy = man_y_ - i + (sum - sum / 2);
                auto p = pos45To90(ix, iy);
                if (!isOutLine(ix, iy))
                {
                    int num = earth_layer_.data(ix, iy) / 2;
                    Color color = { 255, 255, 255, 255 };
                    if (num > 0)
                    {
                        auto textures = TextureManager::getInstance();
                        textures->renderTexture(textures->getBattleTile(num), p.x - left, p.y / 2 - top, { color });
                    }
                }
            }
        }
    }

    Weather::getInstance()->setRenderedByMap(enhanced);
    std::vector<ClassicDrawInfo> draw_infos;
    draw_infos.reserve(10000);

    for (int sum = -view_sum_region_; !enhanced && sum <= view_sum_region_ + 15; sum++)
    {
        for (int i = -view_width_region_; i <= view_width_region_; i++)
        {
            int ix = man_x_ + i + (sum / 2);
            int iy = man_y_ - i + (sum - sum / 2);
            auto p = pos45To90(ix, iy);
            if (!isOutLine(ix, iy))
            {
                int num = building_layer_.data(ix, iy) / 2;
                if (num > 0)
                {
                    ClassicDrawInfo info;
                    info.texture = TextureManager::getInstance()->getBattleTile(num);
                    if (!info.texture) { continue; }
                    info.p.x = p.x;
                    info.p.y = p.y;
                    info.shadow = 0;
                    info.is_wall = Scene::isWallTile(num);
                    draw_infos.emplace_back(std::move(info));
                }
            }
        }
    }

    for (auto r : battle_roles_)
    {
        ClassicDrawInfo info;
        info.color = { 255, 255, 255, 255 };
        info.alpha = 255;
        info.white = 0;
        if (battle_cursor_->isRunning() && !acting_role_->isAuto())
        {
            info.color = { 128, 128, 128, 255 };
            if (inEffect(acting_role_, r))
            {
                info.color = { 255, 255, 255, 255 };
            }
        }
        info.p = r->Pos;
        if (result_ == -1 && r->Shake)
        {
            info.p.x += -2.5 + rand_.rand() * 5;
        }
        r->FaceTowards = realTowardsToFaceTowards(r->RealTowards);
        info.texture = TextureManager::getInstance()->getTexture(
            std::format("fight/fight{:03}", r->HeadID), calRolePic(r, r->ActType, r->ActFrame));
        if (r->Dead)
        {
            info.rot = r->FaceTowards >= 2 ? 90 : 270;
            info.draw_turn = 0;
        }
        if (r->Attention)
        {
            info.alpha = 255 - r->Attention * 4;
        }
        info.shadow = 1;
        adjustClassicRoleDrawInfo(r, info);
        draw_infos.emplace_back(std::move(info));
    }

    for (auto& ae : attack_effects_)
    {
        ClassicDrawInfo info;
        info.texture = TextureManager::getInstance()->getTexture(ae.Path, ae.TotalEffectFrame > 0 ? ae.Frame % ae.TotalEffectFrame : 0);
        info.p = ae.FollowRole ? ae.FollowRole->Pos : ae.Pos;
        info.color = { 255, 255, 255, 255 };
        info.alpha = 192;
        info.is_effect = true;
        info.shadow = 1;
        if (ae.Attacker && ae.Attacker->Team == 0)
        {
            info.shadow = 2;
        }
        info.alpha = 255 * (ae.TotalFrame * 1.25 - ae.Frame) / (ae.TotalFrame * 1.25);
        draw_infos.emplace_back(std::move(info));
    }

    auto sort_building = [](ClassicDrawInfo& d1, ClassicDrawInfo& d2)
    {
        if (d1.p.y != d2.p.y)
        {
            return d1.p.y < d2.p.y;
        }
        return d1.p.x < d2.p.x;
    };
    std::sort(draw_infos.begin(), draw_infos.end(), sort_building);

    for (auto& d : draw_infos)
    {
        d.p.x -= left;
        d.p.y -= top * 2;
        if (d.shadow)
        {
            auto tex = d.texture;
            if (enhanced && !d.is_effect && !d.rot && MapEffects::hasContactShadow(tex)) { continue; }
            if (tex)
            {
                double scalex = 1;
                double scaley = 0.3;
                int yd = tex->dy * 0.7;
                if (d.rot)
                {
                    scalex = 0.3;
                    scaley = 1;
                    yd = tex->dy * 0.1;
                }
                if (d.shadow == 1)
                {
                    TextureManager::getInstance()->renderTexture(tex, d.p.x, d.p.y / 2 + yd,
                        { { 32, 32, 32, 255 }, uint8_t(d.alpha / 2), scalex, scaley, double(d.rot) });
                }
                if (d.shadow == 2)
                {
                    TextureManager::getInstance()->renderTexture(tex, d.p.x, d.p.y / 2 + yd,
                        { { 128, 128, 128, 255 }, uint8_t(d.alpha / 2), scalex, scaley, double(d.rot2), 128 });
                }
            }
        }
    }

    for (int turn = 0; turn < 2; turn++)
    {
        for (auto& d : draw_infos)
        {
            if (d.draw_turn != turn) { continue; }
            double scaley = d.rot ? 0.5 : 1;
            std::vector<Color> color_v;
            std::vector<float> brightness_v;
            if ((d.alpha == 255 && !d.is_wall) || d.is_effect)
            {
                brightness_v.resize(4, 0);
                brightness_v[0] = 0.5f;
            }
            TextureRenderInfo info{ d.color, d.alpha, scaley, 1, double(d.rot), d.white, color_v, brightness_v };
            int x = d.p.x, y = d.p.y / 2 - d.p.z;
            if (d.is_effect) { SpriteMetadata::effect(d.texture, x, y, d.alpha); }
            if (!enhanced || d.is_effect || !MapEffects::drawFighter(d.texture, x, y, info))
            {
                TextureManager::getInstance()->renderTexture(d.texture, x, y, info);
            }
            if (d.breathless)
            {
                int tile_scale = (std::max)(1, TILE_W / TILE_W_0);
                TextureManager::getInstance()->renderTexture("title", 205, d.p.x - 5, d.p.y / 2 - d.p.z - 36 * tile_scale,
                    { { 255, 255, 255, 255 }, 255, 0.1, 0.1, double(d.rot2), 0 });
            }
        }
    }

    for (auto r : battle_roles_)
    {
        renderExtraRoleInfo(r, r->Pos.x - left, r->Pos.y / 2 - top);
    }

    Color c = { 255, 255, 255, 255 };
    Engine::getInstance()->setColor(whole_scene, c);
    Rect rect0 = { 0, 0, w, h };
    Rect rect1 = rect0;
    Engine::getInstance()->setRenderTarget("scene");
    if (close_up_)
    {
        rect0.w /= 2;
        rect0.h /= 2;
        rect0.x += rect0.w / 2;
        int tile_scale = (std::max)(1, TILE_W / TILE_W_0);
        rect0.y = (std::max)(0, rect0.h / 2 - 20 * tile_scale);
    }

    for (auto& te : text_effects_)
    {
        int w_ui, h_ui;
        Engine::getInstance()->getUISize(w_ui, h_ui);
        int x = (te.Pos.x - left - rect0.x) * w_ui / rect0.w;
        int y = (te.Pos.y / 2 - top - rect0.y) * h_ui / rect0.h;
        Font::getInstance()->draw(te.Text, te.Size, x, y, te.color, 255);
    }
    Engine::getInstance()->renderTexture(whole_scene, &rect0, &rect1, 0);
    Engine::getInstance()->renderTextureToMain("scene");
    drawClassicExtraEffects();
}

int BattleSceneAct::calRolePic(Role* r, int style, int frame)
{
    // Action modes hold the penultimate pose while the attack resolves.
    if (style < 0 || style >= 5) { return BattleScene::calRolePic(r, -1, 0); }
    if (r->FightFrame[style] <= 0 && TILE_W < 4 * TILE_W_0)
    {
        for (int i = 0; i < 5; ++i)
        {
            if (r->FightFrame[i] > 0) { style = i; }
        }
    }
    int last = (std::max)(0, r->FightFrame[style] - 2);
    return BattleScene::calRolePic(r, style, std::clamp(frame, 0, last));
}

void BattleSceneAct::initializePaperPresentation()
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
    camera_focus_ = paper_presentation_.initialFocus();
    free_camera_pitch_ = std::atan(camera_height_ / free_camera_distance_);
    camera_pos_ = camera_focus_ + Pointf{ std::cos(camera_angle_) * free_camera_distance_, std::sin(camera_angle_) * free_camera_distance_, camera_height_ };
}

void BattleSceneAct::handlePaperPresentationEvent(EngineEvent& e)
{
    if (!usePaperPresentation())
    {
        return;
    }

    if ((e.type == EVENT_KEY_UP && e.key.key == K_Q)
        || (e.type == EVENT_MOUSE_BUTTON_UP && e.button.button == BUTTON_MIDDLE)
        || (e.type == EVENT_GAMEPAD_BUTTON_UP && e.gbutton.button == GAMEPAD_BUTTON_RIGHT_STICK))
    {
        camera_locked_ = !camera_locked_;
        if (!camera_locked_)
        {
            camera_distance_ = free_camera_distance_ > 0 ? free_camera_distance_ : PAPER_CAMERA_DEFAULT_DISTANCE;
            free_camera_pitch_ = std::atan(camera_height_ / camera_distance_);
        }
    }
    if (!camera_locked_ && e.type == EVENT_MOUSE_WHEEL && e.wheel.y != 0)
    {
        free_camera_distance_ = std::clamp(free_camera_distance_ - e.wheel.y * PAPER_CAMERA_WHEEL_ZOOM_STEP,
            PAPER_CAMERA_MIN_DISTANCE, PAPER_CAMERA_MAX_DISTANCE);
    }
    if (!camera_locked_
        && e.type == EVENT_MOUSE_MOTION
        && (e.motion.state & SDL_BUTTON_RMASK))
    {
        panPaperCamera({ -e.motion.xrel, -e.motion.yrel });
    }
}

void BattleSceneAct::panPaperCamera(FPoint delta)
{
    auto engine = Engine::getInstance();
    camera_angle_ += delta.x / engine->getUIWidth() * M_PI;
    free_camera_pitch_ -= delta.y / engine->getUIHeight()
        * (PAPER_CAMERA_MAX_HEIGHT - PAPER_CAMERA_MIN_HEIGHT) / free_camera_distance_;
}

void BattleSceneAct::updatePaperCamera()
{
    if (!usePaperPresentation() || camera_locked_) { return; }
    auto engine = Engine::getInstance();
    if (engine->checkKeyPress(K_Z)) { free_camera_distance_ += PAPER_CAMERA_ZOOM_STEP; }
    if (engine->checkKeyPress(K_X)) { free_camera_distance_ -= PAPER_CAMERA_ZOOM_STEP; }
    free_camera_distance_ /= engine->consumeTouchPinchScale();
    panPaperCamera(engine->consumeTouchCameraPan());
    float height_delta = 0;
    auto left_trigger = engine->gameControllerGetAxis(GAMEPAD_AXIS_LEFT_TRIGGER);
    auto right_trigger = engine->gameControllerGetAxis(GAMEPAD_AXIS_RIGHT_TRIGGER);
    if (left_trigger > 6000) { free_camera_distance_ += PAPER_CAMERA_ZOOM_STEP * GameUtil::clamp(left_trigger, 0, 20000) / 20000.0f; }
    if (right_trigger > 6000) { free_camera_distance_ -= PAPER_CAMERA_ZOOM_STEP * GameUtil::clamp(right_trigger, 0, 20000) / 20000.0f; }

    float rotate = 0;
    if (engine->checkKeyPress(K_LEFT)) { rotate += 1; }
    if (engine->checkKeyPress(K_RIGHT)) { rotate -= 1; }
    if (engine->checkKeyPress(K_UP)) { height_delta -= 1; }
    if (engine->checkKeyPress(K_DOWN)) { height_delta += 1; }
    auto right_axis_x = engine->gameControllerGetAxis(GAMEPAD_AXIS_RIGHTX);
    auto right_axis_y = engine->gameControllerGetAxis(GAMEPAD_AXIS_RIGHTY);
    if (std::abs(right_axis_x) >= 6000) { rotate -= GameUtil::clamp(right_axis_x, -20000, 20000) / 20000.0f; }
    if (std::abs(right_axis_y) >= 6000)
    {
        free_camera_pitch_ += GameUtil::clamp(right_axis_y, -20000, 20000) / 20000.0f
            * PAPER_FREE_CAMERA_ROTATE_SPEED;
    }
    camera_angle_ += rotate * PAPER_FREE_CAMERA_ROTATE_SPEED;
    free_camera_distance_ = std::clamp(free_camera_distance_, PAPER_CAMERA_MIN_DISTANCE, PAPER_CAMERA_MAX_DISTANCE);
    free_camera_pitch_ += height_delta * PAPER_FREE_CAMERA_HEIGHT_SPEED / free_camera_distance_;
    free_camera_pitch_ = std::clamp(free_camera_pitch_,
        std::atan(PAPER_CAMERA_MIN_HEIGHT / free_camera_distance_),
        std::atan(PAPER_CAMERA_MAX_HEIGHT / free_camera_distance_));
    camera_height_ = free_camera_distance_ * std::tan(free_camera_pitch_);
    camera_distance_ = free_camera_distance_;
}

void BattleSceneAct::handleActionBattleShortcuts(const EngineEvent& e)
{
    if ((e.type == EVENT_KEY_UP && e.key.key == K_TAB)
        || (e.type == EVENT_GAMEPAD_BUTTON_UP && e.gbutton.button == GAMEPAD_BUTTON_BACK))
    {
        role_->Auto = role_->Auto == 0 ? 1 : 0;
    }
    if ((e.type == EVENT_KEY_UP && e.key.key == K_ESCAPE)
        || (e.type == EVENT_GAMEPAD_BUTTON_UP && e.gbutton.button == GAMEPAD_BUTTON_START))
    {
        auto menu = std::make_shared<MenuText>();
        menu->setStrings({ "確認", "取消" });
        menu->setPosition(400, 300);
        menu->setFontSize(24);
        menu->setHaveBox(true);
        menu->setText("認輸？");
        menu->arrange(0, 50, 150, 0);
        if (menu->run() == 0)
        {
            for (auto r : friends_)
            {
                r->ExpGot = 0;
            }
            exitWithResult(1);
        }
    }
}

Pointf BattleSceneAct::getPaperMoveDirection(float input_right, float input_forward) const
{
    Pointf view_direction = camera_.center - camera_.pos;
    view_direction.z = 0;
    if (view_direction.norm() == 0)
    {
        view_direction = { 0, 1, 0 };
    }
    view_direction.normTo(1);
    Pointf paper_right = { view_direction.y, -view_direction.x, 0 };
    return paper_right * input_right + view_direction * input_forward;
}

int BattleSceneAct::checkResult()
{
    int team0 = getTeamMateCount(0);
    int team1 = enemies_.size() + getTeamMateCount(1);
    if (team0 > 0 && team1 == 0)
    {
        return 0;
    }
    if (team0 == 0 && team1 >= 0)
    {
        return 1;
    }
    return -1;
}

Role* BattleSceneAct::findNearestEnemy(int team, Pointf p)
{
    Role* nearest = nullptr;
    double nearest_distance = std::numeric_limits<double>::max();
    for (auto role : battle_roles_)
    {
        if (role && role->Team != team && role->Dead == 0)
        {
            double distance = EuclidDis(role->Pos, p);
            if (distance < nearest_distance)
            {
                nearest = role;
                nearest_distance = distance;
            }
        }
    }
    return nearest;
}

Role* BattleSceneAct::findFarthestEnemy(int team, Pointf p)
{
    Role* farthest = nullptr;
    double farthest_distance = 0;
    for (auto role : battle_roles_)
    {
        if (role && role->Team != team && role->Dead == 0)
        {
            double distance = EuclidDis(role->Pos, p);
            if (distance > farthest_distance)
            {
                farthest = role;
                farthest_distance = distance;
            }
        }
    }
    return farthest;
}

void BattleSceneAct::setID(int id)
{
    battle_id_ = id;
    info_ = BattleMap::getInstance()->getBattleInfo(id);

    BattleMap::getInstance()->copyLayerData(info_->BattleFieldID, 0, &earth_layer_);
    BattleMap::getInstance()->copyLayerData(info_->BattleFieldID, 1, &building_layer_);
}

void BattleSceneAct::drawPaperPresentation()
{
    Weather::getInstance()->setRenderedByMap(false);
    // PaperPresentation projects the ground and sprites directly into the scene.
    auto p = pos90To45(pos_.x, pos_.y);
    man_x_ = p.x;
    man_y_ = p.y;
    if (camera_focus_.norm() == 0)
    {
        float center = float(COORD_COUNT * TILE_W);
        camera_focus_ = { center, center, 0 };
    }
    Role* locked_role = role_ && camera_locked_ ? findNearestEnemy(role_->Team, role_->Pos) : nullptr;
    if (locked_role)
    {
        camera_focus_ = { locked_role->Pos.x, locked_role->Pos.y, 0 };
    }
    else if (role_)
    {
        camera_focus_ = { role_->Pos.x, role_->Pos.y, 0 };
    }
    Pointf camera_dir;
    if (camera_locked_ && role_)
    {
        camera_dir = Pointf{ role_->Pos.x - camera_focus_.x, role_->Pos.y - camera_focus_.y, 0 };
        if (camera_dir.norm() == 0)
        {
            camera_dir = role_->RealTowards;
            camera_dir.z = 0;
            if (camera_dir.norm() == 0)
            {
                camera_dir = { 0, 1, 0 };
            }
        }
        camera_dir.normTo(PAPER_CAMERA_DEFAULT_DISTANCE);
        camera_distance_ = PAPER_CAMERA_DEFAULT_DISTANCE;
        camera_angle_ = std::atan2(camera_dir.y, camera_dir.x);
        camera_pos_ = { role_->Pos.x + camera_dir.x, role_->Pos.y + camera_dir.y, camera_height_ };
    }
    else
    {
        if (camera_distance_ <= 0)
        {
            camera_distance_ = PAPER_CAMERA_DEFAULT_DISTANCE;
        }
        free_camera_distance_ = camera_distance_;
        camera_height_ = camera_distance_ * std::tan(free_camera_pitch_);
        camera_dir = { std::cos(camera_angle_) * camera_distance_, std::sin(camera_angle_) * camera_distance_, 0 };
        camera_pos_ = { camera_focus_.x + camera_dir.x, camera_focus_.y + camera_dir.y, camera_height_ };
    }
    camera_.center = camera_focus_;
    const Pointf origin = locked_role ? Pointf{ role_->Pos.x, role_->Pos.y, 0 } : camera_focus_;
    camera_.pos = origin + (camera_pos_ - origin) * paperCameraScale();
    if (paper_shake_ > 0)
    {
        Pointf shake_offset = { float(rand_.rand_int(3) - rand_.rand_int(3)) * 2.0f,
            float(rand_.rand_int(3) - rand_.rand_int(3)) * 2.0f, 0 };
        camera_.center += shake_offset;
        camera_.pos += shake_offset;
        paper_shake_--;
    }
    camera_height_ = camera_pos_.z;
    if (!camera_locked_)
    {
        camera_distance_ = Pointf{ camera_pos_.x - camera_focus_.x, camera_pos_.y - camera_focus_.y, 0 }.norm();
        free_camera_distance_ = camera_distance_;
    }
    camera_angle_ = std::atan2(camera_pos_.y - camera_focus_.y, camera_pos_.x - camera_focus_.x);
    camera_.setFov(PaperSky::CameraFov);
    camera_.setViewport(float(render_center_x_ * 2), float(render_center_y_ * 2));
    Pointf view_dir = camera_.center - camera_.pos;
    view_dir.z = 0;
    if (view_dir.norm() == 0)
    {
        view_dir = { 0, 1, 0 };
    }
    view_dir.normTo(1);
    Pointf paper_right = { view_dir.y, -view_dir.x, 0 };
    auto calc_depth = [&](const Pointf& p)
    {
        auto v = p - camera_.pos;
        auto n = view_dir;
        return v.x * n.x + v.y * n.y;
    };
    using PaperSprite = PaperRenderSprite;

    auto to_paper_anchor = [](Pointf p)
    {
        return Pointf{ p.x, p.y, p.z };
    };

    std::vector<PaperSprite> sprites;
    int sprite_order = 0;
    auto push_sprite = [&](PaperSprite sprite)
    {
        sprite.order = sprite_order++;
        sprites.emplace_back(std::move(sprite));
    };
    for (auto r : battle_roles_)
    {
        if (!r)
        {
            continue;
        }
        PaperSprite sprite;
        if (r->RealTowards.norm() > 0.001)
        {
            r->FaceTowards = realTowardsToCameraFaceTowards(r->RealTowards, view_dir, paper_right, r->FaceTowards);
        }
        sprite.tex = TextureManager::getInstance()->getTexture(
            std::format("fight/fight{:03}", r->HeadID), calRolePic(r, r->ActType, r->ActFrame));
        sprite.anchor = to_paper_anchor(r->Pos);
        sprite.alpha = r->Attention ? 255 - r->Attention * 4 : 255;
        sprite.turn = r->Dead ? 0 : 1;
        if (r->Dead || r->HP <= 0)
        {
            sprite.rotation = r->FaceTowards >= 2 ? 90 : 270;
            sprite.turn = 0;
        }
        if (battle_cursor_->isRunning() && !acting_role_->isAuto())
        {
            sprite.color = inEffect(acting_role_, r) ? Color{ 255, 255, 255, 255 } : Color{ 128, 128, 128, 255 };
        }
        if (result_ == -1 && r->Shake)
        {
            sprite.anchor.x += -2.5 + rand_.rand() * 5;
        }
        sprite.depth = calc_depth(sprite.anchor);
        push_sprite(std::move(sprite));
    }

    for (auto& ae : attack_effects_)
    {
        PaperSprite sprite;
        int frame = ae.TotalEffectFrame > 0 ? ae.Frame % ae.TotalEffectFrame : 0;
        sprite.tex = TextureManager::getInstance()->getTexture(ae.Path, frame);
        sprite.anchor = to_paper_anchor(ae.FollowRole ? ae.FollowRole->Pos : ae.Pos);
        float fade_duration = std::max(1.0f, ae.TotalFrame * 1.25f);
        float alpha = 255.0f * (fade_duration - ae.Frame) / fade_duration;
        sprite.alpha = uint8_t(std::clamp(alpha, 0.0f, 255.0f));
        sprite.depth = calc_depth(sprite.anchor);
        sprite.face_camera = true;
        push_sprite(std::move(sprite));
    }

    PaperFrame paper_frame;
    paper_frame.camera = &camera_;
    paper_frame.sprites = std::move(sprites);
    if (locked_role && locked_role->Dead == 0 && locked_role->HP > 0)
    {
        paper_frame.locked_position = &locked_role->Pos;
    }
    paper_frame.role_info_anchors.reserve(battle_roles_.size());
    for (auto r : battle_roles_)
    {
        if (!r)
        {
            continue;
        }
        paper_frame.role_info_anchors.push_back({ r, r->Pos });
    }
    paper_frame.text_effects.reserve(text_effects_.size());
    for (const auto& te : text_effects_)
    {
        paper_frame.text_effects.push_back({ te.PaperPos, te.Text, te.Size, te.PaperRise, te.color });
    }
    paper_frame.current_frame = current_frame_;
    paper_frame.tile_width = TILE_W;
    paper_frame.tile_width_base = TILE_W_0;
    paper_frame.lock_texture_id = PAPER_LOCK_MARK_TEXTURE;
    paper_frame.role_info_top_gap = PAPER_ROLE_INFO_TOP_GAP;
    paper_frame.scene_width = render_center_x_ * 2;
    paper_frame.scene_height = render_center_y_ * 2;
    paper_frame.render_role_info = [this](Role* role, int x, int y)
    {
        renderExtraRoleInfo(role, x, y);
    };
    paper_presentation_.renderScene(Engine::getInstance(), paper_frame);
    Engine::getInstance()->renderTextureToMain("scene");
    if (sword_light_)
    {
        auto tex = TextureManager::getInstance()->getTexture("title", 203);
        if (tex)
        {
            int w = tex->w;
            int h = tex->h;
            double zoom_max = 1.0 * Engine::getInstance()->getUIWidth() / w;
            double zoom = zoom_max * sword_light_ / 20;
            w = int(w * zoom);
            h = int(h * zoom);
            int x = Engine::getInstance()->getUIWidth() / 2 - w / 2;
            int y = Engine::getInstance()->getUIHeight() / 2 - h / 2 + swordLightYOffset();
            TextureManager::getInstance()->renderTexture("title", 203, x, y,
                { sword_light_color_, 255, zoom, zoom, 0, 0 });
        }
    }
}

int BattleSceneAct::realTowardsToCameraFaceTowards(const Pointf& dir, const Pointf& view_dir, const Pointf& paper_right, int current_face_towards)
{
    Pointf n = dir;
    n.z = 0;
    if (n.norm() == 0)
    {
        return current_face_towards;
    }
    n.normTo(1);
    float right = n.x * paper_right.x + n.y * paper_right.y;
    float forward = n.x * view_dir.x + n.y * view_dir.y;
    constexpr float right_epsilon = 0.2f;
    if (std::abs(right) < right_epsilon)
    {
        bool keep_right = current_face_towards == Towards_RightUp || current_face_towards == Towards_RightDown;
        if (keep_right)
        {
            return forward > 0 ? Towards_RightUp : Towards_RightDown;
        }
        return forward > 0 ? Towards_LeftUp : Towards_LeftDown;
    }
    if (right > 0 && forward > 0) { return Towards_RightUp; }
    if (right > 0 && forward <= 0) { return Towards_RightDown; }
    if (right < 0 && forward >= 0) { return Towards_LeftUp; }
    if (right < 0 && forward < 0) { return Towards_LeftDown; }
    return Towards_None;
}
