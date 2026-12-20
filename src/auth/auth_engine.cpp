#include "auth/auth_engine.h"

#include "application.h"
#include "auth/endpoints/accounts_post.h"
#include "auth/endpoints/admin_reset_lockout.h"
#include "auth/endpoints/healthz.h"
#include "auth/endpoints/session_current.h"
#include "auth/endpoints/sessions_post.h"
#include "auth/lockout_tracker.h"
#include "auth/rate_limiter.h"
#include "log/log.h"

#include <httplib.h>

#include <atomic>
#include <chrono>
#include <future>
#include <mutex>
#include <system_error>
#include <thread>

namespace bahamut::auth
{
namespace
{

constexpr std::chrono::milliseconds kShutdownPollInterval{ 10 };

[[nodiscard]] std::chrono::seconds MinutesAsSeconds(std::uint32_t minutes)
{
    return std::chrono::seconds(static_cast<std::int64_t>(minutes) * 60);
}

[[nodiscard]] std::chrono::seconds HoursAsSeconds(std::uint32_t hours)
{
    return std::chrono::seconds(static_cast<std::int64_t>(hours) * 3600);
}

} // namespace

struct AuthEngine::Impl
{
    AuthConfig                 config;
    httplib::Server            server;
    std::atomic<std::uint16_t> boundPort{ 0 };
    std::thread                listenerThread;
    std::atomic<bool>          listening{ false };
    std::mutex                 lifecycleMutex;

    FixedWindowRateLimiter registerLimiter;
    FixedWindowRateLimiter loginLimiter;
    LockoutTracker         lockoutTracker;

    explicit Impl(AuthConfig configIn)
    : config(std::move(configIn))
    , registerLimiter(config.login.perIpRegisterHour, HoursAsSeconds(1))
    , loginLimiter(config.login.perIpLoginMinute, MinutesAsSeconds(1))
    , lockoutTracker(
          config.login.perUsernameFailThreshold,
          MinutesAsSeconds(config.login.perUsernameFailWindowMin),
          MinutesAsSeconds(config.login.lockoutWindowMin))
    {
        if (!config.closeRequested)
        {
            config.closeRequested = []()
            {
                return bahamut::common::Application::CloseRequested();
            };
        }
    }

    [[nodiscard]] bool Bind()
    {
        if (config.bindPort == 0)
        {
            const int bound = server.bind_to_any_port(config.bindHost);
            if (bound <= 0)
            {
                return false;
            }
            boundPort.store(static_cast<std::uint16_t>(bound));
            return true;
        }

        if (!server.bind_to_port(config.bindHost, config.bindPort))
        {
            return false;
        }
        boundPort.store(config.bindPort);
        return true;
    }
};

AuthEngine::AuthEngine(AuthConfig config)
: impl_(std::make_unique<Impl>(std::move(config)))
{
    endpoints::RegisterHealthz(impl_->server);

    if (impl_->config.hasher != nullptr && impl_->config.clock != nullptr)
    {
        endpoints::RegisterAccountsPost(
            impl_->server,
            *impl_->config.hasher,
            *impl_->config.clock,
            &impl_->registerLimiter,
            impl_->config.login.accountCreation);
    }

    if (impl_->config.sessionIdGenerator != nullptr && impl_->config.hasher != nullptr && impl_->config.clock != nullptr)
    {
        endpoints::RegisterSessionsPost(
            impl_->server,
            *impl_->config.sessionIdGenerator,
            *impl_->config.hasher,
            *impl_->config.clock,
            &impl_->loginLimiter,
            &impl_->lockoutTracker,
            impl_->config.login.logUserIp);

        endpoints::RegisterSessionCurrent(impl_->server);

        endpoints::RegisterAdminResetLockout(impl_->server, impl_->lockoutTracker);
    }
}

AuthEngine::~AuthEngine()
{
    Stop();
}

bool AuthEngine::ListenInBackground()
{
    std::lock_guard lifecycleLock(impl_->lifecycleMutex);

    if (impl_->listenerThread.joinable())
    {
        return false;
    }

    std::promise<bool> launchPromise;
    auto               launchFuture = launchPromise.get_future();
    try
    {
        impl_->listenerThread = std::thread(
            [this, launchFuture = std::move(launchFuture)]() mutable
            {
                if (!launchFuture.get())
                {
                    return;
                }

                impl_->server.listen_after_bind();
                impl_->boundPort.store(0);
                impl_->listening.store(false);
            });
    }
    catch (const std::system_error&)
    {
        return false;
    }

    bool bound = false;
    try
    {
        bound = impl_->Bind();
    }
    catch (...)
    {
        launchPromise.set_value(false);
        impl_->listenerThread.join();
        throw;
    }

    if (!bound)
    {
        launchPromise.set_value(false);
        impl_->listenerThread.join();
        impl_->server.stop();
        return false;
    }

    impl_->listening.store(true);
    launchPromise.set_value(true);

    impl_->server.wait_until_ready();
    if (!impl_->server.is_running())
    {
        impl_->listenerThread.join();
        impl_->server.stop();
        return false;
    }

    return true;
}

void AuthEngine::Stop()
{
    std::lock_guard lifecycleLock(impl_->lifecycleMutex);

    impl_->server.stop();

    if (impl_->listenerThread.joinable())
    {
        impl_->listenerThread.join();
    }
}

std::uint16_t AuthEngine::BoundPort() const noexcept
{
    return impl_->boundPort.load();
}

int AuthEngine::Run()
{
    if (!ListenInBackground())
    {
        ShowErrorFmt(
            "listener: failed to bind or start {}:{}",
            impl_->config.bindHost,
            impl_->config.bindPort);
        return 1;
    }

    ShowInfoFmt("auth: listening on {}:{}", impl_->config.bindHost, impl_->boundPort.load());

    ShowInfoFmt("The auth-server is ready to work after {:.2f} seconds...", bahamut::common::Application::SecondsSinceStart());

    bool closeRequested = false;
    while (impl_->listening.load() && !(closeRequested = impl_->config.closeRequested()))
    {
        std::this_thread::sleep_for(kShutdownPollInterval);
    }

    Stop();
    return closeRequested ? 0 : 1;
}

} // namespace bahamut::auth
