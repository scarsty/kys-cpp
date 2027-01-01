#include "TextureManager.h"
#include "GameUtil.h"
#include "RunNode.h"
#include "UIRenderer.h"
#include "filefunc.h"
#include "strfunc.h"
#include <bit>

void TextureWarpper::setTex(Texture* t)
{
    destory();
    tex[0] = t;
    count = 1;
    loaded = true;
    Engine::getInstance()->getTextureSize(t, w, h);
}

void TextureWarpper::load()
{
    if (!loaded)
    {
        loaded = true;
        //LOG("Load texture {}, {}\n", group_info_->path, num_);
        if (group_info_->zip.opened())
        {
            tex[0] = Engine::getInstance()->loadImageFromMemory(group_info_->zip.readFile(std::to_string(num_) + group_info_->ext_));
        }
        else
        {
            tex[0] = Engine::getInstance()->loadImage(group_info_->path + "/" + std::to_string(num_) + group_info_->ext_);
        }
        if (tex[0])
        {
            count = 1;
        }
        else
        {
            for (int i = 0; i < TextureWarpper::SUB_TEXTURE_COUNT; i++)
            {
                if (group_info_->zip.opened())
                {
                    tex[i] = Engine::getInstance()->loadImageFromMemory(group_info_->zip.readFile(std::to_string(num_) + "_" + std::to_string(i) + group_info_->ext_));
                }
                else
                {
                    tex[i] = Engine::getInstance()->loadImage(group_info_->path + "/" + std::to_string(num_) + "_" + std::to_string(i) + group_info_->ext_);
                }
                if (tex[i] == nullptr)
                {
                    count = i;
                    break;
                }
            }
        }
        if (!tex[0]) { return; }
        Engine::getInstance()->getTextureSize(tex[0], w, h);
        // Keep both button hit boxes and drawing in UI units. The GPU keeps the HD source.
        if (int width = group_info_->ui_width; width > 0 && w > width)
        {
            h = (h * width + w / 2) / w;
            w = width;
        }
    }
}

void TextureWarpper::createWhiteTexture()
{
    if (tex_white == nullptr)
    {
        if (group_info_->zip.opened())
        {
            tex_white = Engine::getInstance()->loadImageFromMemory(group_info_->zip.readFile(std::to_string(num_) + group_info_->ext_), 1);
        }
        else
        {
            tex_white = Engine::getInstance()->loadImage(group_info_->path + "/" + std::to_string(num_) + group_info_->ext_, 1);
        }
    }
}

void TextureWarpper::destory()
{
    for (int i = 0; i < SUB_TEXTURE_COUNT; i++)
    {
        if (tex[i])
        {
            Engine::destroyTexture(tex[i]);
        }
    }
}

std::string TextureGroup::getFileContent(const std::string& filename)
{
    if (!inited_)
    {
        return "";
    }
    if (info_.zip.opened())
    {
        return info_.zip.readFile(filename);
    }
    else
    {
        return filefunc::readFileToString(info_.path + "/" + filename);
    }
}

void TextureGroup::init(const std::string& path, int load_from_path, int load_all)
{
    //纹理组信息
    if (!inited_)
    {
        inited_ = 1;
        info_.path = path;
        if (GameUtil::getInstance()->getInt("game", "tile_scale", 1) >= 4)
        {
            if (path.ends_with("/item")) { info_.ui_width = 80; }
            if (path.ends_with("/head")) { info_.ui_width = 160; }
        }
        if (!load_from_path)
        {
            info_.zip.openRead(path + ".zip");
        }

        std::vector<std::string> files;
        if (info_.zip.opened())
        {
            files = info_.zip.getFileNames();
        }
        else
        {
            files = filefunc::getFilesInPath(info_.path);
        }

        int max_num = -1;
        std::vector<int> numbered;
        std::map<int, unsigned> frames;
        std::string image_ext;
        bool mixed_image_formats = false;
        for (auto& f : files)
        {
            // A zip can also contain nested groups (e.g. battle/stances/*.png).
            if (f.find_first_of("/\\") != std::string::npos) { continue; }
            auto ext = strfunc::toLowerCase(filefunc::getFileExt(f));
            if (ext != "png" && ext != "webp")
            {
                continue;
            }
            if (image_ext.empty())
            {
                image_ext = ext;
            }
            else if (image_ext != ext)
            {
                mixed_image_formats = true;
                break;
            }
            auto name = filefunc::getFileMainNameWithoutPath(f);
            auto nums = strfunc::findNumbers<int>(name);
            if (!nums.empty())
            {
                max_num = (std::max)(max_num, nums[0]);
                if (nums[0] >= 0 && name == std::to_string(nums[0])) { numbered.push_back(nums[0]); }
                else if (nums.size() == 2 && nums[0] >= 0 && unsigned(nums[1]) < TextureWarpper::SUB_TEXTURE_COUNT
                    && name == std::to_string(nums[0]) + "_" + std::to_string(nums[1]))
                {
                    frames[nums[0]] |= 1u << nums[1];
                }
            }
        }
        if (mixed_image_formats)
        {
            LOG("Texture group {} mixes PNG and WebP files; use one image format per group\n", info_.path);
            return;
        }
        if (!image_ext.empty())
        {
            info_.ext_ = "." + image_ext;
        }

        group_.resize((std::max)(0, max_num + 1));
        for (int i = 0; i < group_.size(); i++)
        {
            group_[i] = new TextureWarpper();
            group_[i]->dx = 0;
            group_[i]->dy = 0;
            group_[i]->group_info_ = &info_;
            group_[i]->num_ = i;
        }
        for (int id : numbered) { group_[id]->numbered = true; }
        for (const auto& [id, mask] : frames)
        {
            if (!group_[id]->numbered) { group_[id]->numbered_frames = std::countr_one(mask); }
        }

        std::string index_txt;
        if (info_.zip.opened())
        {
            index_txt = info_.zip.readFile("index.txt");
        }
        else
        {
            auto filename = info_.path + "/index.txt";
            if (filefunc::fileExist(filename))
            {
                index_txt = filefunc::readFileToString(filename);
            }
        }

        if (!index_txt.empty())
        {
            for (auto& line : strfunc::splitString(index_txt, "\n"))
            {
                strfunc::replaceAllSubStringRef(line, "\r", "");
                auto nums = strfunc::findNumbers<int>(line);
                if (nums.size() >= 3)
                {
                    int idx = nums[0];
                    if (idx >= 0 && idx < group_.size())
                    {
                        group_[idx]->dx = nums[1];
                        group_[idx]->dy = nums[2];
                    }
                }
            }
        }
        else
        {
            std::vector<short> offset;
            if (info_.zip.opened())
            {
                std::string index_ka = info_.zip.readFile("index.ka");
                offset.resize(index_ka.size() / 2);
                memcpy(offset.data(), index_ka.data(), offset.size() * 2);
            }
            else
            {
                filefunc::readFileToVector((info_.path + "/index.ka").c_str(), offset);
            }
            int n = (std::min)(int(group_.size()), int(offset.size() / 2));
            for (int i = 0; i < n; i++)
            {
                group_[i]->dx = offset[i * 2];
                group_[i]->dy = offset[i * 2 + 1];
            }
        }

        if (info_.zip.opened())
        {
            LOG("Load texture group from file: {}.zip, {} textures\n", info_.path, group_.size());
        }
        else
        {
            LOG("Load texture group from path: {}, {} textures\n", info_.path, group_.size());
        }
    }
    if (load_all)
    {
        for (int i = 0; i < group_.size(); i++)
        {
            group_[i]->load();
        }
    }
}

TextureManager::TextureManager()
{
    path_ = GameUtil::PATH() + "resource/";
}

TextureManager::~TextureManager()
{
    for (auto& m : map_)
    {
        for (auto& t : m.second.group_)
        {
            delete t;
        }
    }
}

TextureWarpper* TextureManager::getTexture(const std::string& path, int num)
{
    auto& v = getInstance()->map_[path];
    //纹理组信息
    if (getTextureGroupCount(path) == 0)
    {
        return nullptr;
    }
    //纹理信息
    if (num < 0 || num >= v.group_.size())
    {
        return nullptr;
    }
    auto& t = v.group_[num];
    return t;
}

std::optional<std::string> TextureManager::readArchive(const std::string& relative)
{
    auto split = relative.find('/');
    if (split == std::string::npos) { return std::nullopt; }
    // A fighter's group is fight/fightNNN. Masks and variants belong to
    // the group that contains their index. Never treat them as separate ZIPs.
    if (relative.starts_with("fight/") || relative.starts_with("eft/eft") || relative.starts_with("battle/stances/"))
    {
        auto nested = relative.find('/', split + 1);
        if (nested != std::string::npos)
        {
            auto group = getTextureGroup(relative.substr(0, nested));
            if (group->info_.zip.opened()) { return group->getFileContent(relative.substr(nested + 1)); }
        }
    }
    auto group = getTextureGroup(relative.substr(0, split));
    if (!group->info_.zip.opened()) { return std::nullopt; }
    return group->getFileContent(relative.substr(split + 1));
}

TextureWarpper* TextureManager::getBattleTile(int num)
{
    // Choose one bank for the map. A missing WMP tile is intentionally
    // blank even if another mod uses that scene ID for a visible wall.
    return getTexture(getTextureGroupCount("battle") ? "battle" : "smap", num);
}

int TextureManager::getTextureGroupCount(const std::string& path)
{
    auto& v = getInstance()->map_[path];
    if (!v.inited_)
    {
        v.init(path_ + "/" + path, load_from_path_, load_all_);
    }
    return v.group_.size();
}

TextureGroup* TextureManager::getTextureGroup(const std::string& path)
{
    auto& v = getInstance()->map_[path];
    if (!v.inited_)
    {
        v.init(path_ + "/" + path, load_from_path_, load_all_);
    }
    return &v;
}

void TextureManager::renderTexture(TextureWarpper* tex, int x, int y, const RenderInfo& info, int w, int h)
{
    if (tex == nullptr) { return; }
    auto engine = Engine::getInstance();
    if (!UIRenderer::getInstance()->isExecuting()
        && engine->getRenderTarget() == engine->getMainTexture())
    {
        UIRenderer::getInstance()->drawTexture(tex, x, y, info, w, h);
        return;
    }
    tex->load();
    if (tex->tex[0] == nullptr) { return; }
    int rw = w;
    int rh = h;
    if (rw < 0)
    {
        rw = int(tex->w * info.zoom_x);
    }
    if (rh < 0)
    {
        rh = int(tex->h * info.zoom_y);
    }
    size_t i = 0;
    if (tex->count > 1)
    {
        int now = RunNode::getShowTimes();
        //此处同时模拟随机的水面和大场景的瀑布
        if (now == tex->prev_show)
        {
            //若本张图在一帧中再次出现则更换一个贴图
            i = rand() % tex->count;
        }
        else
        {
            //若本张图在一帧中首次出现则顺序贴图
            i = now % tex->count;
        }
        tex->prev_show = now;
    }

    Color c = info.c;
    c.a = info.alpha;
    Rect r = { x, y, rw, rh };
    if (info.color_v.empty() && info.brightness_v.empty())
    {
        engine->setColor(tex->tex[i], c);
        engine->renderTexture(tex->tex[i], r.x - tex->dx, r.y - tex->dy, r.w, r.h, info.angle);
    }
    else
    {
        engine->setColor(tex->tex[i], { 255, 255, 255, info.alpha });
        Rect r1 = { r.x - tex->dx, r.y - tex->dy, rw, rh };
        engine->renderTextureLight(tex->tex[i], nullptr, &r1, info.color_v, info.brightness_v, info.angle);
    }
    if (info.white)
    {
        tex->createWhiteTexture();
        engine->setColor(tex->tex_white, { 255, 255, 255, info.white });
        engine->renderTexture(tex->tex_white, r.x - tex->dx, r.y - tex->dy, r.w, r.h, info.angle);
    }
}
