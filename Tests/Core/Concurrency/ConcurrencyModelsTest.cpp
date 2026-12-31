////////////////////////////////////////////////////////////////////
//                Copyright Oliver J. Rosten 2018.                //
// Distributed under the GNU GENERAL PUBLIC LICENSE, Version 3.0. //
//    (See accompanying file LICENSE.md or copy at                //
//          https://www.gnu.org/licenses/gpl-3.0.en.html)         //
////////////////////////////////////////////////////////////////////

#include "ConcurrencyModelsTest.hpp"
#include "Utilities/ConcurrencyTestUtilities.hpp"

#include "sequoia/Core/Concurrency/ConcurrencyModels.hpp"
#include "sequoia/Core/Meta/Concepts.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <concepts>
#include <cstddef>
#include <format>
#include <future>
#include <iterator>
#include <latch>
#include <queue>
#include <ranges>
#include <semaphore>
#include <span>
#include <stdexcept>
#include <stop_token>
#include <string_view>
#include <thread>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace sequoia::testing
{
  using namespace concurrency;

  namespace
  {
    using int_task = std::packaged_task<int()>;

    /** \brief Returns the sum of the futures' values.

        A future whose value is not ready once `deadline` has passed since the
        call of `sum_results`, or whose task was destroyed unrun, adds nothing.
     */
    [[nodiscard]]
    std::size_t sum_results(std::span<std::future<std::size_t>> futures, const std::chrono::seconds deadline)
    {
      const auto end{std::chrono::steady_clock::now() + deadline};
      auto resultOrZero{
        [end](std::future<std::size_t>& f) -> std::size_t {
          if(!try_wait_for_result_until(f, end))
            return 0;

          try
          {
            return f.get();
          }
          catch(const std::future_error& e)
          {
            if(e.code() != std::future_errc::broken_promise)
              throw;

            return 0;
          }
        }
      };

      auto addResult{
        [&resultOrZero](std::size_t sum, std::future<std::size_t>& f){ return sum + resultOrZero(f); }
      };
      return std::ranges::fold_left(futures, 0uz, addResult);
    }

    /** \brief Returns the elements of the futures' vectors.

        A future whose vector is not ready once `deadline` has passed since the
        call of `concatenate_results` adds nothing.
     */
    template<class T>
    [[nodiscard]]
    std::vector<T> concatenate_results(std::span<std::future<std::vector<T>>> futures,
                                       const std::chrono::seconds deadline)
    {
      const auto end{std::chrono::steady_clock::now() + deadline};
      std::vector<T> elements{};
      for(auto& f : futures)
      {
        if(try_wait_for_result_until(f, end))
          std::ranges::move(f.get(), std::back_inserter(elements));
      }

      return elements;
    }

    /** \brief An RAII wrapper of threads that each call a copy of a function
               object.

        The wrapper holds the future of each call. The wrapper's constructor
        starts a new thread for each call, and returns without waiting for
        any call. The wrapper's destructor joins every thread.
     */
    template<class Fn>
      requires    std::invocable<Fn&>
               && std::copy_constructible<Fn>
    class [[nodiscard]] concurrent_calls
    {
    public:
      using result_type = std::invoke_result_t<Fn&>;

      concurrent_calls(const std::size_t n, const Fn& fn)
      {
        m_Futures.reserve(n);
        m_Threads.reserve(n);
        for([[maybe_unused]] const auto i : std::views::iota(0uz, n))
        {
          std::packaged_task<result_type()> packagedCall{fn};
          m_Futures.push_back(packagedCall.get_future());
          m_Threads.emplace_back(std::move(packagedCall));
        }
      }

      concurrent_calls(const concurrent_calls&)            = delete;
      concurrent_calls& operator=(const concurrent_calls&) = delete;

      [[nodiscard]]
      std::span<std::future<result_type>> futures() noexcept { return m_Futures; }
    private:
      std::vector<std::future<result_type>> m_Futures{};
      std::vector<std::jthread>             m_Threads{};
    };

    /** \brief Calls `attempt` until either a call returns `true` or `deadline`
               has passed; returns whether a call returned `true`.
     */
    template<class Attempt>
    [[nodiscard]]
    bool repeat_until_success(Attempt attempt, const std::chrono::seconds deadline)
      requires invocable_r<Attempt&, bool>
    {
      const auto end{std::chrono::steady_clock::now() + deadline};
      while(!attempt())
      {
        if(std::chrono::steady_clock::now() >= end)
          return false;
      }

      return true;
    }

    /** \brief Waits until the counter of `latch` reaches zero or `deadline`
               has passed; returns whether the counter reached zero.
     */
    [[nodiscard]]
    bool try_wait_for(const std::latch& latch, const std::chrono::seconds deadline)
    {
      return repeat_until_success([&latch](){ return latch.try_wait(); }, deadline);
    }

    /** \brief Returns the number of calls of `attempt` that return `true`
               before the first that returns `false`, calling `attempt` at
               most `n` times.
     */
    template<class Attempt>
    [[nodiscard]]
    std::size_t repeat_while_successful(Attempt attempt, const std::size_t n)
      requires invocable_r<Attempt&, bool>
    {
      for(const auto i : std::views::iota(0uz, n))
      {
        if(!attempt())
          return i;
      }

      return n;
    }

    /** \brief Calls `fn` until either a stop is requested of `stopToken` or
               `deadline` has passed, and sleeps for at least a millisecond
               after each call beyond the first `numUnthrottledCalls`.
     */
    template<class Fn>
    void call_until_stop_requested(Fn fn,
                                   const std::stop_token stopToken,
                                   const std::size_t numUnthrottledCalls,
                                   const std::chrono::seconds deadline)
      requires std::invocable<Fn&>
    {
      const auto end{std::chrono::steady_clock::now() + deadline};
      for(auto callIndex : std::views::iota(0uz))
      {
        if(stopToken.stop_requested() || (std::chrono::steady_clock::now() >= end))
          return;

        fn();

        if(callIndex >= numUnthrottledCalls)
          std::this_thread::sleep_for(std::chrono::milliseconds{1});
      }
    }

    /** \brief Counts down a `std::latch` once, when destroyed. */
    class [[nodiscard]] scoped_count_down
    {
    public:
      explicit scoped_count_down(std::latch& latch)
        : m_Latch{latch}
      {}

      scoped_count_down(const scoped_count_down&) = delete;

      scoped_count_down& operator=(const scoped_count_down&) = delete;

      ~scoped_count_down() { m_Latch.count_down(); }
    private:
      std::latch& m_Latch;
    };

    /** \brief Finishes `q`, then pops each task that `q` holds, and returns the
               tasks in the order that the pops yielded them.
     */
    template<class TaskQueue, class Task = TaskQueue::task_type>
    [[nodiscard]]
    std::vector<Task> finish_then_pop_each(TaskQueue& q)
    {
      q.finish();

      std::vector<Task> tasks{};
      for(auto task{q.pop()}; task.valid(); task = q.pop())
      {
        tasks.push_back(std::move(task));
      }

      return tasks;
    }

    /** \brief A queue whose first push stalls until `release_stall` is called.

        \pre At most one push is stalled at a time, across every instance.
     */
    class stalling_queue
    {
    public:
      static void await_stall() { st_StallBegun.acquire(); }

      static void release_stall() { st_StallReleased.release(); }

      void push(int_task&& task)
      {
        // The task is queued first, so a try-pop during the stall can fail
        // only on the mutex, not on an empty queue
        m_Q.push(std::move(task));

        if(!std::exchange(m_HasStalled, true))
        {
          st_StallBegun.release();
          st_StallReleased.acquire();
        }
      }

      [[nodiscard]]
      bool empty() const noexcept { return m_Q.empty(); }

      [[nodiscard]]
      int_task& front() { return m_Q.front(); }

      void pop() { m_Q.pop(); }
    private:
      // The semaphores are static: a task_queue default-constructs its queue
      // and gives no access to the queue
      inline static std::binary_semaphore st_StallBegun{0}, st_StallReleased{0};

      std::queue<int_task> m_Q{};
      bool m_HasStalled{};
    };

    using stalling_task_queue = task_queue<int, int_task, stalling_queue>;

    /** \brief An RAII wrapper to push a task onto a `stalling_task_queue` from
               another thread.

        The constructor returns once the pushing thread has queued the task and
        holds the queue's mutex. The pushing thread keeps the mutex until the
        destructor releases the stall; the destructor then joins the pushing
        thread.
     */
    class stalled_push
    {
    public:
      /** \pre No task has been pushed onto `q`. */
      stalled_push(stalling_task_queue& q, int_task task)
        : m_Pusher{[&q, task{std::move(task)}]() mutable { q.push(std::move(task)); }}
      {
        stalling_queue::await_stall();
      }

      stalled_push(const stalled_push&)            = delete;
      stalled_push& operator=(const stalled_push&) = delete;

      ~stalled_push() { stalling_queue::release_stall(); }
    private:
      std::jthread m_Pusher{};
    };

    /** \brief A queue which signals the first time it is found empty.

        \pre At most one signal is unawaited at a time, across every instance.
     */
    class wait_signalling_queue
    {
    public:
      static void await_found_empty() { st_FoundEmpty.acquire(); }

      void push(int_task&& task) { m_Q.push(std::move(task)); }

      [[nodiscard]]
      bool empty()
      {
        const bool isEmpty{m_Q.empty()};
        if(isEmpty && !std::exchange(m_HasSignalled, true))
        {
          st_FoundEmpty.release();
        }

        return isEmpty;
      }

      [[nodiscard]]
      int_task& front() { return m_Q.front(); }

      void pop() { m_Q.pop(); }
    private:
      // The semaphore is static: a task_queue default-constructs its queue and
      // gives no access to the queue
      inline static std::binary_semaphore st_FoundEmpty{0};

      std::queue<int_task> m_Q{};
      bool m_HasSignalled{};
    };

    using wait_signalling_task_queue = task_queue<int, int_task, wait_signalling_queue>;

    /** \brief An RAII wrapper that owns a `wait_signalling_task_queue` and
               pops a task from it on another thread, by the blocking `pop`.

        The constructor returns once the pop has found the queue empty. The pop
        releases the queue's mutex only while it waits for a task, so a push
        made after the constructor returns takes the mutex only once the pop is
        waiting. The destructor finishes the queue, so that a pop still waiting
        returns, then waits for the pop to return.
     */
    class waiting_pop
    {
    public:
      waiting_pop()
        : m_Pop{std::async(std::launch::async, [this](){ return m_Queue.pop(); })}
      {
        wait_signalling_queue::await_found_empty();
      }

      waiting_pop(const waiting_pop&)            = delete;
      waiting_pop& operator=(const waiting_pop&) = delete;

      ~waiting_pop() { m_Queue.finish(); }

      [[nodiscard]]
      wait_signalling_task_queue& queue() noexcept { return m_Queue; }

      /** \brief Returns the task that the pop yields.

          Returns an empty task if the pop has not returned within `deadline`.
       */
      [[nodiscard]]
      int_task wait_for_task(const std::chrono::seconds deadline)
      {
        return try_wait_for_result(m_Pop, deadline) ? m_Pop.get() : int_task{};
      }
    private:
      wait_signalling_task_queue m_Queue{};
      std::future<int_task> m_Pop{};
    };
  }

  [[nodiscard]]
  std::filesystem::path threading_models_test::source_file()
  {
    return std::source_location::current().file_name();
  }

  void threading_models_test::run_tests()
  {
    test_explicit_construction_from_a_thread_count();
    test_task_queues();
    test_concurrent_calls_each_have_a_thread_of_their_own();
    test_thread_pools();
    test_asynchronous_model();
    test_exceptions_of_every_model();
    test_execution_of_every_model();
  }

  void threading_models_test::test_explicit_construction_from_a_thread_count()
  {
    using enum task_queue_arrangement;

    STATIC_CHECK( std::is_constructible_v<thread_pool<int, one_per_thread>, std::size_t>);
    STATIC_CHECK(!std::is_convertible_v<std::size_t, thread_pool<int, one_per_thread>>);
    STATIC_CHECK( std::is_constructible_v<thread_pool<int, shared>,         std::size_t>);
    STATIC_CHECK(!std::is_convertible_v<std::size_t, thread_pool<int, shared>>);
  }

  void threading_models_test::test_task_queues()
  {
    test_pops_yield_tasks_in_the_order_pushed();
    test_a_finished_queue_yields_its_tasks_then_empty_tasks();
    test_try_lock_successes();
    test_try_lock_failures();
    test_pushes_wake_a_waiting_pop();
    test_pushes_to_a_finished_queue_throw();
  }

  void threading_models_test::test_pops_yield_tasks_in_the_order_pushed()
  {
    {
      using task_t = task_queue<void>::task_type;

      task_queue<void> q{};
      std::vector<int> runOrder{};
      q.push(task_t{[&runOrder](){ runOrder.push_back(1); }});
      q.push(task_t{[&runOrder](){ runOrder.push_back(2); }});

      for(auto& task : finish_then_pop_each(q))
      {
        task();
      }

      check(equality, "Pops yield tasks with no result in the order pushed", runOrder, std::vector{1, 2});
    }

    {
      auto resultOf{[](int_task& task){ auto future{task.get_future()}; task(); return future.get(); }};

      task_queue<int> q{};
      q.push(int_task{[](){ return 1; }});
      q.push(int_task{[](){ return 2; }});

      auto poppedTasks{finish_then_pop_each(q)};
      std::vector<int> results{};
      std::ranges::transform(poppedTasks, std::back_inserter(results), resultOf);
      check(equality, "Pops yield tasks with a result in the order pushed", results, std::vector{1, 2});
    }
  }

  void threading_models_test::test_a_finished_queue_yields_its_tasks_then_empty_tasks()
  {
    task_queue<int> q{};
    q.push(int_task{[](){ return 1; }});
    q.finish();

    check("A pop from a finished queue yields a task queued before finish was called", q.pop().valid());
    check("A pop from a finished queue that holds no task yields an empty task", !q.pop().valid());
  }

  void threading_models_test::test_try_lock_successes()
  {
    {
      task_queue<int> q{};
      int_task queuedTask{[](){ return 1; }};
      auto queuedFuture{queuedTask.get_future()};
      q.push(std::move(queuedTask));

      int_task poppedTask{};
      auto tryPop{[&q, &poppedTask](){ poppedTask = q.pop(std::try_to_lock); return poppedTask.valid(); }};
      if(check("A try-pop succeeds before the deadline", repeat_until_success(tryPop, deadline_for_a_hang)))
      {
        poppedTask();
        check(equality, "A successful try-pop yields the queued task", queuedFuture.get(), 1);
      }
    }

    {
      task_queue<int> q{};
      int_task tryPushedTask{[](){ return 2; }};
      auto tryPushedFuture{tryPushedTask.get_future()};
      auto tryPush{[&q, &tryPushedTask](){ return q.push(std::move(tryPushedTask), std::try_to_lock); }};
      if(check("A try-push succeeds before the deadline", repeat_until_success(tryPush, deadline_for_a_hang)))
      {
        auto poppedTasks{finish_then_pop_each(q)};
        if(check(equality, "The queue yields the try-pushed task alone", poppedTasks.size(), 1uz))
        {
          poppedTasks.front()();
          check(equality, "A successful try-push queues its task", tryPushedFuture.get(), 2);
        }
      }
    }
  }

  void threading_models_test::test_try_lock_failures()
  {
    stalling_task_queue q{};

    int_task stalledTask{[](){ return 1; }}, refusedTask{[](){ return 2; }};
    auto stalledFuture{stalledTask.get_future()}, refusedFuture{refusedTask.get_future()};

    {
      const stalled_push stall{q, std::move(stalledTask)};

      check("Try-push fails while the mutex is held", !q.push(std::move(refusedTask), std::try_to_lock));
      check("A task refused by try-push is not moved from", refusedTask.valid());

      const auto poppedTask{q.pop(std::try_to_lock)};
      check("Try-pop yields an empty task while the mutex is held, though a task is queued", !poppedTask.valid());
    }

    q.push(std::move(refusedTask));

    auto poppedTasks{finish_then_pop_each(q)};
    if(check(equality, "The queue yields the stalled task and the refused task, pushed again", poppedTasks.size(), 2uz))
    {
      for(auto& task : poppedTasks)
      {
        task();
      }

      check(equality, "The stalled push queues its task", stalledFuture.get(), 1);
      check(equality, "The refused task runs once pushed again", refusedFuture.get(), 2);
    }
  }

  void threading_models_test::test_pushes_wake_a_waiting_pop()
  {
    {
      waiting_pop waitingPop{};

      int_task pushedTask{[](){ return 1; }};
      auto pushedFuture{pushedTask.get_future()};
      waitingPop.queue().push(std::move(pushedTask));

      auto poppedTask{waitingPop.wait_for_task(deadline_for_a_hang)};
      if(check("The push wakes the waiting pop", poppedTask.valid()))
      {
        poppedTask();
        check(equality, "The waiting pop yields the pushed task", pushedFuture.get(), 1);
      }
    }

    {
      waiting_pop waitingPop{};

      int_task tryPushedTask{[](){ return 2; }};
      auto tryPushedFuture{tryPushedTask.get_future()};

      auto tryPush{
        [&waitingPop, &tryPushedTask](){
          return waitingPop.queue().push(std::move(tryPushedTask), std::try_to_lock);
        }
      };

      const bool pushed{repeat_until_success(tryPush, deadline_for_a_hang)};
      if(check("A try-push succeeds once the pop waits, before the deadline", pushed))
      {
        auto poppedTask{waitingPop.wait_for_task(deadline_for_a_hang)};
        if(check("The try-push wakes the waiting pop", poppedTask.valid()))
        {
          poppedTask();
          check(equality, "The waiting pop yields the try-pushed task", tryPushedFuture.get(), 2);
        }
      }
    }
  }

  void threading_models_test::test_pushes_to_a_finished_queue_throw()
  {
    task_queue<int> q{};
    q.finish();

    check_exception_thrown<refused_push>("A push to a finished queue throws",
                                         [&q](){ q.push(int_task{[](){ return 1; }}); });

    auto tryPush{[&q](){ return q.push(int_task{[](){ return 2; }}, std::try_to_lock); }};
    auto tryPushUntilLocked{[&tryPush](){ return repeat_until_success(tryPush, deadline_for_a_hang); }};
    check_exception_thrown<refused_push>("A try-push to a finished queue throws once it takes the mutex",
                                         tryPushUntilLocked);
  }

  /** A test of this file's `concurrent_calls`, not of a threading model: the
      tests that use `concurrent_calls` rely on each of its calls running on a
      new thread of its own, at once with the others.
   */
  void threading_models_test::test_concurrent_calls_each_have_a_thread_of_their_own()
  {
    constexpr std::size_t numNewThreads{4};

    // Every call of `awaitEveryCallRunning` uses the latch, so the latch is
    // declared before `calls`, whose destructor waits for those calls to end.
    // The test's thread calls `awaitEveryCallRunning` too, and the check counts
    // that call's result, so that the check fails where `calls` runs one of its
    // calls on the test's thread, whether within its constructor or after it.
    std::latch everyCallRunning{numNewThreads + 1};

    auto awaitEveryCallRunning{
      [&everyCallRunning]() {
        everyCallRunning.count_down();
        return try_wait_for(everyCallRunning, deadline_for_a_hang) ? 1uz : 0uz;
      }
    };

    concurrent_calls calls{numNewThreads, awaitEveryCallRunning};
    const auto testThreadResult{awaitEveryCallRunning()};

    check(equality,
          std::format("Each of {} calls of concurrent_calls runs on a new thread of its own, at once with the others "
                      "and with the test's thread",
                      numNewThreads),
          testThreadResult + sum_results(calls.futures(), deadline_for_a_hang),
          numNewThreads + 1);
  }

  void threading_models_test::test_thread_pools()
  {
    using enum task_queue_arrangement;

    test_thread_pools_refuse_zero_threads();
    test_pool_kind<thread_pool<std::size_t, one_per_thread>>("a queue for each thread");
    test_pool_kind<thread_pool<std::size_t, shared>>("a shared queue");
  }

  template<class ThreadPool>
  void threading_models_test::test_pool_kind(std::string_view poolKind)
  {
    constexpr std::size_t numThreads{2};
    test_every_task_pushed_from_several_threads_runs<ThreadPool>(std::format("a {}-thread pool with {}",
                                                                             numThreads,
                                                                             poolKind),
                                                                 100,
                                                                 numThreads);
    test_each_task_runs_without_join<ThreadPool>(poolKind);
    test_a_new_pools_first_tasks_each_have_a_thread_of_their_own<ThreadPool>(poolKind);
    test_every_push_during_join_runs_or_throws<ThreadPool>(poolKind);
    test_a_push_after_join_throws<ThreadPool>(poolKind);
    test_a_second_join_returns<ThreadPool>(poolKind);
    test_concurrent_joins_each_wait_for_every_task<ThreadPool>(poolKind);
    test_a_task_joins_another_pool_but_not_its_own<ThreadPool>(poolKind);
    test_the_destructor_waits_for_every_task<ThreadPool>(poolKind);
  }

  void threading_models_test::test_thread_pools_refuse_zero_threads()
  {
    using enum task_queue_arrangement;

    check_exception_thrown<std::invalid_argument>("A thread pool with a queue for each thread refuses zero threads",
                                                  [](){ thread_pool<int, one_per_thread>{0u}; });

    check_exception_thrown<std::invalid_argument>("A thread pool with a shared queue refuses zero threads",
                                                  [](){ thread_pool<int, shared>{0u}; });
  }

  template<class ThreadModel, class... Args>
  void threading_models_test::test_every_task_pushed_from_several_threads_runs(std::string_view modelKind,
                                                                             const std::size_t pushesPerPusher,
                                                                             Args&&... args)
  {
    constexpr std::size_t numPushers{4};

    ThreadModel model{std::forward<Args>(args)...};
    std::latch startingGate{numPushers};

    // A pusher returns its tasks' futures without waiting for the tasks, so
    // that a late task takes none of the time allowed for the pusher
    auto pushTasks{
      [&model, &startingGate, pushesPerPusher]() -> std::vector<std::future<std::size_t>> {
        auto pushTask{[&model](){ return model.push([](){ return 1uz; }); }};
        startingGate.count_down();
        if(!try_wait_for(startingGate, deadline_for_a_hang))
          return {};

        return call_repeatedly(pushesPerPusher, pushTask);
      }
    };

    concurrent_calls pushers{numPushers, pushTasks};
    auto taskResults{concatenate_results(pushers.futures(), deadline_for_a_hang)};

    // This check sees a task that a push loses; a race between pushes that
    // loses no task is ThreadSanitizer's to see
    check(equality,
          std::format("Each of {} threads pushes {} tasks at once to {}, and every task runs",
                      numPushers,
                      pushesPerPusher,
                      modelKind),
          sum_results(taskResults, deadline_for_a_hang),
          numPushers * pushesPerPusher);
  }

  template<class ThreadPool>
  void threading_models_test::test_each_task_runs_without_join(std::string_view poolKind)
  {
    constexpr std::size_t numThreads{2}, numPushes{100};

    // The test pushes each task only once the task before it has finished, so
    // that every other thread of the pool waits for a task. With a queue for
    // each thread, the pool assigns the pushes to each queue in turn, a choice
    // that its contract leaves open, and so the pushes reach every queue. The
    // wait for a task left queued and unrun reaches the deadline; the pool's
    // destructor then runs that task, and the test ends.

    std::atomic<std::size_t> runCount{};
    ThreadPool pool{numThreads};

    auto pushAndAwaitResult{
      [&pool, &runCount]() {
        return try_wait_for_result(pool.push([&runCount](){ return ++runCount; }), deadline_for_a_hang);
      }
    };

    const auto numReadyFutures{repeat_while_successful(pushAndAwaitResult, numPushes)};

    // A future is ready once its task has run, or once a pool that drops the
    // task has destroyed it; the count of runs tells the two apart. The check
    // obtains the number of futures ready by the deadline, paired with the
    // count of runs.
    check(equality,
          std::format("Each of {} tasks pushed one at a time to a {}-thread pool with {} runs with no call of join",
                      numPushes,
                      numThreads,
                      poolKind),
          std::pair{numReadyFutures, runCount.load()},
          std::pair{numPushes, numPushes});
  }

  /** A pin: the pool's contract lets a task wait for the tasks queued ahead of
      it. The test runner's pool has a queue for each thread, and the runner's
      speed-up relies on each of the first tasks pushed to a new pool, one for
      each thread, having a thread of its own.
   */
  template<class ThreadPool>
  void threading_models_test::test_a_new_pools_first_tasks_each_have_a_thread_of_their_own(std::string_view poolKind)
  {
    constexpr std::size_t numThreads{8};

    // The pool's tasks use the latch, so the latch outlives the pool
    std::latch everyTaskRunning{numThreads};
    ThreadPool pool{numThreads};

    // Each task waits for every task to be running, so a task that waits for a
    // thread busy with another task keeps the latch from reaching zero by the
    // deadline
    auto pushTask{
      [&pool, &everyTaskRunning](){
        return pool.push([&everyTaskRunning](){
          everyTaskRunning.count_down();
          return try_wait_for(everyTaskRunning, deadline_for_a_hang) ? 1uz : 0uz;
        });
      }
    };

    auto firstTaskResults{call_repeatedly(numThreads, pushTask)};

    check(equality,
          std::format("A pin: each of the first {} tasks pushed to a new {}-thread pool with {} "
                      "has a thread of its own",
                      numThreads,
                      numThreads,
                      poolKind),
          sum_results(firstTaskResults, deadline_for_a_hang),
          numThreads);
  }

  template<class ThreadPool>
  void threading_models_test::test_every_push_during_join_runs_or_throws(std::string_view poolKind)
  {
    // No measurement chose `numPushesUnthrottled`; measure the memory that a
    // pool which never refuses takes before changing it
    constexpr std::size_t numPushers{2}, numThreads{2}, numPushesUnthrottled{1000};

    // The task's deadline, counted from when a thread of the pool takes the
    // task, is far beyond the time that the test takes to start the pushers
    // and the pool takes to refuse them once `join` begins, so that only a
    // pool which accepts pushes throughout `join` reaches it. The deadline is
    // shorter than other tests' deadlines, since a pool that never refuses
    // reaches it on every run.
    constexpr std::chrono::seconds deadline{2};

    std::atomic<std::size_t> runCount{},
                             refusalCount{};
    std::stop_source pushingStopSource{};
    std::binary_semaphore everyPusherRefused{0};
    ThreadPool pool{numThreads};
    std::latch firstPushesMade{numPushers};

    // A task pushed first holds one of the pool's threads until every pusher
    // has been refused or the deadline has passed; `join` waits for the task.
    // The task returns the number of pushers refused by then.
    auto refusalsBeforeJoinReturns{
      pool.push(
        [&refusalCount, &everyPusherRefused, deadline]() {
          std::ignore = everyPusherRefused.try_acquire_for(deadline);
          return refusalCount.load();
        }
      )
    };

    // A pusher stops once refused; it also stops once `join` has returned,
    // which for a pool that never refuses is once the task's deadline has
    // passed. A pusher stopped by the return of `join` then pushes once more,
    // and every correct pool refuses that push.
    auto pushUntilRefused{
      [&pool, &runCount, &refusalCount, &everyPusherRefused, &pushingStopSource, &firstPushesMade]() {
        std::size_t accepted{};
        auto pushOne{
          [&pool, &runCount, &accepted]() {
            std::ignore = pool.push([&runCount](){ return ++runCount; });
            ++accepted;
          }
        };

        try
        {
          {
            // The guard counts the latch down even where the first push
            // throws, so that the main thread's wait for the latch ends
            const scoped_count_down firstPushMade{firstPushesMade};
            pushOne();
          }

          // A pool that never refuses would otherwise queue tasks as fast as
          // the pushers make them, until the task's deadline passes
          call_until_stop_requested(pushOne, pushingStopSource.get_token(), numPushesUnthrottled, deadline_for_a_hang);

          pushOne();
        }
        catch(const refused_push&)
        {
          if(++refusalCount == numPushers)
            everyPusherRefused.release();
        }

        return accepted;
      }
    };

    concurrent_calls pushers{numPushers, pushUntilRefused};

    // Each pusher has made its first push before `join` begins, so that the
    // pushes overlap `join`
    std::ignore = try_wait_for(firstPushesMade, deadline_for_a_hang);
    pool.join();
    pushingStopSource.request_stop();

    const auto acceptedTotal{sum_results(pushers.futures(), deadline_for_a_hang)};

    check(equality,
          std::format("While {} threads push to a {}-thread pool with {} and it joins, "
                      "each is refused, by the push after the join at the latest",
                      numPushers,
                      numThreads,
                      poolKind),
          refusalCount.load(),
          numPushers);

    check(equality,
          std::format("While {} threads push to a {}-thread pool with {} and it joins, each is refused before "
                      "join returns, so the pushes overlap join; this pins the pool's refusal of every push once "
                      "join begins, which the contract leaves open",
                      numPushers,
                      numThreads,
                      poolKind),
          try_wait_for_result(refusalsBeforeJoinReturns, deadline_for_a_hang) ? refusalsBeforeJoinReturns.get() : 0uz,
          numPushers);

    // This check sees an accepted task that never runs, where a run's timing
    // loses one; a race between a push and `join` is ThreadSanitizer's to see
    check(equality,
          std::format("While {} threads push to a {}-thread pool with {} and it joins, every push it accepts runs",
                      numPushers,
                      numThreads,
                      poolKind),
          acceptedTotal,
          runCount.load());
  }

  template<class ThreadPool>
  void threading_models_test::test_a_push_after_join_throws(std::string_view poolKind)
  {
    ThreadPool pool{2u};
    pool.join();

    check_exception_thrown<refused_push>(std::format("A push after join to a pool with {} throws", poolKind),
                                         [&pool](){ return pool.push([](){ return 1uz; }); });

    check_exception_thrown<refused_push>(
      std::format("A push of a function and its arguments after join to a pool with {} throws", poolKind),
      [&pool](){ return pool.push([](std::size_t i){ return i; }, 1uz); }
    );
  }

  template<class ThreadPool>
  void threading_models_test::test_a_second_join_returns(std::string_view poolKind)
  {
    ThreadPool pool{2u};
    auto result{pool.push([](){ return 1uz; })};
    pool.join();
    pool.join();

    check(equality,
          std::format("A second join of a pool with {} returns, and the task pushed before the first yields its result",
                      poolKind),
          try_wait_for_result(result, deadline_for_a_hang) ? result.get() : 0uz,
          1uz);
  }

  template<class ThreadPool>
  void threading_models_test::test_concurrent_joins_each_wait_for_every_task(std::string_view poolKind)
  {
    constexpr std::size_t numJoiners{2}, numThreads{2}, numTasks{numThreads};

    std::atomic<std::size_t> runCount{};
    std::latch joinersReady{numJoiners};
    ThreadPool pool{numThreads};

    // Every task waits until each joiner is about to call `join`, so that no
    // call of `join` returns before each joiner is about to make its call.
    // The wait has a deadline, since where a push throws no joiner starts.
    std::ignore = call_repeatedly(
      numTasks,
      [&pool, &runCount, &joinersReady]() {
        return pool.push(
          [&runCount, &joinersReady]() {
            std::ignore = try_wait_for(joinersReady, deadline_for_a_hang);
            return ++runCount;
          }
        );
      }
    );

    auto joinThenCount{
      [&pool, &runCount, &joinersReady]() {
        joinersReady.count_down();
        pool.join();
        return runCount.load();
      }
    };

    concurrent_calls joiners{numJoiners, joinThenCount};

    // These checks see a join that returns before a task finishes, or that
    // throws; a race between the calls of `join` is ThreadSanitizer's to see
    const auto concurrentJoins{
      std::format("{} concurrent joins of a {}-thread pool with {}", numJoiners, numThreads, poolKind)
    };
    for(auto& count : joiners.futures())
    {
      if(check(std::format("A wait for each of {} ends before the deadline", concurrentJoins),
               try_wait_for_result(count, deadline_for_a_hang)))
      {
        check(equality,
              std::format("Each of {} returns once every task has run", concurrentJoins),
              count.get(),
              numTasks);
      }
    }
  }

  template<class ThreadPool>
  void threading_models_test::test_a_task_joins_another_pool_but_not_its_own(std::string_view poolKind)
  {
    ThreadPool pool{2u}, otherPool{2u};
    auto ownJoinFuture{pool.push([&pool](){ pool.join(); return 1uz; })};

    if(check(std::format("A wait for the future of a task that calls join on its own pool with {} "
                         "ends before the deadline",
                         poolKind),
             try_wait_for_result(ownJoinFuture, deadline_for_a_hang)))
    {
      check_exception_thrown<std::logic_error>(
        std::format("A task's call of join on its own pool with {} throws", poolKind),
        [&ownJoinFuture]() { return ownJoinFuture.get(); }
      );
    }

    auto otherJoinFuture{pool.push([&otherPool](){ otherPool.join(); return 1uz; })};

    check(equality,
          std::format("A task's call of join on another pool with {} returns", poolKind),
          try_wait_for_result(otherJoinFuture, deadline_for_a_hang) ? otherJoinFuture.get() : 0uz,
          1uz);
  }

  template<class ThreadPool>
  void threading_models_test::test_the_destructor_waits_for_every_task(std::string_view poolKind)
  {
    constexpr std::size_t numThreads{2}, numTasks{4};

    std::atomic<std::size_t> runCount{};

    {
      std::latch tasksMayRun{1};
      ThreadPool pool{numThreads};

      // No task can run before the pool's scope is about to end, so that the
      // destructor begins while tasks are queued or running, unless every
      // task finishes first. The guard, declared after the pool, counts the
      // latch down before the destructor begins, even where a push throws.
      const scoped_count_down tasksRunAtScopeEnd{tasksMayRun};

      std::ignore = call_repeatedly(
        numTasks,
        [&pool, &runCount, &tasksMayRun]() {
          return pool.push(
            [&runCount, &tasksMayRun]() {
              std::ignore = try_wait_for(tasksMayRun, deadline_for_a_hang);
              return ++runCount;
            }
          );
        }
      );
    }

    check(equality,
          std::format("Each of {} tasks pushed to a {}-thread pool with {} has run once the pool is destroyed",
                      numTasks,
                      numThreads,
                      poolKind),
          runCount.load(),
          numTasks);
  }

  void threading_models_test::test_asynchronous_model()
  {
    test_the_asynchronous_models_tasks_each_have_a_thread_of_their_own();
    // Fewer pushes than a pool's, since each push holds a thread until the
    // model is destroyed
    test_every_task_pushed_from_several_threads_runs<asynchronous<std::size_t>>("the asynchronous model", 25);
    test_the_asynchronous_models_destructor_waits_for_every_task();
  }

  void threading_models_test::test_the_asynchronous_models_tasks_each_have_a_thread_of_their_own()
  {
    constexpr std::size_t numTasks{4};

    // The model's tasks use the latch, so the latch outlives the model
    std::latch everyTaskRunning{numTasks + 1};
    asynchronous<std::size_t> model{};

    auto awaitEveryTaskRunning{
      [&everyTaskRunning]() {
        everyTaskRunning.count_down();
        return try_wait_for(everyTaskRunning, deadline_for_a_hang) ? 1uz : 0uz;
      }
    };

    auto pushTask{[&model, &awaitEveryTaskRunning](){ return model.push(awaitEveryTaskRunning); }};

    auto taskResults{call_repeatedly(numTasks, pushTask)};
    const auto testThreadResult{awaitEveryTaskRunning()};

    check(equality,
          std::format("Each of {} tasks pushed to the asynchronous model runs on a new thread of its own, "
                      "at once with the others and with the test's thread",
                      numTasks),
          testThreadResult + sum_results(taskResults, deadline_for_a_hang),
          numTasks + 1);
  }

  void threading_models_test::test_the_asynchronous_models_destructor_waits_for_every_task()
  {
    constexpr std::size_t numTasks{4};

    // The model's tasks use the latch, so the latch outlives the model
    std::latch tasksMayPush{1};

    // The lambda destroys the model before the check reads the futures
    auto taskResults{
      [&tasksMayPush]() {
        asynchronous<std::size_t> model{};

        // The guard, declared after the model, counts the latch down as the
        // model's scope ends, so that each task pushes a task of its own just
        // before or during the model's destruction
        const scoped_count_down tasksPushAtScopeEnd{tasksMayPush};

        auto pushTask{
          [&model, &tasksMayPush]() {
            return model.push(
              [&model, &tasksMayPush]() {
                if(!try_wait_for(tasksMayPush, deadline_for_a_hang))
                  return 0uz;

                auto pushedTaskResult{model.push([](){ return 1uz; })};
                return try_wait_for_result(pushedTaskResult, deadline_for_a_hang) ? pushedTaskResult.get() : 0uz;
              }
            );
          }
        };

        return call_repeatedly(numTasks, pushTask);
      }()
    };

    check(equality,
          std::format("Each of {} tasks pushed to the asynchronous model, and the task that each pushes once the "
                      "model's scope ends, has finished by the time the model is destroyed",
                      numTasks),
          sum_results(taskResults, std::chrono::seconds{}),
          numTasks);
  }

  void threading_models_test::test_exceptions_of_every_model()
  {
    using enum task_queue_arrangement;

    test_exceptions<thread_pool<void, one_per_thread>>("a 2-thread pool with a queue for each thread", 2u);
    test_exceptions<thread_pool<void, shared>>("a 2-thread pool with a shared queue", 2u);
    test_exceptions<asynchronous<void>>("the asynchronous model");

    test_exceptions<thread_pool<int, one_per_thread>>("a 2-thread pool with a queue for each thread", 2u);
    test_exceptions<thread_pool<int, shared>>("a 2-thread pool with a shared queue", 2u);
    test_exceptions<asynchronous<int>>("the asynchronous model");

    test_serial_exceptions();
  }

  template<class ThreadModel, class... Args>
  void threading_models_test::test_exceptions(std::string_view modelKind, Args&&... args)
  {
    ThreadModel model{std::forward<Args>(args)...};
    using R = ThreadModel::return_type;
    constexpr std::string_view resultKind{std::is_void_v<R> ? "no result" : "a result"};

    auto fut{model.push([]() -> R { throw std::runtime_error{"Error!"}; })};

    if(check(std::format("A wait for the future of a task with {} ends before the deadline, where {} runs the task",
                         resultKind,
                         modelKind),
             try_wait_for_result(fut, deadline_for_a_hang)))
    {
      check_exception_thrown<std::runtime_error>(
        std::format("The future of a task with {} rethrows the task's exception, where {} runs the task",
                    resultKind,
                    modelKind),
        [&fut]() { return fut.get(); }
      );
    }
  }

  void threading_models_test::test_execution_of_every_model()
  {
    using enum task_queue_arrangement;

    test_execution<thread_pool<int, one_per_thread>>("a 1-thread pool with a queue for each thread", 1u);
    test_execution<thread_pool<int, shared>>("a 1-thread pool with a shared queue", 1u);
    test_execution<thread_pool<int, one_per_thread>>("a 2-thread pool with a queue for each thread", 2u);
    test_execution<thread_pool<int, shared>>("a 2-thread pool with a shared queue", 2u);
    test_execution<asynchronous<int>>("the asynchronous model");

    test_serial_execution();
  }

  template<class ThreadModel, class... Args>
  void threading_models_test::test_execution(std::string_view modelKind, Args&&... args)
  {
    ThreadModel model{std::forward<Args>(args)...};
    auto fut{model.push([](){ return 42; })};
    if(check(std::format("A wait for the future of a task ends before the deadline, where {} runs the task", modelKind),
             try_wait_for_result(fut, deadline_for_a_hang)))
    {
      check(equality,
            std::format("The future of a task yields the task's result, where {} runs the task", modelKind),
            fut.get(),
            42);
    }
  }

  void threading_models_test::test_serial_exceptions()
  {
    check_exception_thrown<std::runtime_error>(
      "",
      [](){ return serial<void>{}.push([]() { throw std::runtime_error{"Error!"}; }); });

    check_exception_thrown<std::runtime_error>(
      "",
      [](){ return serial<int>{}.push([]() -> int { throw std::runtime_error{"Error!"}; }); });
  }

  void threading_models_test::test_serial_execution()
  {
    {
      serial<int> model{};
      check(equality, "", model.push([](){ return 42; }), 42);
      check(equality, "", model.push([](){ return 43; }), 43);
    }

    {
      serial<void> model{};
      int x{};
      model.push([&x]() { ++x; });
      check(equality, "", x, 1);
    }
  }

}
