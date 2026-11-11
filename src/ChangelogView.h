#pragma once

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

class ChangelogView final : public UiScreen
{
public:
    using Decision = int;
    explicit ChangelogView(ChangelogData data);

    UiOutput<Decision>& decisions()
    {
        return decisions_;
    }

    void draw() override;
    bool onNavigate(UiNavigation navigation) override
    {
        return body_->onNavigate(navigation);
    }

    bool onConfirm() override
    {
        decisions_.publish(0);
        return true;
    }

    bool onCancel() override
    {
        decisions_.publish(0);
        return true;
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
    UiOutput<Decision> decisions_;
};
