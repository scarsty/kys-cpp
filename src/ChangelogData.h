#ifndef KYS_SRC_CHANGELOG_DATA_H
#define KYS_SRC_CHANGELOG_DATA_H

#include <regex>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

enum class ChangelogLineKind { Paragraph, Category, Bullet };

struct ChangelogLine
{
    ChangelogLineKind kind{};
    std::string text;
    int indent{};
};

struct ChangelogRelease
{
    std::string title;
    std::string date;
    std::vector<ChangelogLine> lines;
};

struct ChangelogData
{
    std::vector<ChangelogRelease> releases;
    std::string error;
};

inline ChangelogData parseChangelog(std::string_view markdown)
{
    if (markdown.starts_with("\xEF\xBB\xBF"))
    {
        markdown.remove_prefix(3);
    }
    // Historical releases use inconsistent heading levels; distinguish releases from sections by date and version.
    static const std::regex releaseHeading(
        R"(^(?:(\d{4}-\d{2}-\d{2})[ \t]+)?(\d+\.\d+\.\d+(?:[-+][\w.+-]+)?(?:[ \t]+.*)?)$)");
    ChangelogData data;
    data.releases.emplace_back();
    std::istringstream input{ std::string(markdown) };
    std::string line;
    while (std::getline(input, line))
    {
        const auto start = line.find_first_not_of(" \t\r");
        if (start == std::string::npos)
        {
            continue;
        }
        const auto end = line.find_last_not_of(" \t\r");
        const auto content = line.substr(start, end - start + 1);
        const auto headingEnd = content.find_first_not_of('#');
        auto& release = data.releases.back();
        if (headingEnd >= 1 && headingEnd <= 6 && headingEnd < content.size()
            && (content[headingEnd] == ' ' || content[headingEnd] == '\t'))
        {
            const auto title = content.substr(content.find_first_not_of(" \t", headingEnd));
            if (title == "更新日誌" || title == "更新日志")
            {
                continue;
            }
            if (std::smatch match; std::regex_match(title, match, releaseHeading))
            {
                if (!release.title.empty())
                {
                    data.releases.emplace_back();
                }
                data.releases.back().title = match[2].str();
                data.releases.back().date = match[1].str();
            }
            else
            {
                release.lines.push_back({ ChangelogLineKind::Category, title });
            }
            continue;
        }

        if (content.size() > 2 && (content[0] == '-' || content[0] == '*' || content[0] == '+')
            && (content[1] == ' ' || content[1] == '\t'))
        {
            int indent{};
            for (std::size_t index = 0; index < start; ++index)
            {
                indent += line[index] == '\t' ? 4 - indent % 4 : 1;
            }
            release.lines.push_back({ ChangelogLineKind::Bullet,
                content.substr(content.find_first_not_of(" \t", 2)), indent });
        }
        else
        {
            release.lines.push_back({ ChangelogLineKind::Paragraph, content });
        }
    }

    auto& first = data.releases.front();
    if (first.title.empty())
    {
        if (first.lines.empty())
        {
            data.releases.clear();
        }
        else
        {
            first.title = "更新內容";
        }
    }
    return data;
}

#endif // KYS_SRC_CHANGELOG_DATA_H
