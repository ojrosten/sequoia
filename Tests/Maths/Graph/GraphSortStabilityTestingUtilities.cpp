////////////////////////////////////////////////////////////////////
//                Copyright Oliver J. Rosten 2027.                //
// Distributed under the GNU GENERAL PUBLIC LICENSE, Version 3.0. //
//    (See accompanying file LICENSE.md or copy at                //
//          https://www.gnu.org/licenses/gpl-3.0.en.html)         //
////////////////////////////////////////////////////////////////////

#include "GraphSortStabilityTestingUtilities.hpp"

#include <algorithm>
#include <numeric>
#include <utility>

namespace sequoia::testing
{
  static_assert(   (1 < stability_check_equivalence_class_count)
                && (stability_check_equivalence_class_count < stability_check_node_count));

  [[nodiscard]]
  stability_check_weights_type ascending_stability_check_weights()
  {
    stability_check_weights_type weights{};
    std::ranges::iota(weights, 0uz);
    return weights;
  }

  [[nodiscard]]
  stability_check_weights_type remainder_sorted_stability_check_weights()
  {
    auto remainderThenWeight{
      [](std::size_t weight) { return std::pair{weight % stability_check_equivalence_class_count, weight}; }
    };

    auto weights{ascending_stability_check_weights()};
    std::ranges::sort(weights, {}, remainderThenWeight);
    return weights;
  }
}
