#pragma once
#include "UiFlow.h"
#include "Widget.h"

#include <cassert>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

struct TextureWarpper;

namespace KysChess
{
struct ChessBattlefieldDefinition;
}

namespace ScenePreloader
{

enum class LoadState { Advanced, Waiting, Failed };

struct LoadProgress
{
    std::size_t completed{ };
    std::size_t total = 1;
    LoadState state = LoadState::Advanced;
    std::string failedAsset;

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
    void addTextureGroup(const std::string& label, const std::string& group, bool allowFailure = false);

    void add(std::string label, std::function<LoadProgress(bool)> advance, LoadProgress progress = { })
    {
        steps_.push_back({ std::move(label), std::move(advance), progress });
        skipCompleted();
    }

    LoadState advance(bool retry = false)
    {
        assert(!complete());
        auto& step = steps_[index_];
        auto progress = step.advance(retry);
        const auto state = progress.state;
        if (state != LoadState::Advanced)
        {
            failedAsset_ = std::move(progress.failedAsset);
            return state;
        }
        assert(progress.fraction() >= step.progress.fraction());
        step.progress = std::move(progress);
        failedAsset_.clear();
        skipCompleted();
        return state;
    }

    const std::string& failedAsset() const { return failedAsset_; }

    bool complete() const
    {
        return index_ == steps_.size();
    }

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
        std::function<LoadProgress(bool)> advance;
        LoadProgress progress;
    };

    std::vector<Step> steps_;
    std::size_t index_{ };
    std::string failedAsset_;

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
    LoadProgress advance(bool retry, bool allowFailure);

private:
    struct ParallelDecodeState;
    std::vector<TextureWarpper*> pending_;
    std::size_t total_{ };
    std::size_t index_{ };
    std::shared_ptr<ParallelDecodeState> parallel_;
};

// 在單幀預算內推進預載佇列，偵測到使用者輸入時立即讓出以保持介面互動流暢。
void advanceForFrame(LoadQueue& loads, bool& retryRequested);

void preloadSubSceneAssets(int submapId);
std::vector<std::pair<std::string, int>> battlefieldAssets(const KysChess::ChessBattlefieldDefinition& battlefield);
[[nodiscard]] UiTask<void> showPromptAndPreload(UiFlow& ui, const std::string& message, LoadQueue loads);

class PreloadPrompt : public Widget
{
public:
    explicit PreloadPrompt(std::string message, const LoadQueue* loads = nullptr);
    ~PreloadPrompt() override;
    void draw() override;

private:
    std::string message_;
    const LoadQueue* loads_{ };
    std::string background_;
};

// 載入提示的生命週期由呼叫端的區域變數持有，資料操作直接順序執行。
class Loading
{
public:
    Loading(UiFlow& ui, std::string message);
    Loading(const Loading&) = delete;
    Loading& operator=(const Loading&) = delete;

    UiTask<void> presented()
    {
        return presentation_.presented();
    }

private:
    PreloadPrompt prompt_;
    UiPresentation presentation_;
};

}    //namespace ScenePreloader
