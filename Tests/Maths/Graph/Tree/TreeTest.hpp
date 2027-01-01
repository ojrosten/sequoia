////////////////////////////////////////////////////////////////////
//                Copyright Oliver J. Rosten 2021.                //
// Distributed under the GNU GENERAL PUBLIC LICENSE, Version 3.0. //
//    (See accompanying file LICENSE.md or copy at                //
//          https://www.gnu.org/licenses/gpl-3.0.en.html)         //
////////////////////////////////////////////////////////////////////

#pragma once

/** \file */

#include "TreeTestingUtilities.hpp"

namespace sequoia::testing
{
  class tree_test final : public regular_test
  {
  public:
    using regular_test::regular_test;

    [[nodiscard]]
    static std::filesystem::path source_file();

    void run_tests();
  private:
    void test_constraints();

    template<maths::dynamic_tree Tree>
    void test_sort_nodes_constraints();

    void test_forest_beneath_constraints();

    void test_root_order_check_constraints();

    void test_constant_evaluation();

    template<maths::dynamic_tree Tree>
    void test_constant_evaluation_of();

    void test_node_weighted_trees();

    template<maths::dynamic_tree Tree>
    void test_node_weighted_trees_of();

    template<maths::dynamic_tree Tree>
    void test_tree();

    template<maths::dynamic_tree Tree>
    void test_root_fixed_at_zero();

    template<maths::dynamic_tree Tree>
    void test_insertion_parent();

    void test_unweighted_trees();

    template<maths::dynamic_tree Tree>
    void test_tree_unweighted_nodes();

    void test_insertion_failures();

    template<maths::dynamic_tree Tree>
    void test_insertion_failures_of();

    void test_forest_ranges();

    void test_adaptors_at_absent_nodes();
  };
}
