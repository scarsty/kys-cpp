#pragma once
#include "UiFlow.h"

#include <cassert>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

struct TextureWarpper;

namespace ScenePreloader
{

struct LoadProgress
{
    std::size_t completed{ };
    std::size_t total = 1;

    double fraction() const
    {
        assert(completed <= total);
        return total == 0 ? 1.0 : static_cast<double>(completed) / total;
    }
};

// 各階段保留固定比重，群組內依逐張貼圖更新；查閱進度不觸發資源 I/O。
class LoadQueue
{
public:
    void addTexture(const std::string& label, const std::string& group, int id);
    void addTextureGroup(const std::string& label, const std::string& group);

    void add(std::string label, std::function<LoadProgress()> advance, LoadProgress progress = { })
    {
        steps_.push_back({ std::move(label), std::move(advance), progress });
        skipCompleted();
    }

    void advance()
    {
        assert(!complete());
        auto& step = steps_[index_];
        const auto progress = step.advance();
        assert(progress.fraction() >= step.progress.fraction());
        step.progress = progress;
        skipCompleted();
    }

    bool complete() const { return index_ == steps_.size(); }

    const std::string& currentLabel() const
    {
        assert(!complete());
        return steps_[index_].label;
    }

    double fraction() const
    {
        if (complete())
        {
            return 1.0;
        }
        double completed{ };
        for (const auto& step : steps_)
        {
            completed += step.progress.fraction();
        }
        return completed / steps_.size();
    }

private:
    struct Step
    {
        std::string label;
        std::function<LoadProgress()> advance;
        LoadProgress progress;
    };

    std::vector<Step> steps_;
    std::size_t index_{ };

    void skipCompleted()
    {
        while (!complete() && steps_[index_].progress.completed == steps_[index_].progress.total)
        {
            ++index_;
        }
    }
};

struct TextureLoadBatch
{
    explicit TextureLoadBatch(std::vector<TextureWarpper*> textures);
    LoadProgress progress() const;
    LoadProgress advance();

private:
    std::vector<TextureWarpper*> pending_;
    std::size_t total_{ };
    std::size_t index_{ };
};

void preloadSubSceneAssets(int submapId);
std::vector<std::pair<std::string, int>> battlefieldAssets(int battlefieldId);
[[nodiscard]] UiTask<void> showPromptAndPreload(UiFlow& ui, const std::string& message, LoadQueue loads);

// 載入提示的生命週期由呼叫端的區域變數持有，資料操作直接順序執行。
class Loading
{
public:
    Loading(UiFlow& ui, std::string message);
    Loading(Loading&&) noexcept;
    ~Loading();

    UiTask<void> presented()
    {
        return presentation_.presented();
    }

private:
    std::unique_ptr<Widget> prompt_;
    UiPresentation presentation_;
    UiInputBlock inputBlock_;
};

[[nodiscard]] UiTask<Loading> showLoading(UiFlow& ui, std::string message);
}    //namespace ScenePreloader
