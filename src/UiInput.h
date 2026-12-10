#ifndef KYS_SRC_UI_INPUT_H
#define KYS_SRC_UI_INPUT_H

#include "UiTask.h"
#include <algorithm>
#include <boost/asio/post.hpp>
#include <boost/cobalt/op.hpp>
#include <cassert>
#include <optional>
#include <vector>

// Delivers synchronous events only to the current waiter, scheduling resumption so input/render traversal finishes cleanly first.
template <class T>
class UiInput
{
    using Error = boost::system::error_code;
    using Handler = boost::cobalt::completion_handler<Error, T>;
    std::optional<Handler> receiver_;

    void complete(Error error, T value = { })
    {
        auto handler = std::move(*receiver_);
        receiver_.reset();
        handler.get_cancellation_slot().clear();
        const auto executor = handler.get_executor();
        boost::asio::post(executor,
            [handler = std::move(handler), error, value = std::move(value)]() mutable
            {
                handler(error, std::move(value));
            });
    }

    struct Wait : boost::cobalt::op<Error, T>
    {
        UiInput& source;

        explicit Wait(UiInput& source) : source(source) { }

        void initiate(Handler handler) override
        {
            assert(!source.receiver_);
            source.receiver_.emplace(std::move(handler));
            auto slot = source.receiver_->get_cancellation_slot();
            if (slot.is_connected())
            {
                slot.assign(
                    [source = &source](boost::asio::cancellation_type type)
                    {
                        if (type != boost::asio::cancellation_type::none)
                        {
                            source->complete(boost::asio::error::operation_aborted);
                        }
                    });
            }
        }
    };

public:
    UiInput() = default;
    UiInput(const UiInput&) = delete;
    UiInput& operator=(const UiInput&) = delete;

    ~UiInput()
    {
        assert(!receiver_);
    }

    bool waiting() const
    {
        return receiver_.has_value();
    }

    bool offer(T value)
    {
        if (!receiver_)
        {
            return false;
        }
        complete({ }, std::move(value));
        return true;
    }

    auto wait()
    {
        return Wait(*this);
    }
};

// All current waiters receive the same notification; waiters added later wait for the next one.
class UiSignal
{
public:
    UiTask<void> wait()
    {
        UiInput<bool> ready;
        waiters_.push_back(&ready);
        UiScopeExit unregister([&]
            {
                std::erase(waiters_, &ready);
            });
        co_await ready.wait();
    }

    void notify()
    {
        auto ready = std::exchange(waiters_, { });
        for (auto* waiter : ready)
        {
            waiter->offer(true);
        }
    }

private:
    std::vector<UiInput<bool>*> waiters_;
};

#endif // KYS_SRC_UI_INPUT_H
