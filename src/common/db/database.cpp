#include "db/database.h"

#include "db/query_validation.h"

#include "log/log.h"
#include "settings.h"
#include "settings_util.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <optional>
#include <sstream>
#include <thread>
#include <unordered_map>

namespace bahamut::db
{
namespace
{

[[nodiscard]] std::string FormatConnectionHostForLog(std::string_view host)
{
    if (host.find(':') == std::string_view::npos)
    {
        return std::string(host);
    }

    if (host.starts_with('[') && host.ends_with(']'))
    {
        return std::string(host);
    }

    std::string formatted;
    formatted.reserve(host.size() + 2);
    formatted.push_back('[');
    formatted.append(host);
    formatted.push_back(']');
    return formatted;
}

std::string ToUpper(std::string text)
{
    for (char& ch : text)
    {
        ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    }
    return text;
}

// Splits on runs of whitespace (including newlines), which also trims leading
// and trailing whitespace and drops empty tokens: exactly the shape needed to
// pull the leading keyword out of a query regardless of its formatting.
std::vector<std::string> SplitWhitespace(const std::string& text)
{
    std::vector<std::string> parts;
    std::istringstream       stream(text);
    std::string              token;
    while (stream >> token)
    {
        parts.push_back(token);
    }
    return parts;
}

thread_local unsigned int tlsLastErrorNumber = 0;

} // namespace

bool DbStatus::Succeeded() const
{
    return error == DbError::None;
}

ResultSetType detail::validateQueryLeadingKeyword(const std::string& query)
{
    static const std::unordered_map<std::string, ResultSetType> kLeadingKeywords = {
        { "SELECT", ResultSetType::Select },
        { "SHOW", ResultSetType::Select },
        { "INSERT", ResultSetType::Update },
        { "UPDATE", ResultSetType::Update },
        { "DELETE", ResultSetType::Update },
        { "REPLACE", ResultSetType::Update },
        { "CREATE", ResultSetType::Update },
        { "ALTER", ResultSetType::Update },
        { "DROP", ResultSetType::Update },
        { "TRUNCATE", ResultSetType::Update },
        { "SET", ResultSetType::Update },
        { "START", ResultSetType::Update },
        { "COMMIT", ResultSetType::Update },
        { "ROLLBACK", ResultSetType::Update },
    };

    const std::vector<std::string> parts = SplitWhitespace(ToUpper(query));
    if (parts.empty())
    {
        return ResultSetType::Invalid;
    }

    const auto it = kLeadingKeywords.find(parts[0]);
    return it != kLeadingKeywords.end() ? it->second : ResultSetType::Invalid;
}

bool detail::validateQueryContent(const std::string& query)
{
    // '%' is not checked for: it is the legitimate SQL wildcard character.
    return query.find("{}") == std::string::npos && query.find(';') == std::string::npos;
}

detail::StatementKind detail::statementKind(const std::string& query)
{
    static const std::unordered_map<std::string, StatementKind> kLeadingKeywordKinds = {
        { "SELECT", StatementKind::Read },
        { "SHOW", StatementKind::Read },
        { "START", StatementKind::TransactionStart },
        { "COMMIT", StatementKind::TransactionCommit },
        { "ROLLBACK", StatementKind::TransactionRollback },
    };

    const std::vector<std::string> parts = SplitWhitespace(ToUpper(query));
    if (parts.empty())
    {
        return StatementKind::Write;
    }

    const auto it = kLeadingKeywordKinds.find(parts[0]);
    return it != kLeadingKeywordKinds.end() ? it->second : StatementKind::Write;
}

std::size_t detail::countPlaceholders(const std::string& query)
{
    return static_cast<std::size_t>(std::count(query.begin(), query.end(), '?'));
}

std::string GetDatabaseVersion()
{
    return GetDatabase().GetVersion();
}

std::string GetDriverVersion()
{
    return GetDatabase().GetDriverVersion();
}

void CheckCharset()
{
    // Checks that the SQL charset is what is required, both for the database
    // itself and for the session's client/connection/results charsets (a
    // session can be UTF8-mismatched even when the database default is fine).
    const std::unique_ptr<ResultSet> rset = PreparedStmt(
        "SELECT @@character_set_database, @@collation_database, @@character_set_client, @@character_set_connection, "
        "@@character_set_results");
    if (rset && rset->RowsCount())
    {
        bool foundError = false;
        while (rset->Next())
        {
            const std::string charsetSetting           = rset->Get<std::string>(0);
            const std::string collationSetting         = rset->Get<std::string>(1);
            const std::string clientCharsetSetting     = rset->Get<std::string>(2);
            const std::string connectionCharsetSetting = rset->Get<std::string>(3);
            const std::string resultsCharsetSetting    = rset->Get<std::string>(4);

            if (!charsetSetting.starts_with("utf8") || !collationSetting.starts_with("utf8") ||
                !clientCharsetSetting.starts_with("utf8") || !connectionCharsetSetting.starts_with("utf8") ||
                !resultsCharsetSetting.starts_with("utf8"))
            {
                foundError = true;

                ShowWarningFmt(
                    "Unexpected character_set or collation setting in database: {}: {} (client={}, connection={}, results={}). "
                    "Expected utf8*.",
                    charsetSetting,
                    collationSetting,
                    clientCharsetSetting,
                    connectionCharsetSetting,
                    resultsCharsetSetting);
            }
        }

        if (foundError)
        {
            ShowWarningFmt("Non utf8 charset can result in data reads and writes being corrupted!");
            ShowWarningFmt("Non utf8 collation can be indicative that the database was not set up per required specifications.");
        }
    }
}

bool TransactionStart()
{
    if (!PreparedStmt("START TRANSACTION"))
    {
        ShowErrorFmt("Failed to start transaction");
        return false;
    }

    return true;
}

bool TransactionCommit()
{
    if (!PreparedStmt("COMMIT"))
    {
        ShowErrorFmt("Failed to commit transaction");
        return false;
    }

    return true;
}

bool TransactionRollback()
{
    if (!PreparedStmt("ROLLBACK"))
    {
        ShowErrorFmt("Failed to rollback transaction");
        return false;
    }

    return true;
}

ConnectionSettings GetConnectionSettings()
{
    ConnectionSettings settings;
    settings.host     = bahamut::settings::Get<std::string>("network.SQL_HOST");
    settings.user     = bahamut::settings::Get<std::string>("network.SQL_LOGIN");
    settings.password = bahamut::settings::Get<std::string>("network.SQL_PASSWORD");
    settings.database = bahamut::settings::Get<std::string>("network.SQL_DATABASE");

    // Parse string-valued Lua overrides strictly so invalid text cannot
    // convert through truthiness to port 1.
    const std::string portText = bahamut::settings::Get<std::string>("network.SQL_PORT");
    settings.port              = bahamut::common::ParseStrictPort(portText).value_or(0);

    return settings;
}

std::uint32_t QueryRetryCount()
{
    // One warning per process. This runs on the query path.
    static std::atomic<bool> warned{ false };

    // Validate string-valued Lua overrides before conversion or clamping.
    const std::string                  rawText = bahamut::settings::Get<std::string>("network.SQL_QUERY_RETRY_COUNT");
    const std::optional<std::uint32_t> parsed  = bahamut::common::ParseStrictUint32(rawText);

    if (!parsed.has_value())
    {
        if (!warned.exchange(true, std::memory_order_relaxed))
        {
            ShowWarningFmt(
                "Configured database query retry count '{}' is not a valid non-negative integer; using 0.",
                rawText);
        }

        return 0;
    }

    if (*parsed <= kMaxQueryRetryCount)
    {
        return *parsed;
    }

    if (!warned.exchange(true, std::memory_order_relaxed))
    {
        ShowWarningFmt(
            "Configured database query retry count {} exceeds the maximum of {}; clamping.",
            *parsed,
            kMaxQueryRetryCount);
    }

    return kMaxQueryRetryCount;
}

bool ValidateConnectionSettings()
{
    const ConnectionSettings settings = GetConnectionSettings();

    if (settings.host.empty())
    {
        ShowErrorFmt("database: host is required");
        return false;
    }

    if (settings.port == 0)
    {
        ShowErrorFmt("database: port must be between 1 and 65535");
        return false;
    }

    if (settings.user.empty())
    {
        ShowErrorFmt("database: user is required");
        return false;
    }

    if (settings.database.empty())
    {
        ShowErrorFmt("database: name is required");
        return false;
    }

    const std::string retryCountText = bahamut::settings::Get<std::string>("network.SQL_QUERY_RETRY_COUNT");
    if (!bahamut::common::ParseStrictUint32(retryCountText).has_value())
    {
        ShowErrorFmt("database: query retry count must be a non-negative integer");
        return false;
    }

    return true;
}

std::string FormatConnectionLogTarget()
{
    const ConnectionSettings settings = GetConnectionSettings();

    std::ostringstream output;
    output << settings.database
           << '@'
           << FormatConnectionHostForLog(settings.host)
           << ':'
           << settings.port;
    return output.str();
}

unsigned int LastErrorNumber()
{
    return tlsLastErrorNumber;
}

void detail::SetLastErrorNumber(unsigned int errnum)
{
    tlsLastErrorNumber = errnum;
}

} // namespace bahamut::db
