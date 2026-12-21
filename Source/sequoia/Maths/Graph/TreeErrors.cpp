////////////////////////////////////////////////////////////////////
//                Copyright Oliver J. Rosten 2026.                //
// Distributed under the GNU GENERAL PUBLIC LICENSE, Version 3.0. //
//    (See accompanying file LICENSE.md or copy at                //
//          https://www.gnu.org/licenses/gpl-3.0.en.html)         //
////////////////////////////////////////////////////////////////////

#include "sequoia/Maths/Graph/TreeErrors.hpp"

#include <format>

namespace sequoia::maths::tree_errors
{
  [[nodiscard]]
  std::string root_displacing_insertion_message(const std::size_t order)
  {
    return std::format("insertion at position 0 would displace the root - graph order is {}", order);
  }

  [[nodiscard]]
  std::string root_displacing_swap_message(const std::size_t i, const std::size_t j)
  {
    return std::format("swap of node {} with node {} would displace the root", i, j);
  }

  [[nodiscard]]
  std::string node_ordered_before_root_message(const std::size_t node)
  {
    return std::format("comparator orders node {} before the root", node);
  }
}
