#include "ScenePreloader.h"
#include "UIRenderer.h"
#include "UiFlow.h"

#include "BiomeKit.h"
#include "ChessGameContent.h"
#include "BattleMap.h"
#include "BattleSceneRenderMath.h"
#include "ChessUiStyle.h"
#include "Engine.h"
#include "Font.h"
#include "GameUtil.h"
#include "PointerInput.h"
#include "Widget.h"
#include "Save.h"
#include "TextureManager.h"
#include "filefunc.h"

#include <algorithm>
#include <chrono>
#include <deque>
#include <optional>
#include <unordered_set>
#include <utility>
#ifndef __EMSCRIPTEN__
#include <condition_variable>
#include <future>
#include <mutex>
#include <thread>
#endif

namespace
{
using Readiness = TextureManager::Availability;
using ScenePreloader::LoadPolicy;
using ScenePreloader::LoadProgress;
using ScenePreloader::LoadState;

bool groupHasAnyImage(const TextureGroup& group)
{
    return std::ranges::any_of(group.group_, [](const TextureWarpper* texture) {
        return texture && texture->hasImage;
    });
}

bool groupPassesSchemaValidation(const std::string& groupName, const TextureGroup& group)
{
    if (!groupHasAnyImage(group))
    {
        return false;
    }
    if (!KysChess::isBiomeKitTextureGroup(groupName))
    {
        return true;
    }
    const std::string filename(KysChess::kBiomeKitSchemaFilename);
    std::string schema;
    if (group.info_.zip.opened())
    {
        schema = group.info_.zip.readFile(filename);
    }
    else if (group.info_.atlas.opened())
    {
        schema = group.info_.atlas.readFile(filename);
    }
    else
    {
        schema = filefunc::readFileToString(group.info_.path + "/" + filename);
    }
    if (!KysChess::validateBiomeKitSchemaContent(schema))
    {
        return false;
    }
    if (groupName == KysChess::biomeKitTextureGroup(KysChess::BiomeKitPack::MountainSect))
    {
        for (const int requiredId : { KysChess::SectKitSprite::kWarBanner, KysChess::SectKitSprite::kWarBannerFlip })
        {
            if (requiredId < 0 || static_cast<std::size_t>(requiredId) >= group.group_.size()
                || !group.group_[static_cast<std::size_t>(requiredId)]
                || !group.group_[static_cast<std::size_t>(requiredId)]->hasImage)
            {
                return false;
            }
        }
    }
    return true;
}

bool textureReady(const TextureWarpper& texture, bool whiteMask)
{
    return (texture.tex[0] || texture.pendingColorPages[0])
        && (!whiteMask || texture.count > 1 || texture.tex_white || texture.pendingWhitePage);
}

LoadProgress loadPreparedTexture(TextureWarpper* texture, const std::string& assetName, bool retry,
    LoadPolicy policy = LoadPolicy::AllowMissing, bool whiteMask = false)
{
    if (!texture || !texture->hasImage)
    {
        if (policy == LoadPolicy::Required)
        {
            return {.state = LoadState::Failed, .failedAsset = assetName};
        }
        return {1, 1};
    }
    if (textureReady(*texture, whiteMask)) return {1, 1};
    if (retry && !texture->getTexture() && !texture->isUploadPending()) texture->loaded = false;
    const bool optionalUpload = policy == LoadPolicy::Optional;
    const auto readiness = TextureManager::getInstance()->prepareTexture(*texture, retry, whiteMask);
    if (readiness == Readiness::Loading) return {.state = LoadState::Waiting};
    if (readiness == Readiness::Ready)
    {
        if (whiteMask && (texture->getTexture() || texture->pendingColorPages[0]))
            texture->createWhiteTexture();
        else
            texture->load(optionalUpload, whiteMask);
        if (textureReady(*texture, whiteMask)) return {1, 1};
    }
    if (optionalUpload) return {1, 1};
    return {.state = LoadState::Failed, .failedAsset = assetName};
}

void preloadTexture(const std::string& group, int id)
{
    if (id < 0)
    {
        return;
    }

    auto* texture = TextureManager::getInstance()->getTexture(group, id);
    if (texture)
    {
        texture->load();
    }
}

enum class PendingInput
{
    None,
    Motion,
    Action,
};

PendingInput pendingUserInput()
{
    if (!PointerInput::instance().empty()) return PendingInput::Action;
#ifndef __EMSCRIPTEN__
    SDL_PumpEvents();
    if (SDL_HasEvent(SDL_EVENT_MOUSE_BUTTON_DOWN)
        || SDL_HasEvent(SDL_EVENT_MOUSE_BUTTON_UP)
        || SDL_HasEvent(SDL_EVENT_MOUSE_WHEEL)
        || SDL_HasEvent(SDL_EVENT_KEY_DOWN)
        || SDL_HasEvent(SDL_EVENT_FINGER_DOWN))
    {
        return PendingInput::Action;
    }
    if (SDL_HasEvent(SDL_EVENT_MOUSE_MOTION))
    {
        return PendingInput::Motion;
    }
#endif
    return PendingInput::None;
}

#ifndef __EMSCRIPTEN__
class SpriteDecodePool
{
public:
    static SpriteDecodePool& instance()
    {
        static SpriteDecodePool pool;
        return pool;
    }

    std::future<DecodedSpriteSurface> enqueue(TextureWarpper::RawSource source)
    {
        std::packaged_task<DecodedSpriteSurface()> task([src = std::move(source)]() {
            return TextureWarpper::decodeRawSource(src);
        });
        auto future = task.get_future();
        {
            std::lock_guard lock(mutex_);
            tasks_.push_back(std::move(task));
        }
        cv_.notify_one();
        return future;
    }

private:
    SpriteDecodePool()
    {
        const unsigned hw = std::thread::hardware_concurrency();
        const unsigned count = std::clamp(hw / 2, 2u, 6u);
        workers_.reserve(count);
        for (unsigned i = 0; i < count; ++i)
        {
            workers_.emplace_back([this]() { run(); });
        }
    }

    ~SpriteDecodePool()
    {
        {
            std::lock_guard lock(mutex_);
            stopping_ = true;
        }
        cv_.notify_all();
        for (auto& worker : workers_)
        {
            if (worker.joinable()) worker.join();
        }
    }

    void run()
    {
        for (;;)
        {
            std::packaged_task<DecodedSpriteSurface()> task;
            {
                std::unique_lock lock(mutex_);
                cv_.wait(lock, [this]() { return stopping_ || !tasks_.empty(); });
                if (stopping_ && tasks_.empty()) return;
                task = std::move(tasks_.front());
                tasks_.pop_front();
            }
            task();
        }
    }

    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<std::packaged_task<DecodedSpriteSurface()>> tasks_;
    std::vector<std::thread> workers_;
    bool stopping_{};
};
#endif
}

namespace ScenePreloader
{

PreloadPrompt::PreloadPrompt(std::string message, const LoadQueue* loads, std::function<void()> onRetry)
    : message_(std::move(message)), loads_(loads), onRetry_(std::move(onRetry))
{
    setBackgroundPolicy(UiBackground::None);
    // Keep the already-presented background frozen so the underlying screen does not trigger another lazy load before the prompt appears.
    if (onRetry_)
    {
        auto triggerRetry = [this]
        {
            if (loads_ && !loads_->failedAsset().empty())
            {
                onRetry_();
            }
        };
        onShortcut(K_RETURN, triggerRetry);
        onShortcut(K_SPACE, triggerRetry);
    }

    auto* engine = Engine::getInstance();
    auto* target = engine->getRenderTarget();
    int width{ }, height{ };
    engine->getTextureSize(engine->getMainTexture(), width, height);
    background_ = std::format("scene-preload-{}", static_cast<void*>(this));
    engine->createRenderedTexture(background_, width, height);
    engine->setRenderTarget(background_);
    engine->renderTexture(engine->getMainTexture(), 0, 0, width, height);
    engine->setRenderTarget(target);
}

PreloadPrompt::~PreloadPrompt()
{
    Engine::getInstance()->destroyTexture(background_);
}

Widget::PointerResult PreloadPrompt::onPointerEvent(const PointerEvent& event)
{
    if (!onRetry_ || !loads_ || loads_->failedAsset().empty() || event.button != SDL_BUTTON_LEFT)
    {
        return PointerResult::Ignored;
    }
    if (event.phase == PointerPhase::ButtonDown)
    {
        return event.insidePresent ? PointerResult::Captured : PointerResult::Ignored;
    }
    if (event.phase == PointerPhase::ButtonUp)
    {
        onRetry_();
        return PointerResult::Handled;
    }
    return PointerResult::Handled;
}

void PreloadPrompt::draw()
{
    using namespace KysChess::ChessUiStyle;
    auto* engine = Engine::getInstance();
    engine->renderTexture(engine->getTexture(background_), 0, 0, engine->getUIWidth(), engine->getUIHeight());
    UIRenderer::getInstance()->fillColor(canvasScrim, 0, 0, engine->getUIWidth(), engine->getUIHeight());
    panel(360, 264, 560, 192);
    // The prompt uses only text and primitives, without depending on icons that have not been downloaded yet.
    label(message_, Type::pageTitle, 384, 288, context, 512);
    if (loads_)
    {
        const bool failed = !loads_->failedAsset().empty();
        label(failed ? std::format("載入失敗：{}", loads_->failedAsset())
                     : (loads_->complete() ? "資源已就緒" : loads_->currentLabel()),
            Type::body, 384, 330, failed ? negative : ink, 440);
        label(std::format("{}%", static_cast<int>(loads_->fraction() * 100)), Type::metadata, 844, 332, context, 60);
        UIRenderer::getInstance()->fillColor(activeFill, 384, 366, 512, 4);
        UIRenderer::getInstance()->fillColor(failed ? negative : context, 384, 366, static_cast<int>(512 * loads_->fraction()), 4);
        label(failed && onRetry_ ? "按 Enter 或點擊重試" : "請稍候，完成後將自動繼續",
            Type::body, 384, 398, failed ? gold : muted, 512);
        return;
    }
    label("正在準備資料與場景", Type::body, 384, 330, ink, 440);
    label("請稍候，完成後將自動繼續", Type::body, 384, 398, muted, 512);
}

struct TextureLoadBatch::ParallelDecodeState
{
#ifndef __EMSCRIPTEN__
    static constexpr std::size_t Lookahead = 32;
    static constexpr std::size_t MaxReadsPerAdvance = 4;
    struct PendingDecode
    {
        std::size_t pendingIndex{};
        std::optional<std::future<DecodedSpriteSurface>> future;
    };
    std::size_t queuedUntil{};
    std::deque<PendingDecode> inflight;
#endif
};

TextureLoadBatch::TextureLoadBatch(std::vector<TextureWarpper*> textures, const std::set<int>& whiteMasks)
    : pending_(std::move(textures)), whiteMasks_(whiteMasks), total_(pending_.size())
{
    std::erase_if(pending_, [this](const auto* texture) {
        return !texture || !texture->hasImage || textureReady(*texture, whiteMasks_.contains(texture->num_));
    });
#ifndef __EMSCRIPTEN__
    if (pending_.size() > 1)
    {
        parallel_ = std::make_shared<ParallelDecodeState>();
    }
#endif
}

LoadProgress TextureLoadBatch::progress() const { return {total_ - pending_.size() + index_, total_}; }

LoadProgress TextureLoadBatch::advance(bool retry, LoadPolicy policy)
{
    assert(index_ < pending_.size());
    const bool optionalUpload = policy == LoadPolicy::Optional;
#ifndef __EMSCRIPTEN__
    if (parallel_ && retry)
    {
        // Discard any prefetched buffers decoded from a stale archive before retrying from the refreshed source.
        parallel_->inflight.clear();
        parallel_->queuedUntil = index_;
    }
    if (parallel_ && !retry)
    {
        auto& state = *parallel_;
        if (state.queuedUntil < index_) state.queuedUntil = index_;
        // Bound archive reads per advance so a single step cannot exceed the frame budget or block input.
        const std::size_t limit = std::min({
            pending_.size(),
            index_ + ParallelDecodeState::Lookahead,
            state.queuedUntil + ParallelDecodeState::MaxReadsPerAdvance,
        });
        while (state.queuedUntil < limit)
        {
            auto* nextTex = pending_[state.queuedUntil];
            ParallelDecodeState::PendingDecode entry{state.queuedUntil, std::nullopt};
            const bool whiteMask = whiteMasks_.contains(nextTex->num_);
            if (!textureReady(*nextTex, whiteMask))
            {
                if (auto raw = nextTex->readPrimarySource(whiteMask))
                {
                    entry.future = SpriteDecodePool::instance().enqueue(std::move(*raw));
                }
            }
            state.inflight.push_back(std::move(entry));
            ++state.queuedUntil;
        }
        while (!state.inflight.empty() && state.inflight.front().pendingIndex < index_)
        {
            state.inflight.pop_front();
        }
        if (!state.inflight.empty() && state.inflight.front().pendingIndex == index_)
        {
            auto& front = state.inflight.front();
            if (front.future)
            {
                if (front.future->wait_for(std::chrono::microseconds(500)) != std::future_status::ready)
                {
                    return {.state = LoadState::Waiting};
                }
                const auto decoded = front.future->get();
                state.inflight.pop_front();
                auto* texture = pending_[index_];
                if (decoded.rgba)
                {
                    texture->applyPrimaryDecoded(decoded, optionalUpload);
                    if (textureReady(*texture, whiteMasks_.contains(texture->num_)))
                    {
                        ++index_;
                        return progress();
                    }
                }
            }
            else
            {
                state.inflight.pop_front();
            }
        }
    }
#endif
    auto* current = pending_[index_];
    const std::string assetName = current && current->group_info_
        ? std::format("{}/{}", current->group_info_->path, current->num_)
        : std::string("texture");
    auto result = loadPreparedTexture(current, assetName, retry, policy, whiteMasks_.contains(current->num_));
    if (result.state == LoadState::Waiting || (result.state == LoadState::Failed && !optionalUpload)) return result;
    ++index_;
    return progress();
}

namespace
{
void attachAtlasUploadHooks(LoadQueue& queue)
{
    queue.setPendingUploadHooks(
        []() { return Engine::getInstance()->spriteAtlas().hasPendingUploads(); },
        [](std::string& failedAsset) {
            const auto status = Engine::getInstance()->spriteAtlas().flushOneStep();
            if (status == SpriteAtlas::FlushStatus::Failed)
            {
                failedAsset = "sprite-atlas";
                return LoadState::Failed;
            }
            return LoadState::Advanced;
        });
}
}

void advanceForFrame(LoadQueue& loads, bool& retryRequested)
{
    if (loads.complete()) return;
    auto& atlas = Engine::getInstance()->spriteAtlas();
#ifdef __EMSCRIPTEN__
    constexpr auto IdleBudget = std::chrono::milliseconds(11);
#else
    constexpr auto IdleBudget = std::chrono::milliseconds(12);
#endif
    constexpr auto MotionBudget = std::chrono::milliseconds(5);
    constexpr std::size_t FlushThresholdBytes = 2 * 1024 * 1024;
    const auto start = std::chrono::steady_clock::now();

    // Enable batched staging without flushing on scope exit so every upload stays under input and budget checks.
    atlas.beginBatch();
    struct BatchGuard
    {
        SpriteAtlas& atlas;
        ~BatchGuard() { atlas.endBatchWithoutFlush(); }
    } guard{atlas};

    bool retry = std::exchange(retryRequested, false);
    do
    {
        if (atlas.pendingUploadBytes() >= FlushThresholdBytes
            || loads.failedAsset() == "sprite-atlas"
            || (loads.tasksComplete() && loads.hasPendingAtlasUploads()))
        {
            if (loads.flushAtlasStep() == LoadState::Failed) break;
        }
        else
        {
            const auto state = loads.advance(std::exchange(retry, false));
            if (state == LoadState::Failed) break;
#ifdef __EMSCRIPTEN__
            if (state == LoadState::Waiting)
            {
                if (loads.hasPendingAtlasUploads())
                {
                    loads.flushAtlasStep();
                }
                break;
            }
#endif
        }
        const auto input = pendingUserInput();
        if (input == PendingInput::Action) break;
        const auto budget = input == PendingInput::Motion ? MotionBudget : IdleBudget;
        if (std::chrono::steady_clock::now() - start >= budget) break;
    } while (!loads.complete());

    if (loads.complete())
    {
        atlas.releaseStagingMemory();
    }
}

void LoadQueue::addTexture(const std::string& label, const std::string& group, int id, LoadPolicy policy)
{
    if (id < 0) return;
    attachAtlasUploadHooks(*this);
    const auto* cached = TextureManager::getInstance()->findTexture(group, id);
    add(label, [group, id, policy, needsRefresh = false](bool retry) mutable {
        auto* textures = TextureManager::getInstance();
        const std::string assetName = std::format("{}/{}", group, id);
        if (retry && policy != LoadPolicy::Optional)
        {
            needsRefresh = true;
        }
        const auto readiness = textures->prepareTexture(group, id, retry);
        if (readiness == Readiness::Loading) return LoadProgress{.state = LoadState::Waiting};
        if (readiness == Readiness::Failed)
        {
            return policy == LoadPolicy::Optional ? LoadProgress{1, 1}
                : LoadProgress{.state = LoadState::Failed, .failedAsset = assetName};
        }
        const bool refreshed = std::exchange(needsRefresh, false);
        if (refreshed)
        {
            textures->refreshGroupForRetry(group);
        }
        return loadPreparedTexture(textures->getTexture(group, id), assetName, false, policy);
    }, {cached && cached->tex[0] ? 1u : 0u, 1});
}

void LoadQueue::addTextureGroup(const std::string& label, const std::string& group, LoadPolicy policy,
    std::set<int> whiteMasks)
{
    attachAtlasUploadHooks(*this);
    std::optional<TextureLoadBatch> batch;
    bool needsReconcileInit = false;
    bool forcePrepareInvalidateInit = false;
    if (const auto* cached = TextureManager::getInstance()->findTextureGroup(group))
    {
        if (policy != LoadPolicy::Required || groupPassesSchemaValidation(group, *cached))
        {
            batch.emplace(cached->group_, whiteMasks);
        }
        else
        {
            // A previously cached Required group failed validation (e.g. stale ZIP schema);
            // force a fresh archive reopen/refetch if the user cancels and later re-enters.
            needsReconcileInit = true;
            forcePrepareInvalidateInit = true;
        }
    }
    const auto progress = batch ? batch->progress() : LoadProgress{};
    add(label, [group, policy, whiteMasks = std::move(whiteMasks), batch = std::move(batch), needsReconcile = needsReconcileInit,
        forcePrepareInvalidate = forcePrepareInvalidateInit](bool retry) mutable {
        auto* textures = TextureManager::getInstance();
        if (retry && policy != LoadPolicy::Optional)
        {
            needsReconcile = true;
        }
        if (!batch || needsReconcile)
        {
            const bool invalidate = retry || std::exchange(forcePrepareInvalidate, false);
            const auto readiness = textures->prepareTexture(group, -1, invalidate);
            if (readiness == Readiness::Loading) return LoadProgress{.state = LoadState::Waiting};
            if (readiness == Readiness::Failed)
            {
                return policy == LoadPolicy::Optional ? LoadProgress{1, 1}
                    : LoadProgress{.state = LoadState::Failed, .failedAsset = group};
            }
            if (needsReconcile)
            {
                textures->refreshGroupForRetry(group);
                const auto* texGroup = textures->getTextureGroup(group);
                if (!groupPassesSchemaValidation(group, *texGroup))
                {
                    return policy == LoadPolicy::Required
                        ? LoadProgress{.state = LoadState::Failed, .failedAsset = group}
                        : LoadProgress{1, 1};
                }
                // Rebuild pending work from the refreshed group while retaining already-uploaded GPU textures,
                // and commit the reconciled baseline progress before starting the next decode.
                batch.emplace(texGroup->group_, whiteMasks);
                needsReconcile = false;
                auto reconciled = batch->progress();
                reconciled.resetProgress = true;
                return reconciled;
            }
            const auto* texGroup = textures->getTextureGroup(group);
            if (!groupPassesSchemaValidation(group, *texGroup))
            {
                return policy == LoadPolicy::Required
                    ? LoadProgress{.state = LoadState::Failed, .failedAsset = group}
                    : LoadProgress{1, 1};
            }
            batch.emplace(texGroup->group_, whiteMasks);
            return batch->progress();
        }
        return batch->advance(retry, policy);
    }, progress);
}

void preloadSubSceneAssets(int submapId)
{
    auto* submap = Save::getInstance()->getSubMapInfo(submapId);
    if (!submap)
    {
        return;
    }

    auto* textureManager = TextureManager::getInstance();
    if (textureManager->getTextureGroupCount("smap") <= 0)
    {
        return;
    }

    std::unordered_set<int> smapIds;
    smapIds.reserve(SUBMAP_COORD_COUNT * 3);
    smapIds.insert(1);
    for (int pic = 2501; pic < 2501 + 28; ++pic)
    {
        smapIds.insert(pic);
    }

    for (int y = 0; y < SUBMAP_COORD_COUNT; ++y)
    {
        for (int x = 0; x < SUBMAP_COORD_COUNT; ++x)
        {
            int earth = submap->Earth(x, y) / 2;
            if (earth > 0)
            {
                smapIds.insert(earth);
            }

            int building = submap->Building(x, y) / 2;
            if (building > 0)
            {
                smapIds.insert(building);
            }

            int decoration = submap->Decoration(x, y) / 2;
            if (decoration > 0)
            {
                smapIds.insert(decoration);
            }

            auto* event = submap->Event(x, y);
            if (event)
            {
                int eventPic = event->CurrentPic / 2;
                if (eventPic > 0)
                {
                    smapIds.insert(eventPic);
                }
            }
        }
    }

    for (int id : smapIds)
    {
        preloadTexture("smap", id);
    }

    for (const auto pack : KysChess::requiredBiomeKitPacksForSubMap(submapId))
    {
        const std::string groupName(KysChess::biomeKitTextureGroup(pack));
        if (textureManager->prepareTexture(groupName, -1, false) == Readiness::Ready)
        {
            auto* group = textureManager->getTextureGroup(groupName);
            for (int id = 0; id < group->getTextureCount(); ++id)
            {
                if (auto* tex = group->group_[id]; tex && tex->hasImage
                    && textureManager->prepareTexture(*tex, false) == Readiness::Ready)
                {
                    tex->load();
                }
            }
        }
    }
}

std::vector<std::pair<std::string, int>> battlefieldAssets(const KysChess::ChessBattlefieldDefinition& battlefield)
{
    std::vector<std::pair<std::string, int>> assets;
    std::unordered_set<int> smapIds;
    smapIds.reserve(BATTLEMAP_COORD_COUNT * 2);
    smapIds.insert(1);
    for (const auto tile : battlefield.layers)
    {
        const int id = tile / 2;
        if (id > 0) smapIds.insert(id);
    }

    for (int id : smapIds)
    {
        assets.emplace_back("smap", id);
    }

    return assets;
}

Loading::Loading(UiFlow& ui, std::string message) : prompt_(std::move(message)), presentation_(ui.open(prompt_))
{
}
}
