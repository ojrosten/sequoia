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

#include <algorithm>
#include <atomic>
#include <concepts>
#include <cstddef>
#include <queue>
#include <ranges>
#include <thread>
#include <tuple>
#include <mutex>
#include <condition_variable>
#include <future>
#include <stdexcept>
#include <type_traits>
#include <vector>

namespace sequoia::concurrency
{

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

    void finish()
    {
      {
        std::scoped_lock<std::mutex> lock{m_Mutex};
        m_Finished = true;
      }

      m_CV.notify_all();
    }

    /** \throws std::logic_error if `finish` has been called */
    void push(task_type&& task)
    {
      std::ignore = push_then_notify(std::unique_lock{m_Mutex}, std::move(task));
    }

    /** \returns whether the push took the queue's lock without waiting, and so
                 pushed `task`
        \throws std::logic_error if `finish` has been called and the push took
                 the queue's lock
     */
    [[nodiscard]]
    bool push(task_type&& task, std::try_to_lock_t t)
    {
      return push_then_notify(std::unique_lock{m_Mutex, t}, std::move(task));
    }

    [[nodiscard]]
    task_type pop(std::try_to_lock_t t)
    {
      if(std::unique_lock<std::mutex> lock{m_Mutex, t}; lock)
      {
        return get();
      }

      return Task{};
    }

    [[nodiscard]]
    task_type pop()
    {
      std::unique_lock<std::mutex> lock{m_Mutex};
      while(m_Q.empty() && !m_Finished) m_CV.wait(lock);

      return get();
    }
  private:
    Q m_Q;
    std::mutex m_Mutex;
    std::condition_variable m_CV;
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
        throw std::logic_error{"A task cannot be pushed to a finished task_queue"};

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

  /** \brief Tasks may be `push`ed, upon which they are fed to std::async */

  template<class R>
  class asynchronous
  {
  public:
    using return_type = R;

    asynchronous() = default;
    asynchronous(const asynchronous&)     = delete;
    asynchronous(asynchronous&&) noexcept = default;
    ~asynchronous() = default;

    asynchronous& operator=(const asynchronous&)     = delete;
    asynchronous& operator=(asynchronous&&) noexcept = default;

    template<class Fn, class... Args>
    [[nodiscard]]
    std::future<R> push(Fn&& fn, Args&&... args)
    {
      return std::async(std::launch::async | std::launch::deferred, std::forward<Fn>(fn), std::forward<Args>(args)...);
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

      Several threads may call `push` concurrently, with one another and with
      `join`. Every task that `push` accepts runs before `join`, or the
      destructor, returns. Once a call of `join` has returned, a later call
      joins no thread. A constructor that throws leaves no thread running.

      \throws std::invalid_argument if constructed with zero threads.
      \throws std::system_error if constructed where a thread cannot be
               started.
   */

  template<class R, task_queue_arrangement Arrangement=task_queue_arrangement::one_per_thread>
  class thread_pool
  {
  public:
    using return_type = R;

    explicit thread_pool(const std::size_t numThreads)
      : m_Queues{make_queues(numThreads)}
      , m_Threads{make_threads(numThreads)}
    {}

    thread_pool(const thread_pool&)= delete;
    thread_pool(thread_pool&&)     = delete;

    ~thread_pool()
    {
      join();
    }

    thread_pool& operator=(const thread_pool&) = delete;
    thread_pool& operator=(thread_pool&&)      = delete;

    /** A push concurrent with `join` either is accepted or throws; which of
        the two is unspecified.

        \throws std::logic_error if `join` has returned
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
        const auto qIndex{m_QueueIndex.fetch_add(1, std::memory_order_relaxed)};
        const auto N{m_Queues.size()};
        const auto assignedIndex{qIndex % N};

        // A try-push is its own test: another thread may take a queue's lock
        // between a separate test of the lock and the push
        auto pushedWithoutWaiting{
          [&](const std::size_t attempt) {
            return m_Queues[(assignedIndex + attempt) % N].push(std::move(task), std::try_to_lock);
          }
        };

        const auto attempts{std::views::iota(std::size_t{}, N * num_sweeps_before_blocking)};
        if((qIndex >= N) && std::ranges::any_of(attempts, pushedWithoutWaiting))
          return f;

        m_Queues[assignedIndex].push(std::move(task));
      }
      else
      {
        m_Queues.push(std::move(task));
      }

      return f;
    }

    /** A push concurrent with `join` either is accepted or throws; which of
        the two is unspecified.

        \throws std::logic_error if `join` has returned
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

    void join()
    {
      finish_queues();
      join_each(m_Threads);
    }
  private:
    using task_type   = task_queue<R>::task_type;
    using queues_type = std::conditional_t<Arrangement == task_queue_arrangement::shared,
                                           task_queue<R>,
                                           std::vector<task_queue<R>>>;

    constexpr static std::size_t num_sweeps_before_blocking{46};

    queues_type m_Queues{};
    std::atomic<std::size_t> m_QueueIndex{};

    // Declared after m_Queues, since each thread reads m_Queues from the
    // moment it starts
    std::vector<std::thread> m_Threads{};

    [[nodiscard]]
    static queues_type make_queues(const std::size_t numThreads)
    {
      if constexpr(Arrangement == task_queue_arrangement::one_per_thread)
        return queues_type(numThreads);
      else
        return queues_type{};
    }

    [[nodiscard]]
    std::vector<std::thread> make_threads(const std::size_t numThreads)
    {
      if(!numThreads)
        throw std::invalid_argument{"A thread pool requires at least one thread"};

      std::vector<std::thread> threads{};
      threads.reserve(numThreads);

      for(std::size_t q{}; q<numThreads; ++q)
      {
        auto loop{[=,this]() {
            if constexpr(Arrangement == task_queue_arrangement::one_per_thread)
            {
              task_type task{m_Queues[q].pop()};
              if(task.valid())
                task();
              else
                return;
            }

            while(true)
            {
              task_type task{};

              if constexpr(Arrangement == task_queue_arrangement::one_per_thread)
              {
                const auto N{m_Queues.size()};
                for(std::size_t i{}; i<N; ++i)
                {
                  task = m_Queues[(q+i) % N].pop(std::try_to_lock);
                  if(task.valid()) break;
                }

                if(!task.valid())
                  task = m_Queues[q].pop();
              }
              else
              {
                task = m_Queues.pop();
              }

              if(task.valid())
                task();
              else
                break;

            }
          }
        };

        try
        {
          threads.emplace_back(loop);
        }
        catch(...)
        {
          // The threads already started wait in `pop` until their queues
          // finish, and destroying `threads` while they are joinable would
          // terminate the program. No test reaches this handler, since none
          // can make a thread's start fail.
          finish_queues();
          join_each(threads);
          throw;
        }
      }

      return threads;
    }

    void finish_queues()
    {
      if constexpr(Arrangement == task_queue_arrangement::one_per_thread)
      {
        for(auto& q : m_Queues)
        {
          q.finish();
        }
      }
      else
      {
        m_Queues.finish();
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

  /** \brief A \ref thread_pool whose threads share one queue. */
  template<class R>
  using thread_pool_with_shared_queue = thread_pool<R, task_queue_arrangement::shared>;
}
