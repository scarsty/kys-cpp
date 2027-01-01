#pragma once
#include "Engine.h"
#include "ZipFile2.h"
#include <map>
#include <optional>
#include <vector>

//图片纹理类，用字串和编号来索引
//一个纹理最多可以包含10张子纹理，会随机被贴出，模拟动态效果
//每组图片的偏移用两个int16[n][2]来保存，需要注意的是，UI元素使用的图片最好其偏移都设为0，否则计算鼠标范围时会有一些问题，使用起来也比较麻烦

struct GroupInfo
{
    ZipFile2 zip;
    std::string path;
    std::string ext_ = ".png";
    int ui_width = 0;
};

struct TextureWarpper
{
    enum
    {
        SUB_TEXTURE_COUNT = 10,
    };

    Texture* tex[SUB_TEXTURE_COUNT] = { nullptr };
    Texture* tex_white = nullptr;
    int w = 0, h = 0, dx = 0, dy = 0;
    bool loaded = false;
    bool numbered = false; // An actual file, as opposed to a hole in the index.
    int numbered_frames = 0; // Contiguous 0_0, 0_1, ... when 0 itself is absent.
    int count = 1;
    int prev_show;
    void setTex(Texture* t);
    Texture* getTexture(int i = 0) { return tex[i]; }

    GroupInfo* group_info_ = nullptr;
    int num_ = -1;

    void load();
    void createWhiteTexture();

private:
    void destory();
};

struct TextureGroup
{
    friend class TextureManager;

public:
    std::vector<TextureWarpper*> group_;
    int inited_ = 0;
    GroupInfo info_;
    std::string getFileContent(const std::string& filename);
    int getTextureCount() const { return group_.size(); }

protected:
    void init(const std::string& path, int load_from_path, int load_all);
};

struct TextureRenderInfo
{
    Color c = { 255, 255, 255, 255 };
    uint8_t alpha = 255;
    double zoom_x = 1;
    double zoom_y = 1;
    double angle = 0;
    uint8_t white = 0;
    std::vector<Color> color_v;
    std::vector<float> brightness_v;
};

class TextureManager
{
private:
    TextureManager();
    virtual ~TextureManager();
    std::string path_;
    int load_from_path_ = 0;    //0 - 先尝试读取zip，如没有则读取目录；1 - 不尝试读取zip，直接读取目录
    int load_all_ = 0;
    std::map<const std::string, TextureGroup> map_;

public:
    using RenderInfo = TextureRenderInfo;

public:
    static TextureManager* getInstance()
    {
        static TextureManager tm;
        return &tm;
    }

public:
    void renderTexture(TextureWarpper* tex, int x, int y, const RenderInfo& info = {}, int w = -1, int h = -1);
    void renderTexture(const std::string& path, int num, int x, int y, const RenderInfo& info = {}, int w = -1, int h = -1)
    {
        renderTexture(getTexture(path, num), x, y, info, w, h);
    }

    TextureWarpper* getTexture(const std::string& path, int num);
    TextureWarpper* getBattleTile(int num);
    // Return nullopt for a loose file. An open group ZIP owns its missing entries too.
    std::optional<std::string> readArchive(const std::string& relative);
    int getTextureGroupCount(const std::string& path);
    TextureGroup* getTextureGroup(const std::string& path);
    void setLoadFromPath(int l) { load_from_path_ = l; }
    void setLoadAll(int l) { load_all_ = l; }
};
