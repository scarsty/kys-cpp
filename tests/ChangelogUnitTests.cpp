#include "ChangelogData.h"
#include <catch2/catch_test_macros.hpp>

TEST_CASE("Changelog separates versions from categories at any heading level", "[changelog]")
{
    const auto data = parseChangelog(
        "\xEF\xBB\xBF# 更新日志\r\n"
        "## 0.2.23\r\n"
        "### 戰鬥\r\n"
        "- 第一項\r\n"
        "  - 補充一\r\n"
        "    - 補充二\r\n"
        "## 介面\r\n"
        "- 第二項\r\n"
        "# 2026-10-27 0.2.22\r\n"
        "- 前一版\r\n"
        "## 2026-03-27 0.2.3-prerelease\r\n"
        "- 更早的版本\r\n");

    REQUIRE(data.releases.size() == 3);
    const auto& latest = data.releases[0];
    CHECK(latest.title == "0.2.23");
    CHECK(latest.date.empty());
    REQUIRE(latest.lines.size() == 6);
    CHECK(latest.lines[0].kind == ChangelogLineKind::Category);
    CHECK(latest.lines[0].text == "戰鬥");
    CHECK(latest.lines[1].kind == ChangelogLineKind::Bullet);
    CHECK(latest.lines[1].indent == 0);
    CHECK(latest.lines[2].indent == 2);
    CHECK(latest.lines[3].indent == 4);
    CHECK(latest.lines[4].kind == ChangelogLineKind::Category);
    CHECK(latest.lines[4].text == "介面");
    CHECK(data.releases[1].date == "2026-10-27");
    CHECK(data.releases[1].title == "0.2.22");
    CHECK(data.releases[1].lines.size() == 1);
    CHECK(data.releases[2].title == "0.2.3-prerelease");
}

TEST_CASE("Changelog handles an empty journal and undated notes", "[changelog]")
{
    CHECK(parseChangelog("# 更新日誌\n\n").releases.empty());

    const auto data = parseChangelog("# 更新日誌\n\n目前的調整\n");
    REQUIRE(data.releases.size() == 1);
    CHECK(data.releases[0].title == "更新內容");
    REQUIRE(data.releases[0].lines.size() == 1);
    CHECK(data.releases[0].lines[0].kind == ChangelogLineKind::Paragraph);
}
