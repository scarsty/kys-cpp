#ifndef KYS_SRC_UTF8_PATH_H
#define KYS_SRC_UTF8_PATH_H

#include <filesystem>
#include <string>

namespace KysChess
{

inline std::string pathToUtf8(const std::filesystem::path& path)
{
    const auto text = path.generic_u8string();
    return {
        reinterpret_cast<const char*>(text.data()),
        text.size(),
    };
}

inline std::filesystem::path pathFromUtf8(const std::string& text)
{
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

}

#endif // KYS_SRC_UTF8_PATH_H
