#pragma once

#include "engine.h"
#include "service/service_descriptor.h"

#include <cstdint>
#include <memory>
#include <string>

namespace bahamut::world
{

class WorldClientSessionRegistry;

struct WorldConfig
{
    bahamut::ServiceDescriptor descriptor;

    bool          httpEnabled = false;
    std::string   httpBindHost;
    std::uint16_t httpBindPort = 0;
    std::uint16_t serverId     = 0;
};

[[nodiscard]] WorldClientSessionRegistry ComposeWorldClientSessionRegistry(
    const WorldConfig& config);

class WorldEngine final : public bahamut::common::Engine
{
public:
    explicit WorldEngine(WorldConfig config);
    ~WorldEngine() override;

    int Run() override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bahamut::world
