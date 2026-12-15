////////////////////////////////////////////////////////////////////
//                Copyright Oliver J. Rosten 2020.                //
// Distributed under the GNU GENERAL PUBLIC LICENSE, Version 3.0. //
//    (See accompanying file LICENSE.md or copy at                //
//          https://www.gnu.org/licenses/gpl-3.0.en.html)         //
////////////////////////////////////////////////////////////////////

#include "ConcurrencyModelsPerformanceTest.hpp"
#include "Utilities/ConcurrencyTestUtilities.hpp"

#include "sequoia/Core/Concurrency/ConcurrencyModels.hpp"
#include "sequoia/PlatformSpecific/Helpers.hpp"

#include <algorithm>
#include <chrono>
#include <concepts>
#include <cstddef>
#include <functional>
#include <future>
#include <ranges>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

namespace sequoia::testing
{
  using namespace concurrency;

  namespace
  {
    class wait
    {
    public:
      explicit wait(const std::chrono::milliseconds millisecs)
        : m_Wait{millisecs}
      {}

      void operator()() const
      {
        precise_sleep_for(m_Wait);
      }
    private:
      std::chrono::milliseconds m_Wait{};
    };

    class wait_and_return
    {
    public:
      explicit wait_and_return(const std::chrono::milliseconds millisecs)
        : m_Wait{millisecs}
      {}

      int operator()() const
      {
        m_Wait();
        return 42;
      }
    private:
      wait m_Wait;
    };

    template<std::invocable Task, class ThreadModel>
    class waiting_task
    {
    public:
      using return_type = ThreadModel::return_type;

      template<class... ModelArgs>
      waiting_task(const std::size_t nTasks, Task t, ModelArgs&&... args)
        : m_NumTasks{nTasks}
        , m_Task{std::move(t)}
        , m_Model{std::forward<ModelArgs>(args)...}
      {}

      void operator()()
        requires std::is_void_v<return_type>
      {
        for(auto& f : push_tasks())
        {
          get_within_deadline(f);
        }
      }

      std::vector<return_type> operator()()
        requires (!std::is_void_v<return_type>)
      {
        std::vector<return_type> results{};
        results.reserve(m_NumTasks);
        for(auto& f : push_tasks())
        {
          results.push_back(get_within_deadline(f));
        }

        return results;
      }
    private:
      std::size_t m_NumTasks{};
      Task m_Task{};
      ThreadModel m_Model{};

      [[nodiscard]]
      std::vector<std::future<return_type>> push_tasks()
      {
        // An algorithm, not a view, since a push does not model
        // std::regular_invocable, as std::views::transform requires
        std::vector<std::future<return_type>> futures(m_NumTasks);
        std::ranges::generate(futures, [this](){ return m_Model.push(m_Task); });
        return futures;
      }

      static return_type get_within_deadline(std::future<return_type>& f)
      {
        if(!try_wait_for_result(f, deadline_for_a_hang))
          throw std::runtime_error{"A waiting task's result is not ready by the deadline for a hang"};

        return f.get();
      }
    };

    template<std::invocable Task>
    class waiting_task<Task, serial<void>>
    {
    public:
      waiting_task(const std::size_t nTasks, Task t)
        : m_NumTasks{nTasks}
        , m_Task{std::move(t)}
      {}

      void operator()() const
      {
        serial<void> model{};
        for([[maybe_unused]] const auto i : std::views::iota(0uz, m_NumTasks))
        {
          model.push(m_Task);
        }
      }
    private:
      std::size_t m_NumTasks{};
      Task m_Task{};
    };

    template<std::invocable Task, class R>
    class waiting_task<Task, serial<R>>
    {
    public:
      waiting_task(const std::size_t nTasks, Task t)
        : m_NumTasks{nTasks}
        , m_Task{std::move(t)}
      {}

      std::vector<R> operator()() const
      {
        serial<R> model{};

        std::vector<R> results(m_NumTasks);
        std::ranges::generate(results, [&model, this](){ return model.push(m_Task); });
        return results;
      }
    private:
      std::size_t m_NumTasks{};
      Task m_Task{};
    };

    /** A waiting_task whose tasks sleep, paired with a baseline.

        The baseline is a waiting_task with a model of its own, of the same
        kind, and as many tasks. None of its tasks sleeps.
     */
    template<std::invocable Task, class ThreadModel>
      requires std::constructible_from<Task, std::chrono::milliseconds>
    class waiting_task_with_baseline
    {
    public:
      using waiting_task_type = waiting_task<Task, ThreadModel>;
      using by_reference_type = task_with_baseline<std::reference_wrapper<waiting_task_type>,
                                                   std::reference_wrapper<waiting_task_type>>;

      template<class... ModelArgs>
      waiting_task_with_baseline(const std::size_t nTasks,
                                 const std::chrono::milliseconds sleepDuration,
                                 const ModelArgs&... args)
        : m_Task{nTasks, Task{sleepDuration}, args...}
        , m_Baseline{nTasks, Task{std::chrono::milliseconds::zero()}, args...}
      {}

      [[nodiscard]]
      by_reference_type by_reference() { return {.task{m_Task}, .baseline{m_Baseline}}; }
    private:
      waiting_task_type m_Task,
                        m_Baseline;
    };

    template<class ThreadModel>
    using wait_task_with_baseline = waiting_task_with_baseline<wait, ThreadModel>;

    template<class ThreadModel>
    using wait_and_return_task_with_baseline = waiting_task_with_baseline<wait_and_return, ThreadModel>;

    /** The checks predict these speed-ups where two threads run the waiting
        tasks, and where four do. The comment above test_waiting_task gives
        the reasons for their bounds.
     */
    const relative_performance_parameters two_thread_speedup{.prediction{.lower{1.8}, .upper{2.1}}},
                                          four_thread_speedup{.prediction{.lower{3.5}, .upper{4.1}}};
  }

  [[nodiscard]]
  std::filesystem::path threading_models_performance_test::source_file()
  {
    return std::source_location::current().file_name();
  }

  void threading_models_performance_test::run_tests()
  {
    test_waiting_task(std::chrono::milliseconds{15});
    test_waiting_task_return(std::chrono::milliseconds{15});
  }

  /* Each check subtracts each baseline's duration from its task's, and judges
     the speed-up by what remains. The purpose of a baseline is to dispatch
     its tasks and collect their results as the sleeping waiting_task does, so
     that the cost of doing so is not judged.

     A baseline pushes each of its tasks while no task sleeps. The sleeping
     waiting_task of a concurrent model pushes all but its first task while
     earlier tasks sleep, and so hides the cost of those pushes. The check
     subtracts that cost anyway. So, for a model whose pushes are costly, the
     check measures a speed-up above the ideal, by a fraction which grows as
     the sleep shortens.

     Each pool is constructed before its checks. The checks take the pool's
     waiting_tasks by reference, so no trial times the start or join of the
     pool's threads.

     The lower bounds sit further below the ideal speed-up than a symmetric
     tolerance would put them, because a pool of N on a machine with N hardware
     threads has no headroom: the pool's threads and the thread waiting on them
     are N+1 runnable entities on N cores, and instrumentation costs the rest.
     A tighter bound does not distinguish a pool which failed to parallelise
     from a machine with nothing spare, which is the distinction these checks
     exist to make.

     The upper bounds are not slack: exceeding the ideal by more than the cost
     of the hidden pushes would mean the serial tasks' durations were wrong.

     This is a holding position. Bounds which have to be widened whenever the
     hardware changes are measuring the machine as much as the code.
  */
  void threading_models_performance_test::test_waiting_task(const std::chrono::milliseconds millisecs)
  {
    using enum task_queue_arrangement;

    {
      wait_task_with_baseline<thread_pool<void, one_per_thread>> perThreadQueueTask{2u, millisecs, 2u};
      wait_task_with_baseline<thread_pool<void, shared>>         sharedQueueTask{2u, millisecs, 2u};
      wait_task_with_baseline<serial<void>>                      nullThreadTask{2u, millisecs};
      wait_task_with_baseline<asynchronous<void>>                asyncTask{2u, millisecs};

      check_relative_performance("Two waiting tasks on a 2-thread pool with a queue for each thread, "
                                 "against the serial model",
                                 perThreadQueueTask.by_reference(), nullThreadTask.by_reference(),
                                 two_thread_speedup);
      check_relative_performance("Two waiting tasks on a 2-thread pool with a shared queue, "
                                 "against the serial model",
                                 sharedQueueTask.by_reference(), nullThreadTask.by_reference(),
                                 two_thread_speedup);
      check_relative_performance("Two waiting tasks on the asynchronous model, "
                                 "against the serial model",
                                 asyncTask.by_reference(), nullThreadTask.by_reference(),
                                 two_thread_speedup);
    }

    {
      wait_task_with_baseline<thread_pool<void, one_per_thread>> perThreadQueueTask{4u, millisecs, 2u};
      wait_task_with_baseline<thread_pool<void, shared>>         sharedQueueTask{4u, millisecs, 2u};
      wait_task_with_baseline<serial<void>>                      nullThreadTask{4u, millisecs};

      check_relative_performance("Four waiting tasks on a 2-thread pool with a queue for each thread, "
                                 "against the serial model",
                                 perThreadQueueTask.by_reference(), nullThreadTask.by_reference(),
                                 two_thread_speedup);
      check_relative_performance("Four waiting tasks on a 2-thread pool with a shared queue, "
                                 "against the serial model",
                                 sharedQueueTask.by_reference(), nullThreadTask.by_reference(),
                                 two_thread_speedup);
    }

    {
      wait_task_with_baseline<thread_pool<void, one_per_thread>> perThreadQueueTask{4u, millisecs, 4u};
      wait_task_with_baseline<thread_pool<void, shared>>         sharedQueueTask{4u, millisecs, 4u};
      wait_task_with_baseline<serial<void>>                      nullThreadTask{4u, millisecs};

      check_relative_performance("Four waiting tasks on a 4-thread pool with a queue for each thread, "
                                 "against the serial model",
                                 perThreadQueueTask.by_reference(), nullThreadTask.by_reference(),
                                 four_thread_speedup);
      check_relative_performance("Four waiting tasks on a 4-thread pool with a shared queue, "
                                 "against the serial model",
                                 sharedQueueTask.by_reference(), nullThreadTask.by_reference(),
                                 four_thread_speedup);
    }
  }

  void threading_models_performance_test::test_waiting_task_return(const std::chrono::milliseconds millisecs)
  {
    using enum task_queue_arrangement;

    {
      wait_and_return_task_with_baseline<thread_pool<int, one_per_thread>> perThreadQueueTask{2u, millisecs, 2u};
      wait_and_return_task_with_baseline<thread_pool<int, shared>>         sharedQueueTask{2u, millisecs, 2u};
      wait_and_return_task_with_baseline<serial<int>>                      nullThreadTask{2u, millisecs};
      wait_and_return_task_with_baseline<asynchronous<int>>                asyncTask{2u, millisecs};

      check_relative_performance("Two waiting tasks returning a value on a 2-thread pool with a queue for each thread, "
                                 "against the serial model",
                                 perThreadQueueTask.by_reference(), nullThreadTask.by_reference(),
                                 two_thread_speedup);
      check_relative_performance("Two waiting tasks returning a value on a 2-thread pool with a shared queue, "
                                 "against the serial model",
                                 sharedQueueTask.by_reference(), nullThreadTask.by_reference(),
                                 two_thread_speedup);
      check_relative_performance("Two waiting tasks returning a value on the asynchronous model, "
                                 "against the serial model",
                                 asyncTask.by_reference(), nullThreadTask.by_reference(),
                                 two_thread_speedup);
    }
  }
}
