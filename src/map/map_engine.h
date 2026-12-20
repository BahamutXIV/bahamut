#pragma once

#include "engine.h"
#include "service/service_descriptor.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>

namespace bahamut::lua
{

class LuaHost;

} // namespace bahamut::lua

namespace bahamut::map
{

class MapRuntime;
class IpcClient;
class MapEngineTestAccess;
struct MapLuaGuildleveEntry;
struct MapStaticData;

enum class MapGameplayPollKind : std::uint8_t
{
    Combat,
    Runtime,
    LuaHotReload
};

enum class MapGameplayPollResultCode
{
    Deferred,
    NoWork,
    Executed
};

struct MapGameplayPollResult
{
    MapGameplayPollResultCode resultCode      = MapGameplayPollResultCode::NoWork;
    std::uint8_t              dispatchedKinds = 0;
};

struct MapConfig
{
    bahamut::ServiceDescriptor descriptor;

    std::optional<std::filesystem::path> staticActorsPath;
};

class MapEngine final : public bahamut::common::Engine
{
public:
    explicit MapEngine(MapConfig config);
    // Explicit native-data reuse; alternate roots retain fresh loading.
    MapEngine(MapConfig config, std::shared_ptr<const MapStaticData> staticData);
    ~MapEngine() override;

    [[nodiscard]] MapRuntime* Runtime() noexcept;
    // Composes the selected runtime without entering the service loop.
    [[nodiscard]] int Initialize();
    // Uses the same deferred dispatcher and poll bodies as the service pump.
    MapGameplayPollResult ResumeGameplayTurn(std::uint64_t nowMillis, IpcClient& ipcClient);

    int Run() override;

private:
    friend class MapEngineTestAccess;

    // Composed Lua host and published guildleves; null or empty before Initialize().
    [[nodiscard]] bahamut::lua::LuaHost*                ComposedLuaHost() noexcept;
    [[nodiscard]] std::span<const MapLuaGuildleveEntry> Guildleves() const noexcept;
    // Seed the runtime cadence clocks and run one production poll with an
    // explicit sample. Require a successful Initialize() first.
    void                                InitializeRuntimeCadence(std::uint64_t nowMillis);
    void                                PollRuntime(std::uint64_t nowMillis);
    [[nodiscard]] MapGameplayPollResult Poll(MapGameplayPollKind kind, std::uint64_t nowMillis, IpcClient& ipcClient);
    [[nodiscard]] std::uint64_t         LuaHotReloadPollCount() const noexcept;

    // Overrides applied before Initialize() or Run(). An empty scripts root
    // resolves the default; an empty placements root requires the production
    // data/guildleves directory, and an explicit one must have matching native
    // catalogs. The shutdown predicate stops the loop without changing
    // Application state; a positive interval replaces the writer renewal one.
    void SetScriptsRoot(std::filesystem::path root);
    void SetGuildlevePlacementsRoot(std::filesystem::path root);
    void SetShutdownRequested(std::function<bool()> requested);
    void SetWriterRenewalInterval(std::chrono::milliseconds interval);

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bahamut::map
