#pragma once
#include <cstddef>
#include <type_traits>
#include <functional>
#include <utility>

class UiFlow;

template <class F, class C, class... Args>
decltype(auto) invokeUiInstruction(UiFlow& ui, F function, C* object, Args&&... args)
{
    if constexpr (std::is_invocable_v<F, C*, UiFlow&, Args...>)
    {
        return std::invoke(function, object, ui, std::forward<Args>(args)...);
    }
    else
    {
        return std::invoke(function, object, std::forward<Args>(args)...);
    }
}

template <typename F, typename C, typename... Args>
struct arg_counter
{
};

template <typename F, typename C, typename... Args>
struct arg_counter<F (C::*)(Args...), C>
{
    static constexpr std::size_t value = sizeof...(Args) - (std::size_t{ } + ... + std::is_same_v<Args, UiFlow&>);
};

template <typename F, typename C, typename T, typename... Args>
struct check_return_type
{
};

template <typename F, typename C, typename T, typename... Args>
struct check_return_type<F (C::*)(Args...), C, T>
{
    static constexpr bool value = std::is_same<F, T>::value;
};
