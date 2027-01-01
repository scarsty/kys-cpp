#pragma once
#include <algorithm>
#include <array>
#include <numeric>
#ifdef _MSC_VER
#include <execution>
#elif defined(__EMSCRIPTEN_PTHREADS__) || defined(__ANDROID__)
#include <functional>
#endif

namespace kysppc
{
int availableHardwareCores();

// A background lighting pass can overlap several smaller foreground jobs.
// Leave workers available for the traveller, input and the streaming upload.
class BackgroundRaster
{
public:
    BackgroundRaster() { active = true; }

    ~BackgroundRaster() { active = false; }

#ifdef _MSC_VER
    static constexpr int maxBands = 16;

    static int limit()
    {
        const int cores = availableHardwareCores();
        return std::clamp(active ? cores / 2 : cores, 1, maxBands);
    }
#endif

private:
    static inline thread_local bool active = false;
};

#if defined(__EMSCRIPTEN_PTHREADS__) || defined(__ANDROID__)
void workerBands(int extent, int minimum, const std::function<void(int, int)>& process);
#endif

// All schedulers split only independent row or column ranges. Callers
// see a completed pass, including on hosts without shared memory.
template <class F> void rasterBands(int extent, int minimum, const F& process)
{
#ifdef _MSC_VER
    const int count = std::clamp(extent / minimum, 1, BackgroundRaster::limit());
    if (count > 1)
    {
        std::array<int, BackgroundRaster::maxBands> indices;
        std::iota(indices.begin(), indices.begin() + count, 0);
        std::for_each(std::execution::par, indices.begin(), indices.begin() + count,
            [&](int i)
            {
                process(i * extent / count, (i + 1) * extent / count);
            });
        return;
    }
#elif defined(__EMSCRIPTEN_PTHREADS__) || defined(__ANDROID__)
    if (extent >= minimum * 2)
    {
        workerBands(extent, minimum, process);
        return;
    }
#endif
    process(0, extent);
}
}
