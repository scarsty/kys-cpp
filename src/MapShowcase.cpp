#include "MapEffects.h"
#include "Font.h"
#include "GameUtil.h"
#include "MainScene.h"
#include "SubScene.h"
#include <array>
#include <format>
#include <stdexcept>

namespace MapEffects
{
namespace
{
struct View
{
    const char* title;
    int scene, x, y, face, light, weather;
};

// Coordinates are KYS-CPP's. These are real cameras on the installed maps.
constexpr View views[] = {
    { "小村客房", 70, 9, 31, 1, 2, 2 },
    { "海濱營地", -1, 220, 267, 2, 1, 1 },
    { "雪山湖畔", -1, 58, 60, 2, 1, 4 },
    { "深山古寺", -1, 225, 333, 3, 3, 5 },
    { "大漠邊陲", -1, 83, 330, 3, 1, 6 },
    { "小村郊外", -1, 358, 235, 1, 2, 3 },
};

// Run the normal travel draw methods without entering a campaign, invoking
// scripts, opening the save database or persisting any player preferences.
class Showcase final : public RunNode
{
    SubMapInfo village{};
    std::shared_ptr<MainScene> outside;
    std::shared_ptr<Scene> map;
    int index = 0;
    bool bar = true;
    static constexpr std::array keys{ SDLK_LEFT, SDLK_RIGHT, SDLK_BACKSLASH, SDLK_LEFTBRACKET,
        SDLK_RIGHTBRACKET, SDLK_R, SDLK_D, SDLK_H };
    static constexpr int stride = 132;
    static constexpr int width = stride * int(keys.size());

    void select(int i)
    {
        constexpr int count = int(std::size(views));
        index = (i + count) % count;
        const auto& v = views[index];
        auto game = GameUtil::getInstance();
        game->setKey("game", "time_mode", std::to_string(v.light));
        game->setKey("game", "dragon_weather", std::to_string(v.weather));
        configure();
        if (v.scene >= 0)
        {
            readInitialScene(v.scene, village);
            auto sub = std::make_shared<SubScene>(v.scene, village);
            sub->setManViewPosition(v.x, v.y);
            map = sub;
        }
        else
        {
            if (!outside) { outside = MainScene::getInstance(); }
            outside->setManPosition(v.x, v.y);
            map = outside;
        }
        map->setTowards(v.face);
        map->cursor_x_ = map->cursor_y_ = -1;
        map->calViewRegion();
    }

    Rect controls() const
    {
        auto engine = Engine::getInstance();
        return { (engine->getUIWidth() - width) / 2, engine->getUIHeight() - 94, width, 70 };
    }

    void activate(SDL_Keycode key)
    {
        if (key == SDLK_LEFT || key == SDLK_COMMA || key == SDLK_LESS) { select(index - 1); }
        else if (key == SDLK_RIGHT || key == SDLK_SPACE || key == SDLK_PERIOD || key == SDLK_GREATER) { select(index + 1); }
        else if (key == SDLK_H) { bar = !bar; }
        else { switchEffect(key, false); }
    }

public:
    void onEntrance() override
    {
        auto game = GameUtil::getInstance();
        game->setKey("game", "dragon_environment", "1");
        game->setKey("game", "dragon_reflections", "1");
        game->setKey("game", "dragon_details", "1");
        game->setKey("game", "dragon_at_ms", "-1");
        select(0);
    }

    void onWindowResized() override { if (map) { map->calViewRegion(); } }
    void onPressedCancel() override { setExit(true); }

    void dealEvent(EngineEvent& event) override
    {
        if (event.type == EVENT_KEY_DOWN && !event.key.repeat) { activate(event.key.key); }
        if (event.type != EVENT_MOUSE_BUTTON_UP || event.button.button != BUTTON_LEFT) { return; }
        if (!bar) { bar = true; return; }
        const auto rect = controls();
        int x, y;
        Engine::getInstance()->getMouseStateInStartWindow(x, y);
        if (x >= rect.x && x < rect.x + rect.w && y >= rect.y && y < rect.y + rect.h)
        {
            activate(keys[(x - rect.x) / stride]);
        }
    }

    void draw() override
    {
        map->drawPreview();
        if (!bar) { return; }
        auto engine = Engine::getInstance();
        auto font = Font::getInstance();
        auto game = GameUtil::getInstance();
        const auto rect = controls();
        const auto& v = views[index];
        const Color gold{ 244, 209, 143, 255 }, ink{ 12, 19, 25, 220 };
        engine->setRenderMainTexture();
        engine->fillColor(ink, rect.x, rect.y - 38, 232, 38);
        font->draw(std::format("{:02} / {:02}   {}", index + 1, std::size(views), v.title),
            22, rect.x + 18, rect.y - 32, gold);
        engine->fillColor(ink, rect.x, rect.y, width, rect.h);
        engine->fillColor(gold, rect.x, rect.y, width, 1);
        const char* labels[] = { "上一景", "下一景", "環境", "光照", "天氣", "水面倒影", "環境細節", "隱藏選單" };
        const char* hints[] = { "<", ">", "\\", "[", "]", "R", "D", "H" };
        const char* values[] = { "", "", enabled() ? "蒼龍" : "經典", lightLabels[game->getInt("game", "time_mode")],
            weatherLabels[game->getInt("game", "dragon_weather")],
            game->getInt("game", "dragon_reflections") ? "開" : "關",
            game->getInt("game", "dragon_details") ? "開" : "關", "" };
        int mx, my;
        engine->getMouseStateInStartWindow(mx, my);
        for (int i = 0; i < int(keys.size()); ++i)
        {
            const int x = rect.x + i * stride;
            if (i) { engine->fillColor({ 237, 215, 163, 65 }, x, rect.y + 12, 1, 46); }
            if (mx >= x && mx < x + stride && my >= rect.y && my < rect.y + rect.h)
            {
                engine->fillColor({ 240, 202, 135, 47 }, x, rect.y + 1, stride, rect.h - 1);
            }
            const bool option = *values[i];
            const std::string label = option ? std::format("{}  {}", labels[i], hints[i]) : hints[i];
            const std::string value = option ? values[i] : labels[i];
            font->draw(label, 16, x + stride / 2 - Font::getTextDrawSize(label) * 4, rect.y + 10, gold);
            const bool inactive = !enabled() && i >= 4 && i <= 6;
            font->draw(value, 22, x + stride / 2 - Font::getTextDrawSize(value) * 11 / 2, rect.y + 33,
                { 255, 252, 236, 255 }, inactive ? 130 : 255);
        }
    }
};
}

int showcase()
{
    try
    {
        if (!available()) { throw std::runtime_error("Install Dragon 4x and biomes/ to use --showcase"); }
        std::make_shared<Showcase>()->run();
        return 0;
    }
    catch (const std::exception& e)
    {
        LOG("Dragon showcase: {}\n", e.what());
        return 2;
    }
}
}
