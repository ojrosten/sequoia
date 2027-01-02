////////////////////////////////////////////////////////////////////
//                Copyright Oliver J. Rosten 2026.                //
// Distributed under the GNU GENERAL PUBLIC LICENSE, Version 3.0. //
//    (See accompanying file LICENSE.md or copy at                //
//          https://www.gnu.org/licenses/gpl-3.0.en.html)         //
////////////////////////////////////////////////////////////////////

#pragma once

/** \file
    \brief Utilities for testing that the node sorts of graphs are stable.
 */

#include "Maths/Graph/GraphTestingUtilities.hpp"

#include "sequoia/Core/Numeric/IntegerConversions.hpp"
#include "sequoia/TestFramework/RegularTestCore.hpp"
#include "sequoia/TestFramework/StateTransitionUtilities.hpp"

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <numeric>
#include <string_view>
#include <utility>

namespace sequoia::testing
{
  /** \brief The number of nodes in each graph whose sort is checked for
             stability.

      std::ranges::sort need not be stable. Under libstdc++ of GCC 16 and
      libc++ of LLVM 23, it reorders weights with equal remainders on
      division by `stability_check_equivalence_class_count` when it sorts
      this many weights, starting in ascending order, by those remainders.
   */
  inline constexpr std::size_t stability_check_node_count{64};

  /** \brief The number of classes of equivalent node weights in each check
             of stability.

      Two weights are equivalent if their remainders on division by this
      number are equal.
   */
  inline constexpr std::size_t stability_check_equivalence_class_count{4};

  /** \brief Returns the index of the equivalence class that holds `weight`. */
  [[nodiscard]]
  constexpr std::size_t stability_check_equivalence_class_index_of(std::size_t weight)
  {
    return weight % stability_check_equivalence_class_count;
  }

  using stability_check_weights_type = std::array<std::size_t, stability_check_node_count>;

  /** \brief Returns the weights `0` to `stability_check_node_count - 1`, in
             ascending order.
   */
  [[nodiscard]]
  constexpr stability_check_weights_type ascending_stability_check_weights()
  {
    stability_check_weights_type weights{};
    std::ranges::iota(weights, 0uz);
    return weights;
  }

  /** \brief Returns the weights of `ascending_stability_check_weights()`, in
             ascending order of remainder on division by
             `stability_check_equivalence_class_count`, and of weight where
             the remainders are equal.
   */
  [[nodiscard]]
  constexpr stability_check_weights_type remainder_sorted_stability_check_weights()
  {
    auto remainderThenWeight{
      [](std::size_t weight) { return std::pair{stability_check_equivalence_class_index_of(weight), weight}; }
    };

    auto weights{ascending_stability_check_weights()};
    std::ranges::sort(weights, {}, remainderThenWeight);
    return weights;
  }

  /** \brief Returns a graph with no edges, in which node `i` has weight
             `weights[i]`.
   */
  template<maths::dynamic_network G>
    requires std::same_as<typename G::node_weight_type, std::size_t>
  [[nodiscard]]
  G edgeless_graph_with_node_weights(const stability_check_weights_type& weights)
  {
    G g{};
    for(const std::size_t weight : weights)
    {
      g.add_node(weight);
    }

    return g;
  }

  /** \brief Returns a graph with no edges, in which node `i` has weight
             `weights[i]`.
   */
  template<maths::static_network G>
    requires    std::same_as<typename G::node_weight_type, std::size_t>
             && (G::size() == 0)
             && (G::order() == stability_check_node_count)
  [[nodiscard]]
  constexpr G edgeless_graph_with_node_weights(const stability_check_weights_type& weights)
  {
    G g{};
    std::ranges::copy(weights, g.node_weights().begin());
    return g;
  }

  /** \brief Checks, through `test`, that the node sorts of `G` are stable.

      The check sorts the nodes of an edgeless graph by the remainders of
      their weights on division by
      `stability_check_equivalence_class_count`, and expects nodes with
      equal remainders to keep their order.

      The check sorts by remainders twice: over every node, and over the
      nodes from 1 on. Both sorts reach the same state, since a stable sort
      of every node keeps node 0 first: no weight has a remainder less than
      that of node 0's weight, 0.

      The check also sorts the nodes by weight, and expects the order that
      they had before the sorts by remainders.
   */
  template<maths::network G>
  void check_sort_nodes_is_stable(regular_test& test)
  {
    enum graph_description { ascending_weights = 0, remainder_sorted_weights };

    using transition_graph = transition_checker<G>::transition_graph;

    auto weightOf{
      [](const G& g, std::size_t node) {
        return g.cbegin_node_weights()[numeric::unchecked_conversion_to<std::ptrdiff_t>(node)];
      }
    };

    auto remainderComparatorFor{
      [weightOf](const G& g) {
        return [&g, weightOf](std::size_t i, std::size_t j) {
          return   stability_check_equivalence_class_index_of(weightOf(g, i))
                 < stability_check_equivalence_class_index_of(weightOf(g, j));
        };
      }
    };

    transition_graph trg{
      {
        {  // begin 'graph_description::ascending_weights'
          {
            graph_description::remainder_sorted_weights,
            test.report("Sorting every node keeps the order of the nodes the comparator treats as equivalent"),
            [remainderComparatorFor](G g) -> G {
              g.sort_nodes(remainderComparatorFor(g));
              return g;
            }
          },
          {
            graph_description::remainder_sorted_weights,
            test.report("Sorting the nodes from 1 on keeps the order of the nodes the comparator treats as equivalent"),
            [remainderComparatorFor](G g) -> G {
              using index_type = G::edge_index_type;
              g.sort_nodes(index_type{1},
                           numeric::unchecked_conversion_to<index_type>(g.order()),
                           remainderComparatorFor(g));
              return g;
            }
          }
        }, // end 'graph_description::ascending_weights'
        {  // begin 'graph_description::remainder_sorted_weights'
          {
            graph_description::ascending_weights,
            test.report("Sorting the nodes by weight restores their original order"),
            [weightOf](G g) -> G {
              g.sort_nodes([&g, weightOf](std::size_t i, std::size_t j) { return weightOf(g, i) < weightOf(g, j); });
              return g;
            }
          }
        }  // end 'graph_description::remainder_sorted_weights'
      },
      {
        // 'graph_description::ascending_weights'
        []() -> G { return edgeless_graph_with_node_weights<G>(ascending_stability_check_weights()); },

        // 'graph_description::remainder_sorted_weights'
        []() -> G { return edgeless_graph_with_node_weights<G>(remainder_sorted_stability_check_weights()); }
      }
    };

    auto checkerFn{
      [&test](std::string_view description, const G& obtained, const G& prediction, const G& parent) {
        test.check(equality, description, obtained, prediction);
        test.check_semantics(description, prediction, parent);
      }
    };

    transition_checker<G>::check(test.report(""), trg, checkerFn);
  }
}
