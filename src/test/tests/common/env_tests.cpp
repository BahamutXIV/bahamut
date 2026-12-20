#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

#include "env.h"
#include "harness/require.h"

namespace
{

void SetBindHostEnv(const char* value)
{
#if defined(_MSC_VER)
    _putenv_s("BAHAMUT_BIND_HOST", value);
#else
    setenv("BAHAMUT_BIND_HOST", value, 1);
#endif
}

void ClearBindHostEnv()
{
#if defined(_MSC_VER)
    _putenv_s("BAHAMUT_BIND_HOST", "");
#else
    unsetenv("BAHAMUT_BIND_HOST");
#endif
}

class ScopedBindHostEnv
{
public:
    explicit ScopedBindHostEnv(const char* value)
    : previous_(bahamut::common::GetEnv("BAHAMUT_BIND_HOST"))
    {
        if (value)
        {
            SetBindHostEnv(value);
        }
        else
        {
            ClearBindHostEnv();
        }
    }

    ~ScopedBindHostEnv()
    {
        if (previous_)
        {
            SetBindHostEnv(previous_->c_str());
        }
        else
        {
            ClearBindHostEnv();
        }
    }

    ScopedBindHostEnv(const ScopedBindHostEnv&)            = delete;
    ScopedBindHostEnv& operator=(const ScopedBindHostEnv&) = delete;

private:
    std::optional<std::string> previous_;
};

TEST_CASE("Resolve bind host returns the default when the environment is unset", "[common][env]")
{
    const ScopedBindHostEnv bindHostEnvironment(nullptr);

    ClearBindHostEnv();

    const std::string resolved = bahamut::common::ResolveBindHost("127.0.0.1");

    BAHAMUT_REQUIRE(resolved == "127.0.0.1", "unset BAHAMUT_BIND_HOST should leave the passed default address");
}

TEST_CASE("Resolve bind host prefers the environment over the default", "[common][env]")
{
    const ScopedBindHostEnv bindHostEnvironment(nullptr);

    SetBindHostEnv("0.0.0.0");

    const std::string resolved = bahamut::common::ResolveBindHost("127.0.0.1");

    ClearBindHostEnv();

    BAHAMUT_REQUIRE(resolved == "0.0.0.0", "BAHAMUT_BIND_HOST should override the passed default address");
}

} // namespace
