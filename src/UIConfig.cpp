#include "UIConfig.h"

#include "Audio.h"
#include "MapEffects.h"
#include "Engine.h"
#include "Font.h"
#include "GameUtil.h"
#include "RunNode.h"
#include "TextureManager.h"

#include <algorithm>

namespace
{
bool needsMapEffects(const std::string& key)
{
    return key == "dragon_weather" || key == "dragon_reflections" || key == "dragon_details";
}
}

int UIConfig::clampIndex(int value, int count)
{
    if (count <= 0)
    {
        return 0;
    }
    return (std::max)(0, (std::min)(value, count - 1));
}

std::vector<std::string> UIConfig::createVolumeOptions()
{
    std::vector<std::string> options;
    for (int value = 0; value <= 100; value += 10)
    {
        options.push_back(std::to_string(value));
    }
    return options;
}

UIConfig::UIConfig()
{
    if (MapEffects::available()) { row_gap_ = 30; }
    auto volume_options = createVolumeOptions();
    addOption("音樂音量", "music", "volume", volume_options);
    addOption("戰鬥音效", "music", "volumewav", volume_options);
    addOption("行走模式", "game", "smooth_walking", { "原版", "快速", "標準", "慢速" });
    addOption("戰鬥模式", "game", "battle_mode", { "回合制", "半即時", "黑帝斯", "隻狼", "RTS" });
    addOption("遠征隊規則", "game", "expedition33", { "關閉", "開啟" });
    addOption("戰鬥畫法", "game", "battle_presentation", { "經典", "紙片" });
    addOption("格擋輔助", "game", "easy_block", { "關閉", "開啟" });
    addOption("直接勝利", "game", "battle_debug_win", { "關閉", "開啟" });
    addOption("文字顯示", "game", "simplified_chinese", { "繁體", "簡體" });
    addOption("手柄震動", "game", "controller_rumble", { "關閉", "開啟" });
    addOption("虛擬手柄", "game", "use_virtual_stick", { "關閉", "開啟" });
    if (MapEffects::available())
    {
        addOption("環境效果", "game", "dragon_environment", { "經典", "蒼龍" });
        addOption("光照", "game", "time_mode", { "循環", "白天", "夜晚", "黃昏" });
        addOption("天氣", "game", "dragon_weather", { "自動", "晴天", "雨天", "雷雨", "雪天", "薄霧", "沙塵" });
        addOption("水面倒影", "game", "dragon_reflections", { "關閉", "開啟" });
        addOption("環境細節", "game", "dragon_details", { "關閉", "開啟" });
    }
    else { addOption("時間系統", "game", "time_mode", { "變化", "正午", "子夜" }); }
    addOption("貼圖左上高光", "game", "texture_top_left_highlight", { "關閉", "開啟" });
    addOption("全屏", "game", "fullscreen", { "關閉", "開啟" });

    const int button_y = int(items_.size()) * row_gap_ + BUTTON_TOP_GAP;
    button_ok_ = std::make_shared<Button>();
    button_ok_->setFontSize(24);
    button_ok_->setText("確認");
    addChild(button_ok_, 100, button_y);

    button_cancel_ = std::make_shared<Button>();
    button_cancel_->setFontSize(24);
    button_cancel_->setText("取消");
    addChild(button_cancel_, 200, button_y);

    w_ = ROW_WIDTH;
    h_ = button_y + 30;

    loadConfig();
    refreshTexts();
}

UIConfig::~UIConfig()
{
}

void UIConfig::addOption(const std::string& label, const std::string& section, const std::string& key, const std::vector<std::string>& options)
{
    OptionItem item;
    item.label = label;
    item.section = section;
    item.key = key;
    item.options = options;

    item.row = std::make_shared<Button>();
    item.row->setFontSize(24);
    item.row->setText(label);
    item.row->setHaveBox(false);
    item.row->setTextColor({ 48, 32, 16, 255 }, { 255, 255, 255, 255 }, { 255, 255, 255, 255 });
    item.row->setSize(ROW_WIDTH, ROW_HEIGHT);
    addChild(item.row, 0, int(items_.size()) * row_gap_);

    auto button_left = std::make_shared<Button>();
    button_left->setTexture("title", 104);
    item.row->addChild(button_left, ARROW_LEFT_OFFSET, 4);
    buttons_left_.push_back(button_left);

    auto button_right = std::make_shared<Button>();
    button_right->setTexture("title", 105);
    item.row->addChild(button_right, ARROW_RIGHT_OFFSET, 4);
    buttons_right_.push_back(button_right);

    items_.push_back(std::move(item));
}

UIConfig::OptionItem* UIConfig::findOption(const std::string& section, const std::string& key)
{
    for (auto& item : items_)
    {
        if (item.section == section && item.key == key)
        {
            return &item;
        }
    }
    return nullptr;
}

void UIConfig::loadConfig()
{
    for (auto& item : items_)
    {
        int default_value = item.section == "game" && item.key == "texture_top_left_highlight" ? 1 : 0;
        if (item.key == "dragon_environment" || item.key == "dragon_reflections" || item.key == "dragon_details")
        {
            default_value = 1;
        }
        if (item.section == "game" && item.key == "smooth_walking") { default_value = 2; }
        if (item.section == "game" && item.key == "time_mode")
        {
            default_value = GameUtil::getInstance()->getInt("game", "dynamic_day_night", 1) != 0 ? 0 : 1;
        }
        int value = GameUtil::getInstance()->getInt(item.section, item.key, default_value);
        if (item.section == "music" && (item.key == "volume" || item.key == "volumewav"))
        {
            value /= 10;
        }
        item.value = clampIndex(value, int(item.options.size()));
    }
    if (auto item = findOption("music", "volume"))
    {
        item->value = clampIndex(GameUtil::getInstance()->getInt("music", "volume", 20) / 10, int(item->options.size()));
    }
    if (auto item = findOption("music", "volumewav"))
    {
        item->value = clampIndex(GameUtil::getInstance()->getInt("music", "volumewav", 50) / 10, int(item->options.size()));
    }
    int battle_mode = GameUtil::getInstance()->getInt("game", "battle_mode", 0);
    if (auto item = findOption("game", "battle_mode"))
    {
        item->value = clampIndex(battle_mode, int(item->options.size()));
        if (battle_mode != item->value)
        {
            GameUtil::getInstance()->setKey("game", "battle_mode", std::to_string(item->value));
        }
    }
    if (auto item = findOption("game", "battle_debug_win"))
    {
        item->value = GameUtil::getInstance()->getInt("game", "battle_debug_win", 0) != 0 ? 1 : 0;
    }
    for (auto& item : items_)
    {
        item.initial_value = item.value;
    }
}

void UIConfig::saveConfig()
{
    auto game = GameUtil::getInstance();
    bool updateMap = false;
    for (const auto& item : items_)
    {
        if (item.value != item.initial_value && (item.key == "time_mode" || item.key.starts_with("dragon_")))
        {
            updateMap = true;
        }
        int value = item.value;
        if (item.section == "music" && (item.key == "volume" || item.key == "volumewav"))
        {
            value *= 10;
        }
        if (!game->setPlayerPreference(item.section, item.key, std::to_string(value), item.value != item.initial_value))
        {
            continue;
        }

        if (item.section == "music" && item.key == "volume")
        {
            Audio::getInstance()->setVolume(value);
        }
        else if (item.section == "music" && item.key == "volumewav")
        {
            Audio::getInstance()->setVolumeWav(value);
        }
        else if (item.section == "game" && item.key == "simplified_chinese")
        {
            Font::getInstance()->setSimplified(value);
        }
        else if (item.section == "game" && item.key == "fullscreen")
        {
            Engine::getInstance()->setFullScreen(value != 0);
        }
        else if (item.section == "game" && item.key == "texture_top_left_highlight")
        {
            Engine::getInstance()->setTextureTopLeftHighlightEnabled(value != 0);
        }
        else if (item.section == "game" && item.key == "use_virtual_stick")
        {
            RunNode::setUseVirtualStick(value);
        }
    }
    if (updateMap) { MapEffects::configure(); }
}

void UIConfig::refreshTexts()
{
    for (auto& item : items_)
    {
        item.row->setText(item.label);
    }
}

void UIConfig::changeOption(int index, int delta)
{
    if (index < 0 || index >= items_.size())
    {
        return;
    }
    auto& item = items_[index];
    if (needsMapEffects(item.key))
    {
        // Keep the same behaviour as the map shortcuts. Cancel still
        // discards both edits, including the pending switch from classic.
        if (auto mode = findOption("game", "dragon_environment")) { mode->value = 1; }
    }
    item.value += delta;
    if (item.value < 0)
    {
        item.value = int(item.options.size()) - 1;
    }
    else if (item.value >= item.options.size())
    {
        item.value = 0;
    }
}

bool UIConfig::isConfigItemActive() const
{
    return active_child_ >= 0 && active_child_ < int(items_.size());
}

void UIConfig::draw()
{
    auto mode = findOption("game", "dragon_environment");
    for (int i = 0; i < items_.size(); i++)
    {
        auto& item = items_[i];
        int row_x, row_y;
        item.row->getPosition(row_x, row_y);
        uint8_t alpha = item.row->getState() == NodeNormal ? 224 : 255;
        auto value = item.options[clampIndex(item.value, int(item.options.size()))];
        int value_width = 24 * Font::getTextDrawSize(value) / 2;
        int value_x = (ARROW_LEFT_OFFSET + ARROW_WIDTH + ARROW_RIGHT_OFFSET - value_width) / 2;
        auto rect = Font::getBoxRect(0, 24, row_x, row_y);
        int value_right = value_x + value_width;
        int arrow_right = ARROW_RIGHT_OFFSET + ARROW_WIDTH;
        rect.w = (std::max)(value_right, arrow_right) + 20;
        TextureManager::getInstance()->renderTexture("title", 126, rect.x, rect.y, { { 255, 255, 255, 255 }, alpha }, rect.w, rect.h);

        Color value_color = item.row->getState() == NodeNormal ? Color{ 48, 32, 16, 255 } : Color{ 255, 255, 255, 255 };
        if (mode)
        {
            const char* key = item.key == "dragon_environment" ? "\\" : item.key == "time_mode" ? "["
                : item.key == "dragon_weather" ? "]" : nullptr;
            if (key) { Font::getInstance()->draw(key, 20, row_x + 122, row_y + 2, value_color, 224); }
        }
        const bool inactive = mode && !mode->value && needsMapEffects(item.key);
        Font::getInstance()->draw(value, 24, row_x + value_x, row_y, value_color, inactive ? 125 : 255);
    }
}

void UIConfig::dealEvent(EngineEvent& e)
{
    static int first_press = 0;
    if (e.type == EVENT_KEY_DOWN && isConfigItemActive() && (e.key.key == K_LEFT || e.key.key == K_RIGHT))
    {
        if (first_press == 0 || first_press > 5)
        {
            changeOption(active_child_, e.key.key == K_LEFT ? -1 : 1);
        }
        first_press++;
    }
    else if (isConfigItemActive() && Engine::getInstance()->gameControllerGetButton(GAMEPAD_BUTTON_DPAD_LEFT))
    {
        changeOption(active_child_, -1);
        Engine::getInstance()->setInterValControllerPress(200);
    }
    else if (isConfigItemActive() && Engine::getInstance()->gameControllerGetButton(GAMEPAD_BUTTON_DPAD_RIGHT))
    {
        changeOption(active_child_, 1);
        Engine::getInstance()->setInterValControllerPress(200);
    }
    else
    {
        Menu::dealEvent(e);
    }

    if (e.type == EVENT_KEY_UP && (e.key.key == K_LEFT || e.key.key == K_RIGHT))
    {
        first_press = 0;
    }
}

void UIConfig::onPressedOK()
{
    for (int i = 0; i < items_.size(); i++)
    {
        if (buttons_left_[i]->getState() == NodePress)
        {
            changeOption(i, -1);
            return;
        }
        if (buttons_right_[i]->getState() == NodePress)
        {
            changeOption(i, 1);
            return;
        }
    }

    if (button_ok_->getState() == NodePress)
    {
        saveConfig();
        GameUtil::getInstance()->saveConfig();
        exitWithResult(-1);
        return;
    }
    if (button_cancel_->getState() == NodePress)
    {
        exitWithResult(-1);
        return;
    }

    checkActiveToResult();
    if (result_ >= 0 && result_ < int(items_.size()))
    {
        changeOption(result_, 1);
        result_ = -1;
    }
}
