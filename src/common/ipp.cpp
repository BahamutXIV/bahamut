#include "ipp.h"

#include <array>
#include <cstring>

namespace bahamut::ipc
{

Ipp::Ipp(std::uint32_t ip, std::uint16_t port)
: ip_(ip)
, port_(port)
{
}

Ipp::Ipp(std::uint64_t raw)
: Ipp(static_cast<std::uint32_t>(raw), static_cast<std::uint16_t>(raw >> 32))
{
}

std::uint64_t Ipp::RawIpp() const
{
    return static_cast<std::uint64_t>(ip_) | (static_cast<std::uint64_t>(port_) << 32);
}

std::uint32_t Ipp::Ip() const
{
    return ip_;
}

std::uint16_t Ipp::Port() const
{
    return port_;
}

std::string Ipp::IpString() const
{
    std::array<std::uint8_t, 4> octets{};
    std::memcpy(octets.data(), &ip_, octets.size());
    return std::to_string(octets[0]) + "." + std::to_string(octets[1]) + "." +
           std::to_string(octets[2]) + "." + std::to_string(octets[3]);
}

std::string Ipp::ToString() const
{
    return IpString() + ":" + std::to_string(port_);
}

bool Ipp::operator<(const Ipp& other) const
{
    return ip_ < other.ip_ || (ip_ == other.ip_ && port_ < other.port_);
}

bool Ipp::operator==(const Ipp& other) const
{
    return ip_ == other.ip_ && port_ == other.port_;
}

std::optional<std::uint32_t> ParseIp(std::string_view dotted)
{
    std::array<std::uint8_t, 4> octets{};
    std::size_t                 octetIndex = 0;
    std::size_t                 partStart  = 0;

    for (std::size_t i = 0; i <= dotted.size(); ++i)
    {
        if (i != dotted.size() && dotted[i] != '.')
        {
            continue;
        }

        if (octetIndex >= octets.size())
        {
            return std::nullopt;
        }

        std::string_view part = dotted.substr(partStart, i - partStart);
        if (part.empty() || part.size() > 3)
        {
            return std::nullopt;
        }

        unsigned value = 0;
        for (char c : part)
        {
            if (c < '0' || c > '9')
            {
                return std::nullopt;
            }
            value = value * 10 + static_cast<unsigned>(c - '0');
        }

        if (value > 255)
        {
            return std::nullopt;
        }

        octets[octetIndex++] = static_cast<std::uint8_t>(value);
        partStart            = i + 1;
    }

    if (octetIndex != octets.size())
    {
        return std::nullopt;
    }

    std::uint32_t ip = 0;
    std::memcpy(&ip, octets.data(), octets.size());
    return ip;
}

} // namespace bahamut::ipc
