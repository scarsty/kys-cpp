#pragma once
#include "Widget.h"
#include "yaml-cpp/yaml.h"

class WidgetFromJson : public Widget
{
public:
    WidgetFromJson()
    {
    }

    WidgetFromJson(const std::string json_str);
    void init(const std::string json_str);
    virtual ~WidgetFromJson() = default;

private:
    void create(YAML::Node& n, Widget* run_node);
};
