#include "lobby_engine.h"

#include "application.h"
#include "env.h"
#include "listener_handlers.h"
#include "log/log.h"
#include "net/tcp_listener.h"
#include "service/database_bootstrap.h"

#include <chrono>
#include <memory>
#include <utility>

namespace bahamut::lobby
{
namespace
{

inline constexpr std::chrono::milliseconds kDefaultPollInterval{ 250 };

} // namespace

struct LobbyEngine::Impl
{
    LobbyConfig config;

    LobbySessionStore sessionStore;

    explicit Impl(LobbyConfig configIn)
    : config(std::move(configIn))
    {
    }

    [[nodiscard]] int Init()
    {
        const bahamut::DatabaseBootstrapResult database = bahamut::PrepareServiceDatabase();
        if (!database.Succeeded())
        {
            ShowErrorFmt("database: unavailable: {}", database.databaseStatus.message);
            return 1;
        }

        bahamut::LogDatabaseReady(database);

        return 0;
    }

    [[nodiscard]] int RunListener()
    {
        bahamut::net::TcpListenerConfig listenerConfig = BuildLobbyListenerConfig(
            bahamut::common::ResolveBindHost(config.descriptor.defaultEndpoint.address),
            config.descriptor.defaultEndpoint.port,
            sessionStore);

        bahamut::net::TcpListener            listener(std::move(listenerConfig));
        bahamut::net::TcpListenerStartResult listenerStart = listener.Start();
        if (!listenerStart.Succeeded())
        {
            ShowErrorFmt("listener: unavailable: {}", listenerStart.message);
            return 1;
        }

        ShowInfoFmt("The lobby-server is ready to work after {:.2f} seconds...", bahamut::common::Application::SecondsSinceStart());
        while (!bahamut::common::Application::CloseRequested())
        {
            listener.RunFor(kDefaultPollInterval);
        }

        listener.Stop();
        listener.Run();
        return 0;
    }
};

LobbyEngine::LobbyEngine(LobbyConfig config)
: impl_(std::make_unique<Impl>(std::move(config)))
{
}

LobbyEngine::~LobbyEngine() = default;

int LobbyEngine::Run()
{
    const int initResult = impl_->Init();
    if (initResult != 0)
    {
        return initResult;
    }

    return impl_->RunListener();
}

} // namespace bahamut::lobby
