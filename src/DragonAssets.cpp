#include "dragon/kys_assets.h"
#include "GameUtil.h"
#include "TextureManager.h"
#include <SDL3_image/SDL_image.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

namespace kysppc
{
#ifdef __EMSCRIPTEN__
bool usesAssetBundles() { return true; }
bool canReadAhead()
{
    return EM_ASM_INT({ return navigator.connection && navigator.connection.saveData ? 0 : 1; }) != 0;
}
bool assetReady(const std::string& path)
{
    return EM_ASM_INT({ return Module['artworkReady'](UTF8ToString($0)); }, path.c_str()) != 0;
}
ArtworkStatus requestAssetFiles(const std::string& paths, bool)
{
    EM_ASM({ Module['prefetchArtwork'](UTF8ToString($0)); }, paths.c_str());
    return ArtworkStatus::Loading;
}
#else
bool usesAssetBundles() { return false; }
bool canReadAhead() { return true; }
bool assetReady(const std::string&) { return true; }
ArtworkStatus requestAssetFiles(const std::string&, bool) { return ArtworkStatus::Ready; }
#endif

SDL_Surface* loadSurfaceFromMem(const char* bytes, int length)
{
    auto stream = SDL_IOFromConstMem(bytes, length);
    return stream ? IMG_Load_IO(stream, true) : nullptr;
}

SDL_Surface* loadSurfaceFromFile(const std::string& path)
{
    // Only the standard banks can live in a KYS-CPP group ZIP. The biome
    // atlases are loose files in the same virtual filesystem on both hosts.
    const auto root = GameUtil::PATH() + "resource/";
    if (path.starts_with(root))
    {
        auto split = path.find('/', root.size());
        auto bank = path.substr(root.size(), split - root.size());
        if (split != path.npos && (bank == "smap" || bank == "mmap" || bank == "battle"))
        {
            auto group = TextureManager::getInstance()->getTextureGroup(bank);
            if (group->info_.zip.opened())
            {
                auto data = group->getFileContent(path.substr(split + 1));
                return data.empty() ? nullptr : loadSurfaceFromMem(data.data(), int(data.size()));
            }
        }
    }
    return IMG_Load(path.c_str());
}
}
