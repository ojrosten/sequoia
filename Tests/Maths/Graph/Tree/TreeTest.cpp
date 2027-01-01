////////////////////////////////////////////////////////////////////
//                Copyright Oliver J. Rosten 2021.                //
// Distributed under the GNU GENERAL PUBLIC LICENSE, Version 3.0. //
//    (See accompanying file LICENSE.md or copy at                //
//          https://www.gnu.org/licenses/gpl-3.0.en.html)         //
////////////////////////////////////////////////////////////////////

#include "TreeTest.hpp"

#include "Maths/Graph/GraphRefusalTestingUtilities.hpp"
#include "Maths/Graph/GraphSortStabilityTestingUtilities.hpp"

#include "sequoia/Maths/Graph/DynamicTree.hpp"
#include "sequoia/Maths/Graph/TreeErrors.hpp"
#include "sequoia/TestFramework/ExceptionSafetyTestUtilities.hpp"
#include "sequoia/TestFramework/StateTransitionUtilities.hpp"

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <format>
#include <functional>
#include <iterator>
#include <ranges>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace sequoia::testing
{
  using namespace maths;

  namespace
  {
    template<class Tree>
    inline constexpr bool forest_beneath_callable_v{
      requires(const Tree& tree) { forest_beneath(tree, 0); }
    };

    /** \brief Orders node 0 first, and the other nodes by descending index. */
    inline constexpr auto root_first_then_descending_index{
      [](std::size_t i, std::size_t j) { return (i == 0) ? (j != 0) : ((j != 0) && (i > j)); }
    };

    /** \brief Orders node 2 before every other node, and treats the others
               as equivalent.
     */
    inline constexpr auto node_2_first{
      [](std::size_t i, std::size_t j) { return (i == 2) && (j != 2); }
    };

    /** \brief Treats node 0 and the odd nodes as equivalent, and orders them
               before the even nodes other than 0.
     */
    inline constexpr auto root_and_odd_nodes_first{
      [](std::size_t i, std::size_t j) {
        auto isOtherEven{[](std::size_t n) { return (n != 0) && (n % 2 == 0); }};
        return !isOtherEven(i) && isOtherEven(j);
      }
    };

    /** \brief Returns a tree whose root has weight 0, with a child for each
               of `childWeights`, in order.
     */
    template<maths::dynamic_tree Tree>
    [[nodiscard]]
    Tree star_tree(const std::vector<int>& childWeights)
    {
      Tree tree{{0}};
      for(const int weight : childWeights)
      {
        tree.add_node(0, weight);
      }

      return tree;
    }

    /** \brief Returns the weights `1` to `stability_check_node_count - 1`,
               in ascending order, so that, in the tree that `star_tree`
               builds from them, each node's weight is its index.

        Under libstdc++ of GCC 16 and libc++ of LLVM 23, std::ranges::sort
        reorders some nodes that `root_and_odd_nodes_first` treats as
        equivalent when it sorts `stability_check_node_count` nodes, given
        in ascending order of index.
     */
    [[nodiscard]]
    std::vector<int> star_child_weights()
    {
      constexpr int nodeCount{stability_check_node_count};
      return std::views::iota(1, nodeCount) | std::ranges::to<std::vector>();
    }

    /** \brief Returns the odd weights of `star_child_weights()`, in ascending
               order, then its even weights, in ascending order.
     */
    [[nodiscard]]
    std::vector<int> star_child_weights_odd_first()
    {
      constexpr int nodeCount{stability_check_node_count};
      auto weights{std::views::iota(1, nodeCount) | std::views::stride(2) | std::ranges::to<std::vector>()};
      std::ranges::copy(std::views::iota(2, nodeCount) | std::views::stride(2), std::back_inserter(weights));
      return weights;
    }

    /** \brief Returns a description of `Tree`, such as "Directed tree with
               forward links".
     */
    template<maths::dynamic_tree Tree>
    [[nodiscard]]
    std::string tree_description()
    {
      constexpr std::string_view links{  (Tree::link_dir == tree_link_direction::forward)  ? "forward"
                                       : (Tree::link_dir == tree_link_direction::backward) ? "backward"
                                                                                            : "symmetric"};

      return std::format("{} tree with {} links", is_directed(Tree::flavour) ? "Directed" : "Undirected", links);
    }

    /** \brief Returns a function, for a transition graph's nodes, that
               checks that a tree is equivalent to an initializer.
     */
    template<maths::dynamic_tree Tree>
    [[nodiscard]]
    auto tree_initialization_check_fn(tree_test& test)
    {
      return [&test](std::string_view message, const Tree& t, tree_initializer<typename Tree::node_weight_type> i) {
        test.check(equivalence, message, t, i);
      };
    }

    /** \brief Returns a CheckFn for a transition graph.

        The CheckFn checks equality on every edge of the transition graph, and
        calls `check_semantics` on every such edge that is not a self-loop.
     */
    template<maths::dynamic_tree Tree>
    [[nodiscard]]
    auto tree_transition_check_fn(tree_test& test)
    {
      return [&test](std::string_view description,
                     const Tree& obtained,
                     const Tree& prediction,
                     const Tree& hostState,
                     const std::size_t host,
                     const std::size_t target) {
        test.check(equality, description, obtained, prediction);
        if(host != target)
          test.check_semantics(description, prediction, hostState);
      };
    }

    inline constexpr auto by_ascending_target{
      [](const auto& l, const auto& r) { return l.target_node() < r.target_node(); }
    };

    inline constexpr auto by_descending_target{
      [](const auto& l, const auto& r) { return l.target_node() > r.target_node(); }
    };

    /** \brief Sorts the root's edges by ascending index of their targets.

        The root's edges are already sorted so in a tree built from an
        initializer.
     */
    template<maths::dynamic_tree Tree>
    constexpr void sort_root_edges(Tree& tree)
    {
      tree.sort_edges(tree.cedges(0), by_ascending_target);
    }

    /** \brief Returns `tree` with nodes `i` and `j` swapped.

        An initializer numbers the nodes depth first, so a swap can give a tree
        that no initializer gives, such as one in which a child's index is
        lower than its parent's.
     */
    template<maths::dynamic_tree Tree>
    [[nodiscard]]
    constexpr Tree with_nodes_swapped(Tree tree, const std::size_t i, const std::size_t j)
    {
      tree.swap_nodes(i, j);
      return tree;
    }

    template<maths::dynamic_tree Tree>
    [[nodiscard]]
    constexpr bool pruning_removes_child()
    {
      Tree t{{42, {{-7, {{3}}}, {6}}}};
      t.prune(1);
      return t == Tree{{42, {{6}}}};
    }

    template<maths::dynamic_tree Tree>
    [[nodiscard]]
    constexpr bool pruning_keeps_siblings_child()
    {
      Tree t{{42, {{-7}, {6, {{3}}}}}};
      t.prune(1);
      return t == Tree{{42, {{6, {{3}}}}}};
    }

    template<maths::dynamic_tree Tree>
    [[nodiscard]]
    constexpr bool pruning_keeps_edge_order()
    {
      Tree t{{42, {{-7}, {6}, {3}}}};
      t.sort_edges(t.cedges(0), by_descending_target);
      t.prune(1);

      Tree prediction{{42, {{6}, {3}}}};
      prediction.sort_edges(prediction.cedges(0), by_descending_target);
      return t == prediction;
    }

    /** \brief Returns whether `reorderNodes` reverses the order of the root's
               children, in a tree whose root has two.
     */
    template<maths::dynamic_tree Tree, std::invocable<Tree&> Operation>
    [[nodiscard]]
    constexpr bool reverses_children(Operation reorderNodes)
    {
      Tree t{{42, {{-7}, {6}}}};
      reorderNodes(t);
      sort_root_edges(t);
      return t == Tree{{42, {{6}, {-7}}}};
    }

    template<maths::dynamic_tree Tree>
    [[nodiscard]]
    constexpr bool swap_reverses_children()
    {
      return reverses_children<Tree>([](Tree& t) { t.swap_nodes(1, 2); });
    }

    template<maths::dynamic_tree Tree>
    [[nodiscard]]
    constexpr bool swapped_nodes_keep_parents_and_children()
    {
      Tree t{{42, {{-7}, {6, {{3}}}}}};
      t.swap_nodes(1, 2);

      // An initializer numbers the nodes depth first, so no initializer gives
      // the tree that the first swap leaves
      t.swap_nodes(2, 3);
      sort_root_edges(t);
      return t == Tree{{42, {{6, {{3}}}, {-7}}}};
    }

    template<maths::dynamic_tree Tree>
    [[nodiscard]]
    constexpr bool range_sort_reverses_children()
    {
      return reverses_children<Tree>([](Tree& t) { t.sort_nodes(1, 3, std::ranges::greater{}); });
    }

    template<maths::dynamic_tree Tree>
    [[nodiscard]]
    constexpr bool whole_sort_reverses_children()
    {
      return reverses_children<Tree>([](Tree& t) { t.sort_nodes(root_first_then_descending_index); });
    }

    template<maths::dynamic_tree Tree>
    [[nodiscard]]
    constexpr bool inserted_child_precedes_other()
    {
      Tree t{{42, {{6}}}};
      const auto insertedIndex{t.insert_node(1, 0, -7)};
      sort_root_edges(t);
      return (insertedIndex == 1) && (t == Tree{{42, {{-7}, {6}}}});
    }

    template<maths::dynamic_tree Tree>
    [[nodiscard]]
    constexpr bool inserted_node_is_child_of_given_parent()
    {
      Tree t{{42, {{-7}, {6}}}};
      t.insert_node(2, 1, 3);
      return t == Tree{{42, {{-7, {{3}}}, {6}}}};
    }

    template<maths::dynamic_tree Tree>
    [[nodiscard]]
    constexpr bool node_inserted_at_parents_index_is_its_child()
    {
      Tree t{{42, {{-7}}}};
      t.insert_node(1, 1, 3);

      return t == with_nodes_swapped(Tree{{42, {{-7, {{3}}}}}}, 1, 2);
    }

    template<maths::dynamic_tree Tree>
    [[nodiscard]]
    constexpr bool node_inserted_below_parents_index_is_its_child()
    {
      Tree t{{42, {{-7}, {6}}}};
      t.insert_node(1, 2, 3);

      // The prediction has the nodes of weights 3, -7 and 6 at 1, 2 and 3
      const Tree initial{{42, {{-7}, {6, {{3}}}}}};
      return t == with_nodes_swapped(with_nodes_swapped(initial, 1, 3), 2, 3);
    }

    template<maths::dynamic_tree Tree>
    [[nodiscard]]
    constexpr bool added_node_takes_last_index()
    {
      // The constructor from an initializer and add_node share their
      // implementation, so a comparison of the two trees alone would miss a
      // node that both put at a wrong index
      Tree t{{42, {{-7}}}};
      const auto addedIndex{t.add_node(1, 3)};
      return    (addedIndex == 2)
             && (t == Tree{{42, {{-7, {{3}}}}}})
             && std::ranges::equal(t.cnode_weights(), std::array{42, -7, 3});
    }

    /** \brief An edge weight that takes a fallible step when it is
               default-constructed, copy-constructed or copy-assigned.
     */
    struct fallible_edge_weight
    {
      fallible_copy copy{};

      fallible_edge_weight() { fallible_step_monitor::take_fallible_step(); }

      [[nodiscard]]
      friend bool operator==(const fallible_edge_weight&, const fallible_edge_weight&) noexcept = default;

      template<class Stream>
      friend Stream& operator<<(Stream& s, const fallible_edge_weight&)
      {
        s << "fallible edge weight";
        return s;
      }
    };

    template<class Tree, class Compare>
    inline constexpr bool sort_all_nodes_callable_v{
      requires(Tree& tree, Compare c) { tree.sort_nodes(c); }
    };

    template<class Tree, class Compare>
    inline constexpr bool sort_range_of_nodes_callable_v{
      requires(Tree& tree, Compare c) { tree.sort_nodes(0, 1, c); }
    };

    struct rvalue_only_comparison
    {
      [[nodiscard]]
      constexpr bool operator()(std::size_t i, std::size_t j) && { return i < j; }
    };

    template<class Compare>
    inline constexpr bool root_order_check_callable_v{
      requires(Compare& c) { tree_errors::check_no_node_ordered_before_root(std::size_t{}, c); }
    };
  }

  [[nodiscard]]
  std::filesystem::path tree_test::source_file()
  {
    return std::source_location::current().file_name();
  }

  void tree_test::run_tests()
  {
    test_constraints();
    test_constant_evaluation();
    test_node_weighted_trees();
    test_unweighted_trees();
    test_insertion_failures();
    test_forest_ranges();
    test_adaptors_at_absent_nodes();
  }

  void tree_test::test_constraints()
  {
    test_sort_nodes_constraints<directed_tree<tree_link_direction::forward,     null_weight, int>>();
    test_sort_nodes_constraints<directed_tree<tree_link_direction::backward,    null_weight, int>>();
    test_sort_nodes_constraints<directed_tree<tree_link_direction::symmetric,   null_weight, int>>();
    test_sort_nodes_constraints<undirected_tree<tree_link_direction::symmetric, null_weight, int>>();
    test_forest_beneath_constraints();
    test_root_order_check_constraints();
  }

  template<maths::dynamic_tree Tree>
  void tree_test::test_sort_nodes_constraints()
  {
    using string_comparison_t = bool(*)(const std::string&, const std::string&);

    STATIC_CHECK( sort_all_nodes_callable_v<Tree,      std::ranges::less>);
    STATIC_CHECK(!sort_all_nodes_callable_v<Tree,      string_comparison_t>);
    STATIC_CHECK(!sort_all_nodes_callable_v<Tree,      int>);
    STATIC_CHECK( sort_range_of_nodes_callable_v<Tree, std::ranges::less>);
    STATIC_CHECK(!sort_range_of_nodes_callable_v<Tree, string_comparison_t>);
    STATIC_CHECK(!sort_range_of_nodes_callable_v<Tree, int>);
  }

  void tree_test::test_forest_beneath_constraints()
  {
    STATIC_CHECK( forest_beneath_callable_v<directed_tree<tree_link_direction::forward,     null_weight, int>>);
    STATIC_CHECK(!forest_beneath_callable_v<directed_tree<tree_link_direction::backward,    null_weight, int>>);
    STATIC_CHECK(!forest_beneath_callable_v<directed_tree<tree_link_direction::symmetric,   null_weight, int>>);
    STATIC_CHECK(!forest_beneath_callable_v<undirected_tree<tree_link_direction::symmetric, null_weight, int>>);
  }

  void tree_test::test_root_order_check_constraints()
  {
    using lvalue_comparison_t      = bool(*)(std::size_t&, std::size_t&);
    using rvalue_comparison_t      = bool(*)(std::size_t&&, std::size_t&&);
    using void_result_comparison_t = void(*)(std::size_t, std::size_t);

    STATIC_CHECK( root_order_check_callable_v<    std::ranges::greater>);
    STATIC_CHECK( root_order_check_callable_v<     lvalue_comparison_t>);
    STATIC_CHECK(!root_order_check_callable_v<     rvalue_comparison_t>);
    STATIC_CHECK(!root_order_check_callable_v<void_result_comparison_t>);
    STATIC_CHECK(!root_order_check_callable_v<  rvalue_only_comparison>);

    STATIC_CHECK(
      []() {
        auto ascending{[](std::size_t& i, std::size_t& j) { return i < j; }};
        tree_errors::check_no_node_ordered_before_root(3, ascending);
        return true;
      }(),
      "check_no_node_ordered_before_root calls a comparator that takes its arguments by non-const reference"
    );

    STATIC_CHECK(
      []() {
        std::ranges::greater descending{};
        tree_errors::check_no_node_ordered_before_root(0, descending);
        return true;
      }(),
      "check_no_node_ordered_before_root accepts an empty range, whatever the comparator"
    );
  }

  void tree_test::test_constant_evaluation()
  {
    test_constant_evaluation_of<directed_tree<tree_link_direction::forward,     null_weight, int>>();
    test_constant_evaluation_of<directed_tree<tree_link_direction::backward,    null_weight, int>>();
    test_constant_evaluation_of<directed_tree<tree_link_direction::symmetric,   null_weight, int>>();
    test_constant_evaluation_of<undirected_tree<tree_link_direction::symmetric, null_weight, int>>();

    STATIC_CHECK(
      []() {
        tree_errors::check_insertion_not_displacing_root(0, 0);
        return true;
      }(),
      "check_insertion_not_displacing_root accepts an insertion at 0 of an empty tree"
    );

    STATIC_CHECK(
      []() {
        tree_errors::check_swap_not_displacing_root(0, 0);
        return true;
      }(),
      "check_swap_not_displacing_root accepts a swap of the root with itself"
    );
  }

  template<maths::dynamic_tree Tree>
  void tree_test::test_constant_evaluation_of()
  {
    // TODO: write each evaluation as a lambda in its STATIC_CHECK, once MSVC
    // accepts that. MSVC 19.52 reports the second such STATIC_CHECK of a
    // function template as a redefinition of the first's lambda (C2011).
    STATIC_CHECK(pruning_removes_child<Tree>(), "Pruning a node removes its child too");

    STATIC_CHECK(pruning_keeps_siblings_child<Tree>(), "Pruning a child of the root keeps the other child's own child");

    STATIC_CHECK(
      pruning_keeps_edge_order<Tree>(),
      "Pruning a child of the root keeps the order of the root's remaining edges"
    );

    STATIC_CHECK(swap_reverses_children<Tree>(), "Swapping nodes 1 and 2 reverses the order of the root's children");

    STATIC_CHECK(
      swapped_nodes_keep_parents_and_children<Tree>(),
      "Each of two swapped nodes keeps its parent and its children"
    );

    STATIC_CHECK(
      range_sort_reverses_children<Tree>(),
      "Sorting the nodes from 1 on by descending index reverses the order of the root's children"
    );

    STATIC_CHECK(
      whole_sort_reverses_children<Tree>(),
      "Sorting all the nodes by descending index, the root first, reverses the order of the root's children"
    );

    STATIC_CHECK(
      inserted_child_precedes_other<Tree>(),
      "insert_node gives the child it inserts a lower index than the root's other child, and returns that index"
    );

    STATIC_CHECK(
      inserted_node_is_child_of_given_parent<Tree>(),
      "A node inserted at 2 with parent 1 is a child of node 1"
    );

    STATIC_CHECK(
      node_inserted_at_parents_index_is_its_child<Tree>(),
      "A node inserted at 1 with parent 1 is a child of the node that was at 1"
    );

    STATIC_CHECK(
      node_inserted_below_parents_index_is_its_child<Tree>(),
      "A node inserted at 1 with parent 2 is a child of the node that was at 2"
    );

    STATIC_CHECK(
      added_node_takes_last_index<Tree>(),
      "add_node gives a new child of node 1 the index after the last node's, and returns that index"
    );
  }

  void tree_test::test_node_weighted_trees()
  {
    test_node_weighted_trees_of<directed_tree<tree_link_direction::forward,     null_weight, int>>();
    test_node_weighted_trees_of<directed_tree<tree_link_direction::backward,    null_weight, int>>();
    test_node_weighted_trees_of<directed_tree<tree_link_direction::symmetric,   null_weight, int>>();
    test_node_weighted_trees_of<undirected_tree<tree_link_direction::symmetric, null_weight, int>>();
  }

  template<maths::dynamic_tree Tree>
  void tree_test::test_node_weighted_trees_of()
  {
    test_tree<Tree>();
    test_root_fixed_at_zero<Tree>();
    test_insertion_parent<Tree>();
  }

  template<maths::dynamic_tree Tree>
  void tree_test::test_tree()
  {
    using tree_t = Tree;
    using initializer = tree_initializer<int>;

    const auto context{tree_description<tree_t>()};

    const auto initCheckFn{tree_initialization_check_fn<tree_t>(*this)};

    using transition_checker_t = transition_checker<tree_t>;
    using tree_state_graph     = transition_checker_t::transition_graph;
    using edge_t               = transition_checker_t::edge;

    tree_state_graph g{
      {
        {
          edge_t{1, report("Add node to empty tree"), [](tree_t t) { t.add_node(tree_t::npos, 42); return t; }}
        }, // end node 0 edges
        {
          edge_t{2, report("Add a second node of weight -7"), [](tree_t t) { t.add_node(0, -7); return t; }},
          edge_t{3, report("Add a second node of weight 6"),  [](tree_t t) { t.add_node(0, 6); return t; }},
          edge_t{0, report("Prune a chain whose indices fall from the root's child to the leaf"), [](tree_t t) {
              t.add_node(0, 1);
              t.add_node(1, 2);
              t.add_node(2, 3);
              t.sort_nodes(1, t.order(), std::ranges::greater{});
              t.prune(0);
              return t;
            }
          }
        }, // end node 1 edges
        {
          edge_t{4, report("Add third node"),    [](tree_t t) { t.add_node(0, 6); return t; }},
          edge_t{1, report("Prune single node"), [](tree_t t) { t.prune(1); return t; }},
          edge_t{0, report("Prune both nodes"),  [](tree_t t) { t.prune(0); return t; }}
        }, // end node 2 edges
        {
          edge_t{4, report("Insert a node, then sort the root's edges"), [](tree_t t) -> tree_t {
              t.insert_node(1, 0, -7);
              t.sort_edges(t.cbegin_edges(0), t.cend_edges(0), by_ascending_target);
              return t;
            }
          },
          edge_t{4, report("Insert a node, then sort the root's edges stably"), [](tree_t t) -> tree_t {
              t.insert_node(1, 0, -7);
              t.stable_sort_edges(t.cbegin_edges(0), t.cend_edges(0), by_ascending_target);
              return t;
            }
          }
        }, // end node 3 edges
        {
          edge_t{0, report("Prune three nodes"),   [](tree_t t) { t.prune(0); return t; }},
          edge_t{2, report("Prune right node"),    [](tree_t t) { t.prune(2); return t; }},
          edge_t{3, report("Prune left node"),     [](tree_t t) { t.prune(1); return t; }},
          edge_t{5, report("Add to right branch"), [](tree_t t) { t.add_node(2, 3); return t; }}
        }, // end node 4 edges
        {
          edge_t{0, report("Prune four nodes"),   [](tree_t t) { t.prune(0); return t; }},
          edge_t{0, report("Prune four nodes, where a leaf has a lower index than its parent"), [](tree_t t) {
              t.sort_nodes(1, t.order(), std::ranges::greater{});
              t.prune(0);
              return t;
            }
          },
          edge_t{2, report("Prune right branch"), [](tree_t t) { t.prune(2); return t; }},
          edge_t{2, report("Prune a branch whose leaf has the lower index"), [](tree_t t) {
              t.sort_nodes(1, t.order(), std::ranges::greater{});
              t.prune(2);
              return t;
            }
          },
          edge_t{
            2,
            report("Prune right branch, with the edges of its top node in descending order of target"),
            [](tree_t t) {
              t.sort_edges(t.cbegin_edges(2), t.cend_edges(2), by_descending_target);
              t.prune(2);
              return t;
            }
          }
        } // end node 5 edges
      }, // end edges
      {
        // empty
        tree_t{},
        // 42
        {report(""), initCheckFn, initializer{42}},
        // -7
        //  \
        //   42
        {report(""), initCheckFn, initializer{42, {{-7}}}},
        //  6
        //  \
        //   42
        {report(""), initCheckFn, initializer{42, {{6}}}},
        // -7  6
        //  \ /
        //   42
        {report(""), initCheckFn, initializer{42, {{-7}, {6}}}},
        //       3
        //      /
        // -7  6
        //  \ /
        //   42
        {report(""), initCheckFn, initializer{42, {{-7}, {6, {{3}}}}}}
      } // end nodes
    };

    add_refusal<tree_t, std::out_of_range>(
      *this, g, context, 0, "Prune an empty tree",
      [](tree_t& t) { t.prune(0); }
    );

    add_refusal<tree_t, std::out_of_range>(
      *this, g, context, 2, "Prune a node the tree lacks",
      [](tree_t& t) { t.prune(2); }
    );

    transition_checker_t::check(report(context), g, tree_transition_check_fn<tree_t>(*this));
  }

  template<maths::dynamic_tree Tree>
  void tree_test::test_root_fixed_at_zero()
  {
    using tree_t      = Tree;
    using initializer = tree_initializer<int>;

    const auto context{tree_description<tree_t>()};

    const auto initCheckFn{tree_initialization_check_fn<tree_t>(*this)};

    using transition_checker_t = transition_checker<tree_t>;
    using tree_state_graph     = transition_checker_t::transition_graph;
    using edge_t               = transition_checker_t::edge;

    enum tree_state : std::size_t {
      empty,
      root_only,
      one_child,
      two_children,
      two_children_swapped,
      star,
      star_odd_children_first
    };

    tree_state_graph g{
      {
        {  // begin 'empty'
          edge_t{root_only, report("Insert the first node at 0"), [](tree_t t) {
              t.insert_node(0, tree_t::npos, 42);
              return t;
            }
          },
          edge_t{empty, report("Sort an empty range of an empty tree"), [](tree_t t) {
              t.sort_nodes(0, 0, std::ranges::greater{});
              return t;
            }
          }
        }, // end 'empty'
        {  // begin 'root_only'
          edge_t{one_child, report("Insert a node at 1"), [](tree_t t) { t.insert_node(1, 0, -7); return t; }}
        }, // end 'root_only'
        {  // begin 'one_child'
          edge_t{one_child, report("Swap the root with itself"), [](tree_t t) { t.swap_nodes(0, 0); return t; }},
          edge_t{one_child, report("Sort a range holding only the root"), [](tree_t t) {
              t.sort_nodes(0, 1, std::ranges::greater{});
              return t;
            }
          },
          edge_t{two_children, report("Insert a node at 2"), [](tree_t t) { t.insert_node(2, 0, 6); return t; }}
        }, // end 'one_child'
        {  // begin 'two_children'
          edge_t{two_children, report("Sort a range whose end precedes its start"), [](tree_t t) {
              t.sort_nodes(2, 1, std::ranges::greater{});
              return t;
            }
          },
          edge_t{
            two_children_swapped,
            report("Sort a range of nodes from the root, keeping the root first"),
            [](tree_t t) {
              t.sort_nodes(0, 3, root_first_then_descending_index);
              sort_root_edges(t);
              return t;
            }
          },
          edge_t{two_children_swapped, report("Sort all the nodes, keeping the root first"), [](tree_t t) {
              t.sort_nodes(root_first_then_descending_index);
              sort_root_edges(t);
              return t;
            }
          },
          edge_t{two_children_swapped, report("Swap the two children"), [](tree_t t) {
              t.swap_nodes(1, 2);
              sort_root_edges(t);
              return t;
            }
          }
        }, // end 'two_children'
        {  // begin 'two_children_swapped'
        }, // end 'two_children_swapped'
        {  // begin 'star'
          edge_t{
            star_odd_children_first,
            report("Sort a range of nodes by a comparator that treats some nodes as equivalent to the root"),
            [](tree_t t) {
              t.sort_nodes(0, t.order(), root_and_odd_nodes_first);
              sort_root_edges(t);
              return t;
            }
          },
          edge_t{
            star_odd_children_first,
            report("Sort all the nodes by a comparator that treats some nodes as equivalent to the root"),
            [](tree_t t) {
              t.sort_nodes(root_and_odd_nodes_first);
              sort_root_edges(t);
              return t;
            }
          }
        }, // end 'star'
        {  // begin 'star_odd_children_first'
        }  // end 'star_odd_children_first'
      },
      {
        // 'empty'
        tree_t{},
        // 'root_only': 42
        {report(""), initCheckFn, initializer{42}},
        // 'one_child':
        // -7
        //  \
        //   42
        {report(""), initCheckFn, initializer{42, {{-7}}}},
        // 'two_children':
        // -7  6
        //  \ /
        //   42
        {report(""), initCheckFn, initializer{42, {{-7}, {6}}}},
        // 'two_children_swapped':
        //  6  -7
        //  \ /
        //   42
        {report(""), initCheckFn, initializer{42, {{6}, {-7}}}},
        // 'star': node 0, with children 1 to stability_check_node_count - 1;
        // no transition leads to 'star'
        star_tree<tree_t>(star_child_weights()),
        // 'star_odd_children_first': as 'star', with the children of odd
        // weight first
        star_tree<tree_t>(star_child_weights_odd_first())
      }
    };

    add_refusal<tree_t, std::invalid_argument>(
      *this, g, context, root_only, "Insert a node at 0 of a non-empty tree",
      [](tree_t& t) { t.insert_node(0, 1, -7); }
    );

    add_refusal<tree_t, std::invalid_argument>(
      *this, g, context, one_child, "Insert a node at 0 of a tree of two nodes",
      [](tree_t& t) { t.insert_node(0, 0, 6); }
    );

    add_refusal<tree_t, std::out_of_range>(
      *this, g, context, one_child, "Insert a node beyond the end of the tree",
      [](tree_t& t) { t.insert_node(3, 0, 6); }
    );

    add_refusal<tree_t, std::invalid_argument>(
      *this, g, context, one_child, "Swap the root with another node",
      [](tree_t& t) { t.swap_nodes(0, 1); }
    );

    add_refusal<tree_t, std::invalid_argument>(
      *this, g, context, one_child, "Swap another node with the root",
      [](tree_t& t) { t.swap_nodes(1, 0); }
    );

    add_refusal<tree_t, std::out_of_range>(
      *this, g, context, one_child, "Swap the root with a node the tree lacks",
      [](tree_t& t) { t.swap_nodes(0, 2); }
    );

    add_refusal<tree_t, std::out_of_range>(
      *this, g, context, one_child, "Swap a node the tree lacks with itself",
      [](tree_t& t) { t.swap_nodes(2, 2); }
    );

    add_refusal<tree_t, std::out_of_range>(
      *this, g, context, one_child, "Swap an absent node with the root",
      [](tree_t& t) { t.swap_nodes(2, 0); }
    );

    add_refusal<tree_t, std::invalid_argument>(
      *this, g, context, two_children,
      "Sort a range of nodes by a comparator that orders both children before the root",
      [](tree_t& t) { t.sort_nodes(0, 3, std::ranges::greater{}); }
    );

    add_refusal<tree_t, std::invalid_argument>(
      *this, g, context, two_children,
      "Sort a range of nodes by a comparator that orders only node 2 before the root",
      [](tree_t& t) { t.sort_nodes(0, 3, node_2_first); }
    );

    add_refusal<tree_t, std::out_of_range>(
      *this, g, context, two_children, "Sort a range from the root that ends beyond the tree",
      [](tree_t& t) { t.sort_nodes(0, 4, std::ranges::greater{}); }
    );

    add_refusal<tree_t, std::out_of_range>(
      *this, g, context, two_children, "Sort a range that starts after the root and ends beyond the tree",
      [](tree_t& t) { t.sort_nodes(1, 4, std::ranges::greater{}); }
    );

    add_refusal<tree_t, std::invalid_argument>(
      *this, g, context, two_children,
      "Sort all the nodes by a comparator that orders both children before the root",
      [](tree_t& t) { t.sort_nodes(std::ranges::greater{}); }
    );

    add_refusal<tree_t, std::runtime_error>(
      *this, g, context, two_children, "Sort all the nodes by a comparator that throws on comparing the children",
      [](tree_t& t) {
        t.sort_nodes([](std::size_t i, std::size_t j) {
          if((i != 0) && (j != 0))
            throw std::runtime_error{"Neither node is the root"};

          return j != 0;
        });
      }
    );

    transition_checker_t::check(report(context), g, tree_transition_check_fn<tree_t>(*this));
  }

  template<maths::dynamic_tree Tree>
  void tree_test::test_insertion_parent()
  {
    using tree_t      = Tree;
    using initializer = tree_initializer<int>;

    const auto context{tree_description<tree_t>()};

    const auto initCheckFn{tree_initialization_check_fn<tree_t>(*this)};

    using transition_checker_t = transition_checker<tree_t>;
    using tree_state_graph     = transition_checker_t::transition_graph;
    using edge_t               = transition_checker_t::edge;

    // No transition from another state leads to one_child
    enum tree_state : std::size_t { empty, root_only, one_child };

    tree_state_graph g{
      {
        {  // begin 'empty'
          edge_t{root_only, report("Add a node to an empty tree, with parent 3"), [](tree_t t) {
              t.add_node(3, 42);
              return t;
            }
          },
          edge_t{root_only, report("Insert a node into an empty tree, with parent 3"), [](tree_t t) {
              t.insert_node(0, 3, 42);
              return t;
            }
          }
        }, // end 'empty'
        {  // begin 'root_only'
        }, // end 'root_only'
        {  // begin 'one_child'
        }  // end 'one_child'
      },
      {
        // 'empty'
        tree_t{},
        // 'root_only': 42
        {report(""), initCheckFn, initializer{42}},
        // 'one_child':
        // -7
        //  \
        //   42
        {report(""), initCheckFn, initializer{42, {{-7}}}}
      }
    };

    add_refusal<tree_t, std::out_of_range>(
      *this, g, context, empty, "Insert a node beyond the end of an empty tree",
      [](tree_t& t) { t.insert_node(1, 0, 42); }
    );

    add_refusal<tree_t, std::out_of_range>(
      *this, g, context, one_child, "Insert a node as a child of node 2 of a tree of two nodes",
      [](tree_t& t) { t.insert_node(1, 2, 6); }
    );

    add_refusal<tree_t, std::out_of_range>(
      *this, g, context, one_child, "Insert a node into a non-empty tree as a child of npos",
      [](tree_t& t) { t.insert_node(1, tree_t::npos, 6); }
    );

    add_refusal<tree_t, std::out_of_range>(
      *this, g, context, one_child, "Add a node as a child of node 2 of a tree of two nodes",
      [](tree_t& t) { t.add_node(2, 6); }
    );

    add_refusal<tree_t, std::out_of_range>(
      *this, g, context, one_child, "Add a node to a non-empty tree as a child of npos",
      [](tree_t& t) { t.add_node(tree_t::npos, 6); }
    );

    transition_checker_t::check(report(context), g, tree_transition_check_fn<tree_t>(*this));
  }

  void tree_test::test_unweighted_trees()
  {
    test_tree_unweighted_nodes<directed_tree<tree_link_direction::forward,     null_weight, null_weight>>();
    test_tree_unweighted_nodes<directed_tree<tree_link_direction::backward,    null_weight, null_weight>>();
    test_tree_unweighted_nodes<directed_tree<tree_link_direction::symmetric,   null_weight, null_weight>>();
    test_tree_unweighted_nodes<undirected_tree<tree_link_direction::symmetric, null_weight, null_weight>>();
  }

  template<maths::dynamic_tree Tree>
  void tree_test::test_tree_unweighted_nodes()
  {
    using tree_t      = Tree;
    using initializer = tree_initializer<null_weight>;

    const auto initCheckFn{tree_initialization_check_fn<tree_t>(*this)};

    using transition_checker_t = transition_checker<tree_t>;
    using tree_state_graph     = transition_checker_t::transition_graph;
    using edge_t               = transition_checker_t::edge;

    tree_state_graph g{
      {
        {
          edge_t{1, report("Add node to empty tree"), [](tree_t t) { t.add_node(tree_t::npos); return t; }}
        }, // end node 0 edges
        {
          edge_t{2, report("Add second node"), [](tree_t t) { t.add_node(0); return t; }},
        }, // end node 1 edges
        {
          edge_t{3, report("Add third node"),    [](tree_t t) { t.add_node(0); return t; }},
          edge_t{1, report("Prune single node"), [](tree_t t) { t.prune(1); return t; }},
          edge_t{0, report("Prune both nodes"),  [](tree_t t) { t.prune(0); return t; }}
        }, // end node 2 edges
        {
          edge_t{0, report("Prune three nodes"),   [](tree_t t) { t.prune(0); return t; }},
          edge_t{2, report("Prune right node"),    [](tree_t t) { t.prune(2); return t; }},
          edge_t{4, report("Add to right branch"), [](tree_t t) { t.add_node(2); return t; }}
        }, // end node 3 edges
        {
          edge_t{0, report("Prune four nodes"),   [](tree_t t) { t.prune(0); return t; }},
          edge_t{2, report("Prune right branch"), [](tree_t t) { t.prune(2); return t; }}
        } // end node 4 edges
      }, // end edges
      {
        // empty
        tree_t{},
        // x
        {report(""), initCheckFn, initializer{}},
        // x
        //  \
        //   x
        {report(""), initCheckFn, initializer{{{}}}},
        // x   x
        //  \ /
        //   x
        {report(""), initCheckFn, initializer{{{}, {}}}},
        //       x
        //      /
        // x   x
        //  \ /
        //   x
        {report(""), initCheckFn, initializer{{{}, {{{}}}}}}
      } // end nodes
    };

    transition_checker_t::check(report(tree_description<tree_t>()), g, tree_transition_check_fn<tree_t>(*this));
  }

  void tree_test::test_insertion_failures()
  {
    test_insertion_failures_of<directed_tree<tree_link_direction::forward,     fallible_edge_weight, int>>();
    test_insertion_failures_of<directed_tree<tree_link_direction::backward,    fallible_edge_weight, int>>();
    test_insertion_failures_of<directed_tree<tree_link_direction::symmetric,   fallible_edge_weight, int>>();
    test_insertion_failures_of<undirected_tree<tree_link_direction::symmetric, fallible_edge_weight, int>>();
  }

  template<maths::dynamic_tree Tree>
  void tree_test::test_insertion_failures_of()
  {
    using transition_checker_t = transition_checker<Tree>;

    const auto context{tree_description<Tree>()};

    // No transition from another state leads to one_child
    enum tree_state : std::size_t { one_child, grandchild_at_1, grandchild_at_2 };

    typename transition_checker_t::transition_graph g{};
    g.add_node(Tree{{42, {{-7}}}});
    g.add_node(with_nodes_swapped(Tree{{42, {{-7, {{3}}}}}}, 1, 2));
    g.add_node(Tree{{42, {{-7, {{3}}}}}});

    // A symmetric tree links each node to its parent, and the parent to the
    // node. Each of the two links makes a weight
    constexpr std::size_t numFallibleSteps{(Tree::link_dir == tree_link_direction::symmetric) ? 2 : 1};

    add_fallible_transition<Tree>(
      *this, g, context, one_child, grandchild_at_1, "Insert a node at 1 as a child of node 1", numFallibleSteps,
      [](Tree& t) { t.insert_node(1, 1, 3); }
    );

    add_fallible_transition<Tree>(
      *this, g, context, one_child, grandchild_at_2, "Add a node as a child of node 1", numFallibleSteps,
      [](Tree& t) { t.add_node(1, 3); }
    );

    transition_checker_t::check(report(context), g, tree_transition_check_fn<Tree>(*this));
  }

  void tree_test::test_forest_ranges()
  {
    using tree_t = directed_tree<tree_link_direction::forward, null_weight, int>;

    // 42 with children -7 and 6, the latter with child 3
    const tree_t tree{{42, {{-7}, {6, {{3}}}}}};

    auto rootWeights{
      [](const auto& forest) {
        return   forest
               | std::views::transform([](const auto& adaptor){ return root_weight(adaptor); })
               | std::ranges::to<std::vector>();
      }
    };

    check(equality, "Subtrees beneath the root",       rootWeights(forest_beneath(tree, 0)), std::vector<int>{-7, 6});
    check(equality, "Subtrees beneath an inner node",  rootWeights(forest_beneath(tree, 2)), std::vector<int>{3});
    check(equality, "Subtrees beneath a leaf",         rootWeights(forest_beneath(tree, 1)), std::vector<int>{});
    check_exception_thrown<std::out_of_range>("Subtrees beneath a node the tree lacks",
                                              [&tree](){ return forest_beneath(tree, 4); });

    const std::vector<tree_t> forest{tree, tree_t{{-1}}};
    check(equality, "A forest's trees, each at its root", rootWeights(forest_of(forest)), std::vector<int>{42, -1});
  }

  void tree_test::test_adaptors_at_absent_nodes()
  {
    using tree_t = directed_tree<tree_link_direction::forward, null_weight, int>;

    const std::vector<tree_t> forest{tree_t{}};
    const auto adaptorOfEmptyTree{*forest_of(forest).begin()};

    check("An empty tree's adaptor is false", !adaptorOfEmptyTree);
    check_exception_thrown<std::out_of_range>("root_weight of an empty tree's adaptor",
                                              [&adaptorOfEmptyTree](){ return root_weight(adaptorOfEmptyTree); });
    check_exception_thrown<std::out_of_range>("root_weight_iter of an empty tree's adaptor",
                                              [&adaptorOfEmptyTree](){ return root_weight_iter(adaptorOfEmptyTree); });

    // 42 with children -7 and 6
    tree_t tree{{42, {{-7}, {6}}}};
    const tree_adaptor<tree_t> rootAdaptor{tree, 0};
    tree_adaptor<tree_t> leafAdaptor{tree, 2};
    tree.prune(0);

    check_exception_thrown<std::out_of_range>("root_weight of an adaptor at a node its tree has lost",
                                              [&rootAdaptor](){ return root_weight(rootAdaptor); });

    check_exception_thrown<std::out_of_range>("mutate_root_weight of an adaptor beyond the end of its tree",
                                              [&leafAdaptor](){ mutate_root_weight(leafAdaptor, [](int& w){ ++w; }); });
  }
}
