#include <catch2/catch_test_macros.hpp>

#include "crypto/ipc_nonce.h"

#include <algorithm>

TEST_CASE("IPC nonce rejects entropy failure and zero output", "[common][crypto][ipc][ipc-nonce]")
{
    using bahamut::crypto::IpcNonce;
    using bahamut::crypto::IpcNonceGenerator;
    const IpcNonce    expected{ 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
    IpcNonceGenerator success([&](std::span<std::uint8_t> output)
                              {
                                  CHECK(output.size() == 16);
                                  std::copy(expected.begin(), expected.end(), output.begin());
                                  return true;
                              });
    IpcNonceGenerator failure([](std::span<std::uint8_t> output)
                              {
                                  std::fill(output.begin(), output.end(), 0xFF);
                                  return false;
                              });
    IpcNonceGenerator zero([](std::span<std::uint8_t> output)
                           {
                               std::fill(output.begin(), output.end(), 0);
                               return true;
                           });
    CHECK(success.Generate() == expected);
    CHECK_FALSE(failure.Generate().has_value());
    CHECK_FALSE(zero.Generate().has_value());
    CHECK(success.Generate() == expected);
    CHECK_FALSE(IpcNonceGenerator(IpcNonceGenerator::EntropyOperation{}).Generate().has_value());
}
