#pragma once

#include "auth/auth_login_settings.h"
#include "engine.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace httplib
{

class Server;

}

namespace bahamut::crypto
{

class Argon2Hasher;

}

namespace bahamut::auth
{

class IClock;
class ISessionIdGenerator;

struct AuthConfig
{
    std::string                    bindHost           = "127.0.0.1";
    std::uint16_t                  bindPort           = 8080;
    ISessionIdGenerator*           sessionIdGenerator = nullptr;
    bahamut::crypto::Argon2Hasher* hasher             = nullptr;
    IClock*                        clock              = nullptr;
    std::function<bool()>          closeRequested;
    LoginSettings                  login;
};

class AuthEngine final : public bahamut::common::Engine
{
public:
    explicit AuthEngine(AuthConfig config);
    ~AuthEngine() override;

    int Run() override;

    [[nodiscard]] bool ListenInBackground();
    void               Stop();

    [[nodiscard]] std::uint16_t BoundPort() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bahamut::auth
