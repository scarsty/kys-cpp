#ifndef KYS_SRC_GAME_UTIL_H
#define KYS_SRC_GAME_UTIL_H

#include "INIReader.h"
#include "filefunc.h"
#include "runtime_format.h"    // Runtime std::format helper until C++26.
#include <cmath>
#include <cstdint>
#include <print>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#ifdef __ANDROID__
#include <SDL3/SDL_system.h>
#include <android/log.h>
#endif

// Game utility formulas and helpers (e.g., item effects, damage formulas).
// Generally all static functions.
enum class AssetReadiness { Failed = -1, Loading, Ready, Absent };

class GameUtil : public INIReaderNormal
{
public:
    static AssetReadiness prepareAssetFile(const std::string& path, bool retry);
    static GameUtil* getInstance()
    {
        static GameUtil gu;
        return &gu;
    }

    static const std::string& VERSION()
    {
        getInstance();
        return versionStorage();
    }

    static std::string& PATH()
    {
        static std::string s = autoGamePath();
        return s;
    }

    static std::string fontPath()
    {
#ifdef __EMSCRIPTEN__
        return PATH() + "font/wasm/";
#else
        return PATH() + "font/";
#endif
    }

    static std::string autoGamePath()
    {
        std::string s;
#ifdef __EMSCRIPTEN__
        s = "/game/";
#elif !defined(__ANDROID__)
        s = "../game/";
#else
        s = std::string(SDL_GetAndroidInternalStoragePath()) + "/game/";
#endif
        return s;
    }

    static int sign(int v)
    {
        if (v > 0)
        {
            return 1;
        }
        if (v < 0)
        {
            return -1;
        }
        return 0;
    }

    // Return clamped value
    template <typename T, typename T2>
    static T limit(T current, T2 min_value, T2 max_value)
    {
        if (current < min_value)
        {
            current = min_value;
        }
        if (current > max_value)
        {
            current = max_value;
        }
        return current;
    }

    // limit2 clamps the referenced value in place (two overloads)
    static void limit2(int& current, int min_value, int max_value)
    {
        current = limit(current, min_value, max_value);
    }

    static void limit2(int16_t& current, int min_value, int max_value)
    {
        current = limit(current, min_value, max_value);
    }

    static void limit2(uint16_t& current, int min_value, int max_value)
    {
        current = limit(current, min_value, max_value);
    }

    static bool isMobileDevice()
    {
#if defined(__EMSCRIPTEN__)
        static int cached = -1;
        if (cached == -1)
        {
            cached = EM_ASM_INT({
                return isMobileDevice ? 1 : 0;
            });
            std::print("Mobile device is {}\n", cached);
        }
        return cached == 1;
#elif defined(__ANDROID__)
        return true;
#else
        return false;
#endif
    }

    static bool isLegacyBrowser()
    {
#ifdef __EMSCRIPTEN__
        static int cached = -1;
        if (cached == -1)
        {
            cached = EM_ASM_INT({ return isLegacyBrowser() ? 1 : 0; });
            std::print("Browser fallback is {}\n", cached);
        }
        return cached == 1;
#else
        return false;
#endif
    }

    // Flush IDBFS persistent storage to IndexedDB (no-op on non-WASM).
    static void syncPersistentStorage()
    {
#ifdef __EMSCRIPTEN__
        // clang-format off
        EM_ASM({
            if (typeof FS !== 'undefined' && FS.syncfs) {
                FS.syncfs(false, function(err) {
                    if (err) console.error('[kys] IDBFS flush error:', err);
                });
            }
        });
        // clang-format on
#endif
    }

    // Count the number of decimal digits in an integer
    static int digit(int x)
    {
        const int n = static_cast<int>(floor(log10(0.5 + abs(x))));
        if (x >= 0)
        {
            return n;
        }
        else
        {
            return n + 1;
        }
    }

    static inline constexpr int MAX_MP = 100;
    static inline constexpr double DIALOG_DISMISS_DELAY_MS = 200.0;

    static double& lastDialogDismissTime()
    {
        static double t = -1000.0;
        return t;
    }

private:
    GameUtil();

    static std::string& versionStorage()
    {
        static std::string v;
        return v;
    }
};

template <typename... Args>
void LOG(std::format_string<Args...> fmt, Args... args)
{
    auto str = std::format(fmt, std::forward<Args>(args)...);
    fprintf(stdout, "%s", str.c_str());
#ifdef __ANDROID__
    __android_log_print(ANDROID_LOG_INFO, "KYS", "%s", str.c_str());
#endif
}

#endif // KYS_SRC_GAME_UTIL_H
