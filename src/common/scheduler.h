#pragma once

#include <asio/any_io_executor.hpp>
#include <asio/awaitable.hpp>
#include <asio/bind_allocator.hpp>
#include <asio/bind_cancellation_slot.hpp>
#include <asio/cancellation_signal.hpp>
#include <asio/co_spawn.hpp>
#include <asio/executor_work_guard.hpp>
#include <asio/io_context.hpp>
#include <asio/recycling_allocator.hpp>
#include <asio/steady_timer.hpp>
#include <asio/this_coro.hpp>
#include <asio/use_awaitable.hpp>

#include <atomic>
#include <chrono>
#include <concepts>
#include <cstdint>
#include <exception>
#include <memory>
#include <random>
#include <type_traits>
#include <utility>

namespace bahamut::detail
{

template <typename T>
concept IsInvocable = std::invocable<std::remove_cvref_t<T>>;

template <typename T>
concept IsInvocableReturnsVoid = IsInvocable<T> && std::is_void_v<std::invoke_result_t<std::remove_cvref_t<T>>>;

// FatalOnException
//   Completion handler for fire-and-forget tasks. asio::detached swallows an
//   escaped exception. This rethrows it into std::terminate so the installed
//   crash handler records it instead of the task dying silently.
struct FatalOnException
{
    void operator()(std::exception_ptr eptr) const noexcept
    {
        if (eptr)
        {
            try
            {
                std::rethrow_exception(eptr);
            }
            catch (...)
            {
                std::terminate();
            }
        }
    }
};

// IntervalPhaseMs
//   Random start offset in [0, durationMs] for a recurring task, so timers
//   created together during startup do not all land on the same grid point.
[[nodiscard]] inline std::int64_t IntervalPhaseMs(const std::int64_t durationMs)
{
    if (durationMs <= 0)
    {
        return 0;
    }

    static std::mt19937_64 engine{ std::random_device{}() };
    return std::uniform_int_distribution<std::int64_t>(0, durationMs)(engine);
}

} // namespace bahamut::detail

namespace bahamut::common
{

template <typename T>
using Task = asio::awaitable<T, asio::any_io_executor>;

// Scheduler
//   Owns the main-thread event loop and hands out cancel-on-destroy tokens
//   for recurring work.
//   Services wire their periodic tasks here at init level. Runtime
//   objects stay scheduler-free so tests can drive their ticks directly.
class Scheduler final
{
public:
    // Token
    //   Cancels the task it was issued for when it is destroyed or stopped.
    //   Stop emits into the task's cancellation slot without serialising
    //   against the task itself, so a token must be stopped and destroyed on
    //   the thread its task runs on - for everything this hands out, the main
    //   thread.
    class Token
    {
    public:
        Token() noexcept = default;

        explicit Token(std::shared_ptr<asio::cancellation_signal> signal) noexcept
        : signal_(std::move(signal))
        {
        }

        ~Token()
        {
            Stop();
        }

        void Stop() noexcept
        {
            if (signal_)
            {
                signal_->emit(asio::cancellation_type::all);
                signal_.reset();
            }
        }

        Token(const Token&)            = delete;
        Token& operator=(const Token&) = delete;

        Token(Token&&) noexcept = default;

        Token& operator=(Token&& other) noexcept
        {
            if (this != &other)
            {
                Stop();
                signal_ = std::move(other.signal_);
            }
            return *this;
        }

    private:
        std::shared_ptr<asio::cancellation_signal> signal_;
    };

    Scheduler()
    : mainContext_()
    , mainGuard_(asio::make_work_guard(mainContext_))
    {
    }

    ~Scheduler()
    {
        Stop();
    }

    Scheduler(const Scheduler&)            = delete;
    Scheduler& operator=(const Scheduler&) = delete;
    Scheduler(Scheduler&&)                 = delete;
    Scheduler& operator=(Scheduler&&)      = delete;

    // Runs the main event loop until Stop is called.
    void Run()
    {
        try
        {
            mainContext_.run();
        }
        catch (...)
        {
            Stop();
            throw;
        }

        Stop();
    }

    // Stops execution. Call only from the main thread, not concurrently.
    void Stop()
    {
        closeRequested_.store(true, std::memory_order_relaxed);

        // Order matters: stop the main loop before releasing its work guard.
        mainContext_.stop();
        mainGuard_.reset();
    }

    [[nodiscard]] bool CloseRequested() const noexcept
    {
        return closeRequested_.load(std::memory_order_relaxed);
    }

    // IntervalOnMainThread
    //   Repeats a task on the main thread on a fixed period. The first run is
    //   offset by a random phase within the period rather than a full period
    //   after this call.
    template <detail::IsInvocableReturnsVoid T>
    [[nodiscard]] Token IntervalOnMainThread(const std::chrono::steady_clock::duration duration, T&& func)
    {
        auto signal = std::make_shared<asio::cancellation_signal>();

        const std::int64_t phaseMs =
            detail::IntervalPhaseMs(std::chrono::duration_cast<std::chrono::milliseconds>(duration).count());

        asio::co_spawn(
            mainContext_.get_executor(),
            [this, duration, phaseMs, signal, fn = std::forward<T>(func)]() mutable -> Task<void>
            {
                try
                {
                    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(phaseMs);
                    co_await YieldUntil(deadline);

                    while (!this->CloseRequested())
                    {
                        fn();

                        deadline += duration;

                        // Overran a whole period: resync to now instead of
                        // bursting to catch up.
                        if (const auto now = std::chrono::steady_clock::now(); deadline < now)
                        {
                            deadline = now;
                        }

                        co_await YieldUntil(deadline);
                    }
                }
                catch (const asio::system_error& e)
                {
                    // operation_aborted is the expected result of Token destruction.
                    if (e.code() != asio::error::operation_aborted)
                    {
                        throw;
                    }
                }
            },
            asio::bind_allocator(asio::recycling_allocator<void>(), asio::bind_cancellation_slot(signal->slot(), detail::FatalOnException{})));

        return Token(std::move(signal));
    }

    // YieldUntil
    //   co_await to hand control back to the scheduler until the deadline passes.
    [[nodiscard]] static Task<void> YieldUntil(const std::chrono::steady_clock::time_point deadline)
    {
        const auto executor = co_await asio::this_coro::executor;
        auto       timer    = asio::steady_timer(executor);
        timer.expires_at(deadline);
        co_await timer.async_wait(asio::bind_allocator(asio::recycling_allocator<void>(), asio::use_awaitable));
    }

    [[nodiscard]] asio::io_context& MainContext() noexcept
    {
        return mainContext_;
    }

private:
    std::atomic<bool> closeRequested_{ false };

    asio::io_context                                           mainContext_;
    asio::executor_work_guard<asio::io_context::executor_type> mainGuard_;
};

} // namespace bahamut::common
