#include "ChessContentLoader.h"

#include "BattleMap.h"
#include "ChessBattleEffectParser.h"
#include "ChessCatalogQueries.h"
#include "ChessCombo.h"
#include "ChessEquipment.h"
#include "ChessNeigong.h"
#include "GameVersion.h"
#include "GrpIdxFile.h"
#include "SQLite3Wrapper.h"
#include "SimpleCC.h"
#include "Utf8Path.h"
#include "filefunc.h"
#include "yaml-cpp/yaml.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstring>
#include <format>
#include <map>
#include <set>
#include <stdexcept>

#ifdef _WIN32
#include <Windows.h>
#endif

namespace KysChess
{
namespace
{

bool isChessDataRoot(const std::filesystem::path& path)
{
    return std::filesystem::is_regular_file(path / "save" / "game.db")
        && std::filesystem::is_regular_file(path / "cc" / "STPhrases.txt");
}

bool loadDatabaseRecords(
    const std::filesystem::path& databasePath,
    ChessGameContentData& data,
    const ChessDiagnosticSink& diagnostics)
{
    SQLite3Wrapper database;
    if (!database.open(pathToUtf8(databasePath)))
    {
        emitChessDiagnostic(
            diagnostics,
            ChessDiagnosticSeverity::Error,
            "遊戲資料",
            std::format("無法開啟資料庫 {}", pathToUtf8(databasePath)));
        return false;
    }
    const auto text = [](SQLite3Stmt& statement, int column) {
        const auto* value = statement.getColumnText(column);
        return value ? std::string(reinterpret_cast<const char*>(value)) : std::string{};
    };
    auto roles = database.query("select * from role");
    if (!roles.isValid())
    {
        emitChessDiagnostic(diagnostics, ChessDiagnosticSeverity::Error, "遊戲資料", "角色資料表無效");
        return false;
    }
    while (roles.step())
    {
        ChessRoleDefinition definition;
        definition.ID = roles.getColumnInt(0);
        definition.HeadID = roles.getColumnInt(1);
        definition.Name = text(roles, 2);
        definition.Nick = text(roles, 3);
        definition.Cost = roles.getColumnInt(4);
        definition.Sexual = roles.getColumnInt(5);
        definition.MaxHP = roles.getColumnInt(6);
        definition.MPType = roles.getColumnInt(7);
        definition.MaxMP = roles.getColumnInt(8);
        definition.Attack = roles.getColumnInt(9);
        definition.Speed = roles.getColumnInt(10);
        definition.Defence = roles.getColumnInt(11);
        definition.Medicine = roles.getColumnInt(12);
        definition.UsePoison = roles.getColumnInt(13);
        definition.Detoxification = roles.getColumnInt(14);
        definition.AntiPoison = roles.getColumnInt(15);
        definition.Fist = roles.getColumnInt(16);
        definition.Sword = roles.getColumnInt(17);
        definition.Knife = roles.getColumnInt(18);
        definition.Unusual = roles.getColumnInt(19);
        definition.HiddenWeapon = roles.getColumnInt(20);
        definition.Knowledge = roles.getColumnInt(21);
        definition.Morality = roles.getColumnInt(22);
        definition.AttackWithPoison = roles.getColumnInt(23);
        definition.AttackTwice = roles.getColumnInt(24);
        definition.Fame = roles.getColumnInt(25);
        definition.IQ = roles.getColumnInt(26);
        for (int slot = 0; slot < ROLE_MAGIC_COUNT; ++slot)
        {
            definition.MagicID[slot] = roles.getColumnInt(27 + slot * 2);
            definition.MagicPower[slot] = roles.getColumnInt(28 + slot * 2);
        }
        data.roles.emplace(definition.ID, std::move(definition));
    }

    auto magics = database.query("select 棋戰特效, 棋戰出招音效, 命中音效, magic.* , 棋戰投遞, 棋戰彈速, 棋戰傳導跳數, 棋戰傳導距離, 棋戰傳導衰減 from magic");
    if (!magics.isValid())
    {
        emitChessDiagnostic(diagnostics, ChessDiagnosticSeverity::Error, "遊戲資料", "武學資料表無效");
        return false;
    }
    while (magics.step())
    {
        ChessMagicDefinition definition;
        definition.BattleVisualEffectID = magics.getColumnInt(0);
        definition.AttackSoundID = magics.getColumnInt(1);
        definition.HitSoundID = magics.getColumnInt(2);
        definition.ID = magics.getColumnInt(3);
        definition.Name = text(magics, 4);
        definition.SoundID = magics.getColumnInt(5);
        definition.MagicType = magics.getColumnInt(6);
        definition.EffectID = magics.getColumnInt(7);
        definition.HurtType = magics.getColumnInt(8);
        definition.AttackAreaType = magics.getColumnInt(9);
        definition.NeedMP = magics.getColumnInt(10);
        definition.WithPoison = magics.getColumnInt(11);
        definition.SelectDistance = magics.getColumnInt(12);
        definition.AttackDistance = magics.getColumnInt(13);
        definition.AddMP = magics.getColumnInt(14);
        definition.HurtMP = magics.getColumnInt(15);
        const int rangedForm = magics.getColumnInt(magics.getColumnCount() - 5);
        if (rangedForm < 0 || rangedForm > static_cast<int>(Battle::BattleAttackForm::Ring)
            || rangedForm == static_cast<int>(Battle::BattleAttackForm::Fan))
        {
            emitChessDiagnostic(diagnostics, ChessDiagnosticSeverity::Error, "遊戲資料",
                std::format("武功 {} 棋戰投遞無效：{}", definition.ID, rangedForm));
            return false;
        }
        definition.RangedAttackForm = static_cast<Battle::BattleAttackForm>(rangedForm);
        definition.BattleProjectileSpeedPct = magics.getColumnInt(magics.getColumnCount() - 4);
        definition.BattleConduction.bounceCount = magics.getColumnInt(magics.getColumnCount() - 3);
        definition.BattleConduction.bounceRange = magics.getColumnInt(magics.getColumnCount() - 2);
        definition.BattleConduction.damageReductionPerBouncePct = magics.getColumnInt(magics.getColumnCount() - 1);
        if (!definition.Name.empty() && definition.BattleVisualEffectID < 0)
        {
            emitChessDiagnostic(diagnostics, ChessDiagnosticSeverity::Error, "遊戲資料",
                std::format("武功 {} 缺少棋戰特效", definition.ID));
            return false;
        }
        if (!definition.Name.empty() && definition.AttackSoundID < 0)
        {
            emitChessDiagnostic(diagnostics, ChessDiagnosticSeverity::Error, "遊戲資料",
                std::format("武功 {} 缺少棋戰出招音效", definition.ID));
            return false;
        }
        if (!definition.Name.empty() && definition.HitSoundID < 0)
        {
            emitChessDiagnostic(diagnostics, ChessDiagnosticSeverity::Error, "遊戲資料",
                std::format("武功 {} 缺少命中音效", definition.ID));
            return false;
        }
        data.magics.emplace(definition.ID, std::move(definition));
    }

    auto items = database.query("select * from item");
    if (!items.isValid())
    {
        emitChessDiagnostic(diagnostics, ChessDiagnosticSeverity::Error, "遊戲資料", "物品資料表無效");
        return false;
    }
    while (items.step())
    {
        ChessItemDefinition definition;
        definition.id = items.getColumnInt(0);
        definition.name = text(items, 1);
        definition.magicId = items.getColumnInt(3);
        definition.equipType = items.getColumnInt(6);
        definition.itemType = items.getColumnInt(8);
        definition.addMaxHP = items.getColumnInt(13);
        definition.addAttack = items.getColumnInt(19);
        definition.addSpeed = items.getColumnInt(20);
        definition.addDefence = items.getColumnInt(21);
        definition.addFist = items.getColumnInt(26);
        definition.addSword = items.getColumnInt(27);
        definition.addKnife = items.getColumnInt(28);
        definition.addUnusual = items.getColumnInt(29);
        definition.addHiddenWeapon = items.getColumnInt(30);
        data.items.emplace(definition.id, std::move(definition));
    }
    database.close();
    return true;
}

void loadBattleMaps(const std::filesystem::path& root, ChessGameContentData& data)
{
    std::vector<BattleInfo> records;
    filefunc::readFileToVector(pathToUtf8(root / "resource" / "war.sta"), records);
    for (const auto& record : records)
    {
        ChessBattleMapDefinition definition;
        definition.id = record.ID;
        definition.battlefieldId = record.BattleFieldID;
        definition.musicId = record.Music;
        for (int index = 0; index < TEAMMATE_COUNT; ++index)
        {
            definition.teammateRoleIds.push_back(record.TeamMate[index]);
            definition.teammateX.push_back(record.TeamMateX[index]);
            definition.teammateY.push_back(record.TeamMateY[index]);
        }
        for (int index = 0; index < BATTLE_ENEMY_COUNT; ++index)
        {
            definition.enemyRoleIds.push_back(record.Enemy[index]);
            definition.enemyX.push_back(record.EnemyX[index]);
            definition.enemyY.push_back(record.EnemyY[index]);
        }
        data.battleMaps.emplace(definition.id, std::move(definition));
    }

    std::vector<int> offsets;
    std::vector<int> lengths;
    const auto bytes = GrpIdxFile::getIdxContent(
        pathToUtf8(root / "resource" / "warfld.idx"),
        pathToUtf8(root / "resource" / "warfld.grp"),
        &offsets,
        &lengths);
    for (std::size_t index = 0; index < lengths.size(); ++index)
    {
        ChessBattlefieldDefinition definition;
        definition.id = static_cast<int>(index);
        definition.layers.resize(BATTLEMAP_SAVE_LAYER_COUNT * BATTLEMAP_COORD_COUNT * BATTLEMAP_COORD_COUNT);
        const std::size_t requestedBytes = definition.layers.size() * sizeof(std::int16_t);
        if (static_cast<std::size_t>(lengths[index]) >= requestedBytes)
        {
            std::memcpy(definition.layers.data(), bytes.data() + offsets[index], requestedBytes);
            data.battlefields.emplace(definition.id, std::move(definition));
        }
    }
}

bool loadPoolRoleIds(
    const std::filesystem::path& path,
    std::vector<int>& roleIds,
    const ChessDiagnosticSink& diagnostics)
{
    roleIds.clear();
    try
    {
        const auto root = YAML::LoadFile(pathToUtf8(path));
        const auto roles = root["角色"];
        if (!roles || !roles.IsSequence())
        {
            emitChessDiagnostic(diagnostics, ChessDiagnosticSeverity::Error, "棋池配置", "缺少「角色」列表");
            return false;
        }
        for (const auto& role : roles)
        {
            const int roleId = role.as<int>();
            if (std::ranges::contains(roleIds, roleId))
            {
                emitChessDiagnostic(
                    diagnostics,
                    ChessDiagnosticSeverity::Error,
                    "棋池配置",
                    std::format("角色 ID {} 重複", roleId));
                return false;
            }
            roleIds.push_back(roleId);
        }
    }
    catch (const YAML::Exception& ex)
    {
        emitChessDiagnostic(diagnostics, ChessDiagnosticSeverity::Error, "棋池配置", std::format("無法讀取檔案 {}: {}", pathToUtf8(path), ex.what()));
        return false;
    }
    return true;
}

}

ChessContentRoots chessContentRootsForDataRoot(const std::filesystem::path& dataRoot)
{
    const auto canonicalDataRoot = std::filesystem::weakly_canonical(dataRoot);
    if (canonicalDataRoot.filename() == "game-dev")
    {
        const auto parent = canonicalDataRoot.parent_path();
        const auto repositoryRoot = parent.filename() == "work"
            ? parent.parent_path()
            : parent;
        const auto repositoryConfig = repositoryRoot / "config";
        if (std::filesystem::is_regular_file(repositoryConfig / "chess_challenge.yaml"))
        {
            return {
                canonicalDataRoot,
                std::filesystem::weakly_canonical(repositoryConfig),
            };
        }
    }
    return {
        canonicalDataRoot,
        std::filesystem::weakly_canonical(canonicalDataRoot / "config"),
    };
}

ChessContentRoots discoverChessContentRoots(const std::filesystem::path& executablePath)
{
    const auto executableDirectory = std::filesystem::weakly_canonical(executablePath).parent_path();
    for (auto ancestor = executableDirectory;
         !ancestor.empty();
         ancestor = ancestor.parent_path())
    {
        const std::array candidates{
            ancestor,
            ancestor / "game",
            ancestor / "game-dev",
            ancestor / "work" / "game-dev",
        };
        for (const auto& candidate : candidates)
        {
            if (isChessDataRoot(candidate))
            {
                return chessContentRootsForDataRoot(candidate);
            }
        }
        if (ancestor == ancestor.root_path())
        {
            break;
        }
    }

    return chessContentRootsForDataRoot(executableDirectory.parent_path() / "game");
}

#ifdef _WIN32
std::filesystem::path currentExecutablePath()
{
    std::wstring buffer(32768, L'\0');
    const auto length = GetModuleFileNameW(
        nullptr,
        buffer.data(),
        static_cast<DWORD>(buffer.size()));
    assert(length > 0 && length < buffer.size());
    buffer.resize(length);
    return std::filesystem::path(buffer);
}
#endif

bool loadChessPoolRoleIds(
    const std::filesystem::path& path,
    std::vector<int>& roleIds,
    const ChessDiagnosticSink& diagnostics)
{
    return loadPoolRoleIds(path, roleIds, diagnostics);
}

bool loadChessNpcRoles(
    const std::filesystem::path& path,
    ChessGameContentData& data,
    const ChessTextConverter& toTraditional,
    const ChessDiagnosticSink& diagnostics)
{
    const auto fail = [&](std::string message) {
        emitChessDiagnostic(diagnostics, ChessDiagnosticSeverity::Error, "挑戰角色配置", std::move(message));
        return false;
    };
    try
    {
        const auto root = YAML::LoadFile(pathToUtf8(path));
        const auto entries = root["NPC角色"];
        if (!entries) return true;
        if (!entries.IsSequence()) return fail("「NPC角色」必須是列表");
        std::set<int> roleIds;
        for (const auto& entry : entries)
        {
            ChessRoleDefinition role;
            role.ID = entry["角色ID"].as<int>();
            role.Name = toTraditional(entry["名稱"].as<std::string>());
            role.Nick = toTraditional(entry["稱號"].as<std::string>());
            if (role.ID < 0 || !roleIds.insert(role.ID).second)
                return fail("NPC角色 ID 必須為非負整數且不得重複");
            if (std::ranges::contains(data.poolRoleIds, role.ID))
                return fail(std::format("NPC角色「{}」不可加入棋池", role.Name));
            const int appearanceRoleId = entry["外觀角色ID"].as<int>();
            const auto appearance = data.roles.find(appearanceRoleId);
            if (appearance == data.roles.end())
                return fail(std::format("NPC角色「{}」引用未知外觀角色 ID {}", role.Name, appearanceRoleId));
            role.HeadID = appearance->second.HeadID;
            role.Cost = entry["費用"].as<int>();
            role.MaxHP = entry["生命"].as<int>();
            role.MaxMP = entry["內力"].as<int>();
            role.MPType = entry["內力性質"].as<int>();
            role.Attack = entry["攻擊"].as<int>();
            role.Defence = entry["防禦"].as<int>();
            role.Speed = entry["輕功"].as<int>();
            role.Sword = entry["御劍"].as<int>();
            const int magicId = entry["武功"].as<int>();
            const int magicPower = entry["威力"].as<int>();
            if (role.Name.empty() || role.Cost < 1 || role.Cost > 5
                || role.MaxHP <= 0 || role.MaxMP <= 0 || role.Attack <= 0
                || role.Defence < 0 || role.Speed <= 0 || role.Sword < 0
                || role.MPType < 0 || role.MPType > 2 || magicPower <= 0)
                return fail(std::format("NPC角色「{}」的名稱或屬性數值無效", role.Name));
            if (magicId <= 0 || !data.magics.contains(magicId))
                return fail(std::format("NPC角色「{}」引用未知武功 ID {}", role.Name, magicId));
            for (int star = 1; star <= ROLE_MAGIC_COUNT / SLOTS_PER_STAR; ++star)
            {
                const int slot = RoleSave::getMagicSlotStart(star);
                role.MagicID[slot] = magicId;
                role.MagicPower[slot] = magicPower;
            }
            data.roles.insert_or_assign(role.ID, std::move(role));
        }
    }
    catch (const YAML::Exception& ex)
    {
        return fail(std::format("無法讀取 NPC角色配置 {}: {}", pathToUtf8(path), ex.what()));
    }
    return true;
}

bool validateChessBackboneConversions(
    const ChessGameContent& content,
    const ChessDiagnosticSink& diagnostics)
{
    if (!content.balance().allowsTalent(ChessTalentId::Backbone)) return true;

    const auto& talent = content.balance().talent(ChessTalentId::Backbone);
    bool valid = true;
    for (const int roleId : content.poolRoleIds())
    {
        const auto* role = content.role(roleId);
        if (!role || !talent.canConvertTier(role->Cost)) continue;
        const auto* stats = content.backboneCombatBase(roleId);
        if (!stats)
        {
            emitChessDiagnostic(diagnostics, ChessDiagnosticSeverity::Error, "中堅轉換",
                std::format("棋池缺少{}費棋子，無法計算目標屬性中位數。", talent.targetTier));
            return false;
        }
        if (stats->hp > 0 && stats->attack >= 0 && stats->defence >= 0 && stats->speed >= 0) continue;

        emitChessDiagnostic(diagnostics, ChessDiagnosticSeverity::Error, "中堅轉換",
            std::format("角色「{}」 (ID {}) 從{}費轉為{}費後的屬性無效（生命 {}、攻擊 {}、防禦 {}、輕功 {}）。生命須大於零，其餘屬性不得為負值。",
                role->Name, roleId, role->Cost, talent.targetTier, stats->hp, stats->attack, stats->defence, stats->speed));
        valid = false;
    }
    return valid;
}

static std::optional<Battle::BattleAttackTagConfig> loadChessAttackTags(
    const std::filesystem::path& path,
    const ChessDiagnosticSink& diagnostics)
{
    try
    {
        const auto root = YAML::LoadFile(pathToUtf8(path));
        const auto read = [&]<typename T>(const char* group, const char* key, T& output, T minimum, T maximum) {
            const auto section = root[group];
            const auto value = section.IsMap() ? section[key] : YAML::Node{};
            if (!value.IsScalar())
                throw std::runtime_error(std::format("缺少數值「{}.{}」", group, key));
            try
            {
                output = value.as<T>();
            }
            catch (const YAML::Exception&)
            {
                throw std::runtime_error(std::format("「{}.{}」須為數值", group, key));
            }
            if (!(output >= minimum && output <= maximum))
                throw std::runtime_error(std::format("「{}.{}」須介於 {} 與 {}", group, key, minimum, maximum));
        };

        Battle::BattleAttackTagConfig tags;
        read("近戰", "末段衰減百分比", tags.melee.travelDecayPct, 0, 100);
        read("近戰", "強化追擊間隔", tags.melee.strengthenedInterval, 1, 1000);
        read("近戰", "強化追擊威力百分比", tags.melee.strengthenedStrengthPct, 0, 1000);
        read("近戰", "濺射半徑像素", tags.melee.splashRadius, 0, 10000);
        read("近戰", "護身幀數", tags.melee.guardFrames, 0, 10000);
        read("近戰", "護身減傷百分比", tags.melee.guardReductionPct, 0, 100);
        read("遠程", "末段衰減百分比", tags.ranged.travelDecayPct, 0, 100);
        read("遠程", "絕招追加擊數", tags.ranged.ultimateFollowUp.count, 0, 100);
        read("遠程", "絕招追加每擊威力百分比", tags.ranged.ultimateFollowUp.strengthPct, 0, 1000);
        read("扇形", "末段衰減百分比", tags.fan.travelDecayPct, 0, 100);
        read("扇形", "普攻行程倍率百分比", tags.fan.normalTravelPct, 1, 1000);
        read("扇形", "絕招行程倍率百分比", tags.fan.ultimateTravelPct, 1, 1000);
        read("扇形", "半寬與距離比", tags.fan.slope, 0.0f, 10.0f);
        read("環形", "末段衰減百分比", tags.ring.travelDecayPct, 0, 100);
        read("環形", "行程倍率百分比", tags.ring.travelPct, 1, 1000);
        read("環形", "普攻波速倍率百分比", tags.ring.normalSpeedPct, 1, 1000);
        read("環形", "絕招主擊威力加成百分比", tags.ring.ultimateBonusPct, 0, 1000);
        read("環形", "出招距離額外格數", tags.ring.extraReachTiles, 0.0, 100.0);
        read("連鎖", "末段衰減百分比", tags.chain.travelDecayPct, 0, 100);
        read("連鎖", "基礎跳數調整", tags.chain.bounceCountOffset, -100, 100);
        read("連鎖", "跳躍距離倍率百分比", tags.chain.rangeMultiplierPct, 1, 1000);
        read("連鎖", "每跳衰減倍率百分比", tags.chain.falloffMultiplierPct, 0, 1000);
        read("連鎖", "絕招額外跳數", tags.chain.ultimateExtraBounces, 0, 100);
        read("連鎖", "絕招每跳衰減倍率百分比", tags.chain.ultimateFalloffMultiplierPct, 0, 1000);
        read("連鎖", "絕招首擊威力百分比", tags.chain.ultimateOpeningStrengthPct, 0, 1000);
        read("範圍追加", "擊數", tags.areaFollowUp.count, 0, 100);
        read("範圍追加", "每擊威力百分比", tags.areaFollowUp.strengthPct, 0, 1000);
        return tags;
    }
    catch (const std::runtime_error& ex)
    {
        emitChessDiagnostic(diagnostics, ChessDiagnosticSeverity::Error, "攻擊形態",
            std::format("無法讀取攻擊形態配置 {}: {}", pathToUtf8(path), ex.what()));
        return std::nullopt;
    }
}

std::optional<ChessGameContent> ChessContentLoader::load(const ChessContentLoadOptions& options)
{
    const auto root = std::filesystem::weakly_canonical(options.dataRoot);
    SimpleCC converter;
    if (converter.init({
            pathToUtf8(root / "cc" / "STPhrases.txt"),
            pathToUtf8(root / "cc" / "STCharacters.txt")}) != 0)
    {
        emitChessDiagnostic(options.diagnostics, ChessDiagnosticSeverity::Error, "文字轉換", "無法載入簡繁轉換資料");
        return std::nullopt;
    }
    const ChessTextConverter toTraditional = [&converter](std::string_view text) {
        return converter.conv(std::string(text));
    };

    ChessGameContentData data;
    data.difficulty = options.difficulty;
    if (!loadDatabaseRecords(root / "save" / "game.db", data, options.diagnostics))
    {
        return std::nullopt;
    }

    const auto configRoot = options.configRoot.empty()
        ? root / "config"
        : std::filesystem::weakly_canonical(options.configRoot);
    const auto attackTags = loadChessAttackTags(configRoot / "chess_attack_tags.yaml", options.diagnostics);
    if (!attackTags) return std::nullopt;
    data.attackTags = *attackTags;
    const auto poolPath = configRoot /
        (options.difficulty == Difficulty::Easy ? "chess_pool_easy.yaml" : "chess_pool.yaml");
    if (!loadChessPoolRoleIds(poolPath, data.poolRoleIds, options.diagnostics))
    {
        return std::nullopt;
    }
    if (!loadChessNpcRoles(configRoot / "chess_challenge.yaml", data, toTraditional, options.diagnostics))
    {
        return std::nullopt;
    }
    const auto balancePath = configRoot /
        std::format("chess_balance_{}.yaml", ChessBalance::difficultyConfigSuffix(options.difficulty));
    if (!loadBalanceConfig(
            pathToUtf8(balancePath),
            pathToUtf8(configRoot / "chess_challenge.yaml"),
            toTraditional,
            options.diagnostics,
            data.balance))
    {
        return std::nullopt;
    }

    data.combos = loadChessCombos(pathToUtf8(configRoot / "chess_combos.yaml"), toTraditional, options.diagnostics);
    if (data.combos.empty())
    {
        return std::nullopt;
    }
    if (!loadChessEquipment(
            pathToUtf8(configRoot / "chess_equipment.yaml"),
            toTraditional,
            options.diagnostics,
            data.equipment,
            data.equipmentSynergies))
    {
        return std::nullopt;
    }

    // Named chess equipment gets its item definition from config without requiring extra records in the external database.
    for (const auto& equipment : data.equipment)
    {
        if (equipment.name.empty()) continue;
        data.items.insert_or_assign(equipment.itemId, ChessItemDefinition{
            .id = equipment.itemId,
            .equipType = equipment.equipType,
            .itemType = 1,
            .name = equipment.name});
    }

    if (!loadChessNeigong(
            pathToUtf8(configRoot / "chess_neigong.yaml"),
            data.items,
            data.magics,
            options.diagnostics,
            data.neigongConfig,
            data.neigong))
    {
        return std::nullopt;
    }
    if (!loadMagicEffectsFile(
            pathToUtf8(configRoot / "chess_magic_effects.yaml"),
            data.magicEffects,
            options.diagnostics))
    {
        return std::nullopt;
    }
    loadBattleMaps(root, data);
    ChessGameContent content(std::move(data), loadGameVersion(root));
    if (!validateChessBackboneConversions(content, options.diagnostics)
        || !validateChessPoolAttackForms(content, options.diagnostics))
        return std::nullopt;
    emitChessDiagnostic(options.diagnostics, ChessDiagnosticSeverity::Info, "遊戲內容", "不可變規則內容載入完成");
    return content;
}

}
