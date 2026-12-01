////////////////////////////////////////////////////////////////////
//                Copyright Oliver J. Rosten 2020.                //
// Distributed under the GNU GENERAL PUBLIC LICENSE, Version 3.0. //
//    (See accompanying file LICENSE.md or copy at                //
//          https://www.gnu.org/licenses/gpl-3.0.en.html)         //
////////////////////////////////////////////////////////////////////

#include "TestRunnerTestCreation.hpp"
#include "TestRunnerDiagnosticsUtilities.hpp"
#include "Parsing/CommandLineArgumentsTestingUtilities.hpp"
#include "Utilities/TestUtilities.hpp"

#include "sequoia/Runtime/ShellCommands.hpp"
#include "sequoia/TestFramework/DependencyAnalyzer.hpp"
#include "sequoia/TestFramework/TestCreator.hpp"
#include "sequoia/TestFramework/FileEditors.hpp"
#include "sequoia/TextProcessing/Substitutions.hpp"
#include "sequoia/Streaming/Streaming.hpp"

#include <array>
#include <format>
#include <fstream>

namespace sequoia::testing
{
  namespace fs = std::filesystem;

  [[nodiscard]]
  fs::path test_runner_test_creation::source_file()
  {
    return std::source_location::current().file_name();
  }

  [[nodiscard]]
  std::string test_runner_test_creation::zeroth_arg(std::string_view projectName) const
  {
    return (auxiliary_materials() / projectName / "build"/ back(get_project_paths().build().cmake_cache_dir()) / "FakeExe.txt").generic_string();
  }

  void test_runner_test_creation::run_tests()
  {
    test_type_handling();
    test_project_namespace();
    test_template_data_generation();
    test_creation("FakeProject", std::nullopt, main_location::in_source_dir);
    test_creation("AnotherFakeProject", "curlew", main_location::below_source_dir);
    test_creation_failure();
  }

  void test_runner_test_creation::test_type_handling()
  {
    check_exception_thrown<std::logic_error>("Empty string", []() { return needs_reference_suffix(""); });
    check_exception_thrown<std::logic_error>("Just spaces", []() { return needs_reference_suffix(" "); });
    check_exception_thrown<std::logic_error>("Just a tab", []() { return needs_reference_suffix("\t"); });
    check("Letter",        needs_reference_suffix("a"));
    check("int",          !needs_reference_suffix("int"));
    check(" int",         !needs_reference_suffix(" int"));
    check("  int",        !needs_reference_suffix("  int"));
    check("int*",         !needs_reference_suffix("int*"));
    check("int&",         !needs_reference_suffix("int&"));
    check("int *",        !needs_reference_suffix("int *"));
    check(" int ",        !needs_reference_suffix(" int "));
    check("long",         !needs_reference_suffix("long"));
    check("longint",      needs_reference_suffix("longint"));
    check("long int",     !needs_reference_suffix("long int"));
    check("double",       !needs_reference_suffix("double"));
    check("std::size_t",  !needs_reference_suffix("std::size_t"));
    check("tuple<int>",    needs_reference_suffix("tuple<int>"));
    check("tuple<int >",   needs_reference_suffix("tuple<int >"));
    check("tuple< int >",  needs_reference_suffix("tuple< int >"));

    // Each spelling below contains a shorter spelling from the list, such as
    // "signed", "int" or "char". Only a whole first token matches the list.
    check("unsigned int",        !needs_reference_suffix("unsigned int"));
    check("uint8_t",             !needs_reference_suffix("uint8_t"));
    check("int64_t",             !needs_reference_suffix("int64_t"));
    check("std::int64_t",        !needs_reference_suffix("std::int64_t"));
    check("char16_t",            !needs_reference_suffix("char16_t"));
    check("wchar_t",             !needs_reference_suffix("wchar_t"));
    check("std::intptr_t",        needs_reference_suffix("std::intptr_t"));

    // The first token is compared, so a listed alias may be followed by more
    check("std::size_t const",   !needs_reference_suffix("std::size_t const"));
  }

  void test_runner_test_creation::test_project_namespace()
  {
    using namespace std::string_literals;

    const auto root{auxiliary_materials() /= "Namespaces"};
    fs::create_directories(root / "myProject");
    fs::create_directories(root / "my-project");
    fs::create_directories(root / "0project");

    check(equality, "A directory whose name is an identifier", project_namespace_for(root / "myProject"), "myProject"s);

    check_exception_thrown<std::runtime_error>(
      "A directory which does not exist",
      [&root]() { return project_namespace_for(root / "absent"); }
    );

    check_exception_thrown<std::runtime_error>(
      "A directory whose name is not an identifier",
      [&root]() { return project_namespace_for(root / "my-project"); }
    );

    check_exception_thrown<std::runtime_error>(
      "A directory whose name begins with a digit",
      [&root]() { return project_namespace_for(root / "0project"); }
    );
  }

  void test_runner_test_creation::test_template_data_generation()
  {
    check("", generate_template_data("").empty());
    check_exception_thrown<std::runtime_error>("Unmatched <",
                                               [](){ return generate_template_data("<"); });
    check_exception_thrown<std::runtime_error>("Backwards delimiters",
                                               [](){ return generate_template_data("><"); });
    check_exception_thrown<std::runtime_error>("Missing symbol",
                                               [](){ return generate_template_data("<class>"); });
    check_exception_thrown<std::runtime_error>("Missing symbol",
                                               [](){ return generate_template_data("< class>"); });

    check(equality, "Specialization", generate_template_data("<>"), template_data{{}});
    check(equality, "Class template parameter",
                   generate_template_data("<class T>"), template_data{{"class", "T"}});
    check(equality, "Class template parameter",
                   generate_template_data("<class T >"), template_data{{"class", "T"}});
    check(equality, "Class template parameter",
                   generate_template_data("< class T>"), template_data{{"class", "T"}});

    check(equality, "Two template parameters",
                   generate_template_data("<class T, typename S>"),
                   template_data{{"class", "T"}, {"typename", "S"}});
    check(equality, "Two template parameters",
                   generate_template_data("< class  T,  typename S >"),
                   template_data{{"class", "T"}, {"typename", "S"}});

    check(equality, "Variadic template",
                   generate_template_data("<class... T>"), template_data{{"class...", "T"}});

    check(equality, "Variadic template",
                   generate_template_data("<class ... T>"), template_data{{"class ...", "T"}});
  }

  void test_runner_test_creation::test_creation(std::string_view projectName,
                                                std::optional<std::string> sourceFolder,
                                                main_location mainLocation)
  {
    const auto projectPath{auxiliary_materials() / projectName};
    const source_paths sourcePaths{projectPath, sourceFolder};
    const auto sourceFolderPath{sourcePaths.project()};
    const auto sourceFolderName{back(sourceFolderPath).generic_string()};

    fs::copy(auxiliary_paths::repo(get_project_paths().project_root()), auxiliary_paths::repo(projectPath), fs::copy_options::recursive);

    fs::copy(source_paths{auxiliary_paths::project_template(get_project_paths().project_root())}.cmake_lists(), sourceFolderPath);

    fs::copy(get_project_paths().build_system().repo(), projectPath / "dependencies/sequoia/build_system", fs::copy_options::recursive);

    const auto cmakeCacheDir{projectPath / "build" / back(get_project_paths().build().cmake_cache_dir())};
    fs::create_directory(cmakeCacheDir);
    fs::copy(auxiliary_materials() / "FakeExe.txt", cmakeCacheDir);

    // The test makes the fake executable older than the directory of sequoia's sources. `create`'s check of whether
    // sequoia has changed since the build then reads the fake tree's build record. The check cannot read that record,
    // and says so in a warning.
    const auto sequoiaTime{fs::last_write_time(sequoia_sources())};
    fs::last_write_time(cmakeCacheDir / "FakeExe.txt", sequoiaTime - std::chrono::hours{1});
    fs::copy(get_project_paths().build().cmake_cache_dir() / "CMakeCache.txt", cmakeCacheDir);

    // The copied cache records this build's top-level source directory, and `create` runs CMake from
    // the one its cache records, so it must record the fake project's instead.
    const auto cmakeSourceDir{projectPath / "TestSandbox"};
    record_cmake_source_dir(cmakeCacheDir / "CMakeCache.txt", cmakeSourceDir);

    const main_paths templateMain{auxiliary_paths::project_template(get_project_paths().project_root())
                                    / main_paths::default_main_cpp_from_root()};

    const auto fakeMainDir{
      mainLocation == main_location::in_source_dir ? cmakeSourceDir : cmakeSourceDir / "Outer" / "Inner"
    };
    const main_paths fakeMain{fakeMainDir / "TestSandbox.cpp"};

    fs::create_directories(fakeMain.dir());
    fs::copy(templateMain.file(), fakeMain.file());
    fs::copy(templateMain.dir() / "CMakePresets.json", cmakeSourceDir);

    auto cmakeLists{read_to_string(templateMain.cmake_lists(), std::ios_base::in).value()};
    replace_all(cmakeLists, "myProject", sourceFolder ? sourceFolder.value() : uncapitalize(projectName));
    if(mainLocation == main_location::in_source_dir)
    {
      replace_all(cmakeLists, "TestAllMain.cpp", "TestSandbox.cpp");
    }
    else
    {
      // The template's list of test sources, and the lines `--gen-source` uncomments, move beside the
      // main, since `create` edits the CMakeLists.txt there.
      const auto mainDir{fs::relative(fakeMain.dir(), cmakeSourceDir).generic_string()};
      constexpr std::string_view testSources{"target_sources(TestAll PRIVATE)\n"};
      const auto first{cmakeLists.find("#!")}, last{cmakeLists.find(testSources)};
      if((first == std::string::npos) || (last == std::string::npos) || (last < first))
        throw std::logic_error{"The project template's CMakeLists.txt no longer has the shape this fixture splits"};

      const auto count{last + testSources.size() - first};
      write_to_file(fakeMain.cmake_lists(), std::string_view{cmakeLists}.substr(first, count), std::ios_base::out);
      cmakeLists.replace(first, count, std::format("add_subdirectory({})\n", mainDir));
      replace_all(cmakeLists, "TestAllMain.cpp", mainDir + "/TestSandbox.cpp");

      // Presets between the main and the source directory, so that neither the main's parent nor the
      // nearest directory with presets is where CMake runs.
      fs::copy(templateMain.dir() / "CMakePresets.json", fakeMain.dir().parent_path());
    }

    write_to_file(cmakeSourceDir / "CMakeLists.txt", cmakeLists, std::ios_base::out);

    const main_paths ancillaryMain{projectPath / "TestAncillary" / "TestSandbox.cpp"};
    fs::create_directories(ancillaryMain.dir());
    fs::copy(fakeMain.file(), ancillaryMain.file());
    fs::copy(fakeMain.cmake_lists(), ancillaryMain.cmake_lists());

    commandline_arguments args{{zeroth_arg(projectName)
                               , "create", "regular_test", "other::functional::maybe<class T>", "std::optional<T>"
                               , "create", "regular", "utilities::iterator", "int*"
                               , "create", "regular_test", "stuff::widget", "std::vector<int>", "--gen-source", "Stuff"
                               , "create", "regular_test", "maths::probability", "double", "-g", "Maths"
                               , "create", "regular_test", "maths::angle", "long double", "--gen-source", "Maths"
                               , "create", "regular_test", "human", "std::string", "-g", "hominins"
                               , "create", "regular_test", "stuff::thingummy<class T>", "std::vector<T>", "-g", "Thingummies"
                               , "create", "regular_test", "container<class T>", "const std::vector<T>"
                               , "create", "regular_test", "other::couple<class S, class T>", "std::pair<S, T>",
                                              "--header", "Couple.hpp"
                               , "create", "regular_test", "bar::things", "double", "--header", std::format("{}/Stuff/Things.hpp", sourceFolderName)
                               , "create", "move_only_test", "bar::baz::foo<maths::floating_point T>", "T"
                               , "create", "move_only", "variadic<class... T>", "std::tuple<T...>"
                               , "create", "move_only_test", "multiple<class... T>", "std::tuple<T...>", "--gen-source", "Utilities"
                               , "create", "move_only_test", "cloud", "double", "--gen-source", "Weather"
                               , "create", "free_test", "Utilities.h"
                               , "create", "free_test", std::format("Source/{}/Stuff/Baz.h", sourceFolderName), "--forename", "bazzer"
                               , "create", "free_test", std::format("Source/{}/Stuff/Baz.h", sourceFolderName), "--forename", "bazagain",
                                              "--fullname", "bazagain_free_test"
                               , "create", "free_test", "Stuff/Doohicky.hpp", "--gen-source", "bar::things"
                               , "create", "free_test", "Global/Stuff/Global.hpp", "--gen-source", "::"
                               , "create", "free_test", "Global/Stuff/Defs.hpp", "--gen-source", ""
                               , "create", "free", std::format("{}/Maths/Angle.hpp", sourceFolderName), "--diagnostics"
                               , "create", "regular_allocation_test", "container"
                               , "create", "move_only_allocation_test", "foo"
                               , "create", "regular_allocation_test", "pool", "--gen-source", "Memory"
                               , "create", "move_only_allocation_test", "arena", "-g", "Memory"
                               // An earlier creation generated Widget.hpp in Stuff, so this one does not generate it
                               // in Memory
                               , "create", "regular_allocation_test", "widget", "-g", "Memory"
                               , "create", "performance_test", "Container.hpp"
                               , "create", "performance_test", "Container.hpp"
                               , "create", "free_test", "Utilities.h", "--fullname", "utility_functions_test"
                               , "create", "regular_test", "maths::angle", "long double",
                                              "--fullname", "angle_regular_test"
                               , "create", "move_only_test", "cloud", "double", "--fullname", "cloud_move_only_test"
                               // The testing utilities are named by a path that needs normalising, and lie in the
                               // test's own directory, so the test includes them by file name
                               , "create", "regular_test", "maths::probability", "double",
                                              "--fullname", "probability_family_test",
                                              "--testing-utilities", "Stuff/../Maths/ProbabilityTestingUtilities.hpp"
                               // The testing utilities are named by file name alone, and lie in another directory,
                               // so the test includes them by their path relative to Tests
                               , "create", "regular_test", "human", "std::string",
                                              "--fullname", "human_shared_tester_test",
                                              "--testing-utilities", "WidgetTestingUtilities.hpp"
                               // The next two creations use new types, so every class they register is new
                               , "create", "regular_test", "stuff::gizmo", "int", "-g", "Stuff",
                                              "--fullname", "gizmo_semantics_test"
                               , "create", "move_only_test", "stuff::gadget", "int", "-g", "Stuff",
                                              "--fullname", "gadget_family_test",
                                              "--testing-utilities", "WidgetTestingUtilities.hpp"
                               // The testing utilities are named by their full path
                               , "create", "regular_test", "maths::angle", "long double",
                                              "--fullname", "angle_family_test",
                                              "--testing-utilities",
                                              (projectPath / "Tests/Maths/AngleTestingUtilities.hpp").generic_string()
                               // The test's name ends in `utilities`, yet the test's header is added to the common
                               // includes
                               , "create", "free_test", "Utilities.h", "--fullname", "string_utilities"
                               , "create", "regular_allocation_test", "container",
                                              "--fullname", "container_family_allocation_test",
                                              "--testing-utilities", "ContainerTestingUtilities.hpp"
                               , "create", "performance_test", "Container.hpp", "--fullname", "container_speed_test"}
    };

    std::stringstream outputStream{};
    test_runner tr{args.size(),
                   args.get(),
                   "Oliver Jacob Rosten",
                   "    ",
                   {.source_folder{sourceFolder},
                    .main_cpp{fs::relative(fakeMain.file(), projectPath).generic_string()},
                    .ancillary_main_cpps{{"TestAncillary/TestSandbox.cpp"}},
                    .common_includes{"TestShared/SharedIncludes.hpp"}},
                   outputStream};

    check(equality, "Test creation return code", tr.execute(), return_code::success);

    check(equivalence, "The ancillary main, edited as the main is", ancillaryMain.file(), fakeMain.file());
    check(equivalence,
          "The ancillary main's CMakeLists, edited as the main's is",
          ancillaryMain.cmake_lists(),
          fakeMain.cmake_lists());

    write_to_file(projectPath / "output" / "io.txt", outputStream.str(), std::ios_base::out);

    check_directory(projectName, "output");
    check_directory(projectName, "Source");
    check_directory(projectName, "Tests");
    check_directory(projectName, "TestSandbox");
    check_directory(projectName, "TestShared");

    test_cmake_rerun_failures(projectName, sourceFolder, cmakeCacheDir / "CMakeCache.txt", fakeMain);
    record_cmake_source_dir(cmakeCacheDir / "CMakeCache.txt", cmakeSourceDir);
  }

  void test_runner_test_creation::test_cmake_rerun_failures(std::string_view projectName,
                                                           const std::optional<std::string>& sourceFolder,
                                                           const std::filesystem::path& cacheFile,
                                                           const main_paths& fakeMain)
  {
    const auto projectPath{auxiliary_materials() / projectName};

    auto createAgain{
      [&]() {
        std::stringstream outputStream{};
        commandline_arguments args{{zeroth_arg(projectName), "create", "free_test", "Utilities.h"}};
        test_runner tr{args.size(),
                       args.get(),
                       "Oliver Jacob Rosten",
                       "    ",
                       {.source_folder{sourceFolder},
                        .main_cpp{fs::relative(fakeMain.file(), projectPath).generic_string()},
                        .common_includes{"TestShared/SharedIncludes.hpp"}},
                       outputStream};
      }
    };

    // The fake project's build tree is named for this project's preset, and the messages name the tree,
    // so `stabilizeMessage` masks the preset. `stabilizeMessage` also keeps the whole message, so that a
    // check can tell which step threw, not only that one did.
    std::string message{};
    auto stabilizeMessage{
      [&message](const project_paths& projPaths, std::string thrown) {
        message = thrown;
        const auto preset{back(projPaths.build().cmake_cache_dir()).generic_string()};
        replace_all(thrown, std::format("/{}/", preset), "/<preset>/");
        replace_all(thrown,
                    std::format("--preset {}`", runtime::quote_for_shell(preset)),
                    std::format("--preset {}`", runtime::quote_for_shell("<preset>")));
        return relative_to_root(projPaths, std::move(thrown));
      }
    };

    record_cmake_source_dir(cacheFile, projectPath / "Absent");
    check_exception_thrown<std::runtime_error>(reporter{"Source directory absent"}, createAgain, stabilizeMessage);

    record_cmake_source_dir(cacheFile, auxiliary_materials());
    check_exception_thrown<std::runtime_error>(reporter{"Source directory outside the project"},
                                               createAgain,
                                               stabilizeMessage);

    // The source directory recorded now holds no presets, so CMake itself fails
    record_cmake_source_dir(cacheFile, projectPath / "Source");
    message.clear();
    check_exception_thrown<std::runtime_error>(reporter{"CMake fails"}, createAgain, stabilizeMessage);
    check("The failure reported is CMake's", message.starts_with("Running CMake on the new tests failed"));
  }

  void test_runner_test_creation::record_cmake_source_dir(const std::filesystem::path& cacheFile,
                                                         const std::filesystem::path& sourceDir)
  {
    read_modify_write(
      cacheFile,
      [&sourceDir](std::string& text) {
        constexpr std::string_view entry{"\nCMAKE_HOME_DIRECTORY:INTERNAL="};
        if(const auto pos{text.find(entry)}; pos != std::string::npos)
        {
          const auto start{pos + entry.size()};
          text.replace(start, text.find_first_of("\r\n", start) - start, sourceDir.generic_string());
        }
      }
    );

    check(equality, "Recorded source directory", cmake_cache{cacheFile}.source_dir(), sourceDir);
  }

  void test_runner_test_creation::test_creation_failure()
  {
    const auto project{auxiliary_materials() / "FakeProject"};

    auto create{
      [this](std::initializer_list<std::string> creationArgs) {
        const auto argList{
          [&]() {
            std::vector<std::string> list{zeroth_arg("FakeProject"), "create"};
            list.append_range(creationArgs);
            return list;
          }()
        };

        std::stringstream outputStream{};
        commandline_arguments args{argList};
        test_runner tr{args.size(),
                       args.get(),
                       "Oliver J. Rosten",
                       "  ",
                       {.main_cpp{"TestSandbox/TestSandbox.cpp"}, .common_includes{"TestShared/SharedIncludes.hpp"}},
                       outputStream};
      }
    };

    auto refused{
      [this, &create](std::string_view description, std::initializer_list<std::string> creationArgs) {
        check_exception_thrown<std::runtime_error>(reporter{description},
                                                   [&create, creationArgs]() { create(creationArgs); });
      }
    };

    refused("Plurgh.h does not exist", {"free", "Plurgh.h"});

    // No directory named Pools exists yet. One check after the refusals fails if a refused creation under -g Pools
    // creates such a directory within Source or Tests; another fails if any refused creation amends a CMakeLists.txt.
    auto readCMakeLists{
      [&project]() {
        constexpr std::array<std::string_view, 2> cmakeLists{"Source/fakeProject/CMakeLists.txt",
                                                             "TestSandbox/CMakeLists.txt"};

        auto contents{
          [&project](std::string_view file) { return read_to_string(project / file, std::ios_base::in).value(); }
        };

        return cmakeLists | std::views::transform(contents) | std::ranges::to<std::vector>();
      }
    };

    const auto cmakeListsBefore{readCMakeLists()};

    refused("An allocation test named with its namespace",
            {"regular_allocation_test", "stuff::pool", "-g", "Pools"});
    refused("An allocation test named with its namespace, of a class whose header exists",
            {"regular_allocation_test", "stuff::container", "--header", "Container.hpp"});
    refused("An allocation test named as a template-id",
            {"regular_allocation_test", "pool<T>", "-g", "Pools"});
    refused("An allocation test named with a space",
            {"regular_allocation_test", "my pool", "-g", "Pools"});
    refused("An allocation test named with a leading digit",
            {"regular_allocation_test", "2pool", "-g", "Pools"});
    refused("An allocation test with an empty name",
            {"regular_allocation_test", "", "-g", "Pools"});

    check("No Pools directory created for a refused allocation test",
          !fs::exists(project / "Source/fakeProject/Pools") && !fs::exists(project / "Tests/Pools"));
    check(equality, "No CMakeLists.txt amended for a refused allocation test", readCMakeLists(), cmakeListsBefore);

    refused("Typo in specified class header",
            {"regular_test", "bar::things", "double", "--header", "fakeProject/Stuff/Thingz.hpp"});

    refused("A forename and a full name which disagree",
            {"free", "Utilities.h", "--forename", "utils", "--fullname", "utility_functions_test"});
    refused("A full name for a framework-diagnostics pair",
            {"free", "Utilities.h", "--diagnostics", "--fullname", "utilities_diagnostics"});
    refused("An empty full name", {"free", "Utilities.h", "--fullname", ""});
    refused("A full name which is not an identifier", {"free", "Utilities.h", "--fullname", "2nd_utilities_test"});
    refused("A full name already registered", {"free", "Utilities.h", "--fullname", "widget_test"});
    refused("A full name whose file is present, ignoring case",
            {"free", "Stuff/Doohicky.hpp", "--fullname", "widgettest"});

    refused("Testing utilities absent",
            {"regular_test", "bar::things", "double", "--testing-utilities", "AbsentTestingUtilities.hpp"});
    refused("Testing utilities outside the tests repository",
            {"regular_test", "bar::things", "double", "--testing-utilities", "../TestSandbox/TestSandbox.cpp"});
    refused("Testing utilities named by an empty path",
            {"regular_test", "bar::things", "double", "--testing-utilities", ""});

    // A second file of the same name makes a bare name ambiguous; a directory of that name does not.
    fs::copy(project / "Tests/Stuff/WidgetTestingUtilities.hpp", project / "Tests/Utilities");
    refused("Testing utilities ambiguous",
            {"regular_test", "bar::things", "double", "--testing-utilities", "WidgetTestingUtilities.hpp"});

    fs::create_directories(project / "Tests/Decoy/ProbabilityTestingUtilities.hpp");
    refused("Testing utilities found past a directory of their name, then a full name already registered",
            {"regular_test", "stuff::widget", "std::vector<int>",
             "--testing-utilities", "ProbabilityTestingUtilities.hpp",
             "--fullname", "widget_test"});

    // A refusal deferred past the options would let the second
    // --testing-utilities replace the first, and would refuse the full name,
    // already registered, instead: the recorded message tells the two apart.
    refused("Testing utilities absent, refused before a later option names present ones",
            {"regular_test", "stuff::widget", "std::vector<int>",
             "--testing-utilities", "AbsentTestingUtilities.hpp",
             "--testing-utilities", "ProbabilityTestingUtilities.hpp",
             "--fullname", "widget_test"});

    // The type sprocket is new, so every file for it would be new too: the
    // checks below then see any file written before a refusal. Each creation
    // generates sprocket's header: a search for the header would fail, and
    // keep these checks green without the refusal under test.
    refused("An empty equivalent type", {"regular_test", "stuff::sprocket", "", "-g", "Stuff"});
    refused("An equivalent type of only spaces", {"move_only_test", "stuff::sprocket", " ", "-g", "Stuff"});
    refused("An equivalent type of only a tab", {"regular_test", "stuff::sprocket", "\t", "-g", "Stuff"});
    refused("A full name whose file is a companion's",
            {"regular_test", "stuff::sprocket", "int", "-g", "Stuff", "--fullname", "sprocket_testing_utilities"});

    auto namesSprocket{
      [](const fs::directory_entry& entry) { return entry.path().filename().string().contains("Sprocket"); }
    };

    check("No file written for a refused test",
          std::ranges::none_of(fs::recursive_directory_iterator{project}, namesSprocket));

    auto mentionsSprocket{
      [&project](std::string_view file) {
        const auto text{read_to_string(project / file, std::ios_base::in).value()};
        return text.contains("sprocket") || text.contains("Sprocket");
      }
    };

    check("No registration for a refused test",
          std::ranges::none_of(std::array<std::string_view, 3>{"TestSandbox/TestSandbox.cpp",
                                                               "TestSandbox/CMakeLists.txt",
                                                               "TestShared/SharedIncludes.hpp"},
                               mentionsSprocket));
  }

  void test_runner_test_creation::check_directory(std::string_view projectName, std::string_view dirName)
  {
    const auto targetDir{(working_materials() /= projectName) /= dirName};
    fs::create_directories(targetDir);
    fs::copy((auxiliary_materials() /= projectName) /= dirName, targetDir, fs::copy_options::recursive);
    check(equivalence, "", targetDir, (predictive_materials() /= projectName) /= dirName);
  }
}
