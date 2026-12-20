#include "protocol/byte_buffer.h"

#include <bit>

namespace bahamut::protocol
{

ByteReader::ByteReader(std::span<const std::uint8_t> bytes)
: bytes_(bytes)
{
}

std::size_t ByteReader::Position() const
{
    return position_;
}

std::size_t ByteReader::Size() const
{
    return bytes_.size();
}

std::size_t ByteReader::Remaining() const
{
    return bytes_.size() - position_;
}

bool ByteReader::CanRead(std::size_t count) const
{
    return count <= Remaining();
}

std::optional<std::uint8_t> ByteReader::ReadUInt8()
{
    if (!CanRead(1))
    {
        return std::nullopt;
    }

    std::uint8_t value = bytes_[position_];
    position_ += 1;
    return value;
}

std::optional<std::uint16_t> ByteReader::ReadUInt16()
{
    if (!CanRead(2))
    {
        return std::nullopt;
    }

    std::uint16_t value = static_cast<std::uint16_t>(bytes_[position_]) | static_cast<std::uint16_t>(static_cast<std::uint16_t>(bytes_[position_ + 1]) << 8);
    position_ += 2;
    return value;
}

std::optional<std::uint32_t> ByteReader::ReadUInt32()
{
    if (!CanRead(4))
    {
        return std::nullopt;
    }

    std::uint32_t value = static_cast<std::uint32_t>(bytes_[position_]) | (static_cast<std::uint32_t>(bytes_[position_ + 1]) << 8) | (static_cast<std::uint32_t>(bytes_[position_ + 2]) << 16) | (static_cast<std::uint32_t>(bytes_[position_ + 3]) << 24);
    position_ += 4;
    return value;
}

std::optional<std::uint64_t> ByteReader::ReadUInt64()
{
    if (!CanRead(8))
    {
        return std::nullopt;
    }

    std::uint64_t value = static_cast<std::uint64_t>(bytes_[position_]) | (static_cast<std::uint64_t>(bytes_[position_ + 1]) << 8) | (static_cast<std::uint64_t>(bytes_[position_ + 2]) << 16) | (static_cast<std::uint64_t>(bytes_[position_ + 3]) << 24) | (static_cast<std::uint64_t>(bytes_[position_ + 4]) << 32) | (static_cast<std::uint64_t>(bytes_[position_ + 5]) << 40) | (static_cast<std::uint64_t>(bytes_[position_ + 6]) << 48) | (static_cast<std::uint64_t>(bytes_[position_ + 7]) << 56);
    position_ += 8;
    return value;
}

std::optional<float> ByteReader::ReadFloat32()
{
    std::optional<std::uint32_t> bits = ReadUInt32();
    if (!bits.has_value())
    {
        return std::nullopt;
    }

    return std::bit_cast<float>(*bits);
}

std::optional<std::vector<std::uint8_t>> ByteReader::ReadBytes(std::size_t count)
{
    if (!CanRead(count))
    {
        return std::nullopt;
    }

    std::vector<std::uint8_t> bytes(bytes_.begin() + static_cast<std::ptrdiff_t>(position_),
                                    bytes_.begin() + static_cast<std::ptrdiff_t>(position_ + count));
    position_ += count;
    return bytes;
}

ByteWriter::ByteWriter(std::size_t capacity)
: capacity_(capacity)
{
    bytes_.reserve(capacity_);
}

std::size_t ByteWriter::Size() const
{
    return bytes_.size();
}

std::size_t ByteWriter::Capacity() const
{
    return capacity_;
}

std::size_t ByteWriter::Remaining() const
{
    return capacity_ - bytes_.size();
}

bool ByteWriter::CanWrite(std::size_t count) const
{
    return count <= Remaining();
}

std::span<const std::uint8_t> ByteWriter::Bytes() const
{
    return bytes_;
}

const std::vector<std::uint8_t>& ByteWriter::Data() const
{
    return bytes_;
}

bool ByteWriter::WriteUInt8(std::uint8_t value)
{
    if (!CanWrite(1))
    {
        return false;
    }

    bytes_.push_back(value);
    return true;
}

bool ByteWriter::WriteUInt16(std::uint16_t value)
{
    if (!CanWrite(2))
    {
        return false;
    }

    bytes_.push_back(static_cast<std::uint8_t>(value & 0xFF));
    bytes_.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    return true;
}

bool ByteWriter::WriteUInt32(std::uint32_t value)
{
    if (!CanWrite(4))
    {
        return false;
    }

    bytes_.push_back(static_cast<std::uint8_t>(value & 0xFF));
    bytes_.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    bytes_.push_back(static_cast<std::uint8_t>((value >> 16) & 0xFF));
    bytes_.push_back(static_cast<std::uint8_t>((value >> 24) & 0xFF));
    return true;
}

bool ByteWriter::WriteUInt64(std::uint64_t value)
{
    if (!CanWrite(8))
    {
        return false;
    }

    bytes_.push_back(static_cast<std::uint8_t>(value & 0xFF));
    bytes_.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    bytes_.push_back(static_cast<std::uint8_t>((value >> 16) & 0xFF));
    bytes_.push_back(static_cast<std::uint8_t>((value >> 24) & 0xFF));
    bytes_.push_back(static_cast<std::uint8_t>((value >> 32) & 0xFF));
    bytes_.push_back(static_cast<std::uint8_t>((value >> 40) & 0xFF));
    bytes_.push_back(static_cast<std::uint8_t>((value >> 48) & 0xFF));
    bytes_.push_back(static_cast<std::uint8_t>((value >> 56) & 0xFF));
    return true;
}

bool ByteWriter::WriteFloat32(float value)
{
    return WriteUInt32(std::bit_cast<std::uint32_t>(value));
}

bool ByteWriter::WriteBytes(std::span<const std::uint8_t> bytes)
{
    if (!CanWrite(bytes.size()))
    {
        return false;
    }

    bytes_.insert(bytes_.end(), bytes.begin(), bytes.end());
    return true;
}

} // namespace bahamut::protocol
