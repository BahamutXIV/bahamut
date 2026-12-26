#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "common/db/fake_database.h"

#include "actor/character_state.h"
#include "db/database.h"
#include "harness/test_char.h"
#include "inventory/item_persistence.h"
#include "inventory/retainer_storage.h"
#include "lua/lua_handle_resolver.h"
#include "map_lua_runtime_tests_common.h"
#include "retainer_roster.h"

namespace
{

using namespace bahamut::map;
using bahamut::db::testing::ParamAs;
using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

constexpr std::uint32_t kCharacterId    = 100U;
constexpr std::uint32_t kLimsaCandidate = 3001101U;
constexpr std::uint32_t kRetainerId     = 9U;

bool StartsWith(std::string_view text, std::string_view prefix)
{
    return text.substr(0, prefix.size()) == prefix;
}

std::size_t CountCalls(const ScopedFakeDatabase& fake, std::string_view prefix)
{
    return static_cast<std::size_t>(std::count_if(fake.db.calls.begin(), fake.db.calls.end(), [&](const auto& call)
                                                  {
                                                      return StartsWith(call.query, prefix);
                                                  }));
}

bool HasWrite(const ScopedFakeDatabase& fake)
{
    return CountCalls(fake, "INSERT") + CountCalls(fake, "UPDATE") + CountCalls(fake, "DELETE") != 0;
}

RetainerHireRequest MakeHire(std::string name = "Mira", std::uint32_t manager = kRetainerManagerLimsa, std::uint32_t candidate = kLimsaCandidate)
{
    return { kCharacterId, manager, candidate, std::move(name) };
}

// START TRANSACTION, the character lock and the count.
void EnqueueHireChecks(ScopedFakeDatabase& fake, std::int64_t count)
{
    fake.db.enqueueUpdate(0); // START TRANSACTION
    fake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(kCharacterId) } });
    fake.db.enqueueSelect({ "total" }, { Row{ count } });
}

// Everything through the chara_retainers insert, so only COMMIT is left.
void EnqueueHireWrites(ScopedFakeDatabase& fake)
{
    EnqueueHireChecks(fake, 0);
    fake.db.enqueueSelect({ "id" }, {});                                                // the name is free
    fake.db.enqueueUpdate(1);                                                           // retainers
    fake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(kRetainerId) } }); // LAST_INSERT_ID
    fake.db.enqueueUpdate(1);                                                           // chara_retainers
}

// START TRANSACTION, the character, link and retainer locks, then the other
// owners of the retainer (one when shared).
void EnqueueReleaseLocks(ScopedFakeDatabase& fake, bool shared = false)
{
    fake.db.enqueueUpdate(0); // START TRANSACTION
    fake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(kCharacterId) } });
    fake.db.enqueueSelect({ "retainer_id" }, { Row{ static_cast<std::int64_t>(kRetainerId) } });
    fake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(kRetainerId) } });
    std::vector<Row> others;
    if (shared)
    {
        others.push_back(Row{ std::int64_t{ 4200 } });
    }
    fake.db.enqueueSelect({ "character_id" }, std::move(others));
}

// The package images up to and including heldPackage, which holds a row; all
// three are empty when heldPackage is -1. A held package ends the check.
void EnqueueReleasePackages(ScopedFakeDatabase& fake, int heldPackage = -1)
{
    for (const std::uint16_t packageId : kRetainerLoadedItemPackages)
    {
        const bool       held = heldPackage == packageId;
        std::vector<Row> rows;
        if (held)
        {
            rows.push_back(Row{ std::int64_t{ 0 } });
        }
        fake.db.enqueueSelect({ "slot" }, std::move(rows));
        if (held)
        {
            return;
        }
    }
}

// The caller's link, then, for the last owner, the empty inventory and the retainer.
void EnqueueReleaseDeletes(ScopedFakeDatabase& fake, bool shared = false)
{
    fake.db.enqueueUpdate(1); // chara_retainers
    if (!shared)
    {
        fake.db.enqueueUpdate(0); // retainer_inventory: empty
        fake.db.enqueueUpdate(1); // retainers
    }
}

} // namespace

TEST_CASE("a retainer name is trimmed and then must be 1 to 31 ASCII letters", "[map][retainer][roster][retainer-roster]")
{
    CHECK(CheckRetainerName("Mira").name == "Mira");
    CHECK(CheckRetainerName("  Mira \t").name == "Mira");
    CHECK(CheckRetainerName("a").error == RetainerNameError::None);
    CHECK(CheckRetainerName(std::string(31, 'x')).error == RetainerNameError::None);

    CHECK(CheckRetainerName("").error == RetainerNameError::Empty);
    CHECK(CheckRetainerName(" \t ").error == RetainerNameError::Empty);
    CHECK(CheckRetainerName(std::string(32, 'x')).error == RetainerNameError::TooLong);
    CHECK(CheckRetainerName("  " + std::string(32, 'x')).error == RetainerNameError::TooLong);
    CHECK(CheckRetainerName("Mira2").error == RetainerNameError::NotLetters);
    CHECK(CheckRetainerName("Mi ra").error == RetainerNameError::NotLetters);
    CHECK(CheckRetainerName("Mira-X").error == RetainerNameError::NotLetters);
    CHECK(CheckRetainerName("Mir\xC3\xA9").error == RetainerNameError::NotLetters);
}

TEST_CASE("each manager owns its city's 75 candidates", "[map][retainer][roster][retainer-roster]")
{
    REQUIRE(FindRetainerManagerCity(kRetainerManagerLimsa).has_value());
    CHECK(FindRetainerManagerCity(kRetainerManagerLimsa)->firstCandidate == 3001101U);
    CHECK(FindRetainerManagerCity(kRetainerManagerUldah)->firstCandidate == 3002101U);
    CHECK(FindRetainerManagerCity(kRetainerManagerGridania)->firstCandidate == 3003101U);
    CHECK_FALSE(FindRetainerManagerCity(1000167U).has_value());
}

TEST_CASE("a refused hire request writes nothing and never opens a transaction", "[map][retainer][roster][fake][retainer-roster]")
{
    ScopedFakeDatabase fake;

    SECTION("a class that is not a manager")
    {
        CHECK(HireRetainer(MakeHire("Mira", 1000167U)).error == RetainerHireError::UnknownManager);
    }
    SECTION("a candidate below the city range")
    {
        CHECK(HireRetainer(MakeHire("Mira", kRetainerManagerLimsa, 3001100U)).error == RetainerHireError::CandidateOutOfRange);
    }
    SECTION("a candidate just past the city range")
    {
        CHECK(HireRetainer(MakeHire("Mira", kRetainerManagerLimsa, 3001176U)).error == RetainerHireError::CandidateOutOfRange);
    }
    SECTION("another city's candidate")
    {
        CHECK(HireRetainer(MakeHire("Mira", kRetainerManagerLimsa, 3002101U)).error == RetainerHireError::CandidateOutOfRange);
        CHECK(HireRetainer(MakeHire("Mira", kRetainerManagerGridania, 3001101U)).error == RetainerHireError::CandidateOutOfRange);
    }
    SECTION("an empty name")
    {
        const RetainerHireResult result = HireRetainer(MakeHire(""));
        CHECK(result.error == RetainerHireError::InvalidName);
        CHECK(result.nameError == RetainerNameError::Empty);
    }
    SECTION("a 32 character name")
    {
        const RetainerHireResult result = HireRetainer(MakeHire(std::string(32, 'x')));
        CHECK(result.error == RetainerHireError::InvalidName);
        CHECK(result.nameError == RetainerNameError::TooLong);
    }
    SECTION("a name with a non-letter")
    {
        const RetainerHireResult result = HireRetainer(MakeHire("Mira7"));
        CHECK(result.error == RetainerHireError::InvalidName);
        CHECK(result.nameError == RetainerNameError::NotLetters);
    }
    SECTION("no character")
    {
        auto request        = MakeHire();
        request.characterId = 0;
        CHECK(HireRetainer(request).error == RetainerHireError::InvalidRequest);
    }

    CHECK(fake.db.calls.empty());
}

TEST_CASE("a hire with two retainers already held is refused under the lock", "[map][retainer][roster][fake][retainer-roster]")
{
    ScopedFakeDatabase fake;
    EnqueueHireChecks(fake, static_cast<std::int64_t>(kMaxRetainersPerCharacter));
    fake.db.enqueueUpdate(0); // ROLLBACK

    const RetainerHireResult result = HireRetainer(MakeHire());
    CHECK(result.error == RetainerHireError::LimitReached);
    CHECK(result.resultCode == RetainerRosterResultCode::NotSaved);
    CHECK_FALSE(result.Saved());
    CHECK(result.retainerId == 0);
    CHECK_FALSE(HasWrite(fake));
    CHECK(CountCalls(fake, "COMMIT") == 0);
    CHECK(CountCalls(fake, "ROLLBACK") == 1);
    CHECK(StartsWith(fake.db.calls[2].query, "SELECT COUNT(*)"));
    CHECK(ParamAs<std::uint32_t>(fake.db.calls[2].params[0]) == kCharacterId);
}

TEST_CASE("the advisory hire query reads the count and nothing else", "[map][retainer][roster][fake][retainer-roster]")
{
    SECTION("below the cap")
    {
        ScopedFakeDatabase fake;
        fake.db.enqueueSelect({ "total" }, { Row{ std::int64_t{ 1 } } });
        const std::optional<bool> can = CanHireRetainer(kCharacterId);
        REQUIRE(can.has_value());
        CHECK(*can);
        REQUIRE(fake.db.calls.size() == 1);
        CHECK(StartsWith(fake.db.calls[0].query, "SELECT COUNT(*)"));
        CHECK(ParamAs<std::uint32_t>(fake.db.calls[0].params[0]) == kCharacterId);
        CHECK_FALSE(HasWrite(fake));
    }

    SECTION("at the cap")
    {
        ScopedFakeDatabase fake;
        fake.db.enqueueSelect({ "total" }, { Row{ static_cast<std::int64_t>(kMaxRetainersPerCharacter) } });
        const std::optional<bool> can = CanHireRetainer(kCharacterId);
        REQUIRE(can.has_value());
        CHECK_FALSE(*can);
        CHECK(fake.db.calls.size() == 1);
        CHECK_FALSE(HasWrite(fake));
    }

    SECTION("a repository failure is unknown")
    {
        ScopedFakeDatabase fake;
        fake.db.enqueueFailure(2013);
        CHECK_FALSE(CanHireRetainer(kCharacterId).has_value());
        CHECK(fake.db.calls.size() == 1);
        CHECK_FALSE(HasWrite(fake));
    }
}

TEST_CASE("a name held by any character is refused without case", "[map][retainer][roster][fake][retainer-roster]")
{
    ScopedFakeDatabase fake;
    EnqueueHireChecks(fake, 1);
    fake.db.enqueueSelect({ "id" }, { Row{ std::int64_t{ 4 } } }); // another character's retainer
    fake.db.enqueueUpdate(0);                                      // ROLLBACK

    const RetainerHireResult result = HireRetainer(MakeHire("MiRa"));
    CHECK(result.error == RetainerHireError::NameTaken);
    CHECK(result.resultCode == RetainerRosterResultCode::NotSaved);
    CHECK_FALSE(HasWrite(fake));
    CHECK(CountCalls(fake, "COMMIT") == 0);
    REQUIRE(fake.db.calls.size() >= 4);
    CHECK(StartsWith(fake.db.calls[3].query, "SELECT id FROM retainers WHERE LOWER(name) = ?"));
    CHECK(ParamAs<std::string>(fake.db.calls[3].params[0]) == "mira");
}

TEST_CASE("a saved hire writes the retainer and its owner link in one transaction", "[map][retainer][roster][fake][retainer-roster]")
{
    struct City
    {
        std::uint32_t manager;
        std::uint32_t candidate;
        std::uint32_t placeName;
    };

    const City city = GENERATE(City{ kRetainerManagerLimsa, 3001101U, 133U },
                               City{ kRetainerManagerUldah, 3002175U, 175U },
                               City{ kRetainerManagerGridania, 3003138U, 155U });

    ScopedFakeDatabase fake;
    EnqueueHireWrites(fake);
    fake.db.enqueueUpdate(0); // COMMIT

    const RetainerHireResult result = HireRetainer(MakeHire("  Mira ", city.manager, city.candidate));
    REQUIRE(result.Saved());
    CHECK(result.error == RetainerHireError::None);
    CHECK(result.resultCode == RetainerRosterResultCode::Saved);
    CHECK(result.retainerId == kRetainerId);
    CHECK(result.name == "Mira");

    REQUIRE(fake.db.calls.size() == 8);
    CHECK(fake.db.calls[0].query == "START TRANSACTION");
    CHECK(fake.db.calls[1].query == kLockCharacterRowSql);
    CHECK(StartsWith(fake.db.calls[2].query, "SELECT COUNT(*)"));
    CHECK(StartsWith(fake.db.calls[3].query, "SELECT id FROM retainers WHERE LOWER(name)"));
    CHECK(StartsWith(fake.db.calls[4].query, "INSERT INTO retainers"));
    CHECK(ParamAs<std::string>(fake.db.calls[4].params[0]) == "Mira");
    CHECK(ParamAs<std::uint32_t>(fake.db.calls[4].params[1]) == city.candidate);
    CHECK(ParamAs<std::uint32_t>(fake.db.calls[4].params[2]) == city.placeName);
    CHECK(StartsWith(fake.db.calls[5].query, "SELECT LAST_INSERT_ID()"));
    CHECK(StartsWith(fake.db.calls[6].query, "INSERT INTO chara_retainers"));
    CHECK(ParamAs<std::uint32_t>(fake.db.calls[6].params[0]) == kCharacterId);
    CHECK(ParamAs<std::uint32_t>(fake.db.calls[6].params[1]) == kRetainerId);
    CHECK(fake.db.calls[7].query == "COMMIT");
    CHECK(CountCalls(fake, "INSERT") == 2);
    CHECK(CountCalls(fake, "UPDATE") + CountCalls(fake, "DELETE") == 0);
}

TEST_CASE("a database failure during hire rolls back and is not saved", "[map][retainer][roster][fake][retainer-roster]")
{
    ScopedFakeDatabase fake;
    EnqueueHireChecks(fake, 0);
    fake.db.enqueueSelect({ "id" }, {});
    fake.db.enqueueUpdate(1);                                                           // retainers
    fake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(kRetainerId) } }); // LAST_INSERT_ID
    fake.db.enqueueFailure(1213);                                                       // chara_retainers: deadlock
    fake.db.enqueueUpdate(0);                                                           // ROLLBACK

    const RetainerHireResult result = HireRetainer(MakeHire());
    CHECK(result.error == RetainerHireError::RepositoryFailed);
    CHECK(result.resultCode == RetainerRosterResultCode::NotSaved);
    CHECK_FALSE(result.Saved());
    CHECK(result.retainerId == 0);
    CHECK(result.name.empty());
    CHECK(CountCalls(fake, "COMMIT") == 0);
    CHECK(CountCalls(fake, "ROLLBACK") == 1);
}

TEST_CASE("a lost save reply on hire is unknown and publishes nothing", "[map][retainer][roster][fake][retainer-roster]")
{
    ScopedFakeDatabase fake;
    EnqueueHireWrites(fake);
    fake.db.enqueueFailure(2013); // COMMIT: the reply is lost
    fake.db.enqueueUpdate(0);     // ROLLBACK

    const RetainerHireResult result = HireRetainer(MakeHire());
    CHECK(result.resultCode == RetainerRosterResultCode::Unknown);
    CHECK(result.error == RetainerHireError::RepositoryFailed);
    CHECK_FALSE(result.Saved());
    CHECK(result.retainerId == 0);
    CHECK(result.name.empty());
    CHECK(CountCalls(fake, "COMMIT") == 1);
}

TEST_CASE("a release with an item or gil held is refused and deletes nothing", "[map][retainer][roster][fake][retainer-roster]")
{
    // 0 is the Normal package, 99 the crystals-and-gil package that holds gil, 7 the Bazaar.
    const int heldPackage = GENERATE(0, 99, 7);

    ScopedFakeDatabase fake;
    EnqueueReleaseLocks(fake);
    EnqueueReleasePackages(fake, heldPackage);
    fake.db.enqueueUpdate(0); // ROLLBACK

    const RetainerReleaseResult result = ReleaseRetainer(kCharacterId, kRetainerId);
    CHECK(result.error == RetainerReleaseError::NotEmpty);
    CHECK(result.resultCode == RetainerRosterResultCode::NotSaved);
    CHECK_FALSE(result.Saved());
    CHECK_FALSE(HasWrite(fake));
    CHECK(CountCalls(fake, "COMMIT") == 0);
    CHECK(CountCalls(fake, "ROLLBACK") == 1);
}

TEST_CASE("an empty retainer is released by deleting its rows in one transaction", "[map][retainer][roster][fake][retainer-roster]")
{
    ScopedFakeDatabase fake;
    EnqueueReleaseLocks(fake);
    EnqueueReleasePackages(fake);
    EnqueueReleaseDeletes(fake);
    fake.db.enqueueUpdate(0); // COMMIT

    const RetainerReleaseResult result = ReleaseRetainer(kCharacterId, kRetainerId);
    REQUIRE(result.Saved());
    CHECK(result.resultCode == RetainerRosterResultCode::Saved);

    REQUIRE(fake.db.calls.size() == 12);
    CHECK(fake.db.calls[0].query == "START TRANSACTION");
    CHECK(fake.db.calls[1].query == kLockCharacterRowSql);
    CHECK(StartsWith(fake.db.calls[2].query, "SELECT retainer_id FROM chara_retainers"));
    CHECK(ParamAs<std::uint32_t>(fake.db.calls[2].params[0]) == kCharacterId);
    CHECK(ParamAs<std::uint32_t>(fake.db.calls[2].params[1]) == kRetainerId);
    CHECK(fake.db.calls[3].query == kLockRetainerRowSql);
    CHECK(StartsWith(fake.db.calls[4].query, "SELECT character_id FROM chara_retainers"));
    for (std::size_t index = 0; index < kRetainerLoadedItemPackages.size(); ++index)
    {
        CHECK(fake.db.calls[5 + index].query == kGetRetainerPackageImageSql);
        CHECK(ParamAs<std::uint32_t>(fake.db.calls[5 + index].params[0]) == kRetainerId);
        CHECK(ParamAs<std::uint16_t>(fake.db.calls[5 + index].params[1]) == kRetainerLoadedItemPackages[index]);
    }
    CHECK(StartsWith(fake.db.calls[8].query, "DELETE FROM chara_retainers"));
    CHECK(StartsWith(fake.db.calls[9].query, "DELETE FROM retainer_inventory"));
    CHECK(StartsWith(fake.db.calls[10].query, "DELETE FROM retainers"));
    CHECK(ParamAs<std::uint32_t>(fake.db.calls[10].params[0]) == kRetainerId);
    CHECK(fake.db.calls[11].query == "COMMIT");
    CHECK(CountCalls(fake, "INSERT") + CountCalls(fake, "UPDATE") == 0);
}

TEST_CASE("releasing a shared retainer removes only the caller's link", "[map][retainer][roster][fake][retainer-roster]")
{
    ScopedFakeDatabase fake;
    EnqueueReleaseLocks(fake, true);
    EnqueueReleasePackages(fake);
    EnqueueReleaseDeletes(fake, true);
    fake.db.enqueueUpdate(0); // COMMIT

    const RetainerReleaseResult result = ReleaseRetainer(kCharacterId, kRetainerId);
    REQUIRE(result.Saved());
    REQUIRE(fake.db.calls.size() == 10);
    CHECK(StartsWith(fake.db.calls[8].query, "DELETE FROM chara_retainers"));
    CHECK(ParamAs<std::uint32_t>(fake.db.calls[8].params[0]) == kCharacterId);
    CHECK(fake.db.calls[9].query == "COMMIT");
    CHECK(CountCalls(fake, "DELETE FROM retainers") == 0);
    CHECK(CountCalls(fake, "DELETE FROM retainer_inventory") == 0);
}

TEST_CASE("only the owner can release a retainer", "[map][retainer][roster][fake][retainer-roster]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0); // START TRANSACTION
    fake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(kCharacterId) } });
    fake.db.enqueueSelect({ "retainer_id" }, {}); // no chara_retainers row for this character
    fake.db.enqueueUpdate(0);                     // ROLLBACK

    const RetainerReleaseResult result = ReleaseRetainer(kCharacterId, kRetainerId);
    CHECK(result.error == RetainerReleaseError::NotOwned);
    CHECK(result.resultCode == RetainerRosterResultCode::NotSaved);
    CHECK_FALSE(HasWrite(fake));
    CHECK(CountCalls(fake, "COMMIT") == 0);
}

TEST_CASE("release rejects ids of zero without a transaction", "[map][retainer][roster][fake][retainer-roster]")
{
    ScopedFakeDatabase fake;
    CHECK(ReleaseRetainer(0, kRetainerId).error == RetainerReleaseError::InvalidRequest);
    CHECK(ReleaseRetainer(kCharacterId, 0).error == RetainerReleaseError::InvalidRequest);
    CHECK(fake.db.calls.empty());
}

TEST_CASE("a database failure during release is not saved", "[map][retainer][roster][fake][retainer-roster]")
{
    ScopedFakeDatabase fake;
    EnqueueReleaseLocks(fake);
    EnqueueReleasePackages(fake);
    fake.db.enqueueUpdate(1);     // chara_retainers
    fake.db.enqueueUpdate(0);     // retainer_inventory
    fake.db.enqueueFailure(1213); // retainers
    fake.db.enqueueUpdate(0);     // ROLLBACK

    const RetainerReleaseResult result = ReleaseRetainer(kCharacterId, kRetainerId);
    CHECK(result.error == RetainerReleaseError::RepositoryFailed);
    CHECK(result.resultCode == RetainerRosterResultCode::NotSaved);
    CHECK(CountCalls(fake, "COMMIT") == 0);
    CHECK(CountCalls(fake, "ROLLBACK") == 1);
    REQUIRE(fake.db.calls.size() == 12);
    CHECK(StartsWith(fake.db.calls[8].query, "DELETE FROM chara_retainers"));
    CHECK(StartsWith(fake.db.calls[9].query, "DELETE FROM retainer_inventory"));
    CHECK(StartsWith(fake.db.calls[10].query, "DELETE FROM retainers"));
    CHECK(ParamAs<std::uint32_t>(fake.db.calls[10].params[0]) == kRetainerId);
    CHECK(fake.db.calls[11].query == "ROLLBACK");
}

TEST_CASE("a lost save reply on release is unknown", "[map][retainer][roster][fake][retainer-roster]")
{
    ScopedFakeDatabase fake;
    EnqueueReleaseLocks(fake);
    EnqueueReleasePackages(fake);
    EnqueueReleaseDeletes(fake);
    fake.db.enqueueFailure(2013); // COMMIT: the reply is lost
    fake.db.enqueueUpdate(0);     // ROLLBACK

    const RetainerReleaseResult result = ReleaseRetainer(kCharacterId, kRetainerId);
    CHECK(result.resultCode == RetainerRosterResultCode::Unknown);
    CHECK_FALSE(result.Saved());
    CHECK(result.error == RetainerReleaseError::RepositoryFailed);
}

TEST_CASE("the player handle hires and releases through the native roster", "[map][retainer][roster][lua][fake][retainer-roster]")
{
    using Value = bahamut::lua::LuaHandleValue;

    auto session          = bahamut::test::map_lua_runtime::MakeSession();
    session.character->id = kCharacterId;
    const auto call       = [&](const char* method, std::vector<Value> arguments)
    {
        MapLuaDispatchContext context{ session, session.zoneId, 1, 0, {}, {}, {}, {}, std::nullopt };
        MapLuaHandleResolver  resolver(std::move(context));
        auto                  result = resolver.CallEntityMethod(bahamut::lua::LuaEntityKey{ kCharacterId }, method, arguments);
        REQUIRE(result.has_value());
        REQUIRE(result->AsTable() != nullptr);
        return *result->AsTable();
    };
    const auto text = [](const bahamut::lua::LuaHandleTable& table, const char* field)
    {
        return std::get<std::string>(table.fields.at(field).value);
    };
    const auto flag = [](const bahamut::lua::LuaHandleTable& table, const char* field)
    {
        return std::get<bool>(table.fields.at(field).value);
    };

    SECTION("a saved hire reports the new retainer")
    {
        ScopedFakeDatabase fake;
        EnqueueHireWrites(fake);
        fake.db.enqueueUpdate(0); // COMMIT
        const auto hired = call("hireRetainer", { Value(static_cast<double>(kRetainerManagerLimsa)), Value(static_cast<double>(kLimsaCandidate)), Value("Mira") });
        CHECK(flag(hired, "applied"));
        CHECK(text(hired, "outcome") == "saved");
        CHECK(std::get<double>(hired.fields.at("retainerId").value) == static_cast<double>(kRetainerId));
        CHECK(CountCalls(fake, "INSERT") == 2);
    }

    SECTION("the advisory hire check refuses only at the cap and fails open")
    {
        const auto can = [&](std::vector<Value> arguments)
        {
            MapLuaDispatchContext context{ session, session.zoneId, 1, 0, {}, {}, {}, {}, std::nullopt };
            MapLuaHandleResolver  resolver(std::move(context));
            return resolver.CallEntityMethod(bahamut::lua::LuaEntityKey{ kCharacterId }, "canHireRetainer", arguments);
        };
        const auto answer = [&]()
        {
            const auto result = can({});
            REQUIRE(result.has_value());
            return std::get<bool>(result->value);
        };

        ScopedFakeDatabase fake;
        fake.db.enqueueSelect({ "total" }, { Row{ static_cast<std::int64_t>(kMaxRetainersPerCharacter) } });
        CHECK_FALSE(answer());
        fake.db.enqueueSelect({ "total" }, { Row{ std::int64_t{ 1 } } });
        CHECK(answer());
        fake.db.enqueueFailure(2013);
        CHECK(answer());
        CHECK(CountCalls(fake, "SELECT COUNT(*)") == 3);
        CHECK_FALSE(HasWrite(fake));

        // Any argument is an invalid request and never reads the database.
        const auto invalid = can({ Value(1.0) });
        CHECK((!invalid.has_value() || invalid->IsNil()));
        CHECK(fake.db.calls.size() == 3);
    }

    SECTION("a refused hire reports its reason and writes nothing")
    {
        ScopedFakeDatabase fake;
        const auto         hired = call("hireRetainer", { Value(static_cast<double>(kRetainerManagerLimsa)), Value(static_cast<double>(kLimsaCandidate)), Value("Mira7") });
        CHECK_FALSE(flag(hired, "applied"));
        CHECK(text(hired, "error") == "invalid_name");
        CHECK(text(hired, "outcome") == "not_saved");
        CHECK(fake.db.calls.empty());
    }

    SECTION("a hire with a cancelled name widget result is an invalid request")
    {
        ScopedFakeDatabase fake;
        const auto         hired = call("hireRetainer", { Value(static_cast<double>(kRetainerManagerLimsa)), Value(static_cast<double>(kLimsaCandidate)), Value(-3.0) });
        CHECK_FALSE(flag(hired, "applied"));
        CHECK(text(hired, "error") == "invalid_request");
        CHECK(fake.db.calls.empty());
    }

    SECTION("a release without a summoned retainer writes nothing")
    {
        ScopedFakeDatabase fake;
        const auto         released = call("releaseRetainer", {});
        CHECK_FALSE(flag(released, "applied"));
        CHECK(text(released, "error") == "not_summoned");
        CHECK(fake.db.calls.empty());
    }

    SECTION("bazaar modeling is read and saved for the summoned retainer only")
    {
        const auto invoke = [&](const char* method, std::vector<Value> arguments)
        {
            MapLuaDispatchContext context{ session, session.zoneId, 1, 0, {}, {}, {}, {}, std::nullopt };
            MapLuaHandleResolver  resolver(std::move(context));
            return resolver.CallEntityMethod(bahamut::lua::LuaEntityKey{ kCharacterId }, method, arguments);
        };

        ScopedFakeDatabase fake;
        const auto         unsummoned = invoke("getRetainerBazaarModeling", {});
        CHECK((!unsummoned.has_value() || unsummoned->IsNil()));
        CHECK(fake.db.calls.empty());

        RetainerMeetingRetainerState summoned;
        summoned.retainerId            = kRetainerId;
        session.currentSpawnedRetainer = summoned;

        fake.db.enqueueSelect({ "bazaar_modeling" }, { Row{ std::int64_t{ 1 } } });
        const auto stored = invoke("getRetainerBazaarModeling", {});
        REQUIRE(stored.has_value());
        CHECK(std::get<double>(stored->value) == 1.0);

        fake.db.enqueueUpdate(1);
        const auto saved = invoke("setRetainerBazaarModeling", { Value(0.0) });
        REQUIRE(saved.has_value());
        CHECK(std::get<bool>(saved->value));
        REQUIRE(fake.db.calls.size() == 2);
        CHECK(ParamAs<std::uint32_t>(fake.db.calls[1].params[0]) == 0U);
        CHECK(ParamAs<std::uint32_t>(fake.db.calls[1].params[1]) == kRetainerId);
        CHECK(ParamAs<std::uint32_t>(fake.db.calls[1].params[2]) == kCharacterId);

        const auto rejected = invoke("setRetainerBazaarModeling", { Value(2.0) });
        REQUIRE(rejected.has_value());
        CHECK_FALSE(std::get<bool>(rejected->value));
        CHECK(fake.db.calls.size() == 2);
    }

    SECTION("a release removes the summoned retainer")
    {
        RetainerMeetingRetainerState summoned;
        summoned.retainerId            = kRetainerId;
        session.currentSpawnedRetainer = summoned;

        ScopedFakeDatabase fake;
        EnqueueReleaseLocks(fake);
        EnqueueReleasePackages(fake);
        EnqueueReleaseDeletes(fake);
        fake.db.enqueueUpdate(0); // COMMIT
        const auto released = call("releaseRetainer", {});
        CHECK(flag(released, "applied"));
        CHECK(text(released, "outcome") == "saved");
        CHECK(ParamAs<std::uint32_t>(fake.db.calls[10].params[0]) == kRetainerId);
    }
}

namespace
{

constexpr std::uint64_t kDbItemId = 0x7A00000001ULL;

const std::vector<std::string> kDbRetainerNames = { "RosterDbAlpha", "RosterDbBeta", "RosterDbGamma" };

template <typename... Args>
bool Exec(const std::string& query, Args&&... args)
{
    return static_cast<bool>(bahamut::db::PreparedStmt(query, std::forward<Args>(args)...));
}

std::uint64_t Count(const std::string& query, std::uint32_t id)
{
    auto rows = bahamut::db::PreparedStmt(query, id);
    return rows && rows->Next() ? rows->Get<std::uint64_t>("total") : 9999;
}

CharacterCore SeedOwner(std::string name)
{
    CharacterCore seed;
    seed.name                      = std::move(name);
    seed.currentZoneId             = 23001U;
    seed.tribe                     = 1U;
    seed.parameters.mainSkill      = bahamut::ClassId::Thm;
    seed.parameters.mainSkillLevel = seed.classLevels.thm = 25U;
    return seed;
}

// Removes the rows these database cases create, by their fixed names and item id.
void CleanDbRoster()
{
    for (const std::string& name : kDbRetainerNames)
    {
        Exec("DELETE FROM retainer_inventory WHERE retainer_id IN (SELECT id FROM retainers WHERE name = ?)", name);
        Exec("DELETE FROM chara_retainers WHERE retainer_id IN (SELECT id FROM retainers WHERE name = ?)", name);
        Exec("DELETE FROM retainers WHERE name = ?", name);
    }
    Exec("DELETE FROM item_instances WHERE id = ?", kDbItemId);
}

struct DbRosterCleanup
{
    DbRosterCleanup()
    {
        CleanDbRoster();
    }

    ~DbRosterCleanup()
    {
        CleanDbRoster();
    }
};

} // namespace

TEST_CASE("hire and release run against the real tables", "[map][retainer][roster][database][retainer-roster]")
{
    DbRosterCleanup cleanup;

    auto owner = bahamut::test::TestChar::Create(SeedOwner("Roster Owner"));
    auto other = bahamut::test::TestChar::Create(SeedOwner("Roster Other"));
    REQUIRE(owner.Error().empty());
    REQUIRE(other.Error().empty());

    const auto hire = [](std::uint32_t characterId, std::string name, std::uint32_t manager = kRetainerManagerUldah, std::uint32_t candidate = 3002140U)
    {
        return HireRetainer({ characterId, manager, candidate, std::move(name) });
    };

    const RetainerHireResult first = hire(owner.CharacterId(), " RosterDbAlpha ");
    REQUIRE(first.Saved());
    CHECK(first.name == "RosterDbAlpha");
    CHECK(Count("SELECT COUNT(*) AS total FROM chara_retainers WHERE character_id = ?", owner.CharacterId()) == 1);
    {
        auto row = bahamut::db::PreparedStmt("SELECT name, actor_class_id, place_name, level, cd_id_offset, conditions FROM retainers WHERE id = ?", first.retainerId);
        REQUIRE((row && row->Next()));
        CHECK(row->Get<std::string>("name") == "RosterDbAlpha");
        CHECK(row->Get<std::uint32_t>("actor_class_id") == 3002140U);
        CHECK(row->Get<std::uint32_t>("place_name") == 175U);
        CHECK(row->Get<std::uint32_t>("level") == 1U);
    }

    SECTION("a name held by another character is refused whatever its case")
    {
        const RetainerHireResult taken = hire(other.CharacterId(), "rosterdbALPHA");
        CHECK(taken.error == RetainerHireError::NameTaken);
        CHECK(Count("SELECT COUNT(*) AS total FROM chara_retainers WHERE character_id = ?", other.CharacterId()) == 0);
    }

    SECTION("a third retainer is refused and writes nothing")
    {
        REQUIRE(hire(owner.CharacterId(), "RosterDbBeta").Saved());
        const RetainerHireResult third = hire(owner.CharacterId(), "RosterDbGamma");
        CHECK(third.error == RetainerHireError::LimitReached);
        CHECK(Count("SELECT COUNT(*) AS total FROM chara_retainers WHERE character_id = ?", owner.CharacterId()) == 2);
        CHECK(Count("SELECT COUNT(*) AS total FROM retainers WHERE id > ? AND name = 'RosterDbGamma'", first.retainerId) == 0);
    }

    SECTION("release is refused while an item is stored and removes every row once empty")
    {
        REQUIRE(Exec("INSERT INTO item_instances (id, item_id, quantity, quality) VALUES (?, 1000001, 5, 1)", kDbItemId));
        REQUIRE(Exec("INSERT INTO retainer_inventory (retainer_id, item_instance_id, item_package, slot) VALUES (?, ?, 99, 0)", first.retainerId, kDbItemId));

        const RetainerReleaseResult refused = ReleaseRetainer(owner.CharacterId(), first.retainerId);
        CHECK(refused.error == RetainerReleaseError::NotEmpty);
        CHECK(Count("SELECT COUNT(*) AS total FROM retainers WHERE id = ?", first.retainerId) == 1);
        CHECK(Count("SELECT COUNT(*) AS total FROM chara_retainers WHERE retainer_id = ?", first.retainerId) == 1);

        const RetainerReleaseResult stranger = ReleaseRetainer(other.CharacterId(), first.retainerId);
        CHECK(stranger.error == RetainerReleaseError::NotOwned);

        REQUIRE(Exec("DELETE FROM retainer_inventory WHERE retainer_id = ?", first.retainerId));
        const RetainerReleaseResult released = ReleaseRetainer(owner.CharacterId(), first.retainerId);
        REQUIRE(released.Saved());
        CHECK(Count("SELECT COUNT(*) AS total FROM retainers WHERE id = ?", first.retainerId) == 0);
        CHECK(Count("SELECT COUNT(*) AS total FROM chara_retainers WHERE retainer_id = ?", first.retainerId) == 0);
        CHECK(Count("SELECT COUNT(*) AS total FROM retainer_inventory WHERE retainer_id = ?", first.retainerId) == 0);

        // The freed name can be hired again.
        CHECK(hire(other.CharacterId(), "RosterDbAlpha").Saved());
    }

    SECTION("a shared retainer survives until its last owner releases it")
    {
        REQUIRE(Exec("INSERT INTO chara_retainers (character_id, retainer_id, rename_required) VALUES (?, ?, 0)", other.CharacterId(), first.retainerId));

        REQUIRE(ReleaseRetainer(owner.CharacterId(), first.retainerId).Saved());
        CHECK(Count("SELECT COUNT(*) AS total FROM retainers WHERE id = ?", first.retainerId) == 1);
        CHECK(Count("SELECT COUNT(*) AS total FROM chara_retainers WHERE character_id = ?", owner.CharacterId()) == 0);
        CHECK(Count("SELECT COUNT(*) AS total FROM chara_retainers WHERE character_id = ?", other.CharacterId()) == 1);

        REQUIRE(ReleaseRetainer(other.CharacterId(), first.retainerId).Saved());
        CHECK(Count("SELECT COUNT(*) AS total FROM retainers WHERE id = ?", first.retainerId) == 0);
        CHECK(Count("SELECT COUNT(*) AS total FROM chara_retainers WHERE retainer_id = ?", first.retainerId) == 0);
    }
}

namespace
{

using bahamut::test::map_lua_runtime::LuaRuntimeNumber;

MapLuaRuntimeActionArgument Text(std::string value)
{
    MapLuaRuntimeActionArgument argument;
    argument.type        = MapLuaRuntimeActionArgumentType::String;
    argument.stringValue = std::move(value);
    return argument;
}

bool HasAction(const MapLuaRuntimeStatus& status, MapLuaRuntimeActionKind kind)
{
    return std::any_of(status.runtimeActions.begin(), status.runtimeActions.end(), [&](const auto& action)
                       {
                           return action.kind == kind;
                       });
}

bool HasClientCall(const MapLuaRuntimeStatus& status, std::string_view name)
{
    return std::any_of(status.runtimeActions.begin(), status.runtimeActions.end(), [&](const auto& action)
                       {
                           return action.kind == MapLuaRuntimeActionKind::RunEventFunction && action.eventFunctionName == name;
                       });
}

// Runs one production actor template through the real Lua host, sol2
// coroutines and the player handle resolver, answering each client prompt.
class ProductionScript
{
public:
    ProductionScript(std::uint32_t classId, std::string classPath, std::string className)
    : host_(bahamut::test::map_lua_runtime::ProjectScriptsRoot())
    , actor_{ MakeNpcActorId(23001, 7), className, classId, std::move(classPath), className }
    , runtime_(host_, std::vector<MapLuaStaticActorEntry>{}, std::vector<MapLuaStaticActorEntry>{ actor_ })
    , session_(bahamut::test::map_lua_runtime::MakeSession())
    {
        session_.character->id = kCharacterId;
    }

    ~ProductionScript()
    {
        if (last_.eventCoroutineId != 0)
        {
            runtime_.ReleaseCoroutine(last_.eventCoroutineId);
        }
    }

    ProductionScript(const ProductionScript&)            = delete;
    ProductionScript& operator=(const ProductionScript&) = delete;

    MapSession& Session()
    {
        return session_;
    }

    const MapLuaRuntimeStatus& Start()
    {
        session_.currentEventOwner = actor_.actorId;
        session_.currentEventType  = 0;
        session_.currentEventName  = "talkDefault";
        last_                      = runtime_.CallEventStartedHook(session_, 23001, "sea0Field01");
        return last_;
    }

    const MapLuaRuntimeStatus& Answer(MapLuaRuntimeActionArgument value)
    {
        const std::array<MapLuaRuntimeActionArgument, 1> arguments = { std::move(value) };
        last_                                                      = runtime_.ResumeEventCoroutine(session_, 23001, "sea0Field01", last_.eventCoroutineId, arguments);
        return last_;
    }

private:
    bahamut::lua::LuaHost  host_;
    MapLuaStaticActorEntry actor_;
    LuaHostMapRuntime      runtime_;
    MapSession             session_;
    MapLuaRuntimeStatus    last_;
};

// Walks the manager dialog down the random-candidate path.
class HireDialog
{
public:
    // Queues the first-talk retainer count the next Start() reads; below the cap by default.
    HireDialog(ScopedFakeDatabase& fake, std::uint32_t managerClass, std::int64_t heldRetainers = 1)
    : script_(managerClass, "chara/npc/populace/PopulaceRetainerManager", "PopulaceRetainerManager")
    {
        fake.db.enqueueSelect({ "total" }, { Row{ heldRetainers } });
    }

    void ToTypedName()
    {
        const MapLuaRuntimeStatus& started = script_.Start();
        INFO(started.message << " executed=" << started.executed << " script=" << started.scriptPath);
        REQUIRE(started.Succeeded());
        INFO(started.message << " executed=" << started.executed << " script=" << started.scriptPath);
        REQUIRE(HasClientCall(started, "newEventTalkStep1"));
        REQUIRE(HasClientCall(script_.Answer(LuaRuntimeNumber(1.0)), "eventTalkStep2"));
        REQUIRE(HasClientCall(script_.Answer(LuaRuntimeNumber(0.0)), "eventTalkStep4"));
    }

    void ToFinalPrompt(MapLuaRuntimeActionArgument name)
    {
        ToTypedName();
        const MapLuaRuntimeStatus& named = script_.Answer(std::move(name));
        REQUIRE(named.Succeeded());
        REQUIRE(HasClientCall(named, "eventTalkStepFinalAnswer"));
    }

    ProductionScript& Script()
    {
        return script_;
    }

private:
    ProductionScript script_;
};

} // namespace

TEST_CASE("the production manager script hires through the native roster", "[map][retainer][roster][lua][sol2][fake][retainer-roster]")
{
    SECTION("a confirmed hire saves, finishes the dialog and refreshes the world roster")
    {
        ScopedFakeDatabase fake;
        HireDialog         dialog(fake, kRetainerManagerUldah);
        dialog.ToFinalPrompt(Text("Mira"));
        EnqueueHireWrites(fake);
        fake.db.enqueueUpdate(0); // COMMIT

        const MapLuaRuntimeStatus& finished = dialog.Script().Answer(LuaRuntimeNumber(1.0));
        REQUIRE(finished.Succeeded());
        CHECK(HasClientCall(finished, "eventTalkStepFinish"));
        CHECK_FALSE(HasClientCall(finished, "eventTalkStepBreak"));
        CHECK(HasAction(finished, MapLuaRuntimeActionKind::RefreshRetainerRoster));
        CHECK(HasAction(dialog.Script().Answer(LuaRuntimeNumber(0.0)), MapLuaRuntimeActionKind::EndEvent));
        REQUIRE(CountCalls(fake, "INSERT INTO retainers") == 1);
        const auto inserted = std::find_if(fake.db.calls.begin(), fake.db.calls.end(), [](const auto& call)
                                           {
                                               return StartsWith(call.query, "INSERT INTO retainers");
                                           });
        CHECK(ParamAs<std::string>(inserted->params[0]) == "Mira");
        CHECK(ParamAs<std::uint32_t>(inserted->params[1]) >= 3002101U);
        CHECK(ParamAs<std::uint32_t>(inserted->params[1]) <= 3002175U);
    }

    SECTION("a refused hire shows the break step and refreshes nothing")
    {
        ScopedFakeDatabase fake;
        HireDialog         dialog(fake, kRetainerManagerLimsa);
        dialog.ToFinalPrompt(Text("Mira"));
        EnqueueHireChecks(fake, static_cast<std::int64_t>(kMaxRetainersPerCharacter));
        fake.db.enqueueUpdate(0); // ROLLBACK

        const MapLuaRuntimeStatus& finished = dialog.Script().Answer(LuaRuntimeNumber(1.0));
        REQUIRE(finished.Succeeded());
        CHECK(HasClientCall(finished, "eventTalkStepBreak"));
        CHECK_FALSE(HasClientCall(finished, "eventTalkStepFinish"));
        CHECK_FALSE(HasAction(finished, MapLuaRuntimeActionKind::RefreshRetainerRoster));
        CHECK_FALSE(HasWrite(fake));
    }

    SECTION("a manager spoken to at the cap refuses before the dialog opens")
    {
        ScopedFakeDatabase fake;
        HireDialog         dialog(fake, kRetainerManagerLimsa, static_cast<std::int64_t>(kMaxRetainersPerCharacter));

        const MapLuaRuntimeStatus& started = dialog.Script().Start();
        INFO(started.message << " executed=" << started.executed << " script=" << started.scriptPath);
        REQUIRE(started.Succeeded());
        CHECK(HasClientCall(started, "eventTalkStepError"));
        CHECK_FALSE(HasClientCall(started, "newEventTalkStep1"));

        const MapLuaRuntimeStatus& ended = dialog.Script().Answer(LuaRuntimeNumber(0.0));
        REQUIRE(ended.Succeeded());
        CHECK(HasAction(ended, MapLuaRuntimeActionKind::EndEvent));
        CHECK_FALSE(HasClientCall(ended, "newEventTalkStep1"));
        CHECK(CountCalls(fake, "SELECT COUNT(*)") == 1);
        CHECK(fake.db.calls.size() == 1);
        CHECK_FALSE(HasWrite(fake));
    }

    SECTION("an unknown hire shows the break step and sends no roster refresh")
    {
        ScopedFakeDatabase fake;
        HireDialog         dialog(fake, kRetainerManagerGridania);
        dialog.ToFinalPrompt(Text("Mira"));
        EnqueueHireWrites(fake);
        fake.db.enqueueFailure(2013); // COMMIT: the reply is lost
        fake.db.enqueueUpdate(0);     // ROLLBACK

        const MapLuaRuntimeStatus& finished = dialog.Script().Answer(LuaRuntimeNumber(1.0));
        REQUIRE(finished.Succeeded());
        CHECK(HasClientCall(finished, "eventTalkStepBreak"));
        CHECK_FALSE(HasClientCall(finished, "eventTalkStepFinish"));
        CHECK_FALSE(HasAction(finished, MapLuaRuntimeActionKind::RefreshRetainerRoster));
    }

    SECTION("cancelling the name widget or the final prompt writes nothing")
    {
        ScopedFakeDatabase fake;
        {
            HireDialog cancelled(fake, kRetainerManagerLimsa);
            cancelled.ToTypedName();
            const MapLuaRuntimeStatus& broken = cancelled.Script().Answer(LuaRuntimeNumber(-3.0));
            CHECK(HasClientCall(broken, "eventTalkStepBreak"));
        }
        {
            HireDialog declined(fake, kRetainerManagerLimsa);
            declined.ToFinalPrompt(Text("Mira"));
            const MapLuaRuntimeStatus& ended = declined.Script().Answer(LuaRuntimeNumber(2.0));
            CHECK(HasAction(ended, MapLuaRuntimeActionKind::EndEvent));
            CHECK_FALSE(HasAction(ended, MapLuaRuntimeActionKind::RefreshRetainerRoster));
        }
        // Each first talk reads the count; nothing is written.
        CHECK(CountCalls(fake, "SELECT COUNT(*)") == 2);
        CHECK_FALSE(HasWrite(fake));
    }
}

TEST_CASE("the production retainer menu releases through the native roster", "[map][retainer][roster][lua][sol2][fake][retainer-roster]")
{
    const auto open = [](ProductionScript& script)
    {
        RetainerMeetingRetainerState summoned;
        summoned.retainerId                     = kRetainerId;
        script.Session().currentSpawnedRetainer = summoned;
        const MapLuaRuntimeStatus& menu         = script.Start();
        INFO(menu.message);
        REQUIRE(menu.Succeeded());
        REQUIRE(HasClientCall(menu, "eventTalkRetainerMenu"));
    };
    const auto make = []()
    {
        return std::make_unique<ProductionScript>(3001101U, "chara/npc/retainer/OrdinaryRetainer", "OrdinaryRetainer");
    };

    SECTION("an empty retainer is released and despawned")
    {
        ScopedFakeDatabase fake;
        const auto         script = make();
        open(*script);
        EnqueueReleaseLocks(fake);
        EnqueueReleasePackages(fake);
        EnqueueReleaseDeletes(fake);
        fake.db.enqueueUpdate(0); // COMMIT

        const MapLuaRuntimeStatus& released = script->Answer(LuaRuntimeNumber(3.0));
        REQUIRE(released.Succeeded());
        CHECK(HasAction(released, MapLuaRuntimeActionKind::DespawnRetainer));
        CHECK(HasAction(released, MapLuaRuntimeActionKind::RefreshRetainerRoster));
        CHECK(HasAction(released, MapLuaRuntimeActionKind::EndEvent));
        CHECK(CountCalls(fake, "DELETE FROM retainers") == 1);
    }

    SECTION("a retainer holding items is kept and the menu comes back")
    {
        ScopedFakeDatabase fake;
        const auto         script = make();
        open(*script);
        EnqueueReleaseLocks(fake);
        EnqueueReleasePackages(fake, kRetainerLoadedItemPackages[0]);
        fake.db.enqueueUpdate(0); // ROLLBACK

        const MapLuaRuntimeStatus& refused = script->Answer(LuaRuntimeNumber(3.0));
        REQUIRE(refused.Succeeded());
        CHECK_FALSE(HasAction(refused, MapLuaRuntimeActionKind::DespawnRetainer));
        CHECK_FALSE(HasAction(refused, MapLuaRuntimeActionKind::RefreshRetainerRoster));
        CHECK(HasClientCall(refused, "eventTalkRetainerMenu"));
        CHECK_FALSE(HasWrite(fake));
    }

    SECTION("an unknown release keeps the retainer summoned and sends no roster refresh")
    {
        ScopedFakeDatabase fake;
        const auto         script = make();
        open(*script);
        EnqueueReleaseLocks(fake);
        EnqueueReleasePackages(fake);
        EnqueueReleaseDeletes(fake);
        fake.db.enqueueFailure(2013); // COMMIT: the reply is lost
        fake.db.enqueueUpdate(0);     // ROLLBACK

        const MapLuaRuntimeStatus& unknown = script->Answer(LuaRuntimeNumber(3.0));
        REQUIRE(unknown.Succeeded());
        CHECK_FALSE(HasAction(unknown, MapLuaRuntimeActionKind::DespawnRetainer));
        CHECK_FALSE(HasAction(unknown, MapLuaRuntimeActionKind::RefreshRetainerRoster));
        CHECK(HasClientCall(unknown, "eventTalkRetainerMenu"));
    }
}
