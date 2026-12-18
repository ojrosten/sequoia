////////////////////////////////////////////////////////////////////
//                Copyright Oliver J. Rosten 2026.                //
// Distributed under the GNU GENERAL PUBLIC LICENSE, Version 3.0. //
//    (See accompanying file LICENSE.md or copy at                //
//          https://www.gnu.org/licenses/gpl-3.0.en.html)         //
////////////////////////////////////////////////////////////////////

#pragma once

/** \file
    \brief Builders of tree error messages, and checks that refuse the
           node operations that would move a tree's root

    The checks serve trees, whose root is node 0. A check that refuses
    throws `std::out_of_range`, holding the message that the check's
    builder makes.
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
  std::string root_moving_insertion_message(std::size_t order);

  [[nodiscard]]
  std::string root_moving_swap_message(std::size_t i, std::size_t j);

  [[nodiscard]]
  std::string node_ordered_before_root_message(std::size_t node);

  constexpr void check_insertion_not_moving_root(const std::size_t order, const std::size_t pos)
  {
    if((pos == 0) && (order > 0))
      throw std::out_of_range{root_moving_insertion_message(order)};
  }

  constexpr void check_swap_not_moving_root(const std::size_t i, const std::size_t j)
  {
    if((i != j) && ((i == 0) || (j == 0)))
      throw std::out_of_range{root_moving_swap_message(i, j)};
  }

  /** \brief Throws `std::out_of_range` if `c` orders any of the nodes 1 to
             `last - 1` before node 0.

      The exception's message names the first such node.
   */
  template<class Compare>
    requires std::predicate<Compare&, std::size_t&, std::size_t&>
  constexpr void check_no_node_ordered_before_root(const std::size_t last, Compare& c)
  {
    // iota(1, last) would breach iota_view's precondition for last == 0,
    // since its bound would precede its value
    const auto nonRootNodes{std::views::iota(std::size_t{}, last) | std::views::drop(1)};

    // Non-const lvalues: `c` may take its arguments by non-const reference,
    // as a sort's comparator may
    const auto isOrderedBeforeRoot{
      [&c](std::size_t node) {
        std::size_t root{};
        return c(node, root);
      }
    };

    const auto firstOrderedBeforeRoot{std::ranges::find_if(nonRootNodes, isOrderedBeforeRoot)};
    if(firstOrderedBeforeRoot != std::ranges::end(nonRootNodes))
      throw std::out_of_range{node_ordered_before_root_message(*firstOrderedBeforeRoot)};
  }
}
