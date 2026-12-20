#pragma once

#include <cstddef>
#include <istream>
#include <memory>
#include <string>
#include <type_traits>

namespace bahamut::db
{

// Keeps a blob parameter's owned bytes, streambuf, and istream alive together
// for as long as the prepared-statement binding needs them.
struct BlobWrapper
{
    std::unique_ptr<char[]> data;
    std::size_t             size;

    class BlobStream : public std::streambuf
    {
    public:
        BlobStream(char* buffer, std::size_t size);
    };

    BlobStream   blobStream;
    std::istream istream;

    template <typename T>
    static std::shared_ptr<BlobWrapper> create(T& source);

    BlobWrapper(char* data, std::size_t size);

    [[nodiscard]] std::string toString() const;
};

//
// Out-of-line template definitions
//

template <typename T>
std::shared_ptr<BlobWrapper> BlobWrapper::create(T& source)
{
    static_assert(std::is_trivially_copyable_v<T>, "T must be trivially copyable");
    return std::make_shared<BlobWrapper>(reinterpret_cast<char*>(&source), sizeof(T));
}

} // namespace bahamut::db
