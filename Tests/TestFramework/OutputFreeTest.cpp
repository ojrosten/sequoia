////////////////////////////////////////////////////////////////////
//                Copyright Oliver J. Rosten 2021.                //
// Distributed under the GNU GENERAL PUBLIC LICENSE, Version 3.0. //
//    (See accompanying file LICENSE.md or copy at                //
//          https://www.gnu.org/licenses/gpl-3.0.en.html)         //
////////////////////////////////////////////////////////////////////

#include "OutputFreeTest.hpp"
#include "sequoia/TestFramework/Output.hpp"
#include "sequoia/Streaming/Streaming.hpp"

#include <array>
#include <concepts>
#include <format>
#include <limits>
#include <ranges>
#include <span>
#include <utility>

namespace sequoia::testing
{
  using namespace std::string_literals;
  namespace fs = std::filesystem;

  namespace
  {
    /** The text after the first `open` and before the first `close` */
    [[nodiscard]]
    std::string text_between(std::string_view text, char open, char close)
    {
      const auto start{text.find(open) + 1};
      return std::string{text.substr(start, text.find(close) - start)};
    }
  }

  namespace template_argument_fixtures
  {
    template<std::floating_point T>
    struct bounds
    {
      T lower, upper;
    };

    template<class T, class U>
    struct two_members
    {
      T first;
      U second;
    };

    struct inner
    {
      float value;
    };

    struct outer
    {
      inner nested;
      float value;
    };

    struct point3
    {
      float x, y;
    };

    enum class member_enum { a, b };

    template<class T, class U>
    struct enclosing
    {
      enum class nested { a, b };
    };

    template<auto Value>
    struct value_holder {};

    template<class T>
    struct type_holder {};

    template<auto Value, class T>
    struct value_and_type_holder {};

    struct inff {};

    struct inff_leading {};

    struct trailing_inff {};

    struct nanf {};

    struct Lf0ffc00000 {};

    struct Lfffc0000x {};

    namespace scope_ending_in_2
    {
      struct inff {};
    }

    constexpr float       float_infinity      {std::numeric_limits<float>::infinity()};
    constexpr double      double_infinity     {std::numeric_limits<double>::infinity()};
    constexpr long double long_double_infinity{std::numeric_limits<long double>::infinity()};

    constexpr float       float_nan      {std::numeric_limits<float>::quiet_NaN()};
    constexpr double      double_nan     {std::numeric_limits<double>::quiet_NaN()};
    constexpr long double long_double_nan{std::numeric_limits<long double>::quiet_NaN()};
  }

  [[nodiscard]]
  fs::path output_free_test::source_file()
  {
    return std::source_location::current().file_name();
  }

  void output_free_test::run_tests()
  {
    test_emphasise();
    test_display_character();
    test_exception_message();
    test_tidy_name();
    test_spans();
    test_template_argument_values();
    test_array_iterators();
    test_relative_reporting_path();
    test_absolute_reporting_path();
  }

  void output_free_test::test_emphasise()
  {
    check(equality, "Emphasis", emphasise("foo"), "--foo--"s);
    check(equality, "Nothing to emphasise", emphasise(""), ""s);
  }

  void output_free_test::test_display_character()
  {
    check(equality, "", display_character('\n'), "'\\n'"s);
    check(equality, "", display_character('\t'), "'\\t'"s);
    check(equality, "", display_character('\0'), "'\\0'"s);
    check(equality, "", display_character(' '), "' '"s);

    check(equality, "The first printable ASCII character after the space", display_character('!'), "!"s);
    check(equality, "The last printable ASCII character",                   display_character('~'), "~"s);
    check(equality, "The delete character",                                 display_character('\x7f'), "'\\x7f'"s);

    check(equality, "A printable wide character",               display_character(L'a'), "a"s);
    check(equality, "A control character with no named escape", display_character('\x1b'), "'\\x1b'"s);
    check(equality, "A byte of a multi-byte UTF-8 character",   display_character('\xc3'), "'\\xc3'"s);
    check(equality, "A UTF-8 code unit beyond ASCII",           display_character(char8_t{0xc3}), "'\\xc3'"s);
    check(equality, "A UTF-16 code unit beyond ASCII",          display_character(u'\u00e9'), "'\\xe9'"s);
    check(equality, "A code point whose low byte is a newline", display_character(U'\u010a'), "'\\x10a'"s);
    check(equality,
          "A code point beyond the basic multilingual plane",
          display_character(U'\U0001f600'),
          "'\\x1f600'"s
    );
  }

  void output_free_test::test_exception_message()
  {
    const fs::path file{"Tests/foo.cpp"};
    const top_level_check_exit_info duringCheck     {.via_exception{true},  .message{"Check"}},
                                    duringEmptyCheck{.via_exception{true},  .message{""}},
                                    afterEmptyCheck {.via_exception{false}, .message{""}};

    auto checkMessage{
      [this](const reporter& description, std::string_view message, std::string_view fileName) {
        write_to_file(working_materials() /= fileName, message, std::ios_base::out);
        check(equivalence, description, working_materials() /= fileName, predictive_materials() /= fileName);
      }
    };

    checkMessage("An exception thrown before any check",
                 exception_message("Unexpected", file, std::nullopt, "Oops"),
                 "ExceptionBeforeAnyCheck.txt");

    checkMessage("An exception thrown during a check with a description",
                 exception_message("Unexpected", file, duringCheck, "Oops"),
                 "ExceptionDuringCheck.txt");

    checkMessage("An exception thrown during a check with an empty description",
                 exception_message("Unexpected", file, duringEmptyCheck, "Oops"),
                 "ExceptionDuringEmptyCheck.txt");

    checkMessage("An exception thrown after a check with an empty description",
                 exception_message("Unexpected", file, afterEmptyCheck, "Oops"),
                 "ExceptionAfterEmptyCheck.txt");
  }

  void output_free_test::test_tidy_name()
  {
    check_idempotent_tidy_name("", "(some enum)0", clang_type{}, "0");
    check_idempotent_tidy_name("", "<0f>",         clang_type{}, "<0>");
    check_idempotent_tidy_name("", "<0ul>",        clang_type{}, "<0>");
    check_idempotent_tidy_name("", "<1ul, 0f>",    clang_type{}, "<1, 0>");
    check_idempotent_tidy_name("", "<2ul, 1f>",    clang_type{}, "<2, 1>");
    check(equality, "", tidy_name("<textued_2d>", clang_type{}), "<textued_2d>"s);

    check_idempotent_tidy_name(
      "A hexadecimal float, as libc++abi writes one",
      "value_holder<0x1.8p+0>",
      clang_type{},
      "value_holder<1.500000>"
    );

    check_idempotent_tidy_name(
      "A negative hexadecimal float with a suffix",
      "value_holder<-0x1p-2f>",
      clang_type{},
      "value_holder<-0.250000>"
    );

    check_idempotent_tidy_name("", "struct foo", msvc_type{}, "foo");
    check_idempotent_tidy_name("MSVC function type",         "int __cdecl(void)",    msvc_type{}, "int ()");
    check_idempotent_tidy_name("MSVC pointer to function",   "int (__cdecl*)(void)", msvc_type{}, "int (*)()");
    check_idempotent_tidy_name("MSVC reference to function", "int (__cdecl&)(void)", msvc_type{}, "int (&)()");
    check_idempotent_tidy_name("MSVC parameter list kept",   "int (__cdecl*)(int)",  msvc_type{}, "int (*)(int)");
    check_idempotent_tidy_name(
      "MSVC pointer to function as a template argument",
      "reset_on_move<int (__cdecl*)(void),0>",
      msvc_type{},
      "reset_on_move<int (*)(), 0>"
    );

    check_idempotent_tidy_name(
      "MSVC pointer to function with a class parameter",
      "void (__cdecl*)(class A)",
      msvc_type{},
      "void (*)(A)"
    );

    check_idempotent_tidy_name(
      "MSVC pointer to function with two class parameters",
      "void (__cdecl*)(class A,class B)",
      msvc_type{},
      "void (*)(A, B)"
    );

    check_idempotent_tidy_name(
      "MSVC pointer to function with a struct parameter",
      "void (__cdecl*)(struct S)",
      msvc_type{},
      "void (*)(S)"
    );

    check_idempotent_tidy_name(
      "MSVC pointer to function with an enum parameter",
      "void (__cdecl*)(enum E)",
      msvc_type{},
      "void (*)(E)"
    );

    check_idempotent_tidy_name(
      "MSVC pointer to function with a union parameter",
      "void (__cdecl*)(union U)",
      msvc_type{},
      "void (*)(U)"
    );

    check_idempotent_tidy_name(
      "An identifier ending in class, before a qualifier",
      "struct W<class subclass const * __ptr64>",
      msvc_type{},
      "W<subclass const*>"
    );

    check_idempotent_tidy_name("__int64",          "__int64",          msvc_type{}, "long long");
    check_idempotent_tidy_name("unsigned __int64", "unsigned __int64", msvc_type{}, "unsigned long long");
    check_idempotent_tidy_name(
      "__int64 as a template argument",
      "class std::vector<__int64,class std::allocator<__int64> >",
      msvc_type{},
      "std::vector<long long, std::allocator<long long> >"
    );

    check(equality, "An identifier containing __int64",     tidy_name("my__int64_t", msvc_type{}), "my__int64_t"s);
    check(equality, "An identifier ending in __int64",      tidy_name("as__int64",   msvc_type{}), "as__int64"s);
    check(equality, "An identifier beginning with __int64", tidy_name("__int64_tag", msvc_type{}), "__int64_tag"s);
    check_idempotent_tidy_name(
      "An identifier containing __int64, beside an __int64",
      "my__int64_t<__int64>",
      msvc_type{},
      "my__int64_t<long long>"
    );

    check(equality, "", tidy_name("",  gcc_type{}), ""s);
    check(equality, "", tidy_name(" ", gcc_type{}), " "s);
    check_idempotent_tidy_name(
      "",
      std::format("<(float)[{}]>", std::format("{:X}", std::bit_cast<int>(3.14f))),
      gcc_type{},
      std::format("<{:.6f}>", 3.14f)
    );

    check_idempotent_tidy_name(
      "",
      "coordinates<my_vec_space<1ul>>",
      gcc_type{},
      "coordinates<my_vec_space<1> >"
    );

    check_idempotent_tidy_name(
      "libstdc++'s inline namespace __cxx11",
      "std::__cxx11::list<int>",
      gcc_type{},
      "std::list<int>"
    );

    check(equality,
          "An identifier ending in __cxx11",
          tidy_name("as__cxx11::Foo", gcc_type{}),
          "as__cxx11::Foo"s
    );

    check(equality,
          "An identifier beginning with __cxx11",
          tidy_name("ns::__cxx11_tag", gcc_type{}),
          "ns::__cxx11_tag"s
    );

    check_idempotent_tidy_name(
      "libstdc++'s inline namespace _V2",
      "std::chrono::_V2::steady_clock",
      gcc_type{},
      "std::chrono::steady_clock"
    );

    check(equality, "An identifier ending in _V2",      tidy_name("proto_V2::Foo", gcc_type{}), "proto_V2::Foo"s);
    check(equality, "An identifier beginning with _V2", tidy_name("ns::_V2_tag",   gcc_type{}), "ns::_V2_tag"s);

    // Each of the other compilers' overloads would change this name
    check(equality,
          "An unrecognised compiler's name is left as it is",
          tidy_name("struct foo<0ul> (__cdecl*)(void)", other_compiler_type{}),
          "struct foo<0ul> (__cdecl*)(void)"s
    );

    const std::string normalizedLong{(sizeof(unsigned long) == sizeof(unsigned long long)) ? "long long" : "long"};

    check_idempotent_tidy_name("long", "long", clang_type{}, normalizedLong);
    check_idempotent_tidy_name(
      "unsigned long",
      "unsigned long",
      clang_type{},
      std::format("unsigned {}", normalizedLong)
    );

    check_idempotent_tidy_name(
      "long as a template argument",
      "vector<long>",
      clang_type{},
      std::format("vector<{}>", normalizedLong)
    );

    check_idempotent_tidy_name(
      "long twice",
      "pair<long, long>",
      clang_type{},
      std::format("pair<{}, {}>", normalizedLong, normalizedLong)
    );

    check(equality, "long long",                         tidy_name("long long",    clang_type{}), "long long"s);
    check(equality, "An identifier containing long",     tidy_name("my_long_type", clang_type{}), "my_long_type"s);
    check(equality, "An identifier ending in long",      tidy_name("prolong",      clang_type{}), "prolong"s);
    check(equality, "An identifier beginning with long", tidy_name("longitude",    clang_type{}), "longitude"s);
    check_idempotent_tidy_name(
      "An identifier containing long, beside a long",
      "belongs_to<long>",
      clang_type{},
      std::format("belongs_to<{}>", normalizedLong)
    );

    // The top hex nibble of a negative float is 8 through F, so its hex form begins with a letter
    check_idempotent_tidy_name(
      "A negative float",
      "<(float)[C048F5C3]>",
      gcc_type{},
      "<-3.140000>"
    );

    check_idempotent_tidy_name(
      "A negative float of unit magnitude",
      "<(float)[BF800000]>",
      gcc_type{},
      "<-1.000000>"
    );

    check_idempotent_tidy_name(
      "A hex form with no decimal digit at all",
      "<(float)[FF]>",
      gcc_type{},
      "<0.000000>"
    );

    check_idempotent_tidy_name(
      "A double whose hex form has no decimal digit",
      "<(double)[FF]>",
      gcc_type{},
      "<0.000000>"
    );

    // The top bit of a negative double is set, so its hex form overflows a signed 64-bit read
    check_idempotent_tidy_name(
      "A negative double",
      "<(double)[C00921FB54442D18]>",
      gcc_type{},
      "<-3.141593>"
    );

    check_idempotent_tidy_name(
      "Negative infinity as a double",
      "<(double)[FFF0000000000000]>",
      gcc_type{},
      "<-inf>"
    );

    check_idempotent_tidy_name(
      "A positive float, as the control",
      "<(float)[4048F5C3]>",
      gcc_type{},
      "<3.140000>"
    );

    check(equality,
          "A hex form with an odd number of digits is left as it is",
          tidy_name("<(float)[FFF]>", gcc_type{}),
          "<(float)[FFF]>"s
    );

    check(equality,
          "A hex form holding a character that is not a hex digit is left as it is",
          tidy_name("<(float)[4048F5CG]>", gcc_type{}),
          "<(float)[4048F5CG]>"s
    );

    check(equality,
          "A hex form wider than the type is left as it is",
          tidy_name("<(float)[4048F5C300]>", gcc_type{}),
          "<(float)[4048F5C300]>"s
    );

    check_idempotent_tidy_name(
      "A literal cast",
      "S<(E)1>",
      gcc_type{},
      "S<1>"
    );

    check_idempotent_tidy_name(
      "Four literal casts",
      "S<(E)1, (E)2, (E)3, (E)4>",
      gcc_type{},
      "S<1, 2, 3, 4>"
    );

    check_idempotent_tidy_name(
      "A short literal cast right after a long",
      "S<(long)1,(E)2>",
      gcc_type{},
      "S<1,2>"
    );

    check_idempotent_tidy_name(
      "A literal cast after a group that is not",
      "S<(E)x, (E)2>",
      gcc_type{},
      "S<(E)x, 2>"
    );

    check_idempotent_tidy_name(
      "A literal cast to a parenthesised type",
      "S<(E (*)())1>",
      gcc_type{},
      "S<1>"
    );

    check_idempotent_tidy_name(
      "A literal cast within parentheses",
      "S<g((E)1)>",
      gcc_type{},
      "S<g(1)>"
    );

    check_idempotent_tidy_name(
      "A cast of a negative literal",
      "S<(E)-1>",
      gcc_type{},
      "S<-1>"
    );

    check(equality,
          "A parenthesised group before a minus that begins no number",
          tidy_name("S<(a)-b>", gcc_type{}),
          "S<(a)-b>"s
    );

    check(equality,
          "A pointer-to-function declarator",
          tidy_name("S<void (*)(int)>", gcc_type{}),
          "S<void (*)(int)>"s
    );

    check(equality,
          "A reference-to-array declarator",
          tidy_name("S<int (&) [2]>", gcc_type{}),
          "S<int (&) [2]>"s
    );

    check(equality,
          "An unmatched opening parenthesis",
          tidy_name("S<(E>", gcc_type{}),
          "S<(E>"s
    );

    check_idempotent_tidy_name(
      "A literal cast after an unmatched (",
      "S<(E, (F)1>",
      gcc_type{},
      "S<(E, 1>"
    );

    check(equality,
          "A span with no closing bracket",
          tidy_name("std::span<int, 18446744073709551615", gcc_type{}),
          "std::span<int, 18446744073709551615"s
    );

    check(equality,
          "An ABI tag in brackets is not a hex form",
          tidy_name("X<&f[abi:cxx11]>", gcc_type{}),
          "X<&f[abi:cxx11]>"s
    );

    check_idempotent_tidy_name(
      "A hex form that ends the name",
      "<(float)[3F800000]",
      gcc_type{},
      "<1.000000"
    );

    check(equality,
          "A digit within an identifier after a non-ASCII character",
          tidy_name("S<\xc3\xb6" "3u>", gcc_type{}),
          "S<\xc3\xb6" "3u>"s
    );

    check(equality,
          "An x87 hex form with a non-zero exponent and a clear integer bit is left as it is",
          tidy_name("<(long double)[3fff0000000000000000]>", gcc_type{}),
          "<(long double)[3fff0000000000000000]>"s
    );
  }

  void output_free_test::test_spans()
  {
    check(equality, "A span of static extent",  demangle<std::span<int, 3>>(), "std::span<int, 3>"s);
    check(equality, "A span of dynamic extent", demangle<std::span<int>>(),    "std::span<int, -1>"s);

    check(equality,
          "Two spans of dynamic extent",
          demangle<std::pair<std::span<int>, std::span<double>>>(),
          "std::pair<std::span<int, -1>, std::span<double, -1> >"s
    );

    check(equality,
          "A span whose element type is a template specialization",
          demangle<std::span<std::array<int, 2>>>(),
          "std::span<std::array<int, 2>, -1>"s
    );

    check(equality,
          "A span of spans",
          demangle<std::span<std::span<int>>>(),
          "std::span<std::span<int, -1>, -1>"s
    );

    const auto dynamicExtent{std::format("{}", std::dynamic_extent)};

    check_idempotent_tidy_name(
      "libc++'s spelling of a span of dynamic extent",
      std::format("std::__1::span<int, {}ul>", dynamicExtent),
      clang_type{},
      "std::span<int, -1>"
    );

    check_idempotent_tidy_name(
      "libstdc++'s spelling of a span of dynamic extent",
      std::format("std::span<int, {}>", dynamicExtent),
      gcc_type{},
      "std::span<int, -1>"
    );

    check(equality,
          "A span in another namespace keeps its extent",
          tidy_name(std::format("other::span<int, {}>", dynamicExtent), gcc_type{}),
          std::format("other::span<int, {}>", dynamicExtent)
    );

    check(equality,
          "A span in a namespace whose name ends in std keeps its extent",
          tidy_name(std::format("mystd::span<int, {}>", dynamicExtent), gcc_type{}),
          std::format("mystd::span<int, {}>", dynamicExtent)
    );

    check(equality,
          "A span in a namespace named std within another keeps its extent",
          tidy_name(std::format("foo::std::span<int, {}>", dynamicExtent), gcc_type{}),
          std::format("foo::std::span<int, {}>", dynamicExtent)
    );

    check_idempotent_tidy_name(
      "A span of dynamic extent as a template argument",
      std::format("S<std::span<int, {}> >", dynamicExtent),
      gcc_type{},
      "S<std::span<int, -1> >"
    );
  }

  void output_free_test::test_template_argument_values()
  {
    using namespace template_argument_fixtures;
    using nested = enclosing<int, float>::nested;

    const std::string fixtureNamespace{"sequoia::testing::template_argument_fixtures::"};

    check(equality,
          "Float infinities in a class-type template argument",
          demangle<value_holder<bounds<float>{-float_infinity, float_infinity}>>(),
          std::format("{0}value_holder<{0}bounds<float>{{-inf, inf}}>", fixtureNamespace)
    );

    check(equality,
          "Double infinities in a class-type template argument",
          demangle<value_holder<bounds<double>{-double_infinity, double_infinity}>>(),
          std::format("{0}value_holder<{0}bounds<double>{{-inf, inf}}>", fixtureNamespace)
    );

    check(equality,
          "A float infinity as a template argument",
          demangle<value_holder<float_infinity>>(),
          std::format("{0}value_holder<inf>", fixtureNamespace)
    );

    check(equality,
          "A type named inff",
          demangle<type_holder<inff>>(),
          std::format("{0}type_holder<{0}inff>", fixtureNamespace)
    );

    check(equality,
          "A type whose name begins with inff",
          demangle<type_holder<inff_leading>>(),
          std::format("{0}type_holder<{0}inff_leading>", fixtureNamespace)
    );

    check(equality,
          "A type whose name ends with inff",
          demangle<type_holder<trailing_inff>>(),
          std::format("{0}type_holder<{0}trailing_inff>", fixtureNamespace)
    );

    check(equality,
          "Long double values in a class-type template argument",
          demangle<value_holder<bounds<long double>{-long_double_infinity, 1.5L}>>(),
          std::format("{0}value_holder<{0}bounds<long double>{{-inf, 1.500000}}>", fixtureNamespace)
    );

    check(equality,
          "A long double as a template argument",
          demangle<value_holder<1.5L>>(),
          std::format("{0}value_holder<1.500000>", fixtureNamespace)
    );

    check(equality,
          "char32_t is named as itself, not as an unsigned integer of its size",
          demangle<char32_t>(),
          "char32_t"s
    );

    check(equality,
          "wchar_t is named as itself, not as an unsigned integer of its size where it is unsigned",
          demangle<wchar_t>(),
          "wchar_t"s
    );

    check(equality,
          "A double with more than six decimal places",
          demangle<value_holder<0.1>>(),
          std::format("{0}value_holder<0.100000>", fixtureNamespace)
    );

    check(equality,
          "A double smaller than the sixth decimal place",
          demangle<value_holder<1e-7>>(),
          std::format("{0}value_holder<0.000000>", fixtureNamespace)
    );

    check(equality,
          "A double rounded up at the sixth decimal place",
          demangle<value_holder<2.0000005>>(),
          std::format("{0}value_holder<2.000001>", fixtureNamespace)
    );

    check(equality,
          "A double whose integer part has many digits",
          demangle<value_holder<1e30>>(),
          std::format("{0}value_holder<1000000000000000019884624838656.000000>", fixtureNamespace)
    );

    check(equality,
          "A negative zero",
          demangle<value_holder<-0.0>>(),
          std::format("{0}value_holder<-0.000000>", fixtureNamespace)
    );

    check(equality,
          "A float signalling NaN as a template argument",
          demangle<value_holder<std::numeric_limits<float>::signaling_NaN()>>(),
          std::format("{0}value_holder<nan>", fixtureNamespace)
    );

    check(equality,
          "Positive float NaNs in a class-type template argument",
          demangle<value_holder<bounds<float>{float_nan, float_nan}>>(),
          std::format("{0}value_holder<{0}bounds<float>{{nan, nan}}>", fixtureNamespace)
    );

    check(equality,
          "Negative float NaNs in a class-type template argument",
          demangle<value_holder<bounds<float>{-float_nan, -float_nan}>>(),
          std::format("{0}value_holder<{0}bounds<float>{{-nan, -nan}}>", fixtureNamespace)
    );

    check(equality,
          "Negative double NaNs in a class-type template argument",
          demangle<value_holder<bounds<double>{-double_nan, -double_nan}>>(),
          std::format("{0}value_holder<{0}bounds<double>{{-nan, -nan}}>", fixtureNamespace)
    );

    check(equality,
          "Negative long double NaNs in a class-type template argument",
          demangle<value_holder<bounds<long double>{-long_double_nan, -long_double_nan}>>(),
          std::format("{0}value_holder<{0}bounds<long double>{{-nan, -nan}}>", fixtureNamespace)
    );

    check(equality,
          "A negative float NaN as a template argument",
          demangle<value_holder<-float_nan>>(),
          std::format("{0}value_holder<-nan>", fixtureNamespace)
    );

    check(equality,
          "A negative float infinity beside a positive float NaN",
          demangle<value_holder<bounds<float>{-float_infinity, float_nan}>>(),
          std::format("{0}value_holder<{0}bounds<float>{{-inf, nan}}>", fixtureNamespace)
    );

    {
      const auto obtained{demangle<value_and_type_holder<float_nan, Lf0ffc00000>>()};
      check(equality,
            "A float NaN beside a type whose name holds too many hex digits for a float after Lf",
            text_between(obtained, '<', ','),
            "nan"s
      );
    }

    {
      const auto obtained{demangle<value_and_type_holder<float_nan, Lfffc0000x>>()};
      check(equality,
            "A float NaN beside a type whose name holds a character that is not a hex digit after Lf",
            text_between(obtained, '<', ','),
            "nan"s
      );
    }

    check(equality,
          "A negative finite float beside a positive float NaN",
          demangle<value_holder<bounds<float>{-1.5f, float_nan}>>(),
          std::format("{0}value_holder<{0}bounds<float>{{-1.500000, nan}}>", fixtureNamespace)
    );

    {
      const auto obtained{demangle<value_and_type_holder<-float_nan, nanf>>()};
      check(equality,
            "A type named nanf beside a float NaN",
            obtained.substr(obtained.rfind(", ") + 2),
            std::format("{0}nanf>", fixtureNamespace)
      );
    }

    check(equality,
          "A type named inff in a scope whose name ends with a digit",
          demangle<type_holder<scope_ending_in_2::inff>>(),
          std::format("{0}type_holder<{0}scope_ending_in_2::inff>", fixtureNamespace)
    );

    check(equality,
          "An integer and a float in a class-type template argument",
          demangle<value_holder<two_members<int, float>{1, 2.0f}>>(),
          std::format("{0}value_holder<{0}two_members<int, float>{{1, 2.000000}}>", fixtureNamespace)
    );

    check(equality,
          "A bool and a char in a class-type template argument",
          demangle<value_holder<two_members<bool, char>{true, 'a'}>>(),
          std::format("{0}value_holder<{0}two_members<bool, char>{{1, 97}}>", fixtureNamespace)
    );

    check(equality,
          "An enumeration and an unsigned in a class-type template argument",
          demangle<value_holder<two_members<member_enum, unsigned>{member_enum::b, 3u}>>(),
          std::format("{0}value_holder<{0}two_members<{0}member_enum, unsigned int>{{1, 3}}>", fixtureNamespace)
    );

    check(equality,
          "An enumeration nested in a class template, in a class-type template argument",
          demangle<value_holder<two_members<nested, int>{nested::b, 3}>>(),
          std::format("{0}value_holder<{0}two_members<{0}enclosing<int, float>::nested, int>{{1, 3}}>",
                      fixtureNamespace)
    );

    check(equality,
          "Negative float and double NaNs in one class-type template argument",
          demangle<value_holder<two_members<float, double>{-float_nan, -double_nan}>>(),
          std::format("{0}value_holder<{0}two_members<float, double>{{-nan, -nan}}>", fixtureNamespace)
    );

    check(equality,
          "A positive float NaN beside a negative double NaN",
          demangle<value_holder<two_members<float, double>{float_nan, -double_nan}>>(),
          std::format("{0}value_holder<{0}two_members<float, double>{{nan, -nan}}>", fixtureNamespace)
    );

    check(equality,
          "A class-type template argument whose name holds a digit",
          demangle<value_holder<point3{1.0f, 2.0f}>>(),
          std::format("{0}value_holder<{0}point3{{1.000000, 2.000000}}>", fixtureNamespace)
    );

    {
      const auto obtained{demangle<value_holder<bounds<float>{float_nan, -float_nan}>>()};
      const auto first{text_between(obtained, '{', ',')};
      check("A positive float NaN beside a negative one is rendered as nan, or as libc++abi's nanf",
            (first == "nan") || (first == "nanf"));
    }

    check(equality,
          "A class template member of a class-type template argument",
          demangle<value_holder<two_members<two_members<int, int>, int>{{1, 2}, 3}>>(),
          std::format("{0}value_holder<{0}two_members<{0}two_members<int, int>, int>"
                      "{{{0}two_members<int, int>{{1, 2}}, 3}}>",
                      fixtureNamespace)
    );

    check(equality,
          "A nested class-type template argument",
          demangle<value_holder<outer{{1.0f}, 2.0f}>>(),
          std::format("{0}value_holder<{0}outer{{{0}inner{{1.000000}}, 2.000000}}>", fixtureNamespace)
    );

    check_idempotent_tidy_name(
      "MSVC's float infinities in a class-type template argument",
      "struct value_holder<struct bounds<float>{float:-inf,float:inf}>",
      msvc_type{},
      "value_holder<bounds<float>{-inf, inf}>"
    );

    check_idempotent_tidy_name(
      "MSVC's double infinities in a class-type template argument",
      "struct value_holder<struct bounds<double>{double:-inf,double:inf}>",
      msvc_type{},
      "value_holder<bounds<double>{-inf, inf}>"
    );

    check_idempotent_tidy_name(
      "MSVC's finite floats in a class-type template argument",
      "struct value_holder<struct bounds<float>{float:0.000000,float:1.500000}>",
      msvc_type{},
      "value_holder<bounds<float>{0.000000, 1.500000}>"
    );

    check_idempotent_tidy_name(
      "MSVC's long doubles in a class-type template argument",
      "struct value_holder<struct bounds<long double>{long double:-inf,long double:1.500000}>",
      msvc_type{},
      "value_holder<bounds<long double>{-inf, 1.500000}>"
    );

    check_idempotent_tidy_name(
      "MSVC's floats in a nested class-type template argument",
      "struct value_holder<struct outer{struct inner{float:1.000000},float:2.000000}>",
      msvc_type{},
      "value_holder<outer{inner{1.000000}, 2.000000}>"
    );

    check_idempotent_tidy_name(
      "MSVC's integer and float in a class-type template argument",
      "struct value_holder<struct two_members<int,float>{int:1,float:2.000000}>",
      msvc_type{},
      "value_holder<two_members<int, float>{1, 2.000000}>"
    );

    check_idempotent_tidy_name(
      "MSVC's bool and char in a class-type template argument",
      "struct value_holder<struct two_members<bool,char>{bool:1,char:97}>",
      msvc_type{},
      "value_holder<two_members<bool, char>{1, 97}>"
    );

    check_idempotent_tidy_name(
      "MSVC's enumeration and unsigned in a class-type template argument",
      "struct value_holder<struct two_members<enum member_enum,unsigned int>{enum member_enum:1,unsigned int:3}>",
      msvc_type{},
      "value_holder<two_members<member_enum, unsigned int>{1, 3}>"
    );

    check_idempotent_tidy_name(
      "MSVC's class template member of a class-type template argument",
      "struct value_holder<struct two_members<struct two_members<int,int>,int>"
      "{struct two_members<int,int>{int:1,int:2},int:3}>",
      msvc_type{},
      "value_holder<two_members<two_members<int, int>, int>{two_members<int, int>{1, 2}, 3}>"
    );

    check_idempotent_tidy_name(
      "MSVC's qualified enumeration member of a class-type template argument",
      "struct value_holder<struct two_members<int,enum ns::E>{int:1,enum ns::E:1}>",
      msvc_type{},
      "value_holder<two_members<int, ns::E>{1, 1}>"
    );

    check_idempotent_tidy_name(
      "MSVC's enumeration nested in a class template, in a class-type template argument",
      "struct value_holder<struct two_members<enum enclosing<int,float>::nested,int>"
      "{enum enclosing<int,float>::nested:1,int:3}>",
      msvc_type{},
      "value_holder<two_members<enclosing<int, float>::nested, int>{1, 3}>"
    );

    check_idempotent_tidy_name(
      "MSVC's NaNs in a class-type template argument",
      "struct value_holder<struct bounds<float>{float:nan,float:-nan(ind)}>",
      msvc_type{},
      "value_holder<bounds<float>{nan, -nan}>"
    );

    check_idempotent_tidy_name(
      "MSVC's negative NaN as a template argument",
      "struct value_holder<-nan(ind)>",
      msvc_type{},
      "value_holder<-nan>"
    );

    check_idempotent_tidy_name(
      "MSVC's signalling NaN as a template argument",
      "struct value_holder<nan(snan)>",
      msvc_type{},
      "value_holder<nan>"
    );
  }

  void output_free_test::test_array_iterators()
  {
    check(equality,
          "A subrange of a std::array's const iterators",
          demangle<std::ranges::subrange<std::array<double, 2>::const_iterator>>(),
          "std::ranges::subrange<double const*, double const*, 1>"s
    );

    check(equality,
          "A subrange of a std::array's const reverse iterators",
          demangle<std::ranges::subrange<std::array<double, 2>::const_reverse_iterator>>(),
          "std::ranges::subrange<std::reverse_iterator<double const*>, std::reverse_iterator<double const*>, 1>"s
    );

    check(equality,
          "A subrange of a std::array's mutable iterators",
          demangle<std::ranges::subrange<std::array<int, 12>::iterator>>(),
          "std::ranges::subrange<int*, int*, 1>"s
    );

    check(equality,
          "A subrange of the const iterators of a std::array of class template type",
          demangle<std::ranges::subrange<std::array<std::pair<int, float>, 3>::const_iterator>>(),
          "std::ranges::subrange<std::pair<int, float> const*, std::pair<int, float> const*, 1>"s
    );

    check(equality,
          "A std::array's const iterator over a std::array's const iterators",
          demangle<std::array<std::array<int, 2>::const_iterator, 3>::const_iterator>(),
          "int const* const*"s
    );

    check(equality,
          "A std::array's const iterator over a std::array's mutable iterators",
          demangle<std::array<std::array<int, 2>::iterator, 3>::const_iterator>(),
          "int* const*"s
    );

    check(equality,
          "A const std::array iterator in a pair",
          demangle<std::pair<const std::array<int, 2>::iterator, int>>(),
          "std::pair<int* const, int>"s
    );

    check_idempotent_tidy_name(
      "MSVC's std::array const iterator over a std::array's const iterators",
      "class std::_Array_const_iterator<class std::_Array_const_iterator<int,2>,3>",
      msvc_type{},
      "int const* const*"
    );

    check_idempotent_tidy_name(
      "MSVC's std::array const iterator over a std::array's mutable iterators",
      "class std::_Array_const_iterator<class std::_Array_iterator<int,2>,3>",
      msvc_type{},
      "int* const*"
    );

    check_idempotent_tidy_name(
      "MSVC's const std::array iterator in a pair",
      "struct box<struct std::pair<class std::_Array_iterator<int,2> const ,int> >",
      msvc_type{},
      "box<std::pair<int* const, int> >"
    );

    check_idempotent_tidy_name(
      "MSVC's pointer to a const std::array const iterator",
      "struct box<class std::_Array_const_iterator<int,2> const * __ptr64>",
      msvc_type{},
      "box<int const* const*>"
    );

    check_idempotent_tidy_name(
      "MSVC's subrange of a std::array's const iterators",
      "class std::ranges::subrange<class std::_Array_const_iterator<double,2>,"
      "class std::_Array_const_iterator<double,2>,1>",
      msvc_type{},
      "std::ranges::subrange<double const*, double const*, 1>"
    );

    check_idempotent_tidy_name(
      "MSVC's subrange of a std::array's const reverse iterators",
      "class std::ranges::subrange<class std::reverse_iterator<class std::_Array_const_iterator<double,2> >,"
      "class std::reverse_iterator<class std::_Array_const_iterator<double,2> >,1>",
      msvc_type{},
      "std::ranges::subrange<std::reverse_iterator<double const*>, std::reverse_iterator<double const*>, 1>"
    );

    check_idempotent_tidy_name(
      "MSVC's subrange of a one-element std::array's const iterators",
      "class std::ranges::subrange<class std::_Array_const_iterator<float,1>,"
      "class std::_Array_const_iterator<float,1>,1>",
      msvc_type{},
      "std::ranges::subrange<float const*, float const*, 1>"
    );

    check_idempotent_tidy_name(
      "MSVC's subrange of a std::array's mutable iterators",
      "class std::ranges::subrange<class std::_Array_iterator<int,12>,class std::_Array_iterator<int,12>,1>",
      msvc_type{},
      "std::ranges::subrange<int*, int*, 1>"
    );

    check_idempotent_tidy_name(
      "MSVC's subrange of the const iterators of a std::array of class template type",
      "class std::ranges::subrange<class std::_Array_const_iterator<struct std::pair<int,float>,3>,"
      "class std::_Array_const_iterator<struct std::pair<int,float>,3>,1>",
      msvc_type{},
      "std::ranges::subrange<std::pair<int, float> const*, std::pair<int, float> const*, 1>"
    );
  }

  void output_free_test::test_relative_reporting_path()
  {
    check(equality, "No ..",     path_for_reporting(      "Tests/foo.cpp", ""), fs::path{"Tests/foo.cpp"});
    check(equality, "Single ..", path_for_reporting(   "../Tests/foo.cpp", ""), fs::path{"Tests/foo.cpp"});
    check(equality, "Double ..", path_for_reporting("../../Tests/foo.cpp", ""), fs::path{"Tests/foo.cpp"});
  }

  void output_free_test::test_absolute_reporting_path()
  {
    const auto root{fs::current_path().root_path()};
    const auto testRepo{root / "Tests"}, file{testRepo / "foo.cpp"};

    check(equality, "File in repo", path_for_reporting(file, testRepo), fs::path{"Tests/foo.cpp"});
    check(equality,
          "File in repo, with a trailing separator",
          path_for_reporting(file, testRepo / ""),
          fs::path{"Tests/foo.cpp"}
    );

    check(equality, "A relative repository leaves the file unchanged", path_for_reporting(file, "Tests"), file);
  }

  template<compiler_flavour F>
  void output_free_test::check_idempotent_tidy_name(const reporter& description,
                                                    std::string name,
                                                    compiler_flavour_constant<F> compiler,
                                                    const std::string& prediction)
  {
    const auto tidiedName{tidy_name(std::move(name), compiler)};
    check(equality, description, tidiedName, prediction);
    check(equality,
          {append_lines(report(description), "tidy_name leaves its own result unchanged"), no_source_location},
          tidy_name(tidiedName, compiler),
          tidiedName
    );
  }
}
