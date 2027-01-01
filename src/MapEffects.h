#pragma once
#include "Types.h"
#include <SDL3/SDL.h>
#include <array>
#include <optional>
#include <span>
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
void setWorld(MapSquareInt& ground, MapSquareInt& surface, MapSquareInt& buildings, MapSquareInt& x, MapSquareInt& y);
struct Camera
{
    int x, y, image;
    Point shift{}; // interpolated camera translation in KYS-CPP's 4x pixels
};
bool world(Camera camera);
bool scene(SubMapInfo& map, int id, Camera camera, int playerX, int playerY, int elevation);
bool battle(MapSquareInt& ground, MapSquareInt& buildings, int x, int y, std::optional<Point> origin);
bool canDrawFighter(const TextureWarpper& texture, const std::string& file);
void effect(const kys::map_effects::EffectAccent& accent, int x, int y, int alpha);
bool fighter(const TextureWarpper& texture, const std::string& file, std::span<const std::array<float, 2>> feet,
    int x, int y, const TextureRenderInfo& info);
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
