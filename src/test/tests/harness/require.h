#pragma once

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>

// The message attaches only to this assertion.
#define BAHAMUT_REQUIRE(condition, message) \
    do                                      \
    {                                       \
        UNSCOPED_INFO(message);             \
        REQUIRE(condition);                 \
    } while (false)
