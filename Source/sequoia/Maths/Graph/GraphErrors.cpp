////////////////////////////////////////////////////////////////////
//                Copyright Oliver J. Rosten 2023.                //
// Distributed under the GNU GENERAL PUBLIC LICENSE, Version 3.0. //
//    (See accompanying file LICENSE.md or copy at                //
//          https://www.gnu.org/licenses/gpl-3.0.en.html)         //
////////////////////////////////////////////////////////////////////

#include "sequoia/Maths/Graph/GraphErrors.hpp"

#include <format>
#include <string_view>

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
    std::string location_prefix(const edge_indices indices)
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
  std::string node_insertion_position_message(const std::size_t order, const std::size_t pos)
  {
    return std::format("insertion position {} out of range - graph order is {}", pos, order);
  }

  [[nodiscard]]
  std::string node_range_end_message(const std::size_t order, const std::size_t last)
  {
    return std::format("range end {} exceeds graph order {}", last, order);
  }

  [[nodiscard]]
  std::string reversed_node_range_message(const std::size_t first, const std::size_t last)
  {
    return std::format("range start {} exceeds range end {}", first, last);
  }

  [[nodiscard]]
  std::string insertion_before_root_message(const std::size_t order)
  {
    return std::format("insertion position 0 precedes the root - graph order is {}", order);
  }

  [[nodiscard]]
  std::string root_moving_swap_message(const std::size_t i, const std::size_t j)
  {
    return std::format("swap of node {} with node {} moves the root", i, j);
  }

  [[nodiscard]]
  std::string node_ordered_before_root_message(const std::size_t node)
  {
    return std::format("comparator orders node {} before the root", node);
  }

  [[nodiscard]]
  std::string edge_target_index_range_message(const edge_indices edgeIndices,
                                              const std::size_t order,
                                              const std::size_t target)
  {
    return std::format("{}target index {} out of range - graph order is {}",
                       location_prefix(edgeIndices),
                       target,
                       order);
  }

  [[nodiscard]]
  std::string edge_complementary_index_range_message(const edge_indices edgeIndices,
                                                     const std::size_t target,
                                                     const std::size_t numEdges,
                                                     const std::size_t complementaryIndex)
  {
    return std::format("{}complementary index {} out of range - the edge's target, node {}, has {} edge(s)",
                       location_prefix(edgeIndices),
                       complementaryIndex,
                       target,
                       numEdges);
  }

  [[nodiscard]]
  std::string loop_insertion_position_message(const std::size_t node,
                                              const std::size_t sizeAfterFirstInsertion,
                                              const std::size_t pos)
  {
    return std::format("insertion position {} out of range - node {} has {} edge(s) "
                       "once the loop's first half is inserted",
                       pos,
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
  std::string unmatched_edge_message(const edge_indices edgeIndices, const std::size_t target)
  {
    return std::format("{}no other edge of node {} targets node {} with a weight equal to this edge's",
                       location_prefix(edgeIndices),
                       target,
                       edgeIndices.node);
  }

  [[nodiscard]]
  std::string odd_num_loops_message(const std::size_t node, const edge_weighting weighting)
  {
    if(weighting == edge_weighting::weighted)
      return std::format("node {} lists a loop partial edge with no other half of equal weight", node);

    return std::format("odd number of loop partial edges for node {}", node);
  }

  [[nodiscard]]
  std::string self_referential_indices_message(const edge_indices edgeIndices)
  {
    return std::format("{}it names itself", location_prefix(edgeIndices));
  }

  [[nodiscard]]
  std::string mismatched_complementary_index_message(const edge_indices edgeIndices,
                                                     const edge_indices partnerIndices,
                                                     const std::size_t partnerComplementaryIndex)
  {
    return std::format("{}the edge it names, {}, has complementary index {}, not {}",
                       location_prefix(edgeIndices),
                       to_string(partnerIndices),
                       partnerComplementaryIndex,
                       edgeIndices.edge);
  }

  [[nodiscard]]
  std::string mismatched_target_message(const edge_indices edgeIndices,
                                        const edge_indices partnerIndices,
                                        const std::size_t partnerTarget)
  {
    return std::format("{}the edge it names, {}, targets node {}, not {}",
                       location_prefix(edgeIndices),
                       to_string(partnerIndices),
                       partnerTarget,
                       edgeIndices.node);
  }

  [[nodiscard]]
  std::string mismatched_weights_message(const edge_indices edgeIndices, const edge_indices partnerIndices)
  {
    return std::format("{}the edge it names, {}, has another weight",
                       location_prefix(edgeIndices),
                       to_string(partnerIndices));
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
  std::string inconsistent_initialization_message(const std::size_t numNodeWeights,
                                                  const std::size_t numEdgeLists)
  {
    return std::format("{} node weight(s), but {} list(s) of edges",
                       numNodeWeights,
                       numEdgeLists);
  }
}
