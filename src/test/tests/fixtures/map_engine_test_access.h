#pragma once

#include "lua/map_lua_guildleve_data.h"
#include "map_engine.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <utility>

namespace bahamut::map
{

// Friend of MapEngine: runs its private production poll bodies and applies
// pre-initialization overrides without widening the public engine surface.
class MapEngineTestAccess
{
public:
    [[nodiscard]] static bahamut::lua::LuaHost* LuaHost(MapEngine& engine) noexcept
    {
        return engine.ComposedLuaHost();
    }

    [[nodiscard]] static std::span<const MapLuaGuildleveEntry> Guildleves(const MapEngine& engine) noexcept
    {
        return engine.Guildleves();
    }

    static void InitializeRuntimeCadence(MapEngine& engine, std::uint64_t nowMillis)
    {
        engine.InitializeRuntimeCadence(nowMillis);
    }

    static void PollRuntime(MapEngine& engine, std::uint64_t nowMillis)
    {
        engine.PollRuntime(nowMillis);
    }

    [[nodiscard]] static MapGameplayPollResult Poll(
        MapEngine&          engine,
        MapGameplayPollKind kind,
        std::uint64_t       nowMillis,
        IpcClient&          ipcClient)
    {
        return engine.Poll(kind, nowMillis, ipcClient);
    }

    [[nodiscard]] static std::uint64_t LuaHotReloadPollCount(const MapEngine& engine) noexcept
    {
        return engine.LuaHotReloadPollCount();
    }

    static void SetScriptsRoot(MapEngine& engine, std::filesystem::path root)
    {
        engine.SetScriptsRoot(std::move(root));
    }

    static void SetGuildlevePlacementsRoot(MapEngine& engine, std::filesystem::path root)
    {
        engine.SetGuildlevePlacementsRoot(std::move(root));
    }

    static void SetShutdownRequested(MapEngine& engine, std::function<bool()> requested)
    {
        engine.SetShutdownRequested(std::move(requested));
    }

    static void SetWriterRenewalInterval(MapEngine& engine, std::chrono::milliseconds interval)
    {
        engine.SetWriterRenewalInterval(interval);
    }
};

} // namespace bahamut::map
