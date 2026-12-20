#pragma once

#include "common/db/fake_database.h"
#include "common/db/keyed_fake_database.h"

#include "db/database.h"
#include "linkshell/linkshell_manager.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace bahamut::tests::harness
{

class FakeLinkshellDatabase final : public bahamut::db::Database
{
public:
    struct CreateRequest
    {
        std::string   name;
        std::uint16_t crestIcon         = 0;
        std::uint32_t masterCharacterId = 0;
    };

    struct MemberMutationRequest
    {
        std::uint64_t linkshellId = 0;
        std::uint32_t characterId = 0;
        std::uint8_t  rank        = 0;
    };

    struct RemoveRequest
    {
        std::uint64_t linkshellId = 0;
        std::uint32_t characterId = 0;
    };

    struct CrestRequest
    {
        std::uint64_t linkshellId = 0;
        std::uint16_t crestIcon   = 0;
    };

    struct RankRequest
    {
        std::uint32_t characterId = 0;
        std::uint8_t  rank        = 0;
        std::uint64_t linkshellId = 0;
    };

    struct ActiveRequest
    {
        std::uint32_t characterId = 0;
        std::string   name;
    };

    struct RecordedCall
    {
        std::string                          query;
        std::vector<bahamut::db::BoundValue> params;
    };

    std::vector<RecordedCall> calls;

    std::unique_ptr<bahamut::db::ResultSet> Execute(
        const std::string& query, const std::vector<bahamut::db::BoundValue>& params) override;
    std::string GetVersion() override;
    std::string GetDriverVersion() override;

    void onSelect(std::string query, std::vector<std::string> columnNames, std::vector<bahamut::db::testing::Row> rows = {});
    void onUpdate(std::string query, std::size_t rowsAffected);
    void onFailure(std::string query, unsigned int errnum);

    std::unordered_map<std::string, bahamut::world::LinkshellRecord>                      recordsByName;
    std::unordered_map<std::uint64_t, bahamut::world::LinkshellRecord>                    recordsById;
    std::unordered_map<std::uint64_t, std::vector<bahamut::world::LinkshellMemberRecord>> membersByLinkshellId;
    std::vector<std::string>                                                              namesLoaded;
    std::vector<std::uint64_t>                                                            idsLoaded;
    std::vector<std::uint64_t>                                                            memberLoads;
    std::vector<std::uint32_t>                                                            playerMembershipLoads;
    std::vector<std::string>                                                              existsChecks;
    std::vector<CreateRequest>                                                            createRequests;
    std::vector<MemberMutationRequest>                                                    addRequests;
    std::vector<RemoveRequest>                                                            removeRequests;
    std::vector<CrestRequest>                                                             crestRequests;
    std::vector<RankRequest>                                                              rankRequests;
    std::vector<ActiveRequest>                                                            activeRequests;
    std::vector<std::uint64_t>                                                            deleteRequests;
    std::uint64_t                                                                         nextCreatedId = 0x300;

    bool loadByNameError       = false;
    bool loadByIdError         = false;
    bool memberLoadError       = false;
    bool playerMembershipError = false;
    bool existsError           = false;
    bool createInsertError     = false;
    bool createBeginError      = false;
    bool createCommitError     = false;
    bool addError              = false;
    bool removeError           = false;
    bool crestError            = false;
    bool rankError             = false;
    bool activeError           = false;
    bool deleteError           = false;

private:
    [[nodiscard]] std::unique_ptr<bahamut::db::ResultSet> Fail(const std::string& query);

    bahamut::db::testing::KeyedFakeDatabase extra_;
};

void AddLinkshell(
    FakeLinkshellDatabase&                             database,
    bahamut::world::LinkshellRecord                    record,
    std::vector<bahamut::world::LinkshellMemberRecord> members);

struct ScopedLinkshellFakeDatabase
{
    FakeLinkshellDatabase db;

    ScopedLinkshellFakeDatabase() = default;

    ScopedLinkshellFakeDatabase(const ScopedLinkshellFakeDatabase&)            = delete;
    ScopedLinkshellFakeDatabase& operator=(const ScopedLinkshellFakeDatabase&) = delete;

private:
    bahamut::db::testing::ScopedDatabaseInstall install_{ &db };
};

} // namespace bahamut::tests::harness
