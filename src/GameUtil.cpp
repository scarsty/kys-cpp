#include "GameUtil.h"

#include "GameVersion.h"

#ifdef __EMSCRIPTEN__
EM_JS(int, prepare_asset_file, (const char* path, int retry), {
    return Module.kysLazyAssets.prepareFile(UTF8ToString(path), retry);
});
#endif

AssetReadiness GameUtil::prepareAssetFile(const std::string& path, bool retry)
{
#ifdef __EMSCRIPTEN__
    return static_cast<AssetReadiness>(prepare_asset_file(path.c_str(), retry));
#else
    return filefunc::fileExist(path) ? AssetReadiness::Ready : AssetReadiness::Absent;
#endif
}

GameUtil::GameUtil()
{
    loadFile(GameUtil::PATH() + "config/kysmod.ini");
    versionStorage() = KysChess::loadGameVersion(GameUtil::PATH());
}
