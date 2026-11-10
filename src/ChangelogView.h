#pragma once

#include "UiOutput.h"
#include "UiScrollState.h"
#include "Widget.h"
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

class ChangelogView final : public Widget
{
public:
    using Decision = int;
    explicit ChangelogView(ChangelogData data);

    UiOutput<Decision>& decisions()
    {
        return decisions_;
    }

    void draw() override;
    void onEvent(EngineEvent& event) override;
    PointerResult onPointerEvent(const PointerEvent& event) override;
    void onPointerInputReset() override;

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
    UiScrollState scroll_;
    UiOutput<Decision> decisions_;
    bool backPressed_{ };
};
