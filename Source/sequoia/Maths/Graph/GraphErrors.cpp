////////////////////////////////////////////////////////////////////
//                Copyright Oliver J. Rosten 2023.                //
// Distributed under the GNU GENERAL PUBLIC LICENSE, Version 3.0. //
//    (See accompanying file LICENSE.md or copy at                //
//          https://www.gnu.org/licenses/gpl-3.0.en.html)         //
////////////////////////////////////////////////////////////////////

#include "sequoia/Maths/Graph/GraphErrors.hpp"

#include <format>

namespace sequoia::maths::graph_errors
{
  namespace
  {
    [[nodiscard]]
    std::string to_string(const edge_indices& indices)
    {
      return std::format("edge {} of node {}", indices.edge, indices.node);
    }

    [[nodiscard]]
    std::string error_prefix(const edge_indices indices)
    {
      return std::format("{}: ", to_string(indices));
    }
  }

  [[nodiscard]]
  std::string node_index_range_message(const std::size_t order, const std::size_t node)
  {
    return std::format("node index {} out of range - graph order is {}", node, order);
  }

  [[nodiscard]]
  std::string node_index_range_message(const std::size_t order, const std::size_t node1, const std::size_t node2)
  {
    return std::format("at least one of node indices {} and {} out of range - graph order is {}",
                       node1,
                       node2,
                       order);
  }

  [[nodiscard]]
  std::string node_insertion_index_message(const std::size_t order, const std::size_t pos)
  {
    return std::format("insertion position {} out of range - graph order is {}", pos, order);
  }

  [[nodiscard]]
  std::string edge_target_index_range_message(const edge_indices edgeIndices,
                                              const std::size_t order,
                                              const std::size_t target)
  {
    return std::format("{}target index {} out of range - graph order is {}",
                       error_prefix(edgeIndices),
                       target,
                       order);
  }

  [[nodiscard]]
  std::string edge_complementary_index_range_message(const edge_indices edgeIndices,
                                                     const std::size_t node,
                                                     const std::size_t numEdges,
                                                     const std::size_t index)
  {
    return std::format("{}complementary index {} out of range - node {} has {} edge(s)",
                       error_prefix(edgeIndices),
                       index,
                       node,
                       numEdges);
  }

  [[nodiscard]]
  std::string edge_insertion_index_message(const std::size_t node,
                                           const std::size_t sizeAfterFirstInsertion,
                                           const std::size_t index)
  {
    return std::format("insertion position {} out of range - node {} has {} edge(s) "
                       "once the loop's first half is inserted",
                       index,
                       node,
                       sizeAfterFirstInsertion);
  }

  [[nodiscard]]
  std::string edge_index_range_message(const std::size_t node,
                                       const std::size_t numEdges,
                                       const std::size_t index)
  {
    return std::format("edge index {} out of range - node {} has {} edge(s)",
                       index,
                       node,
                       numEdges);
  }

  [[nodiscard]]
  std::string absent_partner_message(const std::size_t partner, const edge_indices indices)
  {
    return std::format("partner in partition {} not found for {}",
                       partner,
                       to_string(indices));
  }

  [[nodiscard]]
  std::string odd_num_loops_message(const std::size_t nodeIndex)
  {
    return std::format("odd number of loop edges for node {}", nodeIndex);
  }

  [[nodiscard]]
  std::string self_referential_indices_message(const edge_indices edgeIndices)
  {
    return std::format("{}its partner is itself", error_prefix(edgeIndices));
  }

  [[nodiscard]]
  std::string mismatched_complementary_index_message(const edge_indices edgeIndices,
                                                     const edge_indices partner,
                                                     const std::size_t partnerComplementaryIndex)
  {
    return std::format("{}its partner, {}, has complementary index {}, not {}",
                       error_prefix(edgeIndices),
                       to_string(partner),
                       partnerComplementaryIndex,
                       edgeIndices.edge);
  }

  [[nodiscard]]
  std::string mismatched_target_message(const edge_indices edgeIndices,
                                        const edge_indices partner,
                                        const std::size_t partnerTarget)
  {
    return std::format("{}its partner, {}, targets node {}, not {}",
                       error_prefix(edgeIndices),
                       to_string(partner),
                       partnerTarget,
                       edgeIndices.node);
  }

  [[nodiscard]]
  std::string mismatched_weights_message(const edge_indices edgeIndices, const edge_indices partner)
  {
    return std::format("{}its partner, {}, has another weight", error_prefix(edgeIndices), to_string(partner));
  }

  [[nodiscard]]
  std::string absent_reciprocated_partial_edge_message(const partial_edge_counts counts,
                                                       const edge_weighting weighting)
  {
    const bool weighted{weighting == edge_weighting::weighted};
    std::string_view ofEqualWeight{weighted ? " of equal weight" : ""},
                     ofThatWeight{weighted ? " of that weight" : ""};

    if(!counts.from_target)
    {
      if(counts.to_target == 1)
      {
        return std::format("node {}'s edge to node {} has no reciprocal{}",
                           counts.node,
                           counts.target,
                           ofEqualWeight);
      }

      return std::format("node {}'s {} edges{} to node {} have no reciprocal{}",
                         counts.node,
                         counts.to_target,
                         ofEqualWeight,
                         counts.target,
                         ofThatWeight);
    }

    const partial_edge_counts reversed{
      .node{counts.target},
      .target{counts.node},
      .to_target{counts.from_target},
      .from_target{counts.to_target}
    };

    const auto& [node, target, toTarget, fromTarget]{(counts.to_target > counts.from_target) ? counts : reversed};

    return std::format("node {} has {} edges{} to node {}, but node {} has {}{} to node {}",
                       node,
                       toTarget,
                       ofEqualWeight,
                       target,
                       target,
                       fromTarget,
                       ofThatWeight,
                       node);
  }

  [[nodiscard]]
  std::string absent_partner_weight_message(const edge_indices edgeIndices)
  {
    return std::format("{}partner weight not found", error_prefix(edgeIndices));
  }

  [[nodiscard]]
  std::string inconsistent_initialization_message(const std::size_t numNodes,
                                                  const std::size_t edgePartitions)
  {
    return std::format("{} node weight(s), but {} edge partition(s)",
                       numNodes,
                       edgePartitions);
  }
}
