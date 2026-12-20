#pragma once

#include "engine.h"
#include "service/service_descriptor.h"

#include <memory>

namespace bahamut::lobby
{

struct LobbyConfig
{
    bahamut::ServiceDescriptor descriptor;
};

class LobbyEngine final : public bahamut::common::Engine
{
public:
    explicit LobbyEngine(LobbyConfig config);
    ~LobbyEngine() override;

    int Run() override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bahamut::lobby
