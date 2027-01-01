////////////////////////////////////////////////////////////////////
//                Copyright Oliver J. Rosten 2021.                //
// Distributed under the GNU GENERAL PUBLIC LICENSE, Version 3.0. //
//    (See accompanying file LICENSE.md or copy at                //
//          https://www.gnu.org/licenses/gpl-3.0.en.html)         //
////////////////////////////////////////////////////////////////////

#pragma once

/** \file
    \brief Restriction of Dynamic Graphs to Trees 
*/

#include "sequoia/Core/Numeric/IntegerConversions.hpp"
#include "sequoia/Maths/Graph/DynamicGraph.hpp"
#include "sequoia/Maths/Graph/GraphErrors.hpp"
#include "sequoia/Maths/Graph/GraphTraversalFunctions.hpp"
#include "sequoia/Maths/Graph/TreeErrors.hpp"

#include <cstddef>
#include <ranges>
#include <stdexcept>
#include <vector>

namespace sequoia::maths
{
  /** \brief A graph that offers a tree's node operations, and keeps its
             root at node 0.

      Every other node has one parent, and descends from the root. A node
      operation that would displace the root throws instead.
   */
  template
  <
    graph_flavour Flavour,
    tree_link_direction TreeLinkDir,
    class EdgeWeight,
    class NodeWeight,
    class EdgeMetaData,
    class EdgeStorageConfig = bucketed_edge_storage_config,
    class NodeWeightStorage = node_storage<NodeWeight>
  >
    requires ((TreeLinkDir == tree_link_direction::symmetric) || (Flavour == graph_flavour::directed))
    class tree_base : public
      graph_base
      <
        Flavour,
        EdgeWeight,
        NodeWeight,
        EdgeMetaData,
        EdgeStorageConfig,
        NodeWeightStorage
      >
  {
      using base_type =
        graph_base
        <
          Flavour,
          EdgeWeight,
          NodeWeight,
          EdgeMetaData,
          EdgeStorageConfig,
          NodeWeightStorage
        >;
  public:
    using size_type       = base_type::size_type;
    using edge_index_type = base_type::edge_index_type;

    constexpr static tree_link_direction link_dir{TreeLinkDir};

    tree_base() = default;

    tree_base(const tree_base&)            = default;
    tree_base& operator=(const tree_base&) = default;

    // TODO: think about depth-like vs breadth-like initialization
    constexpr tree_base(tree_initializer<NodeWeight> tree)
      : base_type{tree, tree_link_direction_constant<TreeLinkDir>{}}
    {}

    /** \brief Adds a node after the last, as a child of node `parent`, and
               returns the new node's index.

        In an empty tree, the new node is the root, and `parent` goes unused.

        Gives the strong exception guarantee if making an edge throws, and in
        the case below.

        \throws std::out_of_range if the tree is not empty and lacks
        `parent`.
     */
    template<class... Args>
      requires is_initializable_v<NodeWeight, Args...>
    constexpr size_type add_node(const size_type parent, Args&&... args)
    {
      return base_type::add_node_to_tree(tree_link_direction_constant<TreeLinkDir>{}, parent, std::forward<Args>(args)...);
    }

    /** \brief Inserts a node at `pos`, as `graph_primitive::insert_node`
               does, and returns `pos`.

        The new node is a child of the node whose index is `parent` before
        the insertion. In an empty tree, the new node is the root, and
        `parent` goes unused.

        Gives the strong exception guarantee in each case below, and,
        provided that moving a weight does not throw, if making an edge
        throws.

        \throws std::out_of_range if `pos` exceeds `order()`, or if `pos` is
        not 0 and the tree lacks `parent`.

        \throws std::invalid_argument if `pos` is 0 and the tree is not
        empty.
     */
    template<class... Args>
      requires is_initializable_v<NodeWeight, Args...>
    constexpr size_type insert_node(const size_type pos, const size_type parent, Args&&... args)
    {
      tree_errors::check_insertion_not_displacing_root(this->order(), pos);

      return base_type::insert_node_to_tree(tree_link_direction_constant<TreeLinkDir>{}, pos, parent, std::forward<Args>(args)...);
    }

    /** \brief Removes `node` and its descendants.

        The remaining nodes keep their relative order, and take the indices
        from 0 up. Each keeps its remaining edges, in their order, and,
        where the tree has node weights, its weight. Every edge to a
        remaining node targets that node's new index.

        Gives the strong exception guarantee in the case below.

        \throws std::out_of_range if the tree lacks `node`.
     */
    constexpr void prune(const size_type node)
    {
      graph_errors::check_node_index_range(this->order(), node);

      const auto isInSubtree{subtree_membership(node, tree_link_direction_constant<link_dir>{})};

      // Highest index first: erasing a node shifts every higher index down
      for(const size_type i : std::views::iota(size_type{}, this->order()) | std::views::reverse)
      {
        if(isInSubtree[i])
          this->erase_node(i);
      }
    }

    /** \brief Swaps nodes `i` and `j`, as `graph_primitive::swap_nodes`
               does.

        Gives the strong exception guarantee in each case below.

        \throws std::out_of_range if `i`, `j` or both are not less than
        `order()`.

        \throws std::invalid_argument if `i` and `j` are both less than
        `order()`, they differ, and one of them is 0.
     */
    constexpr void swap_nodes(const edge_index_type i, const edge_index_type j)
    {
      graph_errors::check_node_index_range(this->order(), i, j);
      tree_errors::check_swap_not_displacing_root(i, j);

      base_type::swap_nodes(i, j);
    }

    /** \brief Sorts all the nodes, as `sort_nodes(0, order(), c)` does. */
    template<class Compare>
      requires base_type::template nodes_sortable_by_v<Compare>
    constexpr void sort_nodes(Compare c)
    {
      sort_nodes(edge_index_type{}, numeric::unchecked_conversion_to<edge_index_type>(this->order()), std::move(c));
    }

    /** \brief Sorts the nodes `first` to `last - 1`, as
               `graph_primitive::sort_nodes` does.

        Gives the strong exception guarantee if `c` throws, and in each case
        below.

        \throws std::out_of_range if `first < last` and `last` exceeds
        `order()`.

        \throws std::invalid_argument if `last` does not exceed `order()`,
        node 0 is in the range, and `c` orders some node of the range before
        node 0.
     */
    template<class Compare>
      requires base_type::template nodes_sortable_by_v<Compare>
    constexpr void sort_nodes(const edge_index_type first, const edge_index_type last, Compare c)
    {
      if((first == 0) && (last > 0))
      {
        graph_errors::check_node_range_end(this->order(), last);
        tree_errors::check_no_node_ordered_before_root(last, c);
      }

      base_type::sort_nodes(first, last, std::move(c));
    }

    using base_type::swap_edges;
    using base_type::sort_edges;
    using base_type::stable_sort_edges;
  protected:
    ~tree_base() = default;

    tree_base(tree_base&&) noexcept = default;
    tree_base& operator=(tree_base&&) noexcept = default;
  private:
    /** \brief Returns, for each node, whether the node is `node` or one of
               `node`'s descendants.
     */
    template<tree_link_direction Dir>
      requires (Dir != tree_link_direction::backward)
    [[nodiscard]]
    constexpr std::vector<bool> subtree_membership(const size_type node, tree_link_direction_constant<Dir>) const
    {
      std::vector<bool> isInSubtree(this->order(), false);
      bool withinSubtree{};

      traverse(depth_first,
               *this,
               ignore_disconnected_t{},
               [node, &isInSubtree, &withinSubtree](const size_type n) {
                 if(n == node)
                   withinSubtree = true;

                 isInSubtree[n] = withinSubtree;
               },
               [node, &withinSubtree](const size_type n) {
                 if(n == node)
                   withinSubtree = false;
               });

      return isInSubtree;
    }

    [[nodiscard]]
    constexpr std::vector<bool> subtree_membership(const size_type node, backward_tree_type) const
    {
      std::vector<bool> isInSubtree(this->order(), false);
      isInSubtree[node] = true;

      auto markIfParentIsInSubtree{
        [this, &isInSubtree](const size_type n) {
          if(const auto toParent{this->cbegin_edges(n)};
             (toParent != this->cend_edges(n)) && isInSubtree[toParent->target_node()])
          {
            isInSubtree[n] = true;
          }
        }
      };

      // Each link leads to a parent, so the search finishes with a node's
      // parent before it finishes with the node. No link leads from the root,
      // so find_disconnected_t has the search start again, at the first node
      // not yet found, until it has found every node
      traverse(depth_first, *this, find_disconnected_t{}, null_func_obj{}, markIfParentIsInSubtree);

      return isInSubtree;
    }
  };

  template
  <
    tree_link_direction TreeLinkDir,
    class EdgeWeight,
    class NodeWeight,
    class EdgeStorageConfig = bucketed_edge_storage_config,
    class NodeWeightStorage = node_storage<NodeWeight>
  >
  class directed_tree final : public
    tree_base
    <
      graph_flavour::directed,
      TreeLinkDir,
      EdgeWeight,
      NodeWeight,
      null_meta_data,
      EdgeStorageConfig,
      NodeWeightStorage
    >
  {
  public:
    using tree_base<
            graph_flavour::directed,
            TreeLinkDir,
            EdgeWeight,
            NodeWeight,
            null_meta_data,
            EdgeStorageConfig,
            NodeWeightStorage
        >::tree_base;
  };

  template
  <
    tree_link_direction TreeLinkDir,
    class EdgeWeight,
    class NodeWeight,
    class EdgeMetaData      = null_meta_data,
    class EdgeStorageConfig = bucketed_edge_storage_config,
    class NodeWeightStorage = node_storage<NodeWeight>
  >
    requires (TreeLinkDir == tree_link_direction::symmetric)
  class undirected_tree final : public
    tree_base
    <
      graph_flavour::undirected,
      TreeLinkDir,
      EdgeWeight,
      NodeWeight,
      EdgeMetaData,
      EdgeStorageConfig,
      NodeWeightStorage
    >
  {
  public:
    using tree_base<
            graph_flavour::undirected,
            TreeLinkDir,
            EdgeWeight,
            NodeWeight,
            EdgeMetaData,
            EdgeStorageConfig,
            NodeWeightStorage
        >::tree_base;
  };

  template<class Tree>
  class basic_tree_adaptor
  {
  public:
    using value_type = Tree;

    using size_type = Tree::size_type;

    basic_tree_adaptor() = default;

    basic_tree_adaptor(Tree& tree, size_type node)
      : m_pTree{&tree}
      , m_Node{node}
    {};

    [[nodiscard]]
    Tree& tree()
      requires (!std::is_const_v<Tree>)
    {
      if(!m_pTree) throw std::logic_error{"Tree not found"};

      return *m_pTree;
    }

    [[nodiscard]]
    const Tree& tree() const
    {
      if(!m_pTree) throw std::logic_error{"Tree not found"};

      return *m_pTree;
    }

    [[nodiscard]]
    size_type node() const noexcept
    {
      return m_Node;
    }

    [[nodiscard]]
    bool empty() const noexcept
    {
      return m_pTree == nullptr;
    }

    [[nodiscard]]
    explicit operator bool() const noexcept
    {
      return !empty() && (m_Node < m_pTree->order());
    }

    [[nodiscard]]
    friend bool operator==(const basic_tree_adaptor& lhs, const basic_tree_adaptor& rhs) noexcept = default;
  private:
    Tree* m_pTree{};
    size_type m_Node{Tree::npos};
  };

  template<class Tree>
  using tree_adaptor = basic_tree_adaptor<Tree>;

  template<class Tree>
  using const_tree_adaptor = basic_tree_adaptor<const Tree>;

  /** \throws std::out_of_range if `adaptor` is at a node its tree lacks. */
  template<dynamic_tree T>
  [[nodiscard]]
  auto root_weight_iter(const basic_tree_adaptor<T>& adaptor)
  {
    const auto& tree{adaptor.tree()};
    graph_errors::check_node_index_range(tree.order(), adaptor.node());

    return tree.cbegin_node_weights() + numeric::unchecked_conversion_to<std::ptrdiff_t>(adaptor.node());
  }

  /** \throws std::out_of_range if `adaptor` is at a node its tree lacks. */
  template<dynamic_tree T>
  [[nodiscard]]
  const auto& root_weight(const basic_tree_adaptor<T>& adaptor)
  {
    return *root_weight_iter(adaptor);
  }

  /** Gives the strong exception guarantee in the case below.

      \throws std::out_of_range if `adaptor` is at a node its tree lacks.
   */
  template<dynamic_tree T, class Fn>
    requires std::invocable<Fn&, typename T::node_weight_type&>
  std::invoke_result_t<Fn&, typename T::node_weight_type&> mutate_root_weight(basic_tree_adaptor<T>& adaptor, Fn fn)
  {
    return adaptor.tree().mutate_node_weight(root_weight_iter(adaptor), std::move(fn));
  }

  template<std::input_or_output_iterator Iterator, class TreeAdaptor>
  class forest_from_tree_dereference_policy
  {
  public:
    using proxy               = TreeAdaptor;
    using value_type          = proxy;
    using reference           = proxy;
    using tree_reference_type = TreeAdaptor::value_type&;

    constexpr forest_from_tree_dereference_policy() = default;
    constexpr forest_from_tree_dereference_policy(tree_reference_type tree) : m_pTree{&tree} {}
    constexpr forest_from_tree_dereference_policy(const forest_from_tree_dereference_policy&) = default;

    [[nodiscard]]
    constexpr proxy get(Iterator i) const
    {
      return {*m_pTree, i->target_node()};
    }

    [[nodiscard]]
    friend constexpr bool operator==(const forest_from_tree_dereference_policy&, const forest_from_tree_dereference_policy&) noexcept = default;
  protected:
    constexpr forest_from_tree_dereference_policy(forest_from_tree_dereference_policy&&) = default;

    ~forest_from_tree_dereference_policy() = default;

    constexpr forest_from_tree_dereference_policy& operator=(const forest_from_tree_dereference_policy&) = default;
    constexpr forest_from_tree_dereference_policy& operator=(forest_from_tree_dereference_policy&&) = default;
  private:
    using tree_pointer_type = std::remove_reference_t<tree_reference_type>*;

    tree_pointer_type m_pTree{};
  };

  template<std::input_or_output_iterator Iterator, class Adaptor>
  using forest_from_tree_iterator = utilities::iterator<Iterator, forest_from_tree_dereference_policy<Iterator, Adaptor>>;


  template<std::input_or_output_iterator Iterator, class TreeAdaptor>
  class forest_dereference_policy
  {
  public:
    using proxy      = TreeAdaptor;
    using value_type = proxy;
    using reference  = proxy;

    constexpr forest_dereference_policy() = default;
    constexpr forest_dereference_policy(const forest_dereference_policy&) = default;

    [[nodiscard]]
    constexpr static proxy get(Iterator i)
    {
      return {*i, 0};
    }

    [[nodiscard]]
    friend constexpr bool operator==(const forest_dereference_policy&, const forest_dereference_policy&) noexcept = default;
  protected:
    constexpr forest_dereference_policy(forest_dereference_policy&&) = default;

    ~forest_dereference_policy() = default;

    constexpr forest_dereference_policy& operator=(const forest_dereference_policy&) = default;
    constexpr forest_dereference_policy& operator=(forest_dereference_policy&&) = default;
  };

  template<std::input_or_output_iterator Iterator, class Adaptor>
  using forest_iterator = utilities::iterator<Iterator, forest_dereference_policy<Iterator, Adaptor>>;

  /** \brief Returns the subtrees rooted at `node`'s children, as adaptors of
             `tree`.

      \throws std::out_of_range if `tree` lacks `node`.
   */
  template<dynamic_tree T>
    requires (T::link_dir == tree_link_direction::forward)
  [[nodiscard]]
  auto forest_beneath(const T& tree, typename T::size_type node)
  {
    using iterator = forest_from_tree_iterator<typename T::const_edge_iterator, const_tree_adaptor<T>>;

    const auto edges{tree.cedges(node)};
    return std::ranges::subrange{iterator{edges.begin(), tree}, iterator{edges.end(), tree}};
  }

  /** \brief Returns adaptors of `trees`, one per tree, at node 0. */
  template<std::ranges::input_range Trees>
    requires dynamic_tree<std::ranges::range_value_t<Trees>>
  [[nodiscard]]
  auto forest_of(const Trees& trees)
  {
    using iterator = forest_iterator<std::ranges::iterator_t<const Trees>, const_tree_adaptor<std::ranges::range_value_t<Trees>>>;

    return std::ranges::subrange{iterator{std::ranges::begin(trees)}, iterator{std::ranges::end(trees)}};
  }
}
