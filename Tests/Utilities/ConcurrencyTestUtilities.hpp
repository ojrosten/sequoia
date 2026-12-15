////////////////////////////////////////////////////////////////////
//                Copyright Oliver J. Rosten 2026.                //
// Distributed under the GNU GENERAL PUBLIC LICENSE, Version 3.0. //
//    (See accompanying file LICENSE.md or copy at                //
//          https://www.gnu.org/licenses/gpl-3.0.en.html)         //
////////////////////////////////////////////////////////////////////

#pragma once

/** \file
    \brief Utilities for bounding a test's waits.
*/

#include <chrono>
#include <future>

namespace sequoia::testing
{
  /** \brief A deadline meant to be far longer than any wait that the code
             under test ends, such as a wait for a task to run or for a push
             to wake a pop, so that only a hang reaches it.
   */
  inline constexpr std::chrono::seconds deadline_for_a_hang{5};

  /** \brief Waits at most `deadline` for `f`'s result, and returns whether
             `f` is valid and its `get` then waits on no other thread: its
             result is ready, or its function is deferred.
   */
  template<class T>
  [[nodiscard]]
  bool try_wait_for_result(const std::future<T>& f, const std::chrono::seconds deadline)
  {
    return f.valid() && (f.wait_for(deadline) != std::future_status::timeout);
  }
}
