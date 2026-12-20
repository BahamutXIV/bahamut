#include "crypto/ipc_nonce.h"

#include <algorithm>
#include <utility>

#include <openssl/rand.h>

namespace bahamut::crypto
{

IpcNonceGenerator::IpcNonceGenerator()
: IpcNonceGenerator([](std::span<std::uint8_t> output)
                    {
                        return RAND_bytes(output.data(), static_cast<int>(output.size())) == 1;
                    })
{
}

IpcNonceGenerator::IpcNonceGenerator(EntropyOperation entropy)
: entropy_(std::move(entropy))
{
}

std::optional<IpcNonce> IpcNonceGenerator::Generate()
{
    IpcNonce nonce{};
    if (!entropy_ || !entropy_(nonce) ||
        std::all_of(nonce.begin(), nonce.end(), [](std::uint8_t byte)
                    {
                        return byte == 0;
                    }))
    {
        return std::nullopt;
    }
    return nonce;
}

} // namespace bahamut::crypto
