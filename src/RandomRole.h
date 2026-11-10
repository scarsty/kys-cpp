#pragma once
#include "Head.h"
#include "UIStatus.h"

class RandomRole : public UIStatus
{
public:
    RandomRole();
    virtual ~RandomRole();

    virtual bool onConfirm() override;

    virtual bool onCancel() override
    {
        completeWithResult(-1);
        return true;
    }

    virtual void draw() override;

    std::shared_ptr<Button> button_ok_;
    std::shared_ptr<Head> head_;
};
