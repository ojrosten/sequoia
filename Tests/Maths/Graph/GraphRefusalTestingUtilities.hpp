////////////////////////////////////////////////////////////////////
//                Copyright Oliver J. Rosten 2026.                //
// Distributed under the GNU GENERAL PUBLIC LICENSE, Version 3.0. //
//    (See accompanying file LICENSE.md or copy at                //
//          https://www.gnu.org/licenses/gpl-3.0.en.html)         //
////////////////////////////////////////////////////////////////////

#pragma once

/** \file
    \brief A function that adds to a transition graph a self-loop whose
           transition checks that an operation throws.
 */

#include "sequoia/TestFramework/FreeTestCore.hpp"
#include "sequoia/TestFramework/StateTransitionUtilities.hpp"
#include "sequoia/TextProcessing/Indent.hpp"

#include <concepts>
#include <cstddef>
#include <format>
#include <string>
#include <string_view>
#include <utility>

namespace sequoia::testing
{
  /** \brief Adds to `trg` a self-loop at `host` whose transition checks,
             through `test`, that `operation` throws an `Exception`.

      The self-loop's prediction is `host`'s state, so a check function
      which compares states checks that `operation`, in throwing, leaves
      the state unchanged.
   */
  template<class T, class Exception, test_mode Mode, class Extender, class Operation>
    requires std::invocable<const Operation&, T&>
  void add_refusal(basic_test<Mode, Extender>& test,
                   typename transition_checker<T>::transition_graph& trg,
                   std::string_view context,
                   const std::size_t host,
                   std::string description,
                   Operation operation)
  {
    const auto message{append_lines(context, std::format("Transition from node {} to {}", host, host), description)};

    trg.join(
      host,
      host,
      std::move(description),
      [&test, message, operation](T t) -> T {
        test.template check_exception_thrown<Exception>(
          {message, no_source_location},
          [&t, &operation]() { operation(t); }
        );

        return t;
      }
    );
  }
}
