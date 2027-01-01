////////////////////////////////////////////////////////////////////
//                Copyright Oliver J. Rosten 2027.                //
// Distributed under the GNU GENERAL PUBLIC LICENSE, Version 3.0. //
//    (See accompanying file LICENSE.md or copy at                //
//          https://www.gnu.org/licenses/gpl-3.0.en.html)         //
////////////////////////////////////////////////////////////////////

#include "GraphSortStabilityTestingUtilities.hpp"

namespace sequoia::testing
{
  static_assert(   (1 < stability_check_equivalence_class_count)
                && (stability_check_equivalence_class_count < stability_check_node_count));
}
