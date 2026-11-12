#pragma once

#include <boost/asio/post.hpp>
#include <boost/cobalt/op.hpp>
#include <cassert>
#include <optional>

// 同步事件只交付給目前的等待者；排程恢復以完整離開輸入或繪製走訪。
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
