// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <utility>
#include <variant>

namespace norca
{

/// Combines lambdas into one overload set for std::visit. core::base has one too, but the core links nothing
/// of core-cpp yet; this one goes when it may.
template <typename... Ts>
struct Overloaded: Ts...
{
    using Ts::operator()...;
};

/// std::visit over one variant, dispatched by a chain of index comparisons instead of the table of function
/// pointers libc++ builds for each call. In the WebAssembly module every such table element is an entry of
/// the module's one function table, which the host caps at 1024 elements (Contour's wasm::MaxTableElements);
/// this keeps the dispatch out of it. Behaves as std::visit does: every alternative's call must return one
/// type.
/// @param visitor Called with the active alternative.
/// @param variant The variant, as an lvalue or an rvalue.
/// @return What the visitor returned.
template <std::size_t Index = 0, typename Visitor, typename Variant>
constexpr decltype(auto) visit(Visitor&& visitor, Variant&& variant)
{
    constexpr auto Count = std::variant_size_v<std::remove_cvref_t<Variant>>;
    if constexpr (Index + 1 == Count)
        return std::forward<Visitor>(visitor)(std::get<Index>(std::forward<Variant>(variant)));
    else
    {
        if (variant.index() == Index)
            return std::forward<Visitor>(visitor)(std::get<Index>(std::forward<Variant>(variant)));
        return norca::visit<Index + 1>(std::forward<Visitor>(visitor), std::forward<Variant>(variant));
    }
}

/// std::visit over two variants, as the single-variant overload does.
/// @param visitor Called with the active alternative of each.
/// @param first The first variant.
/// @param second The second variant.
/// @return What the visitor returned.
template <typename Visitor, typename First, typename Second>
constexpr decltype(auto) visit(Visitor&& visitor, First&& first, Second&& second)
{
    return norca::visit(
        [&](auto&& left) -> decltype(auto) {
            return norca::visit([&](auto&& right) -> decltype(auto) { return visitor(left, right); },
                                std::forward<Second>(second));
        },
        std::forward<First>(first));
}

} // namespace norca
