#include "lobby_engine.h"

#include "application.h"
#include "env.h"
#include "listener_handlers.h"
#include "log/log.h"
#include "net/base_packet_frame.h"
#include "net/tcp_listener.h"
#include "service/database_bootstrap.h"

#include <chrono>
#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace bahamut::lobby
{
namespace
{

inline constexpr std::size_t               kLobbyFirstReadLimit    = 1024;
inline constexpr std::size_t               kLobbyFollowUpReadLimit = 2048;
inline constexpr std::size_t               kLobbyMaxFollowUpReads  = 16;
inline constexpr std::chrono::milliseconds kDefaultPollInterval{ 250 };
// packetSize is a uint16, so a single base packet frame never exceeds this.
inline constexpr std::size_t kLobbyFrameBufferByteLimit = 0x10000;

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
        bahamut::net::TcpListenerConfig listenerConfig;
        listenerConfig.address =
            bahamut::common::ResolveBindHost(config.descriptor.defaultEndpoint.address);
        listenerConfig.port                  = config.descriptor.defaultEndpoint.port;
        listenerConfig.firstReadByteLimit    = kLobbyFirstReadLimit;
        listenerConfig.followUpReadByteLimit = kLobbyFollowUpReadLimit;
        listenerConfig.maxFollowUpReads      = kLobbyMaxFollowUpReads;
        listenerConfig.onEvent =
            [this](const bahamut::net::TcpListenerEvent& event)
        {
            ForgetLobbySessionOnTerminalEvent(sessionStore, event);
            LogLobbyListenerEvent(event);
        };

        // TCP reads can coalesce or split base packets, so buffer to packet
        // boundaries and dispatch each once, in order.
        listenerConfig.frameDecoder         = bahamut::net::MeasureBasePacketTcpFrame;
        listenerConfig.frameBufferByteLimit = kLobbyFrameBufferByteLimit;

        listenerConfig.firstReadResponder =
            [this](
                const bahamut::net::TcpPeer&  peer,
                std::span<const std::uint8_t> bytes)
            -> std::optional<std::vector<std::uint8_t>>
        {
            return BuildLobbyFirstReadResponse(peer, bytes, sessionStore);
        };
        listenerConfig.followUpResponder =
            [this](
                const bahamut::net::TcpPeer&  peer,
                std::span<const std::uint8_t> bytes) -> std::optional<std::vector<std::uint8_t>>
        {
            return BuildLobbyFollowUpResponse(peer, bytes, sessionStore);
        };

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
