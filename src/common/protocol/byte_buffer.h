#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace bahamut::protocol
{

class ByteReader
{
public:
    explicit ByteReader(std::span<const std::uint8_t> bytes);

    [[nodiscard]] std::size_t Position() const;
    [[nodiscard]] std::size_t Size() const;
    [[nodiscard]] std::size_t Remaining() const;
    [[nodiscard]] bool        CanRead(std::size_t count) const;

    [[nodiscard]] std::optional<std::uint8_t>              ReadUInt8();
    [[nodiscard]] std::optional<std::uint16_t>             ReadUInt16();
    [[nodiscard]] std::optional<std::uint32_t>             ReadUInt32();
    [[nodiscard]] std::optional<std::uint64_t>             ReadUInt64();
    [[nodiscard]] std::optional<float>                     ReadFloat32();
    [[nodiscard]] std::optional<std::vector<std::uint8_t>> ReadBytes(std::size_t count);

private:
    std::span<const std::uint8_t> bytes_;
    std::size_t                   position_ = 0;
};

class ByteWriter
{
public:
    explicit ByteWriter(std::size_t capacity);

    [[nodiscard]] std::size_t                      Size() const;
    [[nodiscard]] std::size_t                      Capacity() const;
    [[nodiscard]] std::size_t                      Remaining() const;
    [[nodiscard]] bool                             CanWrite(std::size_t count) const;
    [[nodiscard]] std::span<const std::uint8_t>    Bytes() const;
    [[nodiscard]] const std::vector<std::uint8_t>& Data() const;

    [[nodiscard]] bool WriteUInt8(std::uint8_t value);
    [[nodiscard]] bool WriteUInt16(std::uint16_t value);
    [[nodiscard]] bool WriteUInt32(std::uint32_t value);
    [[nodiscard]] bool WriteUInt64(std::uint64_t value);
    [[nodiscard]] bool WriteFloat32(float value);
    [[nodiscard]] bool WriteBytes(std::span<const std::uint8_t> bytes);

private:
    std::vector<std::uint8_t> bytes_;
    std::size_t               capacity_ = 0;
};

} // namespace bahamut::protocol
