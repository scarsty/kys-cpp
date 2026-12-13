#include "ScenePreloader.h"
#include "UIRenderer.h"
#include "UiFlow.h"

#include "BiomeKit.h"
#include "BattleMap.h"
#include "BattleSceneRenderMath.h"
#include "ChessApplicationSessionHost.h"
#include "ChessGameSession.h"
#include "ChessProgressionPlan.h"
#include "ChessSubSceneCatalog.h"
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
    auto hasSprite = [&](int id) {
        const auto index = static_cast<std::size_t>(id);
        return index < group.group_.size() && group.group_[index] && group.group_[index]->hasImage;
    };
    if (groupName == KysChess::biomeKitTextureGroup(KysChess::BiomeKitPack::MountainSect))
    {
        return hasSprite(KysChess::SectKitSprite::kWarBanner) && hasSprite(KysChess::SectKitSprite::kWarBannerFlip);
    }
    if (groupName == KysChess::biomeKitTextureGroup(KysChess::BiomeKitPack::MountainCave))
    {
        // Earlier v5 cave archives end at the cap and lack the Sanctum wall strip.
        return hasSprite(KysChess::CaveKitSprite::kSanctumBasalt);
    }
    if (groupName == KysChess::biomeKitTextureGroup(KysChess::BiomeKitPack::ChessHubs))
    {
        // Older v5 archives lack the garden/observatory tiles and the shared mounted lantern.
        for (int id = 0; id <= KysChess::ChessHubKitSprite::kBeacon; ++id)
            if (!hasSprite(id)) return false;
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
    struct Animation
    {
        std::shared_ptr<TextureWarpper> staged;
        std::vector<TextureWarpper::RawSource> sources;
        std::size_t slot{};
#ifndef __EMSCRIPTEN__
        std::vector<std::future<DecodedSpriteSurface>> decoded;
#endif
    };
    std::optional<Animation> animation;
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
    if (!pending_.empty())
    {
        parallel_ = std::make_shared<ParallelDecodeState>();
    }
}

LoadProgress TextureLoadBatch::progress() const { return {total_ - pending_.size() + index_, total_}; }

LoadProgress TextureLoadBatch::failCurrent(LoadPolicy policy)
{
    parallel_->animation.reset();
    const auto* texture = pending_[index_];
    if (policy != LoadPolicy::Optional)
        return {.state = LoadState::Failed, .failedAsset = std::format("{}/{}", texture->group_info_->path, texture->num_)};
    ++index_;
    return progress();
}

LoadProgress TextureLoadBatch::advanceAnimation(bool retry, LoadPolicy policy)
{
    auto* current = pending_[index_];
    const bool optionalUpload = policy == LoadPolicy::Optional;
    auto& animation = parallel_->animation;
    if (!animation || retry)
    {
        auto sources = current->readAnimationSources(whiteMasks_.contains(current->num_));
        if (!sources) return failCurrent(policy);
        animation.emplace();
        animation->staged = current->stageAnimation();
        animation->sources = std::move(*sources);
#ifndef __EMSCRIPTEN__
        for (auto& source : animation->sources)
            animation->decoded.push_back(SpriteDecodePool::instance().enqueue(std::move(source)));
#endif
        return progress();
    }
    if (animation->slot < animation->sources.size())
    {
        const auto slot = animation->slot;
#ifndef __EMSCRIPTEN__
        auto& future = animation->decoded[slot];
        if (future.wait_for(std::chrono::microseconds(200)) != std::future_status::ready)
            return {.state = LoadState::Waiting};
        auto decoded = future.get();
#else
        auto decoded = TextureWarpper::decodeRawSource(animation->sources[slot]);
#endif
        if (TextureWarpper::stageFrame(animation->staged, static_cast<int>(slot), decoded, optionalUpload))
            ++animation->slot;
        else if (current->minimumFrames() > 1 || slot == 0)
            return failCurrent(policy);
        else
            animation->sources.resize(slot);
        return progress();
    }
    if (animation->staged->isUploadPending())
    {
        if (Engine::getInstance()->spriteAtlas().flushOneStep() == SpriteAtlas::FlushStatus::Failed)
            return {.state = LoadState::Failed, .failedAsset = "sprite-atlas"};
        return progress();
    }
    if (!current->publishAnimation(*animation->staged, static_cast<int>(animation->slot),
            whiteMasks_.contains(current->num_))) return failCurrent(policy);
    animation.reset();
    ++index_;
    return progress();
}

LoadProgress TextureLoadBatch::advance(bool retry, LoadPolicy policy)
{
    assert(index_ < pending_.size());
    const bool optionalUpload = policy == LoadPolicy::Optional;
    auto* current = pending_[index_];
    if (textureReady(*current, whiteMasks_.contains(current->num_)))
    {
        parallel_->animation.reset();
        ++index_;
        return progress();
    }
#ifdef __EMSCRIPTEN__
    if (!parallel_->animation || retry)
    {
        const auto readiness = TextureManager::getInstance()->prepareTexture(*current, retry, whiteMasks_.contains(current->num_));
        if (readiness == Readiness::Loading) return {.state = LoadState::Waiting};
        if (readiness == Readiness::Failed) return failCurrent(policy);
    }
#endif
    if (parallel_->animation || current->minimumFrames() > 1)
        return advanceAnimation(retry, policy);
#ifndef __EMSCRIPTEN__
    if (retry)
    {
        // Discard any prefetched buffers decoded from a stale archive before retrying from the refreshed source.
        parallel_->inflight.clear();
        parallel_->queuedUntil = index_;
    }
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
    if (!current->tex[0] && !current->pendingColorPages[0])
    {
#ifdef __EMSCRIPTEN__
        const bool mask = whiteMasks_.contains(current->num_);
        if (auto raw = current->readPrimarySource(mask))
        {
            const auto decoded = TextureWarpper::decodeRawSource(*raw);
            current->applyPrimaryDecoded(decoded, optionalUpload);
            if (textureReady(*current, mask))
            {
                ++index_;
                return progress();
            }
        }
#endif
        return advanceAnimation(retry, policy);
    }
    const auto name = std::format("{}/{}", current->group_info_->path, current->num_);
    auto result = loadPreparedTexture(current, name, retry, policy, whiteMasks_.contains(current->num_));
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
        const auto state = loads.advanceFrameStep(retry, atlas.pendingUploadBytes() >= FlushThresholdBytes);
        if (state == LoadState::Failed) break;
#ifdef __EMSCRIPTEN__
        if (state == LoadState::Waiting)
        {
            if (loads.hasPendingAtlasUploads()) loads.flushAtlasStep();
            break;
        }
#endif
        const auto input = pendingUserInput();
        if (input == PendingInput::Action) break;
        const auto budget = input == PendingInput::Motion ? MotionBudget : IdleBudget;
        constexpr auto StepReserve = std::chrono::milliseconds(2);
        if (std::chrono::steady_clock::now() - start + StepReserve >= budget) break;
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
    add(label, [group, id, policy, needsRefresh = false, batch = std::optional<TextureLoadBatch>{}](bool retry) mutable {
        auto* textures = TextureManager::getInstance();
        const std::string assetName = std::format("{}/{}", group, id);
        if (retry && policy != LoadPolicy::Optional)
        {
            needsRefresh = true;
        }
        if (batch && !needsRefresh) return batch->advance(false, policy);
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
        auto* texture = textures->getTexture(group, id);
        if (!texture || !texture->hasImage) return loadPreparedTexture(texture, assetName, false, policy);
        batch.emplace(std::vector<TextureWarpper*>{texture});
        return batch->progress();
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
    auto* textureManager = TextureManager::getInstance();

    int resolvedSubmapId = submapId;
    if (KysChess::isChessHubSubMap(submapId))
    {
        const auto& session = KysChess::applicationChessSession();
        const auto roadmap = KysChess::buildChessProgressionRoadmap(session.state(), session.content());
        if (const auto* node = roadmap.currentNode())
        {
            resolvedSubmapId = KysChess::chessStageThemeInfo(node->theme).hubSubMapId;
        }
    }

    auto preloadKitPacks = [&](const std::vector<KysChess::BiomeKitPack>& packs)
    {
        for (const auto pack : packs)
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
    };

    if (KysChess::isCustomChessHubSubMap(resolvedSubmapId))
    {
        for (int pic = 2501; pic < 2501 + 28; ++pic)
        {
            preloadTexture("smap", pic);
        }
        preloadKitPacks(KysChess::buildCustomChessHubPlan(resolvedSubmapId).requiredPacks);
        return;
    }

    auto* submap = Save::getInstance()->getSubMapInfo(resolvedSubmapId);
    if (!submap)
    {
        return;
    }

    const bool kitMap = KysChess::hasBiomeKitSubMap(resolvedSubmapId);

    std::unordered_set<int> smapIds;
    smapIds.reserve(SUBMAP_COORD_COUNT * 3);
    for (int pic = 2501; pic < 2501 + 28; ++pic)
    {
        smapIds.insert(pic);
    }

    for (int y = 0; y < SUBMAP_COORD_COUNT; ++y)
    {
        for (int x = 0; x < SUBMAP_COORD_COUNT; ++x)
        {
            if (!kitMap)
            {
                for (const int tile : {submap->Earth(x, y), submap->Building(x, y), submap->Decoration(x, y)})
                    if (tile / 2 > 0) smapIds.insert(tile / 2);
            }

            auto* event = submap->Event(x, y);
            if (event)
            {
                int eventPic = event->CurrentPic / 2;
                if (eventPic > 0 && !KysChess::resolveSubMapEventBiomeKitSprite(resolvedSubmapId, eventPic).valid())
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

    preloadKitPacks(KysChess::requiredBiomeKitPacksForSubMap(resolvedSubmapId));
}

Loading::Loading(UiFlow& ui, std::string message) : prompt_(std::move(message)), presentation_(ui.open(prompt_))
{
}
}
