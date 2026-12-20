#include "service/ipc_endpoint.h"

#include "ipc/ipc_envelope.h"
#include "ipp.h"
#include "log/log.h"
#include "settings.h"
#include "settings_util.h"

#include <asio/io_context.hpp>
#include <asio/ip/tcp.hpp>

#include <system_error>

namespace bahamut::common
{
namespace
{

constexpr std::string_view kIpKey   = "network.ZMQ_IP";
constexpr std::string_view kPortKey = "network.ZMQ_PORT";

} // namespace

bool IsValidIpcPolicy(const IpcPolicy& policy)
{
    return policy.maxMessageBytes >= ipc::kEnvelopeMinBytes && policy.maxMessageBytes <= ipc::kEnvelopeMaxBytes &&
           policy.queueBytesPerPeer >= policy.maxMessageBytes + 8 &&
           policy.queueBytesTotal >= policy.queueBytesPerPeer &&
           policy.queueMessagesPerPeer > 0 &&
           policy.queueMessagesTotal >= policy.queueMessagesPerPeer &&
           policy.stallTimeoutMillis > 0;
}

std::string IpcEndpointConfig::EndpointString() const
{
    return "tcp://" + ip + ":" + std::to_string(port);
}

std::optional<IpcEndpointConfig> ReadIpcEndpointConfig()
{
    IpcEndpointConfig config;
    config.ip = bahamut::settings::Contains(kIpKey)
                    ? bahamut::settings::Get<std::string>(kIpKey)
                    : std::string("127.0.0.1");

    config.port = 54990;
    if (bahamut::settings::Contains(kPortKey))
    {
        const std::optional<std::uint16_t> parsed =
            ParseStrictPort(bahamut::settings::Get<std::string>(kPortKey));
        if (!parsed.has_value())
        {
            ShowErrorFmt("settings: {} must be between 1 and 65535", kPortKey);
            return std::nullopt;
        }
        config.port = *parsed;
    }

    return config;
}

std::optional<std::uint32_t> ResolveIpcHostIp(const std::string& host)
{
    if (const std::optional<std::uint32_t> literal = ipc::ParseIp(host))
    {
        return literal;
    }
    if (host.empty())
    {
        return std::nullopt;
    }

    asio::io_context        io;
    asio::ip::tcp::resolver resolver(io);
    std::error_code         error;
    const auto              results = resolver.resolve(asio::ip::tcp::v4(), host, "", error);
    if (error || results.empty())
    {
        return std::nullopt;
    }

    return ipc::ParseIp(results.begin()->endpoint().address().to_string());
}

} // namespace bahamut::common
