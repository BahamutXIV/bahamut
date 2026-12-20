#include "db/blob.h"

#include <cstring>
#include <string_view>

namespace bahamut::db
{

BlobWrapper::BlobStream::BlobStream(char* buffer, std::size_t size)
{
    setg(buffer, buffer, buffer + size);
}

BlobWrapper::BlobWrapper(char* data, std::size_t size)
: data(std::make_unique<char[]>(size))
, size(size)
, blobStream(data, size)
, istream(&blobStream)
{
    std::memcpy(this->data.get(), data, size);
}

std::string BlobWrapper::toString() const
{
    // Escape characters the same way a bound string parameter would be, so a
    // blob value can be logged or interpolated safely.
    std::string result;
    result.reserve(size * 2);

    for (const char ch : std::string_view(data.get(), size))
    {
        switch (ch)
        {
            case '\0':
                result += "\\0";
                break;
            case '\'':
                result += "\\'";
                break;
            case '\"':
                result += "\\\"";
                break;
            case '\b':
                result += "\\b";
                break;
            case '\n':
                result += "\\n";
                break;
            case '\r':
                result += "\\r";
                break;
            case '\t':
                result += "\\t";
                break;
            case '\x1A':
                result += "\\Z";
                break;
            case '\\':
                result += "\\\\";
                break;
            case '%':
                result += "%%";
                break;
            default:
                result += ch;
                break;
        }
    }

    return result;
}

} // namespace bahamut::db
