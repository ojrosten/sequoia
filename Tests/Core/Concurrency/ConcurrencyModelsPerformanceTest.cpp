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
#include <format>
#include <functional>
#include <future>
#include <iterator>
#include <ranges>
#include <stdexcept>
#include <string_view>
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

      [[nodiscard]]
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

    template<std::invocable Task, class R>
    class waiting_task<Task, serial<R>>
    {
    public:
      waiting_task(const std::size_t nTasks, Task t)
        : m_NumTasks{nTasks}
        , m_Task{std::move(t)}
      {}

      void operator()() const
        requires std::is_void_v<R>
      {
        serial<R> model{};
        for([[maybe_unused]] const auto i : std::views::iota(0uz, m_NumTasks))
        {
          model.push(m_Task);
        }
      }

      [[nodiscard]]
      std::vector<R> operator()() const
        requires (!std::is_void_v<R>)
      {
        serial<R> model{};

        std::vector<R> results{};
        results.reserve(m_NumTasks);
        auto pushTask{[&model, this](){ return model.push(m_Task); }};
        std::generate_n(std::back_inserter(results), m_NumTasks, pushTask);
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
    constexpr std::chrono::milliseconds sleepDuration{15};
    test_waiting_task<wait>(sleepDuration, "waiting tasks");
    test_waiting_task<wait_and_return>(sleepDuration, "waiting tasks returning a value");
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
  template<class Task>
  void threading_models_performance_test::test_waiting_task(const std::chrono::milliseconds millisecs,
                                                            const std::string_view tasksDescription)
  {
    using enum task_queue_arrangement;
    using return_type                    = std::invoke_result_t<const Task&>;
    using per_thread_queue_with_baseline = waiting_task_with_baseline<Task, thread_pool<return_type, one_per_thread>>;
    using shared_queue_with_baseline     = waiting_task_with_baseline<Task, thread_pool<return_type, shared>>;
    using serial_with_baseline           = waiting_task_with_baseline<Task, serial<return_type>>;
    using asynchronous_with_baseline     = waiting_task_with_baseline<Task, asynchronous<return_type>>;

    auto checkSpeedupOverSerial{
      [this, tasksDescription](auto& modelTask,
                               serial_with_baseline& serialTask,
                               const std::size_t numTasks,
                               std::string_view model,
                               const relative_performance_parameters& speedup) {
        check_relative_performance(
          std::format("{} {} on {}, against the serial model", numTasks, tasksDescription, model),
          modelTask.by_reference(),
          serialTask.by_reference(),
          speedup
        );
      }
    };

    auto checkPools{
      [&checkSpeedupOverSerial, millisecs](const std::size_t numTasks,
                                           const std::size_t numThreads,
                                           const relative_performance_parameters& speedup) {
        per_thread_queue_with_baseline perThreadQueueTask{numTasks, millisecs, numThreads};
        shared_queue_with_baseline     sharedQueueTask   {numTasks, millisecs, numThreads};
        serial_with_baseline           serialTask        {numTasks, millisecs};

        checkSpeedupOverSerial(perThreadQueueTask,
                               serialTask,
                               numTasks,
                               std::format("a {}-thread pool with a queue for each thread", numThreads),
                               speedup);
        checkSpeedupOverSerial(sharedQueueTask,
                               serialTask,
                               numTasks,
                               std::format("a {}-thread pool with a shared queue", numThreads),
                               speedup);
      }
    };

    checkPools(2, 2, two_thread_speedup);
    checkPools(4, 2, two_thread_speedup);
    checkPools(4, 4, four_thread_speedup);

    constexpr std::size_t numAsynchronousTasks{2};
    asynchronous_with_baseline asynchronousTask{numAsynchronousTasks, millisecs};
    serial_with_baseline       serialTask      {numAsynchronousTasks, millisecs};

    // libstdc++ and libc++ each defer a task only where no thread can be
    // started, as read in the headers of gcc 16's and of llvm's libraries
    checkSpeedupOverSerial(asynchronousTask,
                           serialTask,
                           numAsynchronousTasks,
                           "the asynchronous model (a pin: the model may defer its tasks)",
                           two_thread_speedup);
  }
}
