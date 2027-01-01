////////////////////////////////////////////////////////////////////
//                Copyright Oliver J. Rosten 2023.                //
// Distributed under the GNU GENERAL PUBLIC LICENSE, Version 3.0. //
//    (See accompanying file LICENSE.md or copy at                //
//          https://www.gnu.org/licenses/gpl-3.0.en.html)         //
////////////////////////////////////////////////////////////////////

#include "StaticUndirectedEmbeddedGraphFundamentalWeightTest.hpp"
#include "Maths/Graph/GraphTestingUtilities.hpp"
#include "Maths/Graph/GraphSortStabilityTestingUtilities.hpp"

#include "sequoia/Maths/Graph/StaticGraph.hpp"
#include "sequoia/TestFramework/StateTransitionUtilities.hpp"

namespace sequoia::testing
{
  using namespace maths;

  namespace
  {
    class compare
    {
      static_undirected_embedded_graph_fundamental_weight_test& m_Test;
    public:
      explicit compare(static_undirected_embedded_graph_fundamental_weight_test& test)
        : m_Test{test}
      {}

      template<static_network G>
      void operator()(std::string_view description, const G& obtained, const G& prediction, const G& parent, std::size_t host, std::size_t target) const {
        m_Test.check(equality, description, obtained, prediction);
        if(host != target) m_Test.check_semantics(description, prediction, parent);
      }
    };
  }

  [[nodiscard]]
  std::filesystem::path static_undirected_embedded_graph_fundamental_weight_test::source_file()
  {
    return std::source_location::current().file_name();
  }

  void static_undirected_embedded_graph_fundamental_weight_test::run_tests()
  {
    test_sort_nodes_in_constant_evaluation();

    test_empty<float, double>();
    test_empty<null_weight, double>();
    test_empty<float, null_weight>();

    test_node<float, double>();
    test_node<null_weight, double>();

    test_node_0<float, double>();
    test_node_0<float, null_weight>();

    test_node_0_0();
    test_node_0_0interleaved();
    test_node_node();
    test_node_1_node_0();
    test_node_1_1_node_0_0();
    test_node_1_1_node_0_0interleaved();

    check_sort_nodes_is_stable<static_embedded_graph<0, stability_check_node_count, null_weight, std::size_t>>(*this);
  }

  static_assert(   (1 < stability_check_equivalence_class_count)
                && (stability_check_equivalence_class_count < stability_check_node_count));

  void static_undirected_embedded_graph_fundamental_weight_test::test_sort_nodes_in_constant_evaluation()
  {
    using graph_t     = static_embedded_graph<7, 5, float, double>;
    using edge_init_t = graph_t::edge_init_type;

    // The partitions are not all one size. Node 1 holds a loop, and moves to
    // position 4. So each edge's complementary index remains valid only if
    // the edge's partition moves whole, in order.
    STATIC_CHECK(
      []() {
        graph_t g{{{edge_init_t{1, 0, 1.0f}, edge_init_t{2, 0, 2.0f}, edge_init_t{4, 1, 6.0f}},
                   {edge_init_t{0, 0, 1.0f}, edge_init_t{1, 2, 3.0f}, edge_init_t{1, 1, 3.0f}, edge_init_t{3, 2, 7.0f}},
                   {edge_init_t{0, 1, 2.0f}, edge_init_t{3, 0, 4.0f}},
                   {edge_init_t{2, 1, 4.0f}, edge_init_t{4, 0, 5.0f}, edge_init_t{1, 3, 7.0f}},
                   {edge_init_t{3, 1, 5.0f}, edge_init_t{0, 2, 6.0f}}},
                  {3.0, 4.0, 1.0, 0.0, 2.0}};

        g.sort_nodes([&g](auto i, auto j){ return g.cbegin_node_weights()[i] < g.cbegin_node_weights()[j]; });

        return g == graph_t{{{edge_init_t{1, 1, 4.0f}, edge_init_t{2, 0, 5.0f}, edge_init_t{4, 3, 7.0f}},
                             {edge_init_t{3, 1, 2.0f}, edge_init_t{0, 0, 4.0f}},
                             {edge_init_t{0, 1, 5.0f}, edge_init_t{3, 2, 6.0f}},
                             {edge_init_t{4, 0, 1.0f}, edge_init_t{1, 0, 2.0f}, edge_init_t{2, 1, 6.0f}},
                             {edge_init_t{3, 0, 1.0f},
                              edge_init_t{4, 2, 3.0f},
                              edge_init_t{4, 1, 3.0f},
                              edge_init_t{0, 2, 7.0f}}},
                            {0.0, 1.0, 2.0, 3.0, 4.0}};
      }()
    );

    using edgeless_graph_t = static_embedded_graph<0, stability_check_node_count, null_weight, std::size_t>;

    // Node i has weight i, so the comparator orders the nodes by the
    // remainders of their weights
    STATIC_CHECK(
      []() {
        auto g{edgeless_graph_with_node_weights<edgeless_graph_t>(ascending_stability_check_weights())};

        g.sort_nodes([](std::size_t i, std::size_t j) {
          return (i % stability_check_equivalence_class_count) < (j % stability_check_equivalence_class_count);
        });

        return g == edgeless_graph_with_node_weights<edgeless_graph_t>(remainder_sorted_stability_check_weights());
      }(),
      "Sorting every node keeps the order of the nodes the comparator treats as equivalent"
    );
  }

  template<class EdgeWeight, class NodeWeight>
  void static_undirected_embedded_graph_fundamental_weight_test::test_empty()
  {
    using graph_t = static_embedded_graph<0, 0, EdgeWeight, NodeWeight>;
    using edge_init_t = graph_t::edge_init_type;
    using edges_init_t = std::initializer_list<std::initializer_list<edge_init_t>>;

    check_exception_thrown<std::logic_error>("", [](){ graph_t{{}}; });

    constexpr graph_t g{};
    check(equivalence, "", g, edges_init_t{});
    check(equality, "", g, graph_t{});
  }

  template<class EdgeWeight, class NodeWeight>
  void static_undirected_embedded_graph_fundamental_weight_test::test_node()
  {
    enum graph_description { node=0, nodew};

    using graph_t = static_embedded_graph<0, 1, EdgeWeight, NodeWeight>;
    using edge_init_t = graph_t::edge_init_type;
    using edges_init_t = std::initializer_list<std::initializer_list<edge_init_t>>;
    using nodes_init_t = std::initializer_list<NodeWeight>;
    using transition_graph = transition_checker<graph_t>::transition_graph;

    check_exception_thrown<std::logic_error>("", [](){ graph_t{{edge_init_t{0, 1}}}; });

    transition_graph trg{
      {
        { // begin 'graph_description::node'
          {
            graph_description::node,
            report(""),
            [](graph_t g) -> graph_t {
              g.swap_nodes(0, 0);
              return g;
            }
          },
          {
            graph_description::node,
            report(""),
            [](graph_t g) -> graph_t {
              g.sort_nodes(0, 0, [](auto i, auto j){ return i < j; });
              return g;
            }
          },
          {
            graph_description::node,
            report(""),
            [](graph_t g) -> graph_t {
              g.sort_nodes(0, 1, [](auto i, auto j){ return i < j; });
              return g;
            }
          },
          {
            graph_description::nodew,
            report(""),
            [this](graph_t g) -> graph_t {
              check(equality, "", g.mutate_node_weight(g.cbegin_node_weights(), [](auto& w) { w += 2.1; return 42; }), 42);
              return g;
            }
          },
          {
            graph_description::nodew,
            report(""),
            [](graph_t g) -> graph_t {
              g.set_node_weight(g.cbegin_node_weights(), 2.1);
              return g;
            }
          }
        }, // end 'graph_description::node'
        {  // begin 'graph_description::nodew'
        }  // end 'graph_description::nodew'
      },
      {
        // 'graph_description::node'
        [this]() -> graph_t {
          constexpr graph_t g{{}};
          check(equivalence, "", g, edges_init_t{{}});
          check(equality, "", g, graph_t{{}});

          return g;
        },

        // 'graph_description::nodew'
        [this]() -> graph_t {
          constexpr graph_t g{edges_init_t{{}},  nodes_init_t{2.1}};

          check(equivalence, "", g, std::pair{edges_init_t{{}}, nodes_init_t{2.1}});
          check(equality, "", g, graph_t{edges_init_t{{}},  nodes_init_t{2.1}});

          return g;
        }
      }
    };

    transition_checker<graph_t>::check(report(""), trg, compare{*this});
  }

  template<class EdgeWeight, class NodeWeight>
  void static_undirected_embedded_graph_fundamental_weight_test::test_node_0()
  {
    enum graph_description { node_0=0, node_0x, nodew_0x, nodew_0 };

    using graph_t = static_embedded_graph<1, 1, EdgeWeight, NodeWeight>;
    using edge_init_t = graph_t::edge_init_type;
    using edges_init_t = std::initializer_list<std::initializer_list<edge_init_t>>;
    using transition_graph = transition_checker<graph_t>::transition_graph;

    check_exception_thrown<std::logic_error>("", [](){ graph_t{{edge_init_t{0, 2}, edge_init_t{0, 0}}}; });
    check_exception_thrown<std::logic_error>("", [](){ graph_t{{edge_init_t{0, 0}, edge_init_t{0, 0}}}; });
    check_exception_thrown<std::logic_error>("", [](){ graph_t{{edge_init_t{0, 1, 0.2f}, edge_init_t{0, 0, 0.3f}}}; });

    transition_graph trg{
      {
        { // begin 'graph_description::node_0'
          {
            graph_description::node_0x,
            report(""),
            [this](graph_t g) -> graph_t {
              check(equality, "", g.mutate_edge_weight(g.cbegin_edges(0), [](auto& w) { w += 0.2f; return 42; }), 42);
              return g;
            }
          },
          {
            graph_description::node_0x,
            report(""),
            [](graph_t g) -> graph_t {
              g.set_edge_weight(g.cbegin_edges(0), 0.2f);
              return g;
            }
          },
        }, // end 'graph_description::node_0'
        {  // begin 'graph_description::node_0x'
        }  // end 'graph_description::node_0x'
      },
      {
        // 'graph_description::node_0'
        [this]() -> graph_t {
          constexpr graph_t g{{edge_init_t{0, 1}, edge_init_t{0, 0}}};
          check(equivalence, "", g, edges_init_t{{edge_init_t{0, 1}, edge_init_t{0, 0}}});
          check(equality, "", g, graph_t{{edge_init_t{0, 1}, edge_init_t{0, 0}}});

          return g;
        },

        // 'graph_description::node_0x'
        [this]() -> graph_t {
          constexpr graph_t g{{edge_init_t{0, 1, 0.2f}, edge_init_t{0, 0, 0.2f}}};
          check(equivalence, "", g, edges_init_t{{edge_init_t{0, 1, 0.2f}, edge_init_t{0, 0, 0.2f}}});
          check(equality, "", g, graph_t{{edge_init_t{0, 1, 0.2f}, edge_init_t{0, 0, 0.2f}}});

          return g;
        }
      }
    };

    if constexpr(!std::is_empty_v<NodeWeight>)
    {
      using nodes_init_t = std::initializer_list<NodeWeight>;

      // 'graph_description::nodew_0x'
      trg.add_node(        
        [this]() -> graph_t {
          constexpr graph_t g{edges_init_t{{edge_init_t{0, 1, 0.2f}, edge_init_t{0, 0, 0.2f}}}, nodes_init_t{2.1}};

          check(equivalence,
                "",
                g,
                std::pair{edges_init_t{{edge_init_t{0, 1, 0.2f}, edge_init_t{0, 0, 0.2f}}}, nodes_init_t{2.1}});
          check(equality,
                "",
                g,
                graph_t{edges_init_t{{edge_init_t{0, 1, 0.2f}, edge_init_t{0, 0, 0.2f}}},  nodes_init_t{2.1}});

          return g;
        }
      );

      // 'graph_description::nodew_0'
      trg.add_node(
        [this]() -> graph_t {
          constexpr graph_t g{edges_init_t{{edge_init_t{0, 1}, edge_init_t{0, 0}}},  nodes_init_t{2.1}};

          check(equivalence, "", g, std::pair{edges_init_t{{edge_init_t{0, 1}, edge_init_t{0, 0}}}, nodes_init_t{2.1}});
          check(equality, "", g, graph_t{edges_init_t{{edge_init_t{0, 1}, edge_init_t{0, 0}}},  nodes_init_t{2.1}});

          return g;
        }
      );

      trg.join(
        graph_description::node_0,
        graph_description::nodew_0,
        report(""),
        [this](graph_t g) -> graph_t {
          check(equality, "", g.mutate_node_weight(g.cbegin_node_weights(), [](auto& w) { w += 2.1; return 42; }), 42);
          return g;
        }
      );

      trg.join(
        graph_description::node_0,
        graph_description::nodew_0,
        report(""),
        [](graph_t g) -> graph_t {
          g.set_node_weight(g.cbegin_node_weights(), 2.1);
          return g;
        }
      );
    }

    transition_checker<graph_t>::check(report(""), trg, compare{*this});
  }

  void static_undirected_embedded_graph_fundamental_weight_test::test_node_0_0()
  {
    enum graph_description { node_0_0=0, nodew_0_0, node_0x_0, node_0_0x};

    using graph_t = static_embedded_graph<2, 1, float, double>;
    using edge_init_t = graph_t::edge_init_type;
    using edges_init_t = std::initializer_list<std::initializer_list<edge_init_t>>;
    using nodes_init_t = std::initializer_list<double>;
    using transition_graph = transition_checker<graph_t>::transition_graph;

    transition_graph trg{
      {
        { // begin 'graph_description::node_0_0'
          {
            graph_description::nodew_0_0,
            report(""),
            [this](graph_t g) -> graph_t {
              check(equality, "", g.mutate_node_weight(g.cbegin_node_weights(), [](auto& w) { w += 2.1; return 42; }), 42);
              return g;
            }
          },
          {
            graph_description::node_0x_0,
            report(""),
            [this](graph_t g) -> graph_t {
              check(equality, "", g.mutate_edge_weight(g.cbegin_edges(0), [](auto& w) { w += 0.2f; return 42; }), 42);
              return g;
            }
          },
          {
            graph_description::node_0x_0,
            report(""),
            [](graph_t g) -> graph_t {
              g.set_edge_weight(g.cbegin_edges(0), 0.2f);
              return g;
            }
          },
          {
            graph_description::node_0x_0,
            report(""),
            [this](graph_t g) -> graph_t {
              check(equality, "", g.mutate_edge_weight(g.cbegin_edges(0) + 1, [](auto& w) { w += 0.2f; return 42; }), 42);
              return g;
            }
          },
          {
            graph_description::node_0_0x,
            report(""),
            [this](graph_t g) -> graph_t {
              check(equality, "", g.mutate_edge_weight(g.cbegin_edges(0) + 2, [](auto& w) { w += 0.2f; return 42; }), 42);
              return g;
            }
          },
          {
            graph_description::node_0_0x,
            report(""),
            [this](graph_t g) -> graph_t {
              check(equality, "", g.mutate_edge_weight(g.cbegin_edges(0) + 3, [](auto& w) { w += 0.2f; return 42; }), 42);
              return g;
            }
          },
          {
            graph_description::node_0_0x,
            report(""),
            [](graph_t g) -> graph_t {
              g.set_edge_weight(g.cbegin_edges(0)+3, 0.2f);
              return g;
            }
          }
        }, // end 'graph_description::node_0_0'
        {  // begin 'graph_description::nodew_0_0'
        }, // end 'graph_description::nodew_0_0'
        {  // begin 'graph_description::node_0x_0'
        }, // end 'graph_description::node_0x_0'
        {  // begin 'graph_description::nodew_0_0x'
        }, // end 'graph_description::nodew_0_0x'
      },
      {
        // 'graph_description::node_0_0'
        [this]() -> graph_t {
          constexpr graph_t g{{edge_init_t{0, 1}, edge_init_t{0, 0}, edge_init_t{0, 3}, edge_init_t{0, 2}}};
          check(equivalence,
                "",
                g,
                edges_init_t{{edge_init_t{0, 1}, edge_init_t{0, 0}, edge_init_t{0, 3}, edge_init_t{0, 2}}});
          check(equality,
                "",
                g,
                graph_t{{edge_init_t{0, 1}, edge_init_t{0, 0}, edge_init_t{0, 3}, edge_init_t{0, 2}}});

          return g;
        },

        // 'graph_description::nodew_0_0'
        [this]() -> graph_t {
          constexpr graph_t g{edges_init_t{{edge_init_t{0, 1}, edge_init_t{0, 0}, edge_init_t{0, 3}, edge_init_t{0, 2}}}, nodes_init_t{2.1}};

          check(equivalence, "", g, std::pair{edges_init_t{{edge_init_t{0, 1}, edge_init_t{0, 0}, edge_init_t{0, 3}, edge_init_t{0, 2}}}, nodes_init_t{2.1}});
          check(equality, "", g, graph_t{edges_init_t{{edge_init_t{0, 1}, edge_init_t{0, 0}, edge_init_t{0, 3}, edge_init_t{0, 2}}}, nodes_init_t{2.1}});

          return g;
        },

        // 'graph_description::node_0x_0'
        [this]() -> graph_t {
          constexpr graph_t g{{edge_init_t{0, 1, 0.2f}, edge_init_t{0, 0, 0.2f}, edge_init_t{0, 3}, edge_init_t{0, 2}}};
          check(equivalence,
                "",
                g,
                edges_init_t{{edge_init_t{0, 1, 0.2f}, edge_init_t{0, 0, 0.2f}, edge_init_t{0, 3}, edge_init_t{0, 2}}});
          check(equality,
                "",
                g,
                graph_t{{edge_init_t{0, 1, 0.2f}, edge_init_t{0, 0, 0.2f}, edge_init_t{0, 3}, edge_init_t{0, 2}}});

          return g;
        },

        // 'graph_description::node_0_0x'
        [this]() -> graph_t {
          constexpr graph_t g{{edge_init_t{0, 1}, edge_init_t{0, 0}, edge_init_t{0, 3, 0.2f}, edge_init_t{0, 2, 0.2f}}};
          check(equivalence,
                "",
                g,
                edges_init_t{{edge_init_t{0, 1}, edge_init_t{0, 0}, edge_init_t{0, 3, 0.2f}, edge_init_t{0, 2, 0.2f}}});
          check(equality,
                "",
                g,
                graph_t{{edge_init_t{0, 1}, edge_init_t{0, 0}, edge_init_t{0, 3, 0.2f}, edge_init_t{0, 2, 0.2f}}});

          return g;
        }
      }
    };

    transition_checker<graph_t>::check(report(""), trg, compare{*this});
  }

  void static_undirected_embedded_graph_fundamental_weight_test::test_node_0_0interleaved()
  {
    enum graph_description { node_0_0 = 0, nodew_0_0, node_0x_0, node_0_0x };

    using graph_t = static_embedded_graph<2, 1, float, double>;
    using edge_init_t = graph_t::edge_init_type;
    using edges_init_t = std::initializer_list<std::initializer_list<edge_init_t>>;
    using nodes_init_t = std::initializer_list<double>;
    using transition_graph = transition_checker<graph_t>::transition_graph;

    transition_graph trg{
      {
        { // begin 'graph_description::node_0_0'
          {
            graph_description::nodew_0_0,
            report(""),
            [this](graph_t g) -> graph_t {
              check(equality, "", g.mutate_node_weight(g.cbegin_node_weights(), [](auto& w) { w += 2.1; return 42; }), 42);
              return g;
            }
          },
          {
            graph_description::node_0x_0,
            report(""),
            [this](graph_t g) -> graph_t {
              check(equality, "", g.mutate_edge_weight(g.cbegin_edges(0), [](auto& w) { w += 0.2f; return 42; }), 42);
              return g;
            }
          },
          {
            graph_description::node_0x_0,
            report(""),
            [](graph_t g) -> graph_t {
              g.set_edge_weight(g.cbegin_edges(0), 0.2f);
              return g;
            }
          },
          {
            graph_description::node_0x_0,
            report(""),
            [this](graph_t g) -> graph_t {
              check(equality, "", g.mutate_edge_weight(g.cbegin_edges(0) + 2, [](auto& w) { w += 0.2f; return 42; }), 42);
              return g;
            }
          },
          {
            graph_description::node_0_0x,
            report(""),
            [this](graph_t g) -> graph_t {
              check(equality, "", g.mutate_edge_weight(g.cbegin_edges(0) + 1, [](auto& w) { w += 0.2f; return 42; }), 42);
              return g;
            }
          },
          {
            graph_description::node_0_0x,
            report(""),
            [this](graph_t g) -> graph_t {
              check(equality, "", g.mutate_edge_weight(g.cbegin_edges(0) + 3, [](auto& w) { w += 0.2f; return 42; }), 42);
              return g;
            }
          },
          {
            graph_description::node_0_0x,
            report(""),
            [](graph_t g) -> graph_t {
              g.set_edge_weight(g.cbegin_edges(0) + 3, 0.2f);
              return g;
            }
          }
        }, // end 'graph_description::node_0_0'
        {  // begin 'graph_description::nodew_0_0'
        }, // end 'graph_description::nodew_0_0'
        {  // begin 'graph_description::node_0x_0'
        }, // end 'graph_description::node_0x_0'
        {  // begin 'graph_description::nodew_0_0x'
        }, // end 'graph_description::nodew_0_0x'
      },
      {
        // 'graph_description::node_0_0'
        [this]() -> graph_t {
          constexpr graph_t g{{edge_init_t{0, 2}, edge_init_t{0, 3}, edge_init_t{0, 0}, edge_init_t{0, 1}}};
          check(equivalence,
                "",
                g,
                edges_init_t{{edge_init_t{0, 2}, edge_init_t{0, 3}, edge_init_t{0, 0}, edge_init_t{0, 1}}});
          check(equality,
                "",
                g,
                graph_t{{edge_init_t{0, 2}, edge_init_t{0, 3}, edge_init_t{0, 0}, edge_init_t{0, 1}}});

          return g;
        },

        // 'graph_description::nodew_0_0'
        [this]() -> graph_t {
          constexpr graph_t g{edges_init_t{{edge_init_t{0, 2}, edge_init_t{0, 3}, edge_init_t{0, 0}, edge_init_t{0, 1}}}, nodes_init_t{2.1}};
        
          check(equivalence, "", g, std::pair{edges_init_t{{edge_init_t{0, 2}, edge_init_t{0, 3}, edge_init_t{0, 0}, edge_init_t{0, 1}}}, nodes_init_t{2.1}});
          check(equality, "", g, graph_t{edges_init_t{{edge_init_t{0, 2}, edge_init_t{0, 3}, edge_init_t{0, 0}, edge_init_t{0, 1}}}, nodes_init_t{2.1}});
        
          return g;
        },
        
        // 'graph_description::node_0x_0'
        [this]() -> graph_t {
          constexpr graph_t g{{edge_init_t{0, 2, 0.2f}, edge_init_t{0, 3}, edge_init_t{0, 0, 0.2f}, edge_init_t{0, 1}}};
          check(equivalence,
                "",
                g,
                edges_init_t{{edge_init_t{0, 2, 0.2f}, edge_init_t{0, 3}, edge_init_t{0, 0, 0.2f}, edge_init_t{0, 1}}});
          check(equality,
                "",
                g,
                graph_t{{edge_init_t{0, 2, 0.2f}, edge_init_t{0, 3}, edge_init_t{0, 0, 0.2f}, edge_init_t{0, 1}}});
        
          return g;
        },
        
        // 'graph_description::node_0_0x'
        [this]() -> graph_t {
          constexpr graph_t g{{{edge_init_t{0, 2},
                                edge_init_t{0, 3, 0.2f},
                                edge_init_t{0, 0},
                                edge_init_t{0, 1, 0.2f}}}};
          check(equivalence,
                "",
                g,
                edges_init_t{{edge_init_t{0, 2}, edge_init_t{0, 3, 0.2f}, edge_init_t{0, 0}, edge_init_t{0, 1, 0.2f}}});
          check(equality,
                "",
                g,
                graph_t{{edge_init_t{0, 2}, edge_init_t{0, 3, 0.2f}, edge_init_t{0, 0}, edge_init_t{0, 1, 0.2f}}});
        
          return g;
        }
      }
    };

    transition_checker<graph_t>::check(report(""), trg, compare{*this});
  }

  void static_undirected_embedded_graph_fundamental_weight_test::test_node_node()
  {
   enum graph_description { node_node=0, nodew_node, nodew_nodex, nodex_nodew};

    using graph_t = static_embedded_graph<0, 2, float, double>;
    using edge_init_t = graph_t::edge_init_type;
    using edges_init_t = std::initializer_list<std::initializer_list<edge_init_t>>;
    using nodes_init_t = std::initializer_list<double>;
    using transition_graph = transition_checker<graph_t>::transition_graph;

    check_exception_thrown<std::logic_error>("", [](){ graph_t{{}}; });

    transition_graph trg{
      {
        { // begin 'graph_description::node_node'
          {
            graph_description::nodew_node,
            report(""),
            [this](graph_t g) -> graph_t {
              check(equality, "", g.mutate_node_weight(g.cbegin_node_weights(), [](auto& w) { w += 2.1; return 42; }), 42);
              return g;
            }
          },
          {
            graph_description::nodew_node,
            report(""),
            [](graph_t g) -> graph_t {
              g.set_node_weight(g.cbegin_node_weights(), 2.1);
              return g;
            }
          }
        }, // end 'graph_description::node_node'
        {  // begin 'graph_description::nodew_node'
        }, // end 'graph_description::nodew_node'
        {  // begin 'graph_description::nodew_nodex'
          {
            graph_description::nodex_nodew,
            report(""),
            [](graph_t g) -> graph_t {
              g.swap_nodes(0, 1);
              return g;
            }
          },
          {
            graph_description::nodex_nodew,
            report(""),
            [](graph_t g) -> graph_t {
              g.sort_nodes(0, 2, [&g](auto i, auto j){ return g.begin_node_weights()[i] < g.begin_node_weights()[j]; });
              return g;
            }
          },
        }, // end 'graph_description::nodew_nodex'
        {  // begin 'graph_description::nodex_nodew'
        }  // end 'graph_description::nodex_nodew'
      },
      {
        // 'graph_description::node_node'
        [this]() -> graph_t {
          constexpr graph_t g{{}, {}};
          check(equivalence, "", g, edges_init_t{{}, {}});
          check(equality, "", g, graph_t{{}, {}});

          return g;
        },

        // 'graph_description::nodew_node'
        [this]() -> graph_t {
          constexpr graph_t g{edges_init_t{{}, {}},  nodes_init_t{2.1, 0.0}};

          check(equivalence, "", g, std::pair{edges_init_t{{}, {}}, nodes_init_t{2.1, 0.0}});
          check(equality, "", g, graph_t{edges_init_t{{}, {}},  nodes_init_t{2.1, 0.0}});

          return g;
        },

        // 'graph_description::nodew_nodex'
        [this]() -> graph_t {
          constexpr graph_t g{edges_init_t{{}, {}},  nodes_init_t{2.1, -0.7}};

          check(equivalence, "", g, std::pair{edges_init_t{{}, {}}, nodes_init_t{2.1, -0.7}});
          check(equality, "", g, graph_t{edges_init_t{{}, {}},  nodes_init_t{2.1, -0.7}});

          return g;
        },

        // 'graph_description::nodex_nodew'
        [this]() -> graph_t {
          constexpr graph_t g{edges_init_t{{}, {}},  nodes_init_t{-0.7, 2.1}};

          check(equivalence, "", g, std::pair{edges_init_t{{}, {}}, nodes_init_t{-0.7, 2.1}});
          check(equality, "", g, graph_t{edges_init_t{{}, {}},  nodes_init_t{ -0.7, 2.1}});

          return g;
        }
      }
    };

    transition_checker<graph_t>::check(report(""), trg, compare{*this});
  }

  void static_undirected_embedded_graph_fundamental_weight_test::test_node_1_node_0()
  {
    enum graph_description { node_1_node_0 = 0, node_1u_node_0u, nodew_1u_node_0u, node_1u_nodew_0u};

    using graph_t = static_embedded_graph<1, 2, float, double>;
    using edge_init_t = graph_t::edge_init_type;
    using edges_init_t = std::initializer_list<std::initializer_list<edge_init_t>>;
    using nodes_init_t = std::initializer_list<double>;
    using transition_graph = transition_checker<graph_t>::transition_graph;

    transition_graph trg{
      {
        { // begin 'graph_description::node_1_node_0'
          {
            graph_description::node_1u_node_0u,
            report(""),
            [](graph_t g) -> graph_t {
              g.set_edge_weight(g.cbegin_edges(0), 0.2f);
              return g;
            }
          },
          {
            graph_description::node_1u_node_0u,
            report(""),
            [](graph_t g) -> graph_t {
              g.set_edge_weight(g.cbegin_edges(1), 0.2f);
              return g;
            }
          }
        }, // end 'graph_description::node_1_node_0'
        {  // begin 'graph_description::node_1u_node_0u'
          {
            graph_description::nodew_1u_node_0u,
            report(""),
            [](graph_t g) -> graph_t {
              g.set_node_weight(g.cbegin_node_weights(), 2.1);
              return g;
            }
          },
          {
            graph_description::node_1u_nodew_0u,
            report(""),
            [](graph_t g) -> graph_t {
              g.set_node_weight(g.cbegin_node_weights()+1, 2.1);
              return g;
            }
          }
        }, // end 'graph_description::node_1u_node_0u'
        {  // begin 'graph_description::nodew_1u_node_0u'
          {
            graph_description::node_1u_nodew_0u,
            report(""),
            [](graph_t g) -> graph_t {
              g.swap_nodes(0, 1);
              return g;
            }
          }
        }, // end 'graph_description::nodew_1u_node_0u'
        {  // begin 'graph_description::nodew_1u_nodew_0u'
          {
            graph_description::nodew_1u_node_0u,
            report(""),
            [](graph_t g) -> graph_t {
              g.swap_nodes(0, 1);
              return g;
            }
          }
        }  // end 'graph_description::nodew_1u_nodew_0u'
      },
      {
        // 'graph_description::node_1_node_0'
        [this]() -> graph_t {
          constexpr graph_t g{{edge_init_t{1, 0}}, {edge_init_t{0, 0}}};
          check(equivalence, "", g, edges_init_t{{edge_init_t{1, 0}}, {edge_init_t{0, 0}}});
          check(equality, "", g, graph_t{{edge_init_t{1, 0}}, {edge_init_t{0, 0}}});

          return g;
        },

        // 'graph_description::node_1u_node_0u'
        [this]() -> graph_t {
          constexpr graph_t g{{edge_init_t{1, 0, 0.2f}}, {edge_init_t{0, 0, 0.2f}}};
          check(equivalence, "", g, edges_init_t{{edge_init_t{1, 0, 0.2f}}, {edge_init_t{0, 0, 0.2f}}});
          check(equality, "", g, graph_t{{edge_init_t{1, 0, 0.2f}}, {edge_init_t{0, 0, 0.2f}}});

          return g;
        },

        // 'graph_description::nodew_1u_node_0u'
        [this]() -> graph_t {
          constexpr graph_t g{edges_init_t{{edge_init_t{1, 0, 0.2f}}, {edge_init_t{0, 0, 0.2f}}},
                              nodes_init_t{2.1, 0.0}};
          check(equivalence,
                "",
                g,
                std::pair{edges_init_t{{edge_init_t{1, 0, 0.2f}}, {edge_init_t{0, 0, 0.2f}}}, nodes_init_t{2.1, 0.0}});
          check(equality,
                "",
                g,
                graph_t{edges_init_t{{edge_init_t{1, 0, 0.2f}}, {edge_init_t{0, 0, 0.2f}}}, nodes_init_t{2.1, 0.0}});

          return g;
        },

        // 'graph_description::nodew_1u_node_0u'
        [this]() -> graph_t {
          constexpr graph_t g{edges_init_t{{edge_init_t{1, 0, 0.2f}}, {edge_init_t{0, 0, 0.2f}}},
                              nodes_init_t{0.0, 2.1}};
          check(equivalence,
                "",
                g,
                std::pair{edges_init_t{{edge_init_t{1, 0, 0.2f}}, {edge_init_t{0, 0, 0.2f}}}, nodes_init_t{0.0, 2.1}});
          check(equality,
                "",
                g,
                graph_t{edges_init_t{{edge_init_t{1, 0, 0.2f}}, {edge_init_t{0, 0, 0.2f}}}, nodes_init_t{0.0, 2.1}});

          return g;
        }
      }
    };

    transition_checker<graph_t>::check(report(""), trg, compare{*this});
  }

  void static_undirected_embedded_graph_fundamental_weight_test::test_node_1_1_node_0_0()
  {
    enum graph_description { node_1_1_node_0_0 = 0, node_1u_1_node_0u_0, nodew_1u_1_node_0u_0, node_1u_1_nodew_0u_0 };

    using graph_t = static_embedded_graph<2, 2, float, double>;
    using edge_init_t = graph_t::edge_init_type;
    using edges_init_t = std::initializer_list<std::initializer_list<edge_init_t>>;
    using nodes_init_t = std::initializer_list<double>;
    using transition_graph = transition_checker<graph_t>::transition_graph;

    transition_graph trg{
     {
       {  // begin 'graph_description::node_1_1_node_0_0'
         {
           graph_description::node_1u_1_node_0u_0,
           report(""),
           [](graph_t g) -> graph_t {
             g.set_edge_weight(g.cbegin_edges(0), -0.2f);
             return g;
           }
         },
         {
            graph_description::node_1u_1_node_0u_0,
            report(""),
            [this](graph_t g) -> graph_t {
              check(equality, "", g.mutate_edge_weight(g.cbegin_edges(0), [](auto& w) { w -= 0.2f; return 42; }), 42);
              return g;
            }
         },
         {
           graph_description::node_1u_1_node_0u_0,
           report(""),
           [](graph_t g) -> graph_t {
             g.set_edge_weight(g.cbegin_edges(1), -0.2f);
             return g;
           }
         },
         {
            graph_description::node_1u_1_node_0u_0,
            report(""),
            [this](graph_t g) -> graph_t {
              check(equality, "", g.mutate_edge_weight(g.cbegin_edges(1), [](auto& w) { w -= 0.2f; return 42; }), 42);
              return g;
            }
         }
       }, // end 'graph_description::node_1_1_node_0_0'
       {  // begin 'graph_description::node_1u_1_node_0u_0'
         {
            graph_description::node_1u_1_node_0u_0,
            report(""),
            [](graph_t g) -> graph_t {
              g.swap_nodes(0, 1);
              return g;
            }
         }
       }, // end 'graph_description::node_1u_1_node_0u_0'
       {  // begin 'graph_description::nodew_1u_1_node_0u_0'
         {
            graph_description::node_1u_1_nodew_0u_0,
            report(""),
            [](graph_t g) -> graph_t {
              g.swap_nodes(0, 1);
              return g;
            }
         }
       }, // end 'graph_description::nodew_1u_1_node_0_0u'
       {  // begin 'graph_description::node_1u_1_nodew_0u_0'
         {
            graph_description::nodew_1u_1_node_0u_0,
            report(""),
            [](graph_t g) -> graph_t {
              g.swap_nodes(1, 0);
              return g;
            }
         }
       }, // end 'graph_description::node_1u_1_nodew_0u_0'
     },
     {
       // 'graph_description::node_1_1_node_0_0'
       [this]() -> graph_t {
         constexpr graph_t g{{edge_init_t{1, 0}, edge_init_t{1, 1}}, {edge_init_t{0, 0}, edge_init_t{0, 1}}};
         check(equivalence,
               "",
               g,
               edges_init_t{{edge_init_t{1, 0}, edge_init_t{1, 1}}, {edge_init_t{0, 0}, edge_init_t{0, 1}}});
         check(equality,
               "",
               g,
               graph_t{{edge_init_t{1, 0}, edge_init_t{1, 1}}, {edge_init_t{0, 0}, edge_init_t{0, 1}}});

         return g;
       },

      // 'graph_description::node_1u_1_node_0u_0'
      [this]() -> graph_t {
        constexpr graph_t g{{edge_init_t{1, 0, -0.2f}, edge_init_t{1, 1}},
                            {edge_init_t{0, 0, -0.2f}, edge_init_t{0, 1}}};
        check(equivalence,
              "",
              g,
              edges_init_t{{edge_init_t{1, 0, -0.2f}, edge_init_t{1, 1}},
                           {edge_init_t{0, 0, -0.2f}, edge_init_t{0, 1}}});
        check(equality,
              "",
              g,
              graph_t{{edge_init_t{1, 0, -0.2f}, edge_init_t{1, 1}}, {edge_init_t{0, 0, -0.2f}, edge_init_t{0, 1}}});

        return g;
      },

      // 'graph_description::nodew_1u_1_node_0u_0'
      [this]() -> graph_t {
        constexpr graph_t g{edges_init_t{{edge_init_t{1, 0, -0.2f}, edge_init_t{1, 1}}, {edge_init_t{0, 0, -0.2f}, edge_init_t{0, 1}}}, nodes_init_t{2.1, 0.0}};
        check(equivalence, "", g, std::pair{edges_init_t{{edge_init_t{1, 0, -0.2f}, edge_init_t{1, 1}}, {edge_init_t{0, 0, -0.2f}, edge_init_t{0, 1}}}, nodes_init_t{2.1, 0.0}});
        check(equality, "", g, graph_t{edges_init_t{{edge_init_t{1, 0, -0.2f}, edge_init_t{1, 1}}, {edge_init_t{0, 0, -0.2f}, edge_init_t{0, 1}}}, nodes_init_t{2.1, 0.0}});

        return g;
      },

      // 'graph_description::node_1u_1_nodew_0u_0'
      [this]() -> graph_t {
        constexpr graph_t g{edges_init_t{{edge_init_t{1, 0, -0.2f}, edge_init_t{1, 1}}, {edge_init_t{0, 0, -0.2f}, edge_init_t{0, 1}}}, nodes_init_t{0.0, 2.1}};
        check(equivalence, "", g, std::pair{edges_init_t{{edge_init_t{1, 0, -0.2f}, edge_init_t{1, 1}}, {edge_init_t{0, 0, -0.2f}, edge_init_t{0, 1}}}, nodes_init_t{0.0, 2.1}});
        check(equality, "", g, graph_t{edges_init_t{{edge_init_t{1, 0, -0.2f}, edge_init_t{1, 1}}, {edge_init_t{0, 0, -0.2f}, edge_init_t{0, 1}}}, nodes_init_t{0.0, 2.1}});

        return g;
      },
     }
    };

    transition_checker<graph_t>::check(report(""), trg, compare{*this});
  }

  void static_undirected_embedded_graph_fundamental_weight_test::test_node_1_1_node_0_0interleaved()
  {
    enum graph_description { node_1_1_node_0_0 = 0, node_1u_1_node_0_0u, node_1_1u_node_0u_0 };

    using graph_t = static_embedded_graph<2, 2, float, double>;
    using edge_init_t = graph_t::edge_init_type;
    using edges_init_t = std::initializer_list<std::initializer_list<edge_init_t>>;
    using transition_graph = transition_checker<graph_t>::transition_graph;

    transition_graph trg{
     {
       {  // begin 'graph_description::node_1_1_node_0_0'
         {
           graph_description::node_1u_1_node_0_0u,
           report(""),
           [](graph_t g) -> graph_t {
             g.set_edge_weight(g.cbegin_edges(0), -0.2f);
             return g;
           }
         },
         {
            graph_description::node_1u_1_node_0_0u,
            report(""),
            [this](graph_t g) -> graph_t {
              check(equality, "", g.mutate_edge_weight(g.cbegin_edges(0), [](auto& w) { w -= 0.2f; return 42; }), 42);
              return g;
            }
         },
         {
           graph_description::node_1u_1_node_0_0u,
           report(""),
           [](graph_t g) -> graph_t {
             g.set_edge_weight(g.cbegin_edges(1)+1, -0.2f);
             return g;
           }
         },
         {
            graph_description::node_1u_1_node_0_0u,
            report(""),
            [this](graph_t g) -> graph_t {
              check(equality, "", g.mutate_edge_weight(g.cbegin_edges(1)+1, [](auto& w) { w -= 0.2f; return 42; }), 42);
              return g;
            }
         }
       }, // end 'graph_description::node_1_1_node_0_0'
       {  // begin 'graph_description::node_1u_1_node_0_0u'
         {
            graph_description::node_1_1u_node_0u_0,
            report(""),
            [](graph_t g) -> graph_t {
              g.swap_nodes(0, 1);
              return g;
            }
         }
       }, // end 'graph_description::node_1u_1_node_0u_0'
       {  // begin 'graph_description::nodew_1_1u_node_0u_0'
         {
            graph_description::node_1u_1_node_0_0u,
            report(""),
            [](graph_t g) -> graph_t {
              g.swap_nodes(0, 1);
              return g;
            }
         }
       }, // end 'graph_description::nodew_1_1u_node_0_0u'
     },
     {
       // 'graph_description::node_1_1_node_0_0'
       [this]() -> graph_t {
         constexpr graph_t g{{edge_init_t{1, 1}, edge_init_t{1, 0}}, {edge_init_t{0, 1}, edge_init_t{0, 0}}};
         check(equivalence,
               "",
               g,
               edges_init_t{{edge_init_t{1, 1}, edge_init_t{1, 0}}, {edge_init_t{0, 1}, edge_init_t{0, 0}}});
         check(equality,
               "",
               g,
               graph_t{{edge_init_t{1, 1}, edge_init_t{1, 0}}, {edge_init_t{0, 1}, edge_init_t{0, 0}}});

         return g;
       },

      // 'graph_description::node_1u_1_node_0_0u'
      [this]() -> graph_t {
        constexpr graph_t g{{edge_init_t{1, 1, -0.2f}, edge_init_t{1, 0}},
                            {edge_init_t{0, 1}, edge_init_t{0, 0, -0.2f}}};
        check(equivalence,
              "",
              g,
              edges_init_t{{edge_init_t{1, 1, -0.2f}, edge_init_t{1, 0}},
                           {edge_init_t{0, 1}, edge_init_t{0, 0, -0.2f}}});
        check(equality,
              "",
              g,
              graph_t{{edge_init_t{1, 1, -0.2f}, edge_init_t{1, 0}}, {edge_init_t{0, 1}, edge_init_t{0, 0, -0.2f}}});

        return g;
      },

      // 'graph_description::node_1_1u_node_0u_0'
      [this]() -> graph_t {
        constexpr graph_t g{{edge_init_t{1, 1}, edge_init_t{1, 0, -0.2f}},
                            {edge_init_t{0, 1, -0.2f}, edge_init_t{0, 0}}};
        check(equivalence,
              "",
              g,
              edges_init_t{{edge_init_t{1, 1}, edge_init_t{1, 0, -0.2f}},
                           {edge_init_t{0, 1, -0.2f}, edge_init_t{0, 0}}});
        check(equality,
              "",
              g,
              graph_t{{edge_init_t{1, 1}, edge_init_t{1, 0, -0.2f}}, {edge_init_t{0, 1, -0.2f}, edge_init_t{0, 0}}});

        return g;
      }
     }
    };

    transition_checker<graph_t>::check(report(""), trg, compare{*this});
  }
}
