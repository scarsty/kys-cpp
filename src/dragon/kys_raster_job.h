#pragma once

#include "kys_bands.h"
#ifndef KYS_SINGLE_THREADED
#include <condition_variable>
#include <future>
#include <mutex>
#include <thread>
#endif

namespace kysppc
{
// One producer for the back buffer. Keep its worker alive between passes:
// creating a pthread on each relight would involve the browser main loop.
// Without a worker the caller advances the very same job in bounded slices.
class RasterJob
{
public:
    static constexpr bool threaded(bool requested)
    {
#ifdef KYS_SINGLE_THREADED
        return false;
#else
        return requested;
#endif
    }

    ~RasterJob()
    {
#ifndef KYS_SINGLE_THREADED
        if (worker.joinable())
        {
            {
                std::lock_guard lock(mutex);
                closing = true;
            }
            wake.notify_one();
            worker.join();
        }
#endif
    }

    template <class F> void start(bool background, F work)
    {
        complete = false;
#ifndef KYS_SINGLE_THREADED
        if (threaded(background))
        {
            if (!worker.joinable())
                worker = std::thread(
                    [this]
                    {
                        run();
                    });
            {
                std::lock_guard lock(mutex);
                task = std::packaged_task<void()>(
                    [work]
                    {
                        BackgroundRaster budget;
                        work(true);
                    });
                pending = task.get_future();
            }
            wake.notify_one();
            return;
        }
#endif
        // Use the rest of the submission frame as well. This gives slow
        // hosts a full extra slice before the old viewport runs out.
        complete = work(false);
    }

    template <class F> bool advance(bool urgent, bool obsolete, F work)
    {
        if (complete) return true;
#ifndef KYS_SINGLE_THREADED
        if (pending.valid())
        {
            if (!urgent && pending.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
            pending.get();
            complete = true;
            return true;
        }
#endif
        complete = obsolete || work(urgent);
        return complete;
    }

private:
    bool complete{ };
#ifndef KYS_SINGLE_THREADED
    std::mutex mutex;
    std::condition_variable wake;
    bool closing{ };
    std::thread worker;
    std::packaged_task<void()> task;
    std::future<void> pending;

    void run()
    {
        for (;;)
        {
            std::unique_lock lock(mutex);
            wake.wait(lock,
                [this]
                {
                    return closing || task.valid();
                });
            if (closing) return;
            auto work = std::move(task);
            lock.unlock();
            work();
        }
    }
#endif
};
}
