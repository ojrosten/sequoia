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

#include <algorithm>
#include <cstddef>
#include <ranges>
#include <stdexcept>
#include <vector>

namespace sequoia::maths
{
  /** \brief A graph whose node operations keep it a tree, rooted at node 0.

      Every node but the root joins the tree as the child of a node already
      in it, and leaves it with its descendants. A node operation that would
      move the root throws std::out_of_range instead.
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
    tree_base(tree_initializer<NodeWeight> tree)
      : base_type{tree, tree_link_direction_constant<TreeLinkDir>{}}
    {}

    template<class... Args>
      requires is_initializable_v<NodeWeight, Args...>
    size_type add_node(const size_type parent, Args&&... args)
    {
      return base_type::add_node_to_tree(tree_link_direction_constant<TreeLinkDir>{}, parent, std::forward<Args>(args)...);
    }

    /** \brief Inserts at `pos` a child of `parent`, as
               `graph_primitive::insert_node` inserts a node, and returns
               `pos`.

        In an empty tree, the node is the root, and `parent` goes unused.

        \throws std::out_of_range if `pos` is 0 and the tree is not empty,
        as well as where `graph_primitive::insert_node` throws one. These
        refusals leave the tree unchanged.
     */
    template<class... Args>
      requires is_initializable_v<NodeWeight, Args...>
    size_type insert_node(const size_type pos, const size_type parent, Args&&... args)
    {
      if((pos == 0) && (this->order() > 0))
        throw std::out_of_range{graph_errors::root_displacement_message()};

      return base_type::insert_node_to_tree(tree_link_direction_constant<TreeLinkDir>{}, pos, parent, std::forward<Args>(args)...);
    }

    /** \brief Removes `node` and its descendants.

        The remaining nodes keep their relative order, and take the indices
        from 0 up. Each keeps its remaining edges, in their order, and,
        where the tree has node weights, its weight. Every edge to such a
        node targets the node's new index. Unless `node` is 0, node 0 is
        still the root.

        \throws std::out_of_range if the tree lacks `node`. A refusal leaves
        the tree unchanged.
     */
    void prune(const size_type node)
    {
      graph_errors::check_node_index_range(this->order(), node);

      const auto isInSubtree{subtree_membership(node, tree_link_direction_constant<link_dir>{})};

      // Highest index first: erasing a node shifts every higher index down
      for(const auto i : std::views::iota(size_type{}, this->order()) | std::views::reverse)
      {
        if(isInSubtree[i])
          this->erase_node(i);
      }
    }

    /** \brief Swaps nodes `i` and `j`, as `graph_primitive::swap_nodes`
               does.

        \throws std::out_of_range if `i` and `j` differ and either is 0, as
        well as where `graph_primitive::swap_nodes` throws one. A refusal
        leaves the tree unchanged.
     */
    constexpr void swap_nodes(const edge_index_type i, const edge_index_type j)
    {
      if((i != j) && ((i == 0) || (j == 0)))
        throw std::out_of_range{graph_errors::root_displacement_message()};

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

        \throws std::out_of_range if node 0 is in the range and `c` orders
        some node of the range before node 0, as well as where
        `graph_primitive::sort_nodes` throws one. A refusal leaves the tree
        unchanged.
     */
    template<class Compare>
      requires base_type::template nodes_sortable_by_v<Compare>
    constexpr void sort_nodes(const edge_index_type first, const edge_index_type last, Compare c)
    {
      if((first == 0) && (last > 0))
      {
        graph_errors::check_node_range_end(this->order(), last);

        const auto ordersBeforeRoot{[&c](const edge_index_type n) { return c(n, edge_index_type{}); }};
        if(std::ranges::any_of(std::views::iota(edge_index_type{1}, last), ordersBeforeRoot))
          throw std::out_of_range{graph_errors::root_displacement_message()};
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
               its descendants.
     */
    template<tree_link_direction Dir>
      requires (Dir != tree_link_direction::backward)
    [[nodiscard]]
    std::vector<bool> subtree_membership(const size_type node, tree_link_direction_constant<Dir>) const
    {
      std::vector<bool> isInSubtree(this->order(), false);
      bool withinSubtree{};

      traverse(depth_first,
               *this,
               ignore_disconnected_t{},
               [node, &isInSubtree, &withinSubtree](const auto n) {
                 if(n == node)
                   withinSubtree = true;

                 isInSubtree[n] = withinSubtree;
               },
               [node, &withinSubtree](const auto n) {
                 if(n == node)
                   withinSubtree = false;
               });

      return isInSubtree;
    }

    [[nodiscard]]
    std::vector<bool> subtree_membership(const size_type node, backward_tree_type) const
    {
      std::vector<bool> isInSubtree(this->order(), false);
      isInSubtree[node] = true;

      for(size_type i{}; i < this->order(); ++i)
      {
        if(!isInSubtree[i])
          mark_if_descendant(i, isInSubtree);
      }

      return isInSubtree;
    }

    /** \brief Walks from `node` towards the root until the walk reaches a
               node that `isInSubtree` marks, or the root; in the first
               case, marks every node of the walk.
     */
    void mark_if_descendant(const size_type node, std::vector<bool>& isInSubtree) const
    {
      if(auto begin{this->cbegin_edges(node)};  begin != this->cend_edges(node))
      {
        const auto target{begin->target_node()};
        if(isInSubtree[target])
        {
          isInSubtree[node] = true;
        }
        else
        {
          mark_if_descendant(target, isInSubtree);
          if(isInSubtree[target])
            isInSubtree[node] = true;
        }
      }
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

  /** \throws std::out_of_range if `adaptor` is at a node its tree lacks. */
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
