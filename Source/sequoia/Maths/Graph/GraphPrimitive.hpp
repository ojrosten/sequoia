////////////////////////////////////////////////////////////////////
//                Copyright Oliver J. Rosten 2018.                //
// Distributed under the GNU GENERAL PUBLIC LICENSE, Version 3.0. //
//    (See accompanying file LICENSE.md or copy at                //
//          https://www.gnu.org/licenses/gpl-3.0.en.html)         //
////////////////////////////////////////////////////////////////////

#pragma once

/** \file
    \brief Underlying class for the various different graph flavour.
 */

#include "sequoia/Algorithms/Algorithms.hpp"
#include "sequoia/Maths/Graph/Connectivity.hpp"
#include "sequoia/Maths/Graph/GraphTraits.hpp"
#include "sequoia/Core/Numeric/IntegerConversions.hpp"
#include "sequoia/Core/ContainerUtilities/AssignmentUtilities.hpp"

#include <algorithm>
#include <cstddef>
#include <ranges>
#include <vector>

namespace sequoia
{
  namespace maths
  {
    template<class NodeWeight>
    struct tree_initializer
    {
      NodeWeight node;
      std::initializer_list<tree_initializer> children{};
    };

    template<class NodeWeight>
      requires std::is_empty_v<NodeWeight>
    struct tree_initializer<NodeWeight>
    {
      std::initializer_list<tree_initializer> children{};
    };

    enum class tree_link_direction {symmetric, forward, backward};

    template<tree_link_direction d>
    struct tree_link_direction_constant : std::integral_constant<tree_link_direction, d> {};

    using backward_tree_type = tree_link_direction_constant<tree_link_direction::backward>;

    template<network Connectivity, class Nodes>
    class SEQUOIA_MSVC_EMPTY_BASE_HACK graph_primitive : public Connectivity, public Nodes
    {
    private:
      using node_weight_type = Nodes::weight_type;
    public:
      template<class Compare>
      constexpr static bool nodes_sortable_by_v{
           !heterogeneous_nodes<graph_primitive>
        && merge_sortable<std::ranges::iterator_t<std::vector<typename Connectivity::edge_index_type>>,
                          Compare,
                          std::identity>
      };

      using connectivity_type = Connectivity;
      using nodes_type        = Nodes;
      using edge_init_type    = Connectivity::edge_init_type;
      using edge_index_type   = Connectivity::edge_index_type;
      using size_type         = std::common_type_t<typename Connectivity::size_type, typename Nodes::size_type>;

      using edges_initializer = Connectivity::edges_initializer;

      constexpr graph_primitive() = default;

      /** \brief Builds a graph with the edges that `edges` lists.

          \throws std::out_of_range if `edges` holds an index out of range,
          as the connectivity's constructor from `edges` documents.

          \throws std::logic_error if the edges that `edges` lists are
          inconsistent, as that constructor documents.
       */
      constexpr graph_primitive(edges_initializer edges)
        requires std::is_empty_v<node_weight_type>
        : Connectivity{edges}
        , Nodes{}
      {}

      /** \brief Builds a graph with the edges that `edges` lists, and a
                 value-initialized weight for each node.

          \throws std::out_of_range if `edges` holds an index out of range,
          as the connectivity's constructor from `edges` documents.

          \throws std::logic_error if the edges that `edges` lists are
          inconsistent, as that constructor documents.
       */
      constexpr graph_primitive(edges_initializer edges)
        requires (!std::is_empty_v<node_weight_type> && !heterogeneous_nodes<graph_primitive> && std::is_default_constructible_v<node_weight_type>)
        : Connectivity{edges}
        , Nodes(edges.size())
      {}

      /** \brief Builds a graph with the edges that `edges` lists, and the
                 weights that `nodeWeights` lists, the `i`th for node `i`.

          \throws std::logic_error if `nodeWeights.size()` differs from
          `edges.size()`. The count of node weights is checked first.

          \throws std::out_of_range if `edges` holds an index out of range,
          as the connectivity's constructor from `edges` documents.

          \throws std::logic_error if the edges that `edges` lists are
          inconsistent, as that constructor documents.
       */
      constexpr graph_primitive(edges_initializer edges, std::initializer_list<node_weight_type> nodeWeights)
        requires (!std::is_empty_v<node_weight_type> && !heterogeneous_nodes<graph_primitive>)
        : Connectivity{validate_node_weight_count(edges, nodeWeights.size())}
        , Nodes(nodeWeights)
      {}

      /** \brief Builds a graph with the edges that `edges` lists, and the
                 weights `nodeWeights`, the `i`th for node `i`.

          \throws std::logic_error if the number of `nodeWeights` differs
          from `edges.size()`. The count of node weights is checked first.

          \throws std::out_of_range if `edges` holds an index out of range,
          as the connectivity's constructor from `edges` documents.

          \throws std::logic_error if the edges that `edges` lists are
          inconsistent, as that constructor documents.
       */
      template<class... NodeWeights>
        requires heterogeneous_nodes<graph_primitive>
      constexpr graph_primitive(edges_initializer edges, NodeWeights&&... nodeWeights)
        : Connectivity{validate_node_weight_count(edges, sizeof...(NodeWeights))}
        , Nodes{std::forward<NodeWeights>(nodeWeights)...}
      {}

      template<tree_link_direction dir>
        requires (    !heterogeneous_nodes<graph_primitive>
                   && ((dir == tree_link_direction::symmetric) || is_directed(Connectivity::flavour)))
      constexpr graph_primitive(std::initializer_list<tree_initializer<node_weight_type>> forest, tree_link_direction_constant<dir> tdc)
      {
        for(const auto& tree : forest)
        {
          build_tree(std::numeric_limits<size_type>::max(), tree, tdc);
        }
      }

      template<tree_link_direction dir>
      requires (    !heterogeneous_nodes<graph_primitive>
                 && ((dir == tree_link_direction::symmetric) || is_directed(Connectivity::flavour)))
      constexpr graph_primitive(tree_initializer<node_weight_type> tree, tree_link_direction_constant<dir> tdc)
      {
        build_tree(std::numeric_limits<size_type>::max(), tree, tdc);
      }

      constexpr graph_primitive(const graph_primitive&) = default;

      [[nodiscard]]
      constexpr size_type size() const noexcept
      {
        return connectivity_type::size();
      }

      /** \brief Swaps nodes `i` and `j`, each with its edges and, where the
                 graph has node weights, its weight.

          Every edge that targeted `i` targets `j`, and every edge that
          targeted `j` targets `i`.

          Gives the strong exception guarantee in the case below.

          \throws std::out_of_range if `i`, `j` or both are not less than
          `order()`.
       */
      constexpr void swap_nodes(edge_index_type i, edge_index_type j)
      {
        if constexpr(!std::is_empty_v<node_weight_type>)
        {
          Nodes::swap_nodes(i, j);
        }

        Connectivity::swap_nodes(i, j);
      }

      /** \brief Sorts all the nodes, as `sort_nodes(0, order(), c)` does. */
      template<class Compare>
        requires nodes_sortable_by_v<Compare>
      constexpr void sort_nodes(Compare c)
      {
        sort_nodes(edge_index_type{},
                   numeric::unchecked_conversion_to<edge_index_type>(Connectivity::order()),
                   std::move(c));
      }

      /** \brief Sorts the nodes `first` to `last - 1` with `c`, which
                 compares two nodes given their indices.

          Every call of `c` precedes any change to the graph, so `c` reads
          the graph as it was. Nodes which `c` treats as equivalent keep their
          relative order. Each node keeps its weight and its edges, the edges
          in their order.

          \pre `c` is a strict weak ordering on the indices `first` to `last - 1`,
               and does not modify the graph.

          Gives the strong exception guarantee if `c` throws, and in the case
          below.

          \throws std::out_of_range if `first < last` and `last` exceeds
          `order()`.
       */
      template<class Compare>
        requires nodes_sortable_by_v<Compare>
      constexpr void sort_nodes(const edge_index_type first, const edge_index_type last, Compare c)
      {
        if(last <= first)
          return;

        graph_errors::check_node_range_end(Connectivity::order(), last);

        const auto sortedNodes{
          [first, last, &c]() {
            auto nodes{std::views::iota(first, last) | std::ranges::to<std::vector>()};
            sequoia::stable_sort(nodes, std::move(c));
            return nodes;
          }()
        };

        auto destinations{
          [this, first, &sortedNodes]() {
            const auto nodeCount{numeric::unchecked_conversion_to<edge_index_type>(Connectivity::order())};
            auto nodeDestinations{std::views::iota(edge_index_type{}, nodeCount) | std::ranges::to<std::vector>()};
            for(const auto [destination, node] : std::views::zip(std::views::iota(first), sortedNodes))
            {
              nodeDestinations[node] = destination;
            }

            return nodeDestinations;
          }()
        };

        Connectivity::permute_nodes(destinations);
        if constexpr(!std::is_empty_v<node_weight_type>)
        {
          Nodes::permute_nodes(std::move(destinations));
        }
      }

      //===============================equality (not isomorphism) operators================================//

      [[nodiscard]]
      friend constexpr bool operator==(const graph_primitive&, const graph_primitive&) noexcept = default;
    protected:
      // Constructors with allocators

      template<class N>
      constexpr static bool enable_node_allocation_v{!heterogeneous_nodes<graph_primitive> && !std::is_empty_v<N>};

      constexpr static bool copy_constructible_v{
        std::is_copy_constructible_v<typename Connectivity::edge_type> && is_deep_copy_constructible_v<node_weight_type>
      };

      template
      <
        alloc EdgeAllocator,
        alloc NodeAllocator
      >
        requires enable_node_allocation_v<node_weight_type>
      constexpr graph_primitive(const EdgeAllocator& edgeAlloc, const NodeAllocator& nodeAlloc)
       
        : Connectivity(edgeAlloc)
        , Nodes(nodeAlloc)
      {}

      template
      <
        alloc EdgeAllocator,
        alloc EdgePartitionsAllocator,
        alloc NodeAllocator
      >
        requires (enable_node_allocation_v<node_weight_type>)
      constexpr graph_primitive(const EdgeAllocator& edgeAlloc,
                                const EdgePartitionsAllocator& edgePartitionsAlloc,
                                const NodeAllocator& nodeAlloc)
        : Connectivity(edgeAlloc, edgePartitionsAlloc)
        , Nodes(nodeAlloc)
      {}

      template<alloc EdgeAllocator>
        requires (!enable_node_allocation_v<node_weight_type>)
      constexpr graph_primitive(const EdgeAllocator& edgeAlloc)
        : Connectivity(edgeAlloc)
      {}

      template
      <
        alloc EdgeAllocator,
        alloc EdgePartitionsAllocator
      >
        requires(!enable_node_allocation_v<node_weight_type>)
      constexpr graph_primitive(const EdgeAllocator& edgeAlloc, const EdgePartitionsAllocator& edgePartitionsAlloc)
        : Connectivity(edgeAlloc, edgePartitionsAlloc)
      {}

      /** \brief Builds the graph that the constructor from `edges` and
                 `nodeWeights` alone builds, with the allocators given.

          \throws std::logic_error if `nodeWeights.size()` differs
          from `edges.size()`. The count of node weights is checked first.

          \throws std::out_of_range if `edges` holds an index out of range,
          as the connectivity's constructor from `edges` documents.

          \throws std::logic_error if the edges that `edges` lists are
          inconsistent, as that constructor documents.
       */
      template
      <
        alloc EdgeAllocator,
        alloc NodeAllocator
      >
        requires enable_node_allocation_v<node_weight_type>
      constexpr graph_primitive(edges_initializer edges, const EdgeAllocator& edgeAlloc, std::initializer_list<node_weight_type> nodeWeights, const NodeAllocator& nodeAlloc)
        : Connectivity{validate_node_weight_count(edges, nodeWeights.size()), edgeAlloc}
        , Nodes(nodeWeights, nodeAlloc)
      {}

      /** \brief Builds the graph that the constructor from `edges` and
                 `nodeWeights` alone builds, with the allocators given.

          \throws std::logic_error if `nodeWeights.size()` differs
          from `edges.size()`. The count of node weights is checked first.

          \throws std::out_of_range if `edges` holds an index out of range,
          as the connectivity's constructor from `edges` documents.

          \throws std::logic_error if the edges that `edges` lists are
          inconsistent, as that constructor documents.
       */
      template
      <
        alloc EdgeAllocator,
        alloc EdgePartitionsAllocator,
        alloc NodeAllocator
      >
        requires enable_node_allocation_v<node_weight_type>
      constexpr graph_primitive(edges_initializer edges,
                                const EdgeAllocator& edgeAlloc,
                                const EdgePartitionsAllocator& edgePartitionsAlloc,
                                std::initializer_list<node_weight_type> nodeWeights,
                                const NodeAllocator& nodeAlloc)
        : Connectivity{validate_node_weight_count(edges, nodeWeights.size()), edgeAlloc, edgePartitionsAlloc}
        , Nodes(nodeWeights, nodeAlloc)
      {}

      /** \brief Builds the graph that the constructor from `edges` and
                 `nodeWeights` alone builds, with the allocators given.

          \throws std::logic_error if the number of `nodeWeights` differs
          from `edges.size()`. The count of node weights is checked first.

          \throws std::out_of_range if `edges` holds an index out of range,
          as the connectivity's constructor from `edges` documents.

          \throws std::logic_error if the edges that `edges` lists are
          inconsistent, as that constructor documents.
       */
      template
      <
        alloc EdgeAllocator,
        alloc EdgePartitionsAllocator,
        class... NodeWeights
      >
        requires heterogeneous_nodes<graph_primitive>
      constexpr graph_primitive(edges_initializer edges,
                                const EdgeAllocator& edgeAlloc,
                                const EdgePartitionsAllocator& edgePartitionsAlloc,
                                NodeWeights&&... nodeWeights)
        : Connectivity{validate_node_weight_count(edges, sizeof...(NodeWeights)), edgeAlloc, edgePartitionsAlloc}
        , Nodes{std::forward<NodeWeights>(nodeWeights)...}
      {}

      template
      <
        alloc EdgeAllocator,
        alloc NodeAllocator
      >
        requires enable_node_allocation_v<node_weight_type>
      constexpr graph_primitive(edges_initializer edges, const EdgeAllocator& edgeAlloc, const NodeAllocator& nodeAlloc)
        : Connectivity{edges, edgeAlloc}
        , Nodes(edges.size(), nodeAlloc)
      {}

      template
      <
        alloc EdgeAllocator,
        alloc EdgePartitionsAllocator,
        alloc NodeAllocator
      >
        requires enable_node_allocation_v<node_weight_type>
      constexpr graph_primitive(edges_initializer edges,
                                const EdgeAllocator& edgeAlloc,
                                const EdgePartitionsAllocator& edgePartitionsAlloc,
                                const NodeAllocator& nodeAlloc)
        : Connectivity{edges, edgeAlloc, edgePartitionsAlloc}
        , Nodes(edges.size(), nodeAlloc)
      {}

      template
      <
        alloc EdgeAllocator,
        alloc EdgePartitionsAllocator
      >
        requires (!enable_node_allocation_v<node_weight_type>)
      constexpr graph_primitive(edges_initializer edges,
                                const EdgeAllocator& edgeAlloc,
                                const EdgePartitionsAllocator& edgePartitionsAlloc)
        : Connectivity{edges, edgeAlloc, edgePartitionsAlloc}
        , Nodes{}
      {}

      template<alloc EdgeAllocator>
        requires (!enable_node_allocation_v<node_weight_type>)
      constexpr graph_primitive(edges_initializer edges, const EdgeAllocator& edgeAlloc)
        : Connectivity{edges, edgeAlloc}
        , Nodes{}
      {}

      // Copy-like constructors with allocators

      template
      <
        alloc EdgeAllocator,
        alloc EdgePartitionsAllocator,
        alloc NodeAllocator
      >
        requires enable_node_allocation_v<node_weight_type>
      constexpr graph_primitive(const graph_primitive& in,
                                const EdgeAllocator& edgeAlloc,
                                const EdgePartitionsAllocator& edgePartitionsAlloc,
                                const NodeAllocator& nodeAlloc)
        : Connectivity{static_cast<const Connectivity&>(in), edgeAlloc, edgePartitionsAlloc}
        , Nodes(static_cast<const Nodes&>(in), nodeAlloc)
      {}

      template
      <
        alloc EdgeAllocator,
        alloc NodeAllocator
      >
        requires enable_node_allocation_v<node_weight_type>
      constexpr graph_primitive(const graph_primitive& in, const EdgeAllocator& edgeAlloc, const NodeAllocator& nodeAlloc)
        : Connectivity{static_cast<const Connectivity&>(in), edgeAlloc}
        , Nodes(static_cast<const Nodes&>(in), nodeAlloc)
      {}

      template
      <
        alloc EdgeAllocator,
        alloc EdgePartitionsAllocator
      >
        requires (!enable_node_allocation_v<node_weight_type>)
      constexpr graph_primitive(const graph_primitive& in,
                                const EdgeAllocator& edgeAlloc,
                                const EdgePartitionsAllocator& edgePartitionsAlloc)
        : Connectivity{static_cast<const Connectivity&>(in), edgeAlloc, edgePartitionsAlloc}
        , Nodes(static_cast<const Nodes&>(in))
      {}

      template<alloc EdgeAllocator>
        requires (!enable_node_allocation_v<node_weight_type>)
      constexpr graph_primitive(const graph_primitive& in, const EdgeAllocator& edgeAlloc)
        : Connectivity{static_cast<const Connectivity&>(in), edgeAlloc}
        , Nodes(static_cast<const Nodes&>(in))
      {}

      constexpr graph_primitive(graph_primitive&&) noexcept = default;

      // Move-like constructors with allocators

      template
      <
        alloc EdgeAllocator,
        alloc EdgePartitionsAllocator,
        alloc NodeAllocator
      >
        requires enable_node_allocation_v<node_weight_type>
      constexpr graph_primitive(graph_primitive&& in,
                                const EdgeAllocator& edgeAlloc,
                                const EdgePartitionsAllocator& edgePartitionsAlloc,
                                const NodeAllocator& nodeAlloc)
        : Connectivity{static_cast<Connectivity&&>(in), edgeAlloc, edgePartitionsAlloc}
        , Nodes(static_cast<Nodes&&>(in), nodeAlloc)
      {}

      template
      <
        alloc EdgeAllocator,
        alloc NodeAllocator
      >
        requires enable_node_allocation_v<node_weight_type>
      constexpr graph_primitive(graph_primitive&& in, const EdgeAllocator& edgeAlloc, const NodeAllocator& nodeAlloc)
        : Connectivity{static_cast<Connectivity&&>(in), edgeAlloc}
        , Nodes(static_cast<Nodes&&>(in), nodeAlloc)
      {}

      template
      <
        alloc EdgeAllocator,
        alloc EdgePartitionsAllocator,
        alloc NodeAllocator
      >
        requires (!enable_node_allocation_v<node_weight_type>)
      constexpr graph_primitive(graph_primitive&& in,
                                const EdgeAllocator& edgeAlloc,
                                const EdgePartitionsAllocator& edgePartitionsAlloc)
        : Connectivity{static_cast<Connectivity&&>(in), edgeAlloc, edgePartitionsAlloc}
        , Nodes(static_cast<Nodes&&>(in))
      {}

      template
      <
        alloc EdgeAllocator,
        alloc NodeAllocator
      >
        requires (!enable_node_allocation_v<node_weight_type>)
      constexpr graph_primitive(graph_primitive&& in, const EdgeAllocator& edgeAlloc)
        : Connectivity{static_cast<Connectivity&&>(in), edgeAlloc}
        , Nodes(static_cast<Nodes&&>(in))
      {}

      ~graph_primitive() = default;

      constexpr graph_primitive& operator=(graph_primitive&&) noexcept = default;

      constexpr graph_primitive& operator=(const graph_primitive&) = default;

      void swap(graph_primitive& rhs)
        noexcept(noexcept(this->Connectivity::swap(rhs)) && noexcept(this->Nodes::swap(rhs)))
      {
        Connectivity::swap(rhs);
        Nodes::swap(rhs);
      }

      void reserve_nodes(const size_type size)
      {
        if constexpr(!std::is_empty_v<node_weight_type>)
        {
          Nodes::reserve(size);
        }

        Connectivity::reserve_nodes(size);
      }

      [[nodiscard]]
      size_type node_capacity() const noexcept
      {
        if constexpr(!std::is_empty_v<node_weight_type>)
        {
          return std::ranges::min(Connectivity::node_capacity(), Nodes::capacity());
        }
        else
        {
          return Connectivity::node_capacity();
        }
      }

      void shrink_to_fit()
      {
        if constexpr(!std::is_empty_v<node_weight_type>)
        {
          Nodes::shrink_to_fit();
        }

        Connectivity::shrink_to_fit();
      }

      template<class... Args>
      constexpr size_type add_node(Args&&... args)
      {
        return insert_node(this->order(), std::forward<Args>(args)...);
      }

      /** \brief Inserts a node at `pos`, and returns `pos`.

          Where the graph has node weights, `args` make the node's weight.
          Each node whose index was at least `pos` moves up one index, with
          its edges and, where the graph has node weights, its weight. Every
          edge to such a node targets the node's new index.

          Gives the strong exception guarantee in the case below.

          \throws std::out_of_range if `pos` exceeds `order()`.
       */
      template<class... Args>
      constexpr size_type insert_node(const size_type pos, Args&&... args)
      {
        graph_errors::check_node_insertion_position(this->order(), pos);

        insertion_sentinel sentinel{*this, pos};
        insert_node_weight(pos, std::forward<Args>(args)...);

        return Connectivity::insert_node(pos);
      }

      /** \brief Erases `node`, with every edge to or from it and, where the
                 graph has node weights, its weight.

          Each node whose index exceeded `node` moves down one index, with
          its remaining edges and, where the graph has node weights, its
          weight. Every edge to such a node targets the node's new index. The
          remaining edges of each node keep their order.

          Gives the strong exception guarantee in the case below.

          \throws std::out_of_range if `node` is not less than `order()`.
       */
      constexpr void erase_node(const size_type node)
      {
        Connectivity::erase_node(node);
        if constexpr (!std::is_empty_v<node_weight_type>)
          Nodes::erase_node(this->cbegin_node_weights() + numeric::unchecked_conversion_to<std::ptrdiff_t>(node));
      }

      void clear() noexcept
      {
        if constexpr (!std::is_empty_v<node_weight_type>) Nodes::clear();
        Connectivity::clear();
      }

      template<tree_link_direction dir, class... Args>
      constexpr size_type insert_node_to_tree(tree_link_direction_constant<dir>,
                                              size_type pos,
                                              size_type parent,
                                              Args&&... args)
      {
        if(this->order() == 0)
          return insert_node(pos, std::forward<Args>(args)...);

        graph_errors::check_node_index_range(this->order(), parent);

        const auto n{insert_node(pos, std::forward<Args>(args)...)};
        const auto parentAfterInsertion{(parent < pos) ? parent : parent + 1};
        const auto lastJoinSource{(dir == tree_link_direction::backward) ? n : parentAfterInsertion};
        unjoined_node_sentinel sentinel{*this, n, lastJoinSource};

        if constexpr((dir != tree_link_direction::forward) && is_directed(Connectivity::flavour))
        {
          Connectivity::join(n, parentAfterInsertion);
        }

        if constexpr(dir != tree_link_direction::backward)
        {
          Connectivity::join(parentAfterInsertion, n);
        }

        return n;
      }

      template<tree_link_direction dir, class... Args>
      constexpr size_type add_node_to_tree(tree_link_direction_constant<dir> tldc, size_type parent, Args&&... args)
      {
        return insert_node_to_tree(tldc, this->order(), parent, std::forward<Args>(args)...);
      }
    private:
      class [[nodiscard]] insertion_sentinel
      {
      public:
        constexpr insertion_sentinel(graph_primitive& g, size_type index)
          : m_Graph{g}
          , m_NodeIndex{index}
        {}

        insertion_sentinel(const insertion_sentinel&)            = delete;
        insertion_sentinel& operator=(const insertion_sentinel&) = delete;

        constexpr ~insertion_sentinel()
        {
          if constexpr(!std::is_empty_v<node_weight_type>)
          {
            if(static_cast<Nodes&>(m_Graph).size() > static_cast<Connectivity&>(m_Graph).order())
              m_Graph.remove_excess_node(m_NodeIndex);
          }
        }
      private:
        graph_primitive& m_Graph;
        size_type m_NodeIndex{};
      };

      friend insertion_sentinel;

      /** \brief A guard that undoes an insertion into a tree where joining the
                 new node to its parent fails.

          On destruction, the guard erases `node`, unless the number of edges
          from `lastJoinSource` has changed since construction.
       */
      class [[nodiscard]] unjoined_node_sentinel
      {
      public:
        constexpr unjoined_node_sentinel(graph_primitive& g, const size_type node, const size_type lastJoinSource)
          : m_Graph{g}
          , m_Node{node}
          , m_LastJoinSource{lastJoinSource}
          , m_InitialNumEdges{std::ranges::size(g.cedges(lastJoinSource))}
        {}

        unjoined_node_sentinel(const unjoined_node_sentinel&)            = delete;
        unjoined_node_sentinel& operator=(const unjoined_node_sentinel&) = delete;

        constexpr ~unjoined_node_sentinel()
        {
          if(std::ranges::size(m_Graph.cedges(m_LastJoinSource)) == m_InitialNumEdges)
            m_Graph.erase_node(m_Node);
        }
      private:
        graph_primitive& m_Graph;
        size_type m_Node{}, m_LastJoinSource{};
        std::size_t m_InitialNumEdges{};
      };

      [[nodiscard]]
      constexpr static const edges_initializer& validate_node_weight_count(const edges_initializer& edges,
                                                                           const std::size_t numNodeWeights)
      {
        if(numNodeWeights != edges.size())
        {
          throw std::logic_error{
            graph_errors::inconsistent_initialization_message(numNodeWeights, edges.size())
          };
        }

        return edges;
      }

      template<tree_link_direction dir>
        requires (!heterogeneous_nodes<graph_primitive> && !std::is_empty_v<node_weight_type>)
      constexpr void build_tree(size_type root, tree_initializer<node_weight_type> tree, tree_link_direction_constant<dir> tdc)
      {
        if(root >= Connectivity::order()) root = add_node(tree.node);

        for(const auto& child : tree.children)
        {
          const auto n{add_node_to_tree(tdc, root, child.node)};
          build_tree(n, child, tdc);
        }
      }

      template<tree_link_direction dir>
        requires (!heterogeneous_nodes<graph_primitive> && std::is_empty_v<node_weight_type>)
      constexpr void build_tree(size_type root, tree_initializer<node_weight_type> tree, tree_link_direction_constant<dir> tdc)
      {
        if(root >= Connectivity::order()) root = add_node();

        for(const auto& child : tree.children)
        {
          const auto n{add_node_to_tree(tdc, root)};
          build_tree(n, child, tdc);
        }
      }

      template<class... Args>
      constexpr void insert_node_weight(const size_type node, Args&&... args)
      {
        if constexpr (!std::is_empty_v<node_weight_type>)
        {
          Nodes::insert_node(this->cbegin_node_weights() + numeric::unchecked_conversion_to<std::ptrdiff_t>(node),
                             std::forward<Args>(args)...);
        }
      }

      void remove_excess_node(size_type index)
      {
        if(!std::is_empty_v<node_weight_type>)
        {
          Nodes::erase_node(this->cbegin_node_weights() + numeric::unchecked_conversion_to<std::ptrdiff_t>(index));
        }
      }
    };
  }
}
