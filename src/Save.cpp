#include "Save.h"
#include "ChessModHook.h"
#include "ChessSaveFile.h"
#include "ChessSessionCheckpoint.h"
#include "GameUtil.h"
#include "filefunc.h"
#include "SubMapData.h"

#include <utility>

namespace SavePersistence
{

using SceneStateData = KysChess::ChessSaveSceneState;
using SlotData = KysChess::ChessSaveSlotData;

std::string slotJsonFilename(int slot)
{
#ifdef __EMSCRIPTEN__
    return std::format("/persist/{}.json", slot);
#else
    return std::format("{}save/{}.json", GameUtil::PATH(), slot);
#endif
}

SlotData captureSlotData(const Save& save)
{
    SlotData data;
    data.scene.inSubMap = save.InSubMap;
    data.scene.subMapX = save.SubMapX;
    data.scene.subMapY = save.SubMapY;
    data.scene.faceTowards = save.FaceTowards;
    if (!save.chessFavorites().empty())
    {
        data.scene.favoriteRoleIds = save.chessFavorites();
    }
    data.checkpoint = KysChess::ChessModHook::exportCheckpoint().toData();
    return data;
}

std::optional<KysChess::ChessSessionCheckpoint> parseSlotCheckpoint(
    const SlotData& data,
    std::string& error)
{
    KysChess::ChessCheckpointError checkpointError;
    auto checkpoint = KysChess::ChessSessionCheckpoint::fromData(
        data.checkpoint,
        checkpointError);
    if (!checkpoint)
    {
        error = KysChess::chessCheckpointErrorDescription(checkpointError);
    }
    return checkpoint;
}

void applySceneState(const SceneStateData& scene, Save& save)
{
    save.InSubMap = scene.inSubMap;
    save.SubMapX = scene.subMapX;
    save.SubMapY = scene.subMapY;
    save.FaceTowards = scene.faceTowards;
}

std::string slotJsonLoadFilename(int slot)
{
    auto persistedPath = slotJsonFilename(slot);
    if (filefunc::fileExist(persistedPath))
    {
        return persistedPath;
    }

    return {};
}

}    // namespace SavePersistence

std::string Save::getFilename(int slot)
{
    return SavePersistence::slotJsonFilename(slot);
}

bool Save::checkSaveFileExist(int num)
{
    return !SavePersistence::slotJsonLoadFilename(num).empty();
}

bool Save::loadSharedGameData()
{
    auto loaded = loadSubMapData(GameUtil::PATH());
    if (!loaded)
    {
        LOG("讀取場景資料失敗：{}\n", loaded.error());
        return false;
    }
    submaps_ = std::move(*loaded);
    return true;
}

bool Save::prepareChessMode()
{
    if (!loadSharedGameData())
    {
        return false;
    }
    KysChess::ChessModHook::initializeSaveState(*this);
    return true;
}

bool Save::load(int num)
{
    auto jsonPath = SavePersistence::slotJsonLoadFilename(num);
    if (jsonPath.empty())
    {
        LOG("[存檔讀取] 槽位 {} 失敗（步驟 1/2：尋找存檔）：找不到存檔檔案\n", num);
        return false;
    }

    auto loadedSlot = KysChess::readChessSaveSlotFile(jsonPath);
    if (!loadedSlot)
    {
        LOG(
            "[存檔讀取] 槽位 {} 失敗（步驟 1/2：讀取並解析 JSON）：{}；檔案 '{}'\n",
            num,
            loadedSlot.error(),
            jsonPath);
        return false;
    }
    auto slotData = std::move(*loadedSlot);

    std::string error;
    auto checkpoint = SavePersistence::parseSlotCheckpoint(slotData, error);
    if (!checkpoint)
    {
        LOG(
            "[存檔讀取] 槽位 {} 失敗（步驟 2/2：解析自走棋檢查點）：{}；檔案 '{}'\n",
            num,
            error,
            jsonPath);
        return false;
    }
    if (!KysChess::ChessModHook::importCheckpoint(*checkpoint, *this))
    {
        LOG(
            "[存檔讀取] 槽位 {} 失敗（步驟 2/2：驗證並還原自走棋資料）；檔案 '{}'\n",
            num,
            jsonPath);
        return false;
    }
    SavePersistence::applySceneState(slotData.scene, *this);
    chessFavorites_ = std::move(slotData.scene.favoriteRoleIds).value_or(std::set<int>{});

    return true;
}

bool Save::toggleChessFavorite(int roleId)
{
    if (chessFavorites_.erase(roleId) != 0)
    {
        return false;
    }
    chessFavorites_.insert(roleId);
    return true;
}

bool Save::save(int num)
{
    if (!KysChess::ChessModHook::canSaveCheckpoint())
    {
        LOG("[存檔寫入] 槽位 {} 失敗（步驟 1/2：檢查可存檔狀態）\n", num);
        return false;
    }
    auto slotPath = SavePersistence::slotJsonFilename(num);
    auto slotData = SavePersistence::captureSlotData(*this);
    const auto written = KysChess::writeChessSaveSlotFile(slotPath, slotData);
    if (!written)
    {
        LOG(
            "[存檔寫入] 槽位 {} 失敗（步驟 2/2：序列化並寫入 JSON）：{}；檔案 '{}'\n",
            num,
            written.error(),
            slotPath);
        return false;
    }

    GameUtil::syncPersistentStorage();
    return true;
}

bool Save::exportSlotJson(int num, std::string& payload)
{
    payload.clear();

    auto slotPath = SavePersistence::slotJsonLoadFilename(num);
    if (slotPath.empty())
    {
        LOG("[外部存檔匯出] 槽位 {} 失敗（步驟 1/3：尋找存檔）：找不到存檔檔案\n", num);
        return false;
    }

    auto loadedSlot = KysChess::readChessSaveSlotFile(slotPath);
    if (!loadedSlot)
    {
        LOG(
            "[外部存檔匯出] 槽位 {} 失敗（步驟 1/3：讀取並解析 JSON）：{}；檔案 '{}'\n",
            num,
            loadedSlot.error(),
            slotPath);
        return false;
    }
    auto slotData = std::move(*loadedSlot);
    std::string error;
    auto checkpoint = SavePersistence::parseSlotCheckpoint(slotData, error);
    if (!checkpoint
        || !KysChess::ChessModHook::isCheckpointReadable(*checkpoint, error))
    {
        LOG(
            "[外部存檔匯出] 槽位 {} 驗證失敗（步驟 2/3：檢查自走棋檢查點）：{}\n",
            num,
            error);
        return false;
    }
    auto serialized = KysChess::serializeChessSaveSlotJson(slotData);
    if (!serialized)
    {
        LOG(
            "[外部存檔匯出] 槽位 {} 失敗（步驟 3/3：序列化匯出 JSON）：{}\n",
            num,
            serialized.error());
        return false;
    }
    payload = std::move(*serialized);

    return true;
}

bool Save::importSlotJson(int num, const std::string& payload)
{
    KysChess::ChessCheckpointError checkpointError;
    auto parsed = KysChess::parseChessSavePayload(payload, checkpointError);
    if (!parsed)
    {
        LOG(
            "[外部存檔匯入] 槽位 {} 失敗（步驟 1/3：解析存檔 JSON）：{}\n",
            num,
            KysChess::chessCheckpointErrorDescription(checkpointError));
        return false;
    }

    SavePersistence::SlotData slotData;
    slotData.scene = parsed->scene.value_or(
        KysChess::ChessModHook::initialSaveSceneState());
    slotData.checkpoint = parsed->checkpoint.toData();
    std::string error;
    if (!KysChess::ChessModHook::isCheckpointReadable(parsed->checkpoint, error))
    {
        LOG(
            "[外部存檔匯入] 槽位 {} 驗證失敗（步驟 2/3：檢查自走棋檢查點）：{}\n",
            num,
            error);
        return false;
    }

    auto slotPath = SavePersistence::slotJsonFilename(num);
    const auto written = KysChess::writeChessSaveSlotFile(slotPath, slotData);
    if (!written)
    {
        LOG(
            "[外部存檔匯入] 槽位 {} 失敗（步驟 3/3：寫入存檔）：{}；檔案 '{}'\n",
            num,
            written.error(),
            slotPath);
        return false;
    }

    GameUtil::syncPersistentStorage();
    return true;
}
