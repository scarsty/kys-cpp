#include "kys_bands.h"
#include <condition_variable>
#include <exception>
#include <mutex>
#include <thread>
#include <vector>

namespace kysppc
{
namespace
{
// Share a small worker pool on Android and threaded WebAssembly. Tasks
// only access memory and never wait for work on the UI thread.
class Workers
{
    struct Batch
    {
        const std::function<void(int, int)>& process;
        int extent, count, next{ }, active{ };
        std::exception_ptr failure;
    };

    std::mutex mutex;
    std::condition_variable ready, finished;
    std::vector<std::thread> threads;
    std::vector<Batch*> queue;
    bool closing{ };

    void take(std::unique_lock<std::mutex>& lock, Batch& batch)
    {
        const int i = batch.next++;
        if (batch.next == batch.count) std::erase(queue, &batch);
        ++batch.active;
        lock.unlock();
        std::exception_ptr failure;
        try
        {
            batch.process(i * batch.extent / batch.count, (i + 1) * batch.extent / batch.count);
        } catch (...) { failure = std::current_exception(); }
        lock.lock();
        if (failure) batch.failure = failure;
        if (!--batch.active && batch.next == batch.count) finished.notify_all();
    }

    void run()
    {
        std::unique_lock lock(mutex);
        for (;;)
        {
            ready.wait(lock,
                [this]
                {
                    return closing || !queue.empty();
                });
            if (closing) return;
            take(lock, *queue.back());
        }
    }

public:
    Workers()
    {
        // Leave room for the main thread and page preparation. WebAssembly
        // prestarts at most four pthreads, Android shares cores with the OS.
        const int n = std::clamp(int(std::thread::hardware_concurrency()) - 2, 0, 2);
        for (int i = 0; i < n; ++i)
            threads.emplace_back(
                [this]
                {
                    run();
                });
    }

    ~Workers()
    {
        {
            std::lock_guard lock(mutex);
            closing = true;
        }
        ready.notify_all();
        for (auto& thread : threads) thread.join();
    }

    void process(int extent, int minimum, const std::function<void(int, int)>& fn)
    {
        if (threads.empty()) return fn(0, extent);
        Batch batch{ fn, extent, std::min(extent / minimum, int(threads.size() + 1) * 3) };
        std::unique_lock lock(mutex);
        // Foreground patches can overlap work on the next page. The
        // submitting thread contributes to its own pass in either case.
        queue.push_back(&batch);
        ready.notify_all();
        while (batch.next < batch.count) take(lock, batch);
        finished.wait(lock,
            [&]
            {
                return !batch.active;
            });
        if (batch.failure) std::rethrow_exception(batch.failure);
    }
};
}

void workerBands(int extent, int minimum, const std::function<void(int, int)>& process)
{
    static Workers pool;
    pool.process(extent, minimum, process);
}
}
