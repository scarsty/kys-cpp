#pragma once

#include <functional>
#include <memory>
#include <utility>

enum class UiPublishResult
{
    Ignored,
    Accepted
};

// 同步、具型別的介面輸出；未綁定時不保留操作，亦不啟動非同步工作。
template <class T>
class UiOutput
{
public:
    struct Binding
    {
        std::function<bool(T)> accept;
    };

    UiPublishResult publish(T value)
    {
        const auto accept = binding_->accept;
        return accept && accept(std::move(value)) ? UiPublishResult::Accepted : UiPublishResult::Ignored;
    }

    const std::shared_ptr<Binding>& binding() const
    {
        return binding_;
    }

private:
    std::shared_ptr<Binding> binding_ = std::make_shared<Binding>();
};
