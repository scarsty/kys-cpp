#pragma once
#include "TextBox.h"
#include "Types.h"

class ShowExp : public TextBox
{
public:
    static constexpr PointerActivationScope kPointerActivationScope = PointerActivationScope::Anywhere;

    ShowExp();
    ~ShowExp();

    std::vector<Role*> roles_;

    virtual bool onConfirm() override
    {
        completeFromInput(0);
        return true;
    }

    virtual bool onCancel() override
    {
        completeFromInput(-1);
        return true;
    }

    PointerActivationScope pointerActivationScope() const override { return kPointerActivationScope; }

    virtual void draw() override;

    void setRoles(std::vector<Role*> r) { roles_ = r; }

    void setText(const std::string text) { text_ = text; }

private:
    std::string text_;
};
