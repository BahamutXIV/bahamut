#pragma once

#include "arguments.h"
#include "engine.h"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace bahamut::common
{

struct ApplicationConfig
{
    std::string                     serverName;
    std::vector<ArgumentDefinition> arguments;
    // Root settings::Init() reads from. Tests point this at a scratch
    // fixture tree; services keep the repo root default.
    std::filesystem::path settingsRoot = ".";
};

class Application
{
public:
    Application(ApplicationConfig config, int argc, char** argv);
    virtual ~Application();

    Application(const Application&)            = delete;
    Application& operator=(const Application&) = delete;
    Application(Application&&)                 = delete;
    Application& operator=(Application&&)      = delete;

    virtual int Run();

    [[nodiscard]] static bool   CloseRequested() noexcept;
    [[nodiscard]] static double SecondsSinceStart() noexcept;

    [[nodiscard]] const Arguments& Args() const noexcept;

protected:
    // Per-instance timer-resolution hooks. Both pointers must be non-null,
    // the callbacks must not throw or allocate, and context must outlive the
    // Application. The public constructor supplies the OS wrappers.
    struct TimerCallbacks
    {
        void* context;
        bool (*raise)(void* context) noexcept;
        void (*restore)(void* context, bool raised) noexcept;
    };

    Application(ApplicationConfig config, int argc, char** argv, TimerCallbacks timer);

    virtual std::unique_ptr<Engine> CreateEngine() = 0;

private:
    // Appends the shared --log override argument unless the caller already
    // declared one, so every service gets it without redeclaring it.
    static ApplicationConfig WithCommonArguments(ApplicationConfig config);

    ApplicationConfig       config_;
    Arguments               args_;
    std::unique_ptr<Engine> engine_;
    TimerCallbacks          timer_;
    bool                    timerResolutionRaised_{ false };
};

} // namespace bahamut::common
