////////////////////////////////////////////////////////////////////
//                Copyright Oliver J. Rosten 2021.                //
// Distributed under the GNU GENERAL PUBLIC LICENSE, Version 3.0. //
//    (See accompanying file LICENSE.md or copy at                //
//          https://www.gnu.org/licenses/gpl-3.0.en.html)         //
////////////////////////////////////////////////////////////////////

#pragma once

/** \file */

#include "sequoia/TestFramework/FreeTestCore.hpp"
#include "sequoia/PlatformSpecific/PlatformDiscriminators.hpp"

#include <string>

namespace sequoia::testing
{
  class output_free_test final : public free_test
  {
  public:
    using free_test::free_test;

    [[nodiscard]]
    static std::filesystem::path source_file();

    void run_tests();
  private:
    void test_emphasise();

    void test_display_character();

    void test_exception_message();

    void test_tidy_name();

    void test_spans();

    void test_template_argument_values();

    void test_array_iterators();

    void test_relative_reporting_path();

    void test_absolute_reporting_path();

    /** Checks that `tidy_name` respells `name` as `prediction`, and that
        `tidy_name`, given that result with the same `compiler`, returns it
        unchanged.

        A name that `tidy_name` returns unchanged on every platform gets a
        plain check instead: a second pass would repeat the first, so a check
        of the second pass could fail only where the plain check fails.
     */
    template<compiler_flavour F>
    void check_idempotent_tidy_name(const reporter& description,
                                    std::string name,
                                    compiler_flavour_constant<F> compiler,
                                    const std::string& prediction);
  };
}
