#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "application.h"
#include "build_identity.h"
#include "engine.h"
#include "env.h"
#include "log/log.h"
#include "service/service_descriptor.h"
#include "settings.h"
#include "settings_util.h"
#include "world_engine.h"

namespace
{

class WorldMainEngine final : public bahamut::common::Engine
{
public:
    int Run() override;
};

class WorldServerApplication final : public bahamut::common::Application
{
public:
    WorldServerApplication(int argc, char** argv)
    : bahamut::common::Application(MakeConfig(), argc, argv)
    {
    }

protected:
    std::unique_ptr<bahamut::common::Engine> CreateEngine() override
    {
        return std::make_unique<WorldMainEngine>();
    }

private:
    static bahamut::common::ApplicationConfig MakeConfig()
    {
        return bahamut::common::ApplicationConfig{ "world", {} };
    }
};

} // namespace

int WorldMainEngine::Run()
{
    bahamut::LogBuildIdentity();

    std::optional<bahamut::ServiceDescriptor> descriptor =
        bahamut::GetServiceDescriptor(bahamut::ServiceKind::World);
    if (!descriptor.has_value())
    {
        ShowErrorFmt("startup: missing service descriptor");
        return 1;
    }

    bahamut::world::WorldConfig config;
    config.descriptor = *descriptor;

    constexpr std::string_view kBindHostKey = "network.WORLD_BIND_HOST";
    constexpr std::string_view kBindPortKey = "network.WORLD_BIND_PORT";

    const std::string bindHost = bahamut::settings::Contains(kBindHostKey)
                                     ? bahamut::settings::Get<std::string>(kBindHostKey)
                                     : std::string("127.0.0.1");
    if (bindHost.empty())
    {
        ShowErrorFmt("settings: {} must not be empty", kBindHostKey);
        return 1;
    }

    std::uint16_t bindPort = 54992;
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

    constexpr std::string_view kWorldServerIdKey = "network.WORLD_SERVER_ID";
    if (!bahamut::settings::Contains(kWorldServerIdKey))
    {
        ShowErrorFmt("settings: {} is required", kWorldServerIdKey);
        return 1;
    }
    const std::optional<std::uint32_t> parsedServerId =
        bahamut::common::ParseStrictUint32(
            bahamut::settings::Get<std::string>(kWorldServerIdKey));
    if (!parsedServerId.has_value() || *parsedServerId == 0 || *parsedServerId > 65535)
    {
        ShowErrorFmt("settings: {} must be between 1 and 65535", kWorldServerIdKey);
        return 1;
    }
    config.serverId = static_cast<std::uint16_t>(*parsedServerId);

    ShowInfoFmt(
        "listener: client endpoint {}:{}",
        bahamut::common::ResolveBindHost(config.descriptor.defaultEndpoint.address),
        config.descriptor.defaultEndpoint.port);

    constexpr std::string_view kHttpEnabledKey = "network.ENABLE_HTTP";
    constexpr std::string_view kHttpHostKey    = "network.HTTP_HOST";
    constexpr std::string_view kHttpPortKey    = "network.HTTP_PORT";

    if (bahamut::settings::Contains(kHttpEnabledKey))
    {
        config.httpEnabled = bahamut::settings::Get<bool>(kHttpEnabledKey);
    }
    if (config.httpEnabled)
    {
        if (!bahamut::settings::Contains(kHttpHostKey))
        {
            ShowErrorFmt("settings: {} is required when {} is enabled", kHttpHostKey, kHttpEnabledKey);
            return 1;
        }
        config.httpBindHost = bahamut::settings::Get<std::string>(kHttpHostKey);
        if (config.httpBindHost.empty())
        {
            ShowErrorFmt("settings: {} must not be empty", kHttpHostKey);
            return 1;
        }
        if (!bahamut::settings::Contains(kHttpPortKey))
        {
            ShowErrorFmt("settings: {} is required when {} is enabled", kHttpPortKey, kHttpEnabledKey);
            return 1;
        }
        const std::optional<std::uint16_t> parsedPort =
            bahamut::common::ParseStrictPort(bahamut::settings::Get<std::string>(kHttpPortKey));
        if (!parsedPort.has_value())
        {
            ShowErrorFmt("settings: {} must be between 1 and 65535", kHttpPortKey);
            return 1;
        }
        config.httpBindPort = *parsedPort;
    }

    bahamut::world::WorldEngine engine(std::move(config));
    return engine.Run();
}

int main(int argc, char** argv)
{
    WorldServerApplication app(argc, argv);
    return app.Run();
}
