#pragma once
#include "Types.h"
#include <SDL3/SDL.h>
#include <optional>
#include <string>

namespace kys::map_effects { struct EffectAccent; }
struct TextureWarpper;
struct TextureRenderInfo;

namespace MapEffects
{
// Coordinates exposed to KYS-CPP always use its native (column, row) order.
bool available();
bool enabled();
SDL_Point travelSize(int baseWidth);
Point groundCenter();
void setWorld(MapSquareInt& ground, MapSquareInt& surface, MapSquareInt& buildings, MapSquareInt& x, MapSquareInt& y);
struct Camera
{
    int x, y, image;
    Point shift{}; // interpolated camera translation in KYS-CPP's 4x pixels
};
bool world(Camera camera);
bool scene(SubMapInfo& map, int id, Camera camera, Point player, Point destination = {}, double progress = 0);
bool battle(MapSquareInt& ground, MapSquareInt& buildings, int x, int y, std::optional<Point> origin);
bool hasContactShadow(const TextureWarpper* texture);
void effect(const kys::map_effects::EffectAccent& accent, int x, int y, int alpha);
bool drawFighter(const TextureWarpper* texture, int x, float groundY, const TextureRenderInfo& info, float elevation = 0);
void captureDevice(SDL_Renderer* device);
int capture(int argc, char** argv);
void readInitialScene(int id, SubMapInfo& map);
int showcase();
inline constexpr const char* lightLabels[] = { "日夜循環", "白天", "夜晚", "黃昏" };
inline constexpr const char* weatherLabels[] = { "自動", "晴天", "雨天", "雷雨", "雪天", "薄霧", "沙塵" };
void configure();
bool switchEffect(SDL_Keycode key, bool save);
bool shortcut(const SDL_Event& event);
void drawStatus();
void shutdown();
}
