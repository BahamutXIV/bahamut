#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "application.h"
#include "build_identity.h"
#include "engine.h"
#include "env.h"
#include "lobby_engine.h"
#include "log/log.h"
#include "service/service_descriptor.h"
#include "settings.h"
#include "settings_util.h"

namespace
{

class LobbyMainEngine final : public bahamut::common::Engine
{
public:
    int Run() override;
};

class LobbyServerApplication final : public bahamut::common::Application
{
public:
    LobbyServerApplication(int argc, char** argv)
    : bahamut::common::Application(MakeConfig(), argc, argv)
    {
    }

protected:
    std::unique_ptr<bahamut::common::Engine> CreateEngine() override
    {
        return std::make_unique<LobbyMainEngine>();
    }

private:
    static bahamut::common::ApplicationConfig MakeConfig()
    {
        return bahamut::common::ApplicationConfig{ "lobby", {} };
    }
};

} // namespace

int LobbyMainEngine::Run()
{
    bahamut::LogBuildIdentity();

    std::optional<bahamut::ServiceDescriptor> descriptor =
        bahamut::GetServiceDescriptor(bahamut::ServiceKind::Lobby);
    if (!descriptor.has_value())
    {
        ShowErrorFmt("startup: missing service descriptor");
        return 1;
    }

    bahamut::lobby::LobbyConfig config;
    config.descriptor = *descriptor;

    constexpr std::string_view kBindHostKey = "network.LOBBY_BIND_HOST";
    constexpr std::string_view kBindPortKey = "network.LOBBY_BIND_PORT";

    const std::string bindHost = bahamut::settings::Contains(kBindHostKey)
                                     ? bahamut::settings::Get<std::string>(kBindHostKey)
                                     : std::string("127.0.0.1");
    if (bindHost.empty())
    {
        ShowErrorFmt("settings: {} must not be empty", kBindHostKey);
        return 1;
    }

    std::uint16_t bindPort = 54994;
    if (bahamut::settings::Contains(kBindPortKey))
    {
        const std::optional<std::uint16_t> parsedPort =
            bahamut::common::ParseStrictPort(bahamut::settings::Get<std::string>(kBindPortKey));
        if (!parsedPort.has_value())
        {
            ShowErrorFmt("settings: {} must be between 1 and 65535", kBindPortKey);
            return 1;
        }
        bindPort = *parsedPort;
    }

    config.descriptor.defaultEndpoint.address = bindHost;
    config.descriptor.defaultEndpoint.port    = bindPort;

    ShowInfoFmt(
        "listener: client endpoint {}:{}",
        bahamut::common::ResolveBindHost(config.descriptor.defaultEndpoint.address),
        config.descriptor.defaultEndpoint.port);

    bahamut::lobby::LobbyEngine engine(std::move(config));
    return engine.Run();
}

int main(int argc, char** argv)
{
    LobbyServerApplication app(argc, argv);
    return app.Run();
}
