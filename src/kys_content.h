#pragma once
#include "dragon/kys_map_geometry.h"

// Host seam for Dragon's map renderer. KYS-CPP keeps ownership of the game,
// scripts, collision rules and saves. These are the original packed map words.
namespace kysppc
{
struct GameContent
{
    world::Grid earth, surface, building, buildX, buildY;
};
}
