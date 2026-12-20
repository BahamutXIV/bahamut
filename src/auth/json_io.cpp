#include "auth/json_io.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace bahamut::auth::json
{

namespace
{

// Stops at the first nested value, so a deeply nested body costs no storage.
class FlatObjectReader final : public common::Json::json_sax_t
{
public:
    bool null() override
    {
        return store(nullptr);
    }

    bool boolean(bool value) override
    {
        return store(value);
    }

    bool number_integer(number_integer_t value) override
    {
        return store(value);
    }

    bool number_unsigned(number_unsigned_t value) override
    {
        return store(value);
    }

    bool number_float(number_float_t value, const string_t&) override
    {
        return store(value);
    }

    bool string(string_t& value) override
    {
        return store(std::move(value));
    }

    bool binary(binary_t&) override
    {
        return false;
    }

    bool start_object(std::size_t) override
    {
        return !std::exchange(opened_, true);
    }

    bool key(string_t& value) override
    {
        key_ = std::move(value);
        return true;
    }

    bool end_object() override
    {
        return true;
    }

    bool start_array(std::size_t) override
    {
        return false;
    }

    bool end_array() override
    {
        return false;
    }

    bool parse_error(std::size_t, const std::string&, const common::Json::exception&) override
    {
        return false;
    }

    common::Json object = common::Json::object();

private:
    bool store(common::Json value)
    {
        if (!opened_)
        {
            return false;
        }
        object[key_] = std::move(value);
        return true;
    }

    bool        opened_ = false;
    std::string key_;
};

} // namespace

std::optional<common::Json> ParseFlatObject(std::string_view body)
{
    // The parser skips a leading UTF-8 byte order mark and ends input at a raw NUL;
    // request bodies carry neither.
    if (body.starts_with("\xEF\xBB\xBF") || body.find('\0') != std::string_view::npos)
    {
        return std::nullopt;
    }

    FlatObjectReader reader;
    if (!common::Json::sax_parse(body.data(), body.data() + body.size(), &reader))
    {
        return std::nullopt;
    }
    return std::optional<common::Json>(std::move(reader.object));
}

const std::string* FindStringField(const common::Json& object, std::string_view key)
{
    const auto it = object.find(std::string(key));
    if (it == object.end() || !it->is_string())
    {
        return nullptr;
    }
    return &it->get_ref<const std::string&>();
}

std::string EncodeJsonString(std::string_view value)
{
    return common::Json(value).dump(-1, ' ', false, common::Json::error_handler_t::replace);
}

} // namespace bahamut::auth::json
