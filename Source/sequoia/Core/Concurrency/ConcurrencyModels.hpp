////////////////////////////////////////////////////////////////////
//                Copyright Oliver J. Rosten 2018.                //
// Distributed under the GNU GENERAL PUBLIC LICENSE, Version 3.0. //
//    (See accompanying file LICENSE.md or copy at                //
//          https://www.gnu.org/licenses/gpl-3.0.en.html)         //
////////////////////////////////////////////////////////////////////

#pragma once

/** \file
    \brief Classes with a queue-like behaviour to which tasks can be pushed and
           results recovered, possibly following concurrent execution

           The three concurrency models sequoia::concurrency::serial,
           sequoia::concurrency::asynchronous and
           sequoia::concurrency::thread_pool have a common interface for
           pushing tasks via the `push` method.
 */

#include "sequoia/PlatformSpecific/Macros.hpp"

#include <atomic>
#include <concepts>
#include <cstddef>
#include <queue>
#include <ranges>
#include <thread>
#include <tuple>
#include <mutex>
#include <condition_variable>
#include <functional>
#include <future>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

namespace sequoia::concurrency
{
  /** \brief Thrown by a push to a `task_queue` on which `finish` has been
             called.
   */
  class refused_push : public std::logic_error
  {
  public:
    using std::logic_error::logic_error;
  };

  /** \brief A queue of tasks that several threads may use at once.

      A `push` or a `pop` given `std::try_to_lock` never waits for the queue's
      lock: where it cannot take the lock at once, the push pushes nothing and
      the pop yields an empty task.
   */
  template<class R, class Task=std::packaged_task<R()>, class Q=std::queue<Task>>
  class task_queue
  {
  public:
    using task_type = Task;

    task_queue() = default;
    task_queue(const task_queue&) = delete;
    task_queue(task_queue&&)      = delete;

    ~task_queue() = default;

    task_queue& operator=(const task_queue&) = delete;
    task_queue& operator=(task_queue&&)      = delete;

    /** Wakes each blocking `pop` that waits for a task. */
    void finish()
    {
      {
        std::scoped_lock<std::mutex> lock{m_Mutex};
        m_Finished = true;
      }

      m_CV.notify_all();
    }

    /** \throws refused_push if `finish` has been called */
    void push(task_type&& task)
    {
      std::ignore = push_then_notify(std::unique_lock{m_Mutex}, std::move(task));
    }

    /** \returns whether the push took the queue's lock without waiting, and so
                 pushed `task`
        \throws refused_push if `finish` has been called and the push took
                 the queue's lock
     */
    [[nodiscard]]
    bool push(task_type&& task, std::try_to_lock_t t)
    {
      return push_then_notify(std::unique_lock{m_Mutex, t}, std::move(task));
    }

    /** Removes and returns the task at the front of the queue, without
        waiting for the queue's lock.

        \returns an empty task if the pop cannot take the lock at once, or if
                 the queue holds no task
     */
    [[nodiscard]]
    task_type pop(std::try_to_lock_t t)
    {
      if(std::unique_lock<std::mutex> lock{m_Mutex, t}; lock)
      {
        return get();
      }

      return Task{};
    }

    /** Removes and returns the task at the front of the queue.

        While the queue holds no task and `finish` has not been called, waits
        for a push.

        \returns an empty task if `finish` has been called and the queue holds
                 no task
     */
    [[nodiscard]]
    task_type pop()
    {
      std::unique_lock<std::mutex> lock{m_Mutex};
      while(m_Q.empty() && !m_Finished) m_CV.wait(lock);

      return get();
    }
  private:
    Q m_Q{};
    std::mutex m_Mutex{};
    std::condition_variable m_CV{};
    bool m_Finished{};

    [[nodiscard]]
    bool push_then_notify(std::unique_lock<std::mutex> lock, task_type&& task)
    {
      if(!push_if_locked(std::move(lock), std::move(task)))
        return false;

      m_CV.notify_one();
      return true;
    }

    [[nodiscard]]
    bool push_if_locked(std::unique_lock<std::mutex> lock, task_type&& task)
    {
      if(!lock)
        return false;

      if(m_Finished)
        throw refused_push{"A task cannot be pushed to a finished task_queue"};

      m_Q.push(std::move(task));
      return true;
    }

    [[nodiscard]]
    Task get()
    {
      if(!m_Q.empty())
      {
        Task task{std::move(m_Q.front())};
        m_Q.pop();
        return task;
      }

      return {};
    }
  };

  //===================================Serial Execution Model===================================//

  /** \brief Tasks may be `push`ed, upon which they are immediately invoked */

  template<class R>  class serial
  {
  public:
    using return_type = R;

    template<class Fn, class... Args>
      requires std::invocable<Fn, Args...> && std::is_convertible_v<R, std::invoke_result_t<Fn, Args...>>
    [[nodiscard]]
    constexpr std::invoke_result_t<Fn, Args...> push(Fn&& fn, Args&&... args)
    {
      return std::forward<Fn>(fn)(std::forward<Args>(args)...);
    }
  };

  //==================================Asynchronous Execution==================================//

  /** \brief Tasks may be `push`ed, upon which each runs on a new thread of its
             own.

      Several threads may call `push` concurrently, the threads of the
      model's own tasks among them. The model keeps each thread that `push`
      starts until the model's destructor joins the thread, even once the
      thread's task has finished.
   */

  template<class R>
  class asynchronous
  {
  public:
    using return_type = R;

    asynchronous() = default;
    asynchronous(const asynchronous&) = delete;
    asynchronous(asynchronous&&)      = delete;

    /** Waits until every task that `push` started has finished, including
        each task that a task pushes while the destructor waits.
     */
    ~asynchronous()
    {
      for(auto threads{take_threads()}; !threads.empty(); threads = take_threads())
      {
        threads.clear();
      }
    }

    asynchronous& operator=(const asynchronous&) = delete;
    asynchronous& operator=(asynchronous&&)      = delete;

    /** Pushes a task that invokes a decay-copy of `fn` with decay-copies of
        `args`, each as an rvalue.

        \throws std::system_error if a thread cannot be started; the task
                does not run
     */
    template<class Fn, class... Args>
    [[nodiscard]]
    std::future<R> push(Fn&& fn, Args&&... args)
    {
      // The copies are made before the lock is taken, so that a copy or move
      // constructor of `fn` or `args` that calls `push` cannot deadlock
      std::packaged_task<R()> task{
        [fn = std::forward<Fn>(fn), ...args = std::forward<Args>(args)]() mutable {
          return std::invoke(std::move(fn), std::move(args)...);
        }
      };
      std::future<R> f{task.get_future()};

      std::scoped_lock<std::mutex> lock{m_Mutex};
      m_Threads.emplace_back(std::move(task));
      return f;
    }
  private:
    std::vector<std::jthread> m_Threads{};
    std::mutex m_Mutex{};

    [[nodiscard]]
    std::vector<std::jthread> take_threads()
    {
      std::scoped_lock<std::mutex> lock{m_Mutex};
      return std::exchange(m_Threads, {});
    }
  };

  //=======================================Thread Pool========================================//

  /** \brief The arrangement of the task queues of a
             \ref sequoia::concurrency::thread_pool "thread_pool".
   */
  enum class task_queue_arrangement : bool { shared, one_per_thread };

  /** \brief A pool of threads that runs the tasks pushed to it.

      Tasks reach the threads through either one queue, which every thread
      shares, or a queue for each thread. With a queue for each thread, a
      thread may take a task from another thread's queue (task stealing).

      Several threads may call `push` and `join` concurrently. A task that
      `push` accepts runs with no call of `join`, but may wait for the tasks
      queued ahead of it in its queue.
   */

  template<class R, task_queue_arrangement Arrangement=task_queue_arrangement::one_per_thread>
  class thread_pool
  {
  public:
    using return_type = R;

    /** If the constructor throws, no thread that it started is left running.

        \throws std::invalid_argument if `numThreads` is zero
        \throws std::system_error if a thread cannot be started
     */
    explicit thread_pool(const std::size_t numThreads)
      : m_Queues{make_queues(numThreads)}
      , m_Threads{make_threads(m_Queues, numThreads)}
    {}

    thread_pool(const thread_pool&)= delete;
    thread_pool(thread_pool&&)     = delete;

    /** Waits, as `join` does, until every task that `push` accepted has
        finished.
     */
    ~thread_pool()
    {
      join();
    }

    thread_pool& operator=(const thread_pool&) = delete;
    thread_pool& operator=(thread_pool&&)      = delete;

    /** A push concurrent with `join` either is accepted or throws; which of
        the two is unspecified.

        \throws refused_push if `join` has returned
     */
    template<std::invocable Fn>
      requires std::is_convertible_v<std::invoke_result_t<Fn>, R> && std::move_constructible<Fn>
    [[nodiscard]]
    std::future<R> push(Fn fn)
    {
      task_type task{std::move(fn)};
      std::future<R> f{task.get_future()};

      if constexpr(Arrangement == task_queue_arrangement::one_per_thread)
      {
        const auto N{m_Queues.size()};
        const auto pushIndex{m_PushCount.fetch_add(1, std::memory_order_relaxed)};
        const auto assignedIndex{pushIndex % N};

        // Each of the first N pushes waits for the lock of its assigned queue,
        // so that the first N pushes go to N different queues
        if(pushIndex >= N)
        {
          for(const auto attempt : std::views::iota(std::size_t{}, N))
          {
            if(m_Queues[(assignedIndex + attempt) % N].push(std::move(task), std::try_to_lock))
              return f;
          }
        }

        m_Queues[assignedIndex].push(std::move(task));
      }
      else
      {
        m_Queues.push(std::move(task));
      }

      return f;
    }

    /** Pushes a task that calls `fn` with `args`, as the overload that takes
        only `fn` pushes `fn`.
     */
    template<class Fn, class... Args>
      requires    std::invocable<Fn, Args...>
               && std::is_convertible_v<std::invoke_result_t<Fn, Args...>, R>
               && std::move_constructible<Fn>
               && (std::move_constructible<Args> && ...)
    [[nodiscard]]
    std::future<R> push(Fn fn, Args... args)
    {
      return push([fn = std::move(fn), ...args = std::move(args)](){ return fn(args...); });
    }

    /** Waits until every task that `push` accepted has finished.

        A call after one that has returned has no effect.

        \throws std::logic_error if called by a task that the pool runs
     */
    void join()
    {
      // The check precedes the lock so that a task of the pool that calls
      // `join` throws rather than deadlocks.
      if(st_QueuesOfThisThread == &m_Queues)
        throw std::logic_error{"A task of a thread pool cannot join the pool"};

      std::scoped_lock<std::mutex> lock{m_JoinMutex};
      finish_queues(m_Queues);
      join_each(m_Threads);
    }
  private:
    using task_type   = task_queue<R>::task_type;
    using queues_type = std::conditional_t<Arrangement == task_queue_arrangement::shared,
                                           task_queue<R>,
                                           std::vector<task_queue<R>>>;

    struct no_push_count {};

    using push_count_type = std::conditional_t<Arrangement == task_queue_arrangement::shared,
                                               no_push_count,
                                               std::atomic<std::size_t>>;

    // On a thread of a pool, that pool's queues; on any other thread, null
    inline static thread_local const queues_type* st_QueuesOfThisThread{};

    queues_type m_Queues{};
    SEQUOIA_NO_UNIQUE_ADDRESS push_count_type m_PushCount{};
    std::vector<std::thread> m_Threads{};
    std::mutex m_JoinMutex{};

    [[nodiscard]]
    static queues_type make_queues(const std::size_t numThreads)
    {
      if constexpr(Arrangement == task_queue_arrangement::one_per_thread)
        return queues_type(numThreads);
      else
        return queues_type{};
    }

    [[nodiscard]]
    static std::vector<std::thread> make_threads(queues_type& queues, const std::size_t numThreads)
    {
      if(!numThreads)
        throw std::invalid_argument{"A thread pool requires at least one thread"};

      std::vector<std::thread> threads{};
      threads.reserve(numThreads);

      for(const auto queueIndex : std::views::iota(std::size_t{}, numThreads))
      {
        try
        {
          threads.emplace_back([&queues, queueIndex]() { run_tasks(queues, queueIndex); });
        }
        catch(...)
        {
          // The threads already started wait in `pop` until their queues
          // finish, and destroying `threads` while they are joinable would
          // terminate the program. No test reaches this handler, since none
          // can make a thread's start fail.
          finish_queues(queues);
          join_each(threads);
          throw;
        }
      }

      return threads;
    }

    static void run_tasks(queues_type& queues, const std::size_t queueIndex)
    {
      st_QueuesOfThisThread = &queues;

      // A thread's first task is from its own queue, to which `push` sends one
      // of the first N tasks
      if constexpr(Arrangement == task_queue_arrangement::one_per_thread)
      {
        if(auto task{queues[queueIndex].pop()}; task.valid())
          task();
        else
          return;
      }

      for(auto task{next_task(queues, queueIndex)}; task.valid(); task = next_task(queues, queueIndex))
      {
        task();
      }
    }

    [[nodiscard]]
    static task_type next_task(queues_type& queues, const std::size_t queueIndex)
    {
      if constexpr(Arrangement == task_queue_arrangement::one_per_thread)
      {
        const auto N{queues.size()};
        for(const auto attempt : std::views::iota(std::size_t{}, N))
        {
          if(auto task{queues[(queueIndex + attempt) % N].pop(std::try_to_lock)}; task.valid())
            return task;
        }

        return queues[queueIndex].pop();
      }
      else
      {
        return queues.pop();
      }
    }

    static void finish_queues(queues_type& queues)
    {
      if constexpr(Arrangement == task_queue_arrangement::one_per_thread)
      {
        for(auto& queue : queues)
        {
          queue.finish();
        }
      }
      else
      {
        queues.finish();
      }
    }

    static void join_each(std::vector<std::thread>& threads)
    {
      for(auto& t : threads)
      {
        if(t.joinable())
          t.join();
      }
    }
  };
}
