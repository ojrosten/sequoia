////////////////////////////////////////////////////////////////////
//                Copyright Oliver J. Rosten 2026.                //
// Distributed under the GNU GENERAL PUBLIC LICENSE, Version 3.0. //
//    (See accompanying file LICENSE.md or copy at                //
//          https://www.gnu.org/licenses/gpl-3.0.en.html)         //
////////////////////////////////////////////////////////////////////

#pragma once

/** \file
    \brief Builders of tree error messages, and checks that refuse the
           node operations that would displace a tree's root

    A tree's root is node 0. A check that refuses throws
    `std::invalid_argument`, holding the message that the check's builder
    makes.
 */

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <ranges>
#include <stdexcept>
#include <string>

namespace sequoia::maths::tree_errors
{
  [[nodiscard]]
  std::string root_displacing_insertion_message(std::size_t order);

  [[nodiscard]]
  std::string root_displacing_swap_message(std::size_t i, std::size_t j);

  [[nodiscard]]
  std::string node_ordered_before_root_message(std::size_t node);

  constexpr void check_insertion_not_displacing_root(const std::size_t order, const std::size_t pos)
  {
    if((pos == 0) && (order > 0))
      throw std::invalid_argument{root_displacing_insertion_message(order)};
  }

  constexpr void check_swap_not_displacing_root(const std::size_t i, const std::size_t j)
  {
    if((i != j) && ((i == 0) || (j == 0)))
      throw std::invalid_argument{root_displacing_swap_message(i, j)};
  }

  /** \brief Throws `std::invalid_argument` if `c` orders any of the nodes 1
             to `last - 1` before node 0.

      The exception's message names the lowest-indexed node that `c`
      orders before node 0.
   */
  template<class Compare>
    requires std::predicate<Compare&, std::size_t&, std::size_t&>
  constexpr void check_no_node_ordered_before_root(const std::size_t last, Compare& c)
  {
    // `iota(std::size_t{1}, last)` would breach `iota_view`'s precondition
    // for `last == 0`, since its `bound` would precede its `value`
    auto nonRootNodes{std::views::iota(std::size_t{}, last) | std::views::drop(1)};

    auto isOrderedBeforeRoot{
      [&c](std::size_t node) {
        std::size_t root{};
        return c(node, root);
      }
    };

    const auto firstOrderedBeforeRoot{std::ranges::find_if(nonRootNodes, isOrderedBeforeRoot)};
    if(firstOrderedBeforeRoot != std::ranges::end(nonRootNodes))
      throw std::invalid_argument{node_ordered_before_root_message(*firstOrderedBeforeRoot)};
  }
}
