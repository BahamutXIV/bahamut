#pragma once

#include "actor/character_state.h"
#include "harness/test_char.h"

#include "db/database.h"

#include "common/db/keyed_fake_database.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::tests::harness
{

class CharacterInterfaceDatabase final : public bahamut::db::Database
{
public:
    using RecordedCall = bahamut::db::testing::KeyedFakeDatabase::RecordedCall;

    explicit CharacterInterfaceDatabase(bahamut::map::CharacterCore character)
    : production_(&bahamut::db::GetDatabase())
    {
        fixtures_.push_back(SeedCharacter(std::move(character)));
    }

    ~CharacterInterfaceDatabase() override
    {
        CleanupFixtures();
    }

    void onSelect(std::string query, std::vector<std::string> columnNames, std::vector<bahamut::db::testing::Row> rows = {})
    {
        overrides_.onSelect(std::move(query), std::move(columnNames), std::move(rows));
    }

    void onUpdate(std::string query, std::size_t rowsAffected)
    {
        overrides_.onUpdate(std::move(query), rowsAffected);
    }

    void onUpdateOnce(std::string query, std::size_t rowsAffected)
    {
        overrides_.onUpdateOnce(std::move(query), rowsAffected);
    }

    void onFailure(std::string query, unsigned int errnum)
    {
        overrides_.onFailure(std::move(query), errnum);
    }

    void onFailureOnce(std::string query, unsigned int errnum)
    {
        overrides_.onFailureOnce(std::move(query), errnum);
    }

    // A successful real query runs first; the one-shot callback can fault its next sibling.
    void onNextRealQuery(std::string query, std::function<void()> afterQuery)
    {
        afterQueryName_ = std::move(query);
        afterQuery_     = std::move(afterQuery);
    }

    // The real connector commits first; this one-shot interface can lose its acknowledgement.
    void onNextCommit(std::function<void()> afterCommit, bool loseAcknowledgement = false)
    {
        afterCommit_               = std::move(afterCommit);
        loseCommitAcknowledgement_ = loseAcknowledgement;
    }

    std::unique_ptr<bahamut::db::ResultSet> Execute(
        const std::string&                          query,
        const std::vector<bahamut::db::BoundValue>& params) override
    {
        calls_.push_back({ query, params });
        if (overrides_.HasRegisteredResponse(query))
        {
            return overrides_.Execute(query, params);
        }

        auto result = production_->Execute(query, params);
        if (result && query == afterQueryName_ && afterQuery_)
        {
            auto callback = std::exchange(afterQuery_, {});
            afterQueryName_.clear();
            callback();
        }
        if (query == "COMMIT" && result && afterCommit_)
        {
            auto       callback            = std::exchange(afterCommit_, {});
            const bool loseAcknowledgement = std::exchange(loseCommitAcknowledgement_, false);
            callback();
            if (loseAcknowledgement)
            {
                bahamut::db::detail::SetLastErrorNumber(2013);
                return nullptr;
            }
        }
        return result;
    }

    std::string GetVersion() override
    {
        return production_->GetVersion();
    }

    std::string GetDriverVersion() override
    {
        return production_->GetDriverVersion();
    }

    [[nodiscard]] const bahamut::map::CharacterCore& character() const
    {
        return fixtures_.front().Character();
    }

    void AddCharacter(bahamut::map::CharacterCore character)
    {
        for (auto fixture = fixtures_.begin(); fixture != fixtures_.end(); ++fixture)
        {
            if (fixture->CharacterId() != character.id)
            {
                continue;
            }

            CleanupCharacter(*fixture);
            fixtures_.erase(fixture);
            break;
        }
        fixtures_.push_back(SeedCharacter(std::move(character)));
    }

    void TrackServerItemIdForCleanup(std::uint32_t characterId, std::uint64_t serverItemId)
    {
        for (auto& fixture : fixtures_)
        {
            if (fixture.CharacterId() == characterId)
            {
                fixture.TrackServerItemIdForCleanup(serverItemId);
                return;
            }
        }
        throw std::runtime_error("generated item cleanup requires an owned character fixture");
    }

    [[nodiscard]] const bahamut::map::CharacterCore* characterById(std::uint32_t id) const
    {
        for (auto it = fixtures_.rbegin(); it != fixtures_.rend(); ++it)
        {
            if (it->CharacterId() == id)
            {
                return &it->Character();
            }
        }
        return nullptr;
    }

    [[nodiscard]] const std::vector<RecordedCall>& calls() const
    {
        return calls_;
    }

    [[nodiscard]] std::vector<RecordedCall> callsMatching(std::string_view query) const
    {
        std::vector<RecordedCall> matches;
        for (const RecordedCall& call : calls_)
        {
            if (call.query == query)
            {
                matches.push_back(call);
            }
        }

        return matches;
    }

    template <typename T>
    [[nodiscard]] static T ParamAt(const RecordedCall& call, std::size_t index)
    {
        return bahamut::db::testing::ParamAs<T>(call.params.at(index));
    }

private:
    bahamut::test::TestChar SeedCharacter(bahamut::map::CharacterCore character)
    {
        const bahamut::db::testing::ScopedDatabaseInstall production{ production_ };

        bahamut::test::TestChar fixture =
            bahamut::test::TestChar::Create(std::move(character));
        return fixture;
    }

    void CleanupCharacter(bahamut::test::TestChar& fixture)
    {
        const bahamut::db::testing::ScopedDatabaseInstall production{ production_ };

        if (!fixture.Cleanup())
        {
            throw std::runtime_error(
                "database character dbInterface cleanup failed: " +
                std::string(fixture.Error()));
        }
    }

    void CleanupFixtures() noexcept
    {
        bahamut::db::Database* const previous = bahamut::db::OverrideDatabase();
        bahamut::db::SetDatabase(production_);
        for (bahamut::test::TestChar& fixture : fixtures_)
        {
            static_cast<void>(fixture.Cleanup());
        }
        bahamut::db::SetDatabase(previous);
    }

    std::string                             afterQueryName_;
    std::function<void()>                   afterQuery_;
    std::function<void()>                   afterCommit_;
    bool                                    loseCommitAcknowledgement_ = false;
    bahamut::db::testing::KeyedFakeDatabase overrides_;
    bahamut::db::Database*                  production_ = nullptr;
    std::vector<bahamut::test::TestChar>    fixtures_;
    std::vector<RecordedCall>               calls_;
};

struct ScopedCharacterInterfaceDatabase
{
    CharacterInterfaceDatabase db;

    template <typename... Args>
    explicit ScopedCharacterInterfaceDatabase(Args&&... args)
    : db(std::forward<Args>(args)...)
    {
    }

    ScopedCharacterInterfaceDatabase(const ScopedCharacterInterfaceDatabase&)            = delete;
    ScopedCharacterInterfaceDatabase& operator=(const ScopedCharacterInterfaceDatabase&) = delete;

private:
    bahamut::db::testing::ScopedDatabaseInstall install_{ &db };
};

} // namespace bahamut::tests::harness
