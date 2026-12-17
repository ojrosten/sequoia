////////////////////////////////////////////////////////////////////
//                Copyright Oliver J. Rosten 2018.                //
// Distributed under the GNU GENERAL PUBLIC LICENSE, Version 3.0. //
//    (See accompanying file LICENSE.md or copy at                //
//          https://www.gnu.org/licenses/gpl-3.0.en.html)         //
////////////////////////////////////////////////////////////////////

#pragma once

/** \file */

#include "sequoia/TestFramework/RegularTestCore.hpp"

#include <vector>

namespace sequoia::testing
{
  class threading_models_test final : public free_test
  {
  public:
    using free_test::free_test;

    [[nodiscard]]
    static std::filesystem::path source_file();

    void run_tests();
  private:

    void test_explicit_construction_from_a_thread_count();

    void test_task_queues();

    void test_pops_yield_tasks_in_the_order_pushed();

    void test_a_finished_queue_yields_its_tasks_then_empty_tasks();

    void test_try_lock_successes();

    void test_try_lock_failures();

    void test_pushes_wake_a_waiting_pop();

    void test_pushes_to_a_finished_queue_throw();

    void test_concurrent_calls_each_have_a_thread_of_their_own();

    void test_thread_pools();

    template<class ThreadPool>
    void test_pool_kind(std::string_view poolKind);

    void test_thread_pools_refuse_zero_threads();

    template<class ThreadModel, class... Args>
    void test_every_task_pushed_from_several_threads_runs(std::string_view modelKind,
                                                          const std::size_t pushesPerPusher,
                                                          Args&&... args);

    template<class ThreadPool>
    void test_each_task_runs_without_join(std::string_view poolKind);

    template<class ThreadPool>
    void test_a_new_pools_first_tasks_each_have_a_thread_of_their_own(std::string_view poolKind);

    template<class ThreadPool>
    void test_every_push_during_join_runs_or_throws(std::string_view poolKind);

    template<class ThreadPool>
    void test_a_push_after_join_throws(std::string_view poolKind);

    template<class ThreadPool>
    void test_a_second_join_returns(std::string_view poolKind);

    template<class ThreadPool>
    void test_concurrent_joins_each_wait_for_every_task(std::string_view poolKind);

    template<class ThreadPool>
    void test_a_task_joins_another_pool_but_not_its_own(std::string_view poolKind);

    template<class ThreadPool>
    void test_the_destructor_waits_for_every_task(std::string_view poolKind);

    void test_asynchronous_model();

    void test_the_asynchronous_models_tasks_each_have_a_thread_of_their_own();

    void test_the_asynchronous_models_destructor_waits_for_every_task();

    void test_exceptions_of_every_model();

    template<class ThreadModel, class... Args>
    void test_exceptions(std::string_view modelKind, Args&&... args);

    void test_execution_of_every_model();

    template<class ThreadModel, class... Args>
    void test_execution(std::string_view modelKind, Args&&... args);

    void test_serial_exceptions();
    void test_serial_execution();
  };
}
