#pragma once
#include <SDL3/SDL.h>
#include <string>

namespace kysppc
{
SDL_Surface* loadSurfaceFromFile(const std::string& filename);
SDL_Surface* loadSurfaceFromMem(const char* bytes, int length);
// Scheduling hints only. A normal open remains authoritative and retries
// files even if a speculative bundle request has failed.
bool usesAssetBundles();
bool canReadAhead();
bool assetReady(const std::string& path);
enum class ArtworkStatus
{
    Ready,
    Loading,
    Failed
};
ArtworkStatus requestAssetFiles(const std::string& paths, bool speculative = false);
}
