////////////////////////////////////////////////////////////////////
//                Copyright Oliver J. Rosten 2023.                //
// Distributed under the GNU GENERAL PUBLIC LICENSE, Version 3.0. //
//    (See accompanying file LICENSE.md or copy at                //
//          https://www.gnu.org/licenses/gpl-3.0.en.html)         //
////////////////////////////////////////////////////////////////////

#pragma once

/** \file
    \brief Builders of graph error messages, and checks of indices and
           positions

    A check that refuses throws `std::out_of_range`, holding the message
    that the check's builder makes.
 */

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <ranges>
#include <string>
#include <stdexcept>

namespace sequoia::maths::graph_errors
{
  struct edge_indices
  {
    std::size_t node{}, edge{};
  };

  /** \brief The numbers of partial edges from `node` to `target`, and from `target` back to `node`. */
  struct partial_edge_counts
  {
    std::size_t node{}, target{}, to_target{}, from_target{};
  };

  enum class edge_weighting { unweighted, weighted };

  [[nodiscard]]
  std::string node_index_range_message(std::size_t order, std::size_t node);

  [[nodiscard]]
  std::string node_insertion_position_message(std::size_t order, std::size_t pos);

  [[nodiscard]]
  std::string node_range_end_message(std::size_t order, std::size_t last);

  [[nodiscard]]
  std::string reversed_node_range_message(std::size_t first, std::size_t last);

  [[nodiscard]]
  std::string insertion_before_root_message(std::size_t order);

  [[nodiscard]]
  std::string root_moving_swap_message(std::size_t i, std::size_t j);

  [[nodiscard]]
  std::string node_ordered_before_root_message(std::size_t node);

  [[nodiscard]]
  std::string edge_target_index_range_message(edge_indices edgeIndices, std::size_t order, std::size_t target);

  [[nodiscard]]
  std::string edge_complementary_index_range_message(edge_indices edgeIndices,
                                                     std::size_t target,
                                                     std::size_t numEdges,
                                                     std::size_t complementaryIndex);

  [[nodiscard]]
  std::string loop_insertion_position_message(std::size_t node, std::size_t sizeAfterFirstInsertion, std::size_t pos);

  [[nodiscard]]
  std::string edge_index_range_message(std::size_t node, std::size_t numEdges, std::size_t index);

  [[nodiscard]]
  std::string unmatched_edge_message(edge_indices edgeIndices, std::size_t target);

  [[nodiscard]]
  std::string odd_num_loops_message(std::size_t node, edge_weighting weighting);

  [[nodiscard]]
  std::string self_referential_indices_message(edge_indices edgeIndices);

  [[nodiscard]]
  std::string mismatched_complementary_index_message(edge_indices edgeIndices,
                                                     edge_indices partnerIndices,
                                                     std::size_t partnerComplementaryIndex);

  [[nodiscard]]
  std::string mismatched_target_message(edge_indices edgeIndices,
                                        edge_indices partnerIndices,
                                        std::size_t partnerTarget);

  [[nodiscard]]
  std::string mismatched_weights_message(edge_indices edgeIndices, edge_indices partnerIndices);

  /** \pre `counts.to_target` is non-zero and differs from
           `counts.from_target`
   */
  [[nodiscard]]
  std::string absent_reciprocated_partial_edge_message(partial_edge_counts counts, edge_weighting weighting);

  [[nodiscard]]
  std::string inconsistent_initialization_message(std::size_t numNodeWeights, std::size_t numEdgeLists);

  constexpr void check_node_index_range(const std::size_t order, const std::size_t node)
  {
    if(node >= order)
      throw std::out_of_range{node_index_range_message(order, node)};
  }

  constexpr void check_node_index_range(const std::size_t order, const std::size_t node1, const std::size_t node2)
  {
    check_node_index_range(order, node1);
    check_node_index_range(order, node2);
  }

  constexpr void check_node_insertion_position(const std::size_t order, const std::size_t pos)
  {
    if(pos > order)
      throw std::out_of_range{node_insertion_position_message(order, pos)};
  }

  constexpr void check_node_range_end(const std::size_t order, const std::size_t last)
  {
    if(last > order)
      throw std::out_of_range{node_range_end_message(order, last)};
  }

  constexpr void check_node_range_not_reversed(const std::size_t first, const std::size_t last)
  {
    if(first > last)
      throw std::out_of_range{reversed_node_range_message(first, last)};
  }

  constexpr void check_insertion_not_before_root(const std::size_t order, const std::size_t pos)
  {
    if((pos == 0) && (order > 0))
      throw std::out_of_range{insertion_before_root_message(order)};
  }

  constexpr void check_swap_not_moving_root(const std::size_t i, const std::size_t j)
  {
    if((i != j) && ((i == 0) || (j == 0)))
      throw std::out_of_range{root_moving_swap_message(i, j)};
  }

  /** \brief Throws if `c` orders any of the nodes 1 to `last - 1` before
             node 0.
   */
  template<class Compare>
    requires std::predicate<Compare&, std::size_t, std::size_t>
  constexpr void check_no_node_ordered_before_root(const std::size_t last, Compare& c)
  {
    const auto nonRootNodes{std::views::iota(std::size_t{}, last) | std::views::drop(1)};
    const auto isOrderedBeforeRoot{[&c](const std::size_t node) { return c(node, std::size_t{}); }};

    const auto firstOrderedBeforeRoot{std::ranges::find_if(nonRootNodes, isOrderedBeforeRoot)};
    if(firstOrderedBeforeRoot != std::ranges::end(nonRootNodes))
      throw std::out_of_range{node_ordered_before_root_message(*firstOrderedBeforeRoot)};
  }

  constexpr void check_edge_target_index_range(const edge_indices edgeIndices,
                                               const std::size_t order,
                                               const std::size_t target)
  {
    if(target >= order)
      throw std::out_of_range{edge_target_index_range_message(edgeIndices, order, target)};
  }

  constexpr void check_edge_complementary_index_range(const edge_indices edgeIndices,
                                                      const std::size_t target,
                                                      const std::size_t numEdges,
                                                      const std::size_t complementaryIndex)
  {
    if(complementaryIndex >= numEdges)
    {
      throw std::out_of_range{
        edge_complementary_index_range_message(edgeIndices, target, numEdges, complementaryIndex)
      };
    }
  }

  constexpr void check_loop_insertion_position(const std::size_t node,
                                              const std::size_t sizeAfterFirstInsertion,
                                              const std::size_t pos)
  {
    if(pos > sizeAfterFirstInsertion)
      throw std::out_of_range{loop_insertion_position_message(node, sizeAfterFirstInsertion, pos)};
  }

  constexpr void check_edge_index_range(const std::size_t node,
                                        const std::size_t numEdges,
                                        const std::size_t i,
                                        const std::size_t j)
  {
    auto check{
      [node, numEdges](const std::size_t index){
        if(index >= numEdges)
          throw std::out_of_range{edge_index_range_message(node, numEdges, index)};
      }
    };

    check(i);
    check(j);
  }
}
