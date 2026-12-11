#ifndef KYS_SRC_SCENE_PRELOADER_H
#define KYS_SRC_SCENE_PRELOADER_H

#include "UiFlow.h"
#include "Widget.h"

#include <cassert>
#include <cstddef>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

struct TextureWarpper;

namespace ScenePreloader
{

enum class LoadState { Advanced, Waiting, Failed };

enum class LoadPolicy
{
    Required,       // Missing asset/empty group or download/upload failure fails the step.
    AllowMissing,   // Sparse missing entries skip cleanly; download/upload failure fails the step.
    Optional,       // Missing entries and download/upload failures complete cleanly.
};

struct LoadProgress
{
    std::size_t completed{ };
    std::size_t total = 1;
    LoadState state = LoadState::Advanced;
    std::string failedAsset;
    bool resetProgress{ };

    double fraction() const
    {
        assert(completed <= total);
        return total == 0 ? 1.0 : static_cast<double>(completed) / total;
    }
};

// Each stage keeps a fixed weight and updates per texture within a group; querying progress does not trigger asset I/O.
class LoadQueue
{
public:
    void addTexture(const std::string& label, const std::string& group, int id, LoadPolicy policy = LoadPolicy::AllowMissing);
    void addTextureGroup(const std::string& label, const std::string& group, LoadPolicy policy = LoadPolicy::AllowMissing,
        std::set<int> whiteMasks = {});

    void add(std::string label, std::function<LoadProgress(bool)> advance, LoadProgress progress = { })
    {
        steps_.push_back({ std::move(label), std::move(advance), progress });
        skipCompleted();
    }

    LoadState advance(bool retry = false)
    {
        assert(!complete());
        if (tasksComplete())
        {
            return flushAtlasStep();
        }
        auto& step = steps_[index_];
        auto progress = step.advance(retry);
        const auto state = progress.state;
        if (state != LoadState::Advanced)
        {
            failedAsset_ = std::move(progress.failedAsset);
            return state;
        }
        if (!retry && !progress.resetProgress)
        {
            assert(progress.fraction() >= step.progress.fraction());
        }
        step.progress = std::move(progress);
        failedAsset_.clear();
        skipCompleted();
        return state;
    }

    LoadState advanceFrameStep(bool& retry, bool flushFirst)
    {
        if (failedAsset_ == "sprite-atlas")
        {
            retry = false;
            return flushAtlasStep();
        }
        if (flushFirst) return flushAtlasStep();
        return advance(std::exchange(retry, false));
    }

    void setPendingUploadHooks(
        std::function<bool()> hasPending,
        std::function<LoadState(std::string&)> flushOne)
    {
        hasPendingUploads_ = std::move(hasPending);
        flushPendingUpload_ = std::move(flushOne);
    }

    LoadState flushAtlasStep()
    {
        if (!flushPendingUpload_) return LoadState::Advanced;
        std::string failed;
        const auto state = flushPendingUpload_(failed);
        if (state == LoadState::Failed)
        {
            failedAsset_ = std::move(failed);
            return LoadState::Failed;
        }
        failedAsset_.clear();
        return state;
    }

    const std::string& failedAsset() const { return failedAsset_; }

    bool tasksComplete() const
    {
        return index_ == steps_.size();
    }

    bool hasPendingAtlasUploads() const
    {
        return hasPendingUploads_ && hasPendingUploads_();
    }

    bool complete() const
    {
        return tasksComplete() && !hasPendingAtlasUploads();
    }

    const std::string& currentLabel() const
    {
        assert(!complete());
        return index_ < steps_.size() ? steps_[index_].label : atlasUploadLabel_;
    }

    double fraction() const
    {
        if (complete())
        {
            return 1.0;
        }
        if (steps_.empty())
        {
            return 0.0;
        }
        double completed{ };
        for (const auto& step : steps_)
        {
            completed += step.progress.fraction();
        }
        const double ratio = completed / steps_.size();
        return tasksComplete() ? std::min(0.99, ratio) : ratio;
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
    std::string atlasUploadLabel_ = "上傳圖集";
    std::function<bool()> hasPendingUploads_;
    std::function<LoadState(std::string&)> flushPendingUpload_;

    void skipCompleted()
    {
        while (!tasksComplete() && steps_[index_].progress.completed == steps_[index_].progress.total)
        {
            ++index_;
        }
    }
};

struct TextureLoadBatch
{
    explicit TextureLoadBatch(std::vector<TextureWarpper*> textures, const std::set<int>& whiteMasks = {});
    LoadProgress progress() const;
    LoadProgress advance(bool retry, LoadPolicy policy);

private:
    LoadProgress failCurrent(LoadPolicy policy);
    LoadProgress advanceAnimation(bool retry, LoadPolicy policy);
    struct ParallelDecodeState;
    std::vector<TextureWarpper*> pending_;
    std::set<int> whiteMasks_;
    std::size_t total_{ };
    std::size_t index_{ };
    std::shared_ptr<ParallelDecodeState> parallel_;
};

// Advance the preload queue within the per-frame budget, yielding immediately when user input arrives.
void advanceForFrame(LoadQueue& loads, bool& retryRequested);

void preloadSubSceneAssets(int submapId);

class PreloadPrompt : public Widget
{
public:
    explicit PreloadPrompt(std::string message, const LoadQueue* loads = nullptr, std::function<void()> onRetry = { });
    ~PreloadPrompt() override;
    void draw() override;
    PointerResult onPointerEvent(const PointerEvent& event) override;

private:
    std::string message_;
    const LoadQueue* loads_{ };
    std::function<void()> onRetry_;
    std::string background_;
};

// The loading prompt lifetime is owned by a caller local variable; data operations run sequentially.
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

#endif // KYS_SRC_SCENE_PRELOADER_H
