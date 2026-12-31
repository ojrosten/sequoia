////////////////////////////////////////////////////////////////////
//                Copyright Oliver J. Rosten 2026.                //
// Distributed under the GNU GENERAL PUBLIC LICENSE, Version 3.0. //
//    (See accompanying file LICENSE.md or copy at                //
//          https://www.gnu.org/licenses/gpl-3.0.en.html)         //
////////////////////////////////////////////////////////////////////

#pragma once

/** \file
    \brief Utilities for the tests of concurrency: bounding a test's waits,
           and collecting the results of repeated calls.
*/

#include <algorithm>
#include <chrono>
#include <concepts>
#include <cstddef>
#include <future>
#include <iterator>
#include <type_traits>
#include <utility>
#include <vector>

namespace sequoia::testing
{
  /** \brief A deadline meant to be far longer than any wait that the code
             under test ends, such as a wait for a task to run or for a push
             to wake a pop, so that only a hang reaches it.

      On GitHub's Windows runners, under AddressSanitizer, such waits have
      taken more than 5 seconds. The slowest run measured there of a whole test
      with such waits took 45 seconds, so the deadline exceeds each wait in it.
   */
  inline constexpr std::chrono::seconds deadline_for_a_hang{60};

  /** \brief Waits until `end` at the latest for `f`'s result, and returns
             whether `f` is valid and its result is ready, so `false` for a
             deferred function that has not run.
   */
  template<class T>
  [[nodiscard]]
  bool try_wait_for_result_until(const std::future<T>& f, const std::chrono::steady_clock::time_point end)
  {
    return f.valid() && (f.wait_until(end) == std::future_status::ready);
  }

  /** \brief Waits at most `deadline` for `f`'s result, and returns whether
             `f` is valid and its result is ready, so `false` for a
             deferred function that has not run.
   */
  template<class T>
  [[nodiscard]]
  bool try_wait_for_result(const std::future<T>& f, const std::chrono::seconds deadline)
  {
    return try_wait_for_result_until(f, std::chrono::steady_clock::now() + deadline);
  }

  /** \brief Calls `fn` `n` times, and returns the results. */
  template<class Fn>
  [[nodiscard]]
  std::vector<std::invoke_result_t<Fn&>> call_repeatedly(const std::size_t n, Fn fn)
    requires std::invocable<Fn&>
  {
    // An algorithm, not a view, since each call may have effects
    std::vector<std::invoke_result_t<Fn&>> results{};
    results.reserve(n);
    std::generate_n(std::back_inserter(results), n, std::move(fn));
    return results;
  }
}
