#ifndef KYS_SRC_CHANGELOG_VIEW_H
#define KYS_SRC_CHANGELOG_VIEW_H

#include "ChangelogData.h"
#include "UiChoiceList.h"
#include "UiRegion.h"
#include "UiScreen.h"

class ChangelogView final : public UiScreen<int>
{
public:
    explicit ChangelogView(ChangelogData data);

private:
    void layout() override;
    void draw() override;
    void drawVersions();
    void drawRelease();

    class VersionList;

    struct Row
    {
        ChangelogLineKind kind{};
        std::vector<std::string> lines;
        UiRect frame{};
    };

    ChangelogData data_;
    std::vector<Row> rows_;
    int displayedRelease_ = -1;
    VersionList* versions_{};
    UiScrollArea* body_{};
    UiRegion* back_{};
};

#endif // KYS_SRC_CHANGELOG_VIEW_H
