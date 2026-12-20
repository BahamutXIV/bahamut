#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "application.h"
#include "arguments.h"
#include "auth/auth_engine.h"
#include "auth/auth_login_settings.h"
#include "auth/clock.h"
#include "auth/service_init.h"
#include "build_identity.h"
#include "common/crypto/argon2_hasher.h"
#include "engine.h"
#include "env.h"
#include "log/log.h"
#include "settings.h"
#include "settings_util.h"

namespace
{

class AuthMainEngine final : public bahamut::common::Engine
{
public:
    explicit AuthMainEngine(const bahamut::common::Arguments& args)
    : args_(args)
    {
    }

    int Run() override;

private:
    const bahamut::common::Arguments& args_;
};

class AuthServerApplication final : public bahamut::common::Application
{
public:
    AuthServerApplication(int argc, char** argv)
    : bahamut::common::Application(MakeConfig(), argc, argv)
    {
    }

protected:
    std::unique_ptr<bahamut::common::Engine> CreateEngine() override
    {
        return std::make_unique<AuthMainEngine>(Args());
    }

private:
    static bahamut::common::ApplicationConfig MakeConfig()
    {
        using bahamut::common::ArgumentDefinition;
        using bahamut::common::ArgumentType;
        return bahamut::common::ApplicationConfig{
            "auth",
            {
                ArgumentDefinition{
                    "--bind-host",
                    "Bind host for the HTTP listener (default 127.0.0.1).",
                    ArgumentType::Single,
                },
                ArgumentDefinition{
                    "--bind-port",
                    "Bind port for the HTTP listener (default 8080).",
                    ArgumentType::Single,
                },
                ArgumentDefinition{
                    "--no-db",
                    "Run healthz-only without opening MariaDB (CI/smoke).",
                    ArgumentType::Flag,
                },
            },
        };
    }
};

} // namespace

int AuthMainEngine::Run()
{
    bahamut::LogBuildIdentity();

    bahamut::auth::AuthConfig config;

    constexpr std::string_view kBindHostKey = "network.AUTH_BIND_HOST";
    constexpr std::string_view kBindPortKey = "network.AUTH_BIND_PORT";

    if (bahamut::settings::Contains(kBindHostKey))
    {
        config.bindHost = bahamut::settings::Get<std::string>(kBindHostKey);
    }
    if (config.bindHost.empty())
    {
        ShowErrorFmt("settings: {} must not be empty", kBindHostKey);
        return 1;
    }

    if (bahamut::settings::Contains(kBindPortKey))
    {
        const std::optional<std::uint16_t> parsedPort =
            bahamut::common::ParseStrictPort(bahamut::settings::Get<std::string>(kBindPortKey));
        if (!parsedPort.has_value())
        {
            ShowErrorFmt("settings: {} must be between 1 and 65535", kBindPortKey);
            return 1;
        }
        config.bindPort = *parsedPort;
    }

    config.login = bahamut::auth::LoadLoginSettingsFromProcessSettings();

    // Precedence: settings default -> BAHAMUT_BIND_HOST env -> --bind-host arg.
    config.bindHost = bahamut::common::ResolveBindHost(config.bindHost);

    const auto host = args_.Value("--bind-host");
    if (host.has_value())
    {
        config.bindHost.assign(*host);
    }

    const auto portArg = args_.Value("--bind-port");
    if (portArg.has_value())
    {
        try
        {
            const int port = std::stoi(std::string(*portArg));
            if (port < 0 || port > 65535)
            {
                ShowErrorFmt("arguments: --bind-port out of range: {}", *portArg);
                return 1;
            }
            config.bindPort = static_cast<std::uint16_t>(port);
        }
        catch (const std::exception&)
        {
            ShowErrorFmt("arguments: --bind-port not a number: {}", *portArg);
            return 1;
        }
    }

    const bool noDb = args_.Has("--no-db");

    bahamut::crypto::Argon2Hasher  hasher;
    bahamut::auth::SystemClock     clock;
    bahamut::auth::AuthRuntimeInit init;

    if (noDb)
    {
        ShowInfoFmt("database: init skipped for --no-db (healthz-only)");
    }
    else
    {
        init = bahamut::auth::InitAuthRuntime();
        if (!init.Succeeded())
        {
            ShowErrorFmt("database: unavailable: {}", init.databaseStatus.message);
            return 1;
        }

        bahamut::LogDatabaseReady(init);

        config.sessionIdGenerator = init.sessionIdGenerator.get();
        config.hasher             = &hasher;
        config.clock              = &clock;
    }

    bahamut::auth::AuthEngine engine(std::move(config));
    return engine.Run();
}

int main(int argc, char** argv)
{
    AuthServerApplication app(argc, argv);
    return app.Run();
}
