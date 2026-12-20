#pragma once

#include "db/database.h"
#include "db/query_validation.h"
#include "db/result_set.h"

#include "fake_database.h"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace bahamut::db::testing
{

class KeyedFakeDatabase final : public Database
{
public:
    struct RecordedCall
    {
        std::string             query;
        std::vector<BoundValue> params;
    };

    void onSelect(std::string query, std::vector<std::string> columnNames, std::vector<Row> rows = {})
    {
        Response response;
        response.kind        = ResponseKind::Select;
        response.columnNames = std::move(columnNames);
        response.rows        = std::move(rows);
        responses_.insert_or_assign(std::move(query), std::move(response));
    }

    void onSelectOnce(std::string query, std::vector<std::string> columnNames, std::vector<Row> rows = {})
    {
        Response response;
        response.kind        = ResponseKind::Select;
        response.columnNames = std::move(columnNames);
        response.rows        = std::move(rows);
        onceResponses_[std::move(query)].push_back(std::move(response));
    }

    void onUpdate(std::string query, std::size_t rowsAffected)
    {
        Response response;
        response.kind         = ResponseKind::Update;
        response.rowsAffected = rowsAffected;
        responses_.insert_or_assign(std::move(query), std::move(response));
    }

    void onUpdateOnce(std::string query, std::size_t rowsAffected)
    {
        Response response;
        response.kind         = ResponseKind::Update;
        response.rowsAffected = rowsAffected;
        onceResponses_[std::move(query)].push_back(std::move(response));
    }

    void onFailure(std::string query, unsigned int errnum)
    {
        Response response;
        response.kind   = ResponseKind::Failure;
        response.errnum = errnum;
        responses_.insert_or_assign(std::move(query), std::move(response));
    }

    void onFailureOnce(std::string query, unsigned int errnum)
    {
        Response response;
        response.kind   = ResponseKind::Failure;
        response.errnum = errnum;
        onceResponses_[std::move(query)].push_back(std::move(response));
    }

    std::unique_ptr<ResultSet> Execute(const std::string& query, const std::vector<BoundValue>& params) override
    {
        calls.push_back({ query, params });

        if (detail::validateQueryLeadingKeyword(query) == ResultSetType::Invalid ||
            !detail::validateQueryContent(query))
        {
            detail::SetLastErrorNumber(0);
            return nullptr;
        }

        const std::size_t expectedParamCount = detail::countPlaceholders(query);
        if (params.size() != expectedParamCount)
        {
            throw std::runtime_error(
                "KeyedFakeDatabase::Execute: parameter count mismatch for query '" + query + "': expected " +
                std::to_string(expectedParamCount) + ", provided " + std::to_string(params.size()));
        }

        const auto onceIt = onceResponses_.find(query);
        if (onceIt != onceResponses_.end() && !onceIt->second.empty())
        {
            const Response response = std::move(onceIt->second.front());
            onceIt->second.erase(onceIt->second.begin());
            return ServeResponse(query, response);
        }

        const auto responseIt = responses_.find(query);
        if (responseIt != responses_.end())
        {
            return ServeResponse(query, responseIt->second);
        }

        if (IsControlStatement(query))
        {
            detail::SetLastErrorNumber(0);
            return MakeControlResult(query);
        }

        throw std::runtime_error("KeyedFakeDatabase::Execute: unregistered query '" + query + "'");
    }

    std::string GetVersion() override
    {
        return "FakeDatabase 1.0";
    }

    std::string GetDriverVersion() override
    {
        return "FakeDatabase Driver 1.0";
    }

    [[nodiscard]] bool HasRegisteredResponse(const std::string& query) const
    {
        const auto onceIt = onceResponses_.find(query);
        if (onceIt != onceResponses_.end() && !onceIt->second.empty())
        {
            return true;
        }
        return responses_.find(query) != responses_.end();
    }

    std::vector<RecordedCall> calls;

private:
    enum class ResponseKind
    {
        Select,
        Update,
        Failure
    };

    struct Response
    {
        ResponseKind kind = ResponseKind::Select;

        std::vector<std::string> columnNames;
        std::vector<Row>         rows;

        std::size_t  rowsAffected = 0;
        unsigned int errnum       = 0;
    };

    [[nodiscard]] static std::unique_ptr<ResultSet> ServeResponse(const std::string& query, const Response& response)
    {
        switch (response.kind)
        {
            case ResponseKind::Select:
                detail::SetLastErrorNumber(0);
                return std::make_unique<InMemoryResultSet>(query, response.columnNames, response.rows);
            case ResponseKind::Update:
                detail::SetLastErrorNumber(0);
                return std::make_unique<InMemoryResultSet>(query, response.rowsAffected);
            case ResponseKind::Failure:
                detail::SetLastErrorNumber(response.errnum);
                return nullptr;
        }
        return nullptr;
    }

    [[nodiscard]] static bool IsControlStatement(const std::string& query)
    {
        return query == "START TRANSACTION" || query == "COMMIT" || query == "ROLLBACK" ||
               query == "SET @@autocommit = ?" || query == "SELECT @@autocommit";
    }

    [[nodiscard]] static std::unique_ptr<ResultSet> MakeControlResult(const std::string& query)
    {
        if (query == "SELECT @@autocommit")
        {
            return std::make_unique<InMemoryResultSet>(
                query,
                std::vector<std::string>{ "@@autocommit" },
                std::vector<Row>{ Row{ static_cast<std::int64_t>(1) } });
        }

        return std::make_unique<InMemoryResultSet>(query, std::size_t{ 0 });
    }

    std::unordered_map<std::string, Response>              responses_;
    std::unordered_map<std::string, std::vector<Response>> onceResponses_;
};

struct ScopedKeyedFakeDatabase
{
    KeyedFakeDatabase db;

    ScopedKeyedFakeDatabase() = default;

    ScopedKeyedFakeDatabase(const ScopedKeyedFakeDatabase&)            = delete;
    ScopedKeyedFakeDatabase& operator=(const ScopedKeyedFakeDatabase&) = delete;

private:
    ScopedDatabaseInstall install_{ &db };
};

} // namespace bahamut::db::testing
