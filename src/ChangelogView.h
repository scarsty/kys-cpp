#pragma once

#include "UiControls.h"
#include "UiOutput.h"
#include "UiRegion.h"
#include "UiScreen.h"
#include "UiScrollArea.h"
#include <string>
#include <vector>

struct ChangelogLine
{
    int headingLevel{ };
    int bulletIndent = -1;
    std::string text;
};

struct ChangelogData
{
    std::string title;
    std::string sourcePath;
    std::string error;
    std::vector<ChangelogLine> lines;
};

class ChangelogView final : public UiScreen<int>
{
public:
    explicit ChangelogView(ChangelogData data);

    void draw() override;
    bool onNavigate(UiNavigation navigation) override
    {
        return body_->onNavigate(navigation);
    }


private:
    struct Row
    {
        std::string text;
        int size{ };
        int indent{ };
        int y{ };
        bool heading{ };
    };

    ChangelogData data_;
    std::vector<Row> rows_;
    std::shared_ptr<UiScrollArea> body_;
    std::shared_ptr<UiRegion> back_;
    std::shared_ptr<UiFocusGroup> actions_;
};
