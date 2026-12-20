#include <filesystem>
#include <memory>
#include <optional>
#include <string>

#include "actor/static_actors.h"
#include "application.h"
#include "engine.h"
#include "env.h"
#include "log/log.h"
#include "map_engine.h"
#include "map_settings.h"
#include "service/ipc_endpoint.h"
#include "service/service_descriptor.h"
#include "version.h"

namespace
{

inline constexpr const char* kStaticActorsEnv = "BAHAMUT_STATIC_ACTOR_CATALOG";

class MapMainEngine final : public bahamut::common::Engine
{
public:
    int Run() override;
};

class MapServerApplication final : public bahamut::common::Application
{
public:
    MapServerApplication(int argc, char** argv)
    : bahamut::common::Application(MakeConfig(), argc, argv)
    {
    }

protected:
    std::unique_ptr<bahamut::common::Engine> CreateEngine() override
    {
        return std::make_unique<MapMainEngine>();
    }

private:
    static bahamut::common::ApplicationConfig MakeConfig()
    {
        return bahamut::common::ApplicationConfig{ "map", {} };
    }
};

} // namespace

int MapMainEngine::Run()
{
    ShowInfoFmt("Last Branch: {}", bahamut::ProjectBranch());
    ShowInfoFmt("SHA: {} ({})", bahamut::ProjectVersion(), bahamut::ProjectCommitDate());

    // This fixed endpoint is also the zones ownership key.
    std::optional<bahamut::ServiceDescriptor> descriptor =
        bahamut::GetServiceDescriptor(bahamut::ServiceKind::Map);
    if (!descriptor.has_value())
    {
        ShowErrorFmt("startup: missing service descriptor");
        return 1;
    }

    const std::optional<bahamut::common::IpcEndpointConfig> ipcEndpoint =
        bahamut::common::ReadIpcEndpointConfig();
    if (!ipcEndpoint.has_value())
    {
        return 1;
    }

    ShowInfoFmt(
        "listener: ipc endpoint {}, routing id {}:{}",
        ipcEndpoint->EndpointString(),
        descriptor->defaultEndpoint.address,
        descriptor->defaultEndpoint.port);

    bahamut::map::MapConfig config;
    config.descriptor = *descriptor;

    // An encoded client catalog override takes priority over the tracked manifest.
    if (std::optional<std::string> value = bahamut::common::GetEnv(kStaticActorsEnv))
    {
        config.staticActorsPath = std::filesystem::path(*value);
    }
    else
    {
        config.staticActorsPath = bahamut::map::ResolveDefaultStaticActorsManifestPath();
    }

    bahamut::map::SetActiveMapSettings(bahamut::map::LoadMapSettingsFromProcessSettings());

    bahamut::map::MapEngine engine(std::move(config));
    return engine.Run();
}

int main(int argc, char** argv)
{
    MapServerApplication app(argc, argv);
    return app.Run();
}
