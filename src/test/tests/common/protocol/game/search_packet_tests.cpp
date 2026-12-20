#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "harness/packet_opcode.h"
#include "harness/payload_read.h"
#include "harness/require.h"
#include "protocol/game/c2s/0x01dc_player_search_profile.h"
#include "protocol/game/c2s/0x01dd_player_search_request.h"
#include "protocol/game/s2c/0x01d7_item_search_results_begin.h"
#include "protocol/game/s2c/0x01d8_item_search_results_body.h"
#include "protocol/game/s2c/0x01d9_item_search_results_end.h"
#include "protocol/game/s2c/0x01da_retainer_result_end.h"
#include "protocol/game/s2c/0x01db_retainer_result_body.h"
#include "protocol/game/s2c/0x01dc_retainer_result_update.h"
#include "protocol/game/s2c/0x01dd_retainer_search_history.h"
#include "protocol/game/s2c/0x01df_player_search_info_result.h"
#include "protocol/game/s2c/0x01e0_player_search_comment_result.h"
#include "protocol/game/s2c/0x01e1_item_search_close.h"
#include "protocol/opcodes.h"
#include "protocol/packet_route.h"
#include "protocol/sub_packet.h"

namespace
{

bool IsZeroFilled(const bahamut::protocol::SubPacket& packet)
{
    return std::all_of(
        packet.payload.begin(),
        packet.payload.end(),
        [](std::uint8_t value)
        {
            return value == 0;
        });
}

bool PayloadMatchesString(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset,
    std::string_view                    value)
{
    if (packet.payload.size() < offset + value.size())
    {
        return false;
    }

    for (std::size_t index = 0; index < value.size(); ++index)
    {
        if (packet.payload[offset + index] != static_cast<std::uint8_t>(value[index]))
        {
            return false;
        }
    }

    return true;
}

TEST_CASE("Item search results begin packet builds its shape", "[common][search-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildItemSearchResultsBeginPacket(0x300, 0x11223344);

    BAHAMUT_REQUIRE(packet.has_value(), "item search results begin packet should build");

    BAHAMUT_REQUIRE(HasOpcode(*packet, bahamut::protocol::MapServerOpcode::ItemSearchResultsBegin), "item search results begin should preserve opcode");
    BAHAMUT_REQUIRE(packet->header.sourceId == 0x300, "item search results begin should preserve source actor");
    BAHAMUT_REQUIRE((packet->gameMessage.has_value() && packet->gameMessage->timestamp == 0x11223344), "item search results begin should preserve timestamp");
    BAHAMUT_REQUIRE(packet->header.subpacketSize == 0x28, "item search results begin should preserve subpacket size");
    BAHAMUT_REQUIRE(packet->payload.size() == bahamut::protocol::map::kItemSearchResultsBeginPayloadSize, "item search results begin should use payload size");
    BAHAMUT_REQUIRE(IsZeroFilled(*packet), "item search results begin should zero payload");
}

TEST_CASE("Item search results body packet builds its shape", "[common][search-packet]")
{
    std::array<bahamut::protocol::map::ItemSearchResult, 3> results = { { { 101, 2 },
                                                                          { 202, 4 },
                                                                          { 303, 8 } } };

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildItemSearchResultsBodyPacket(
            0x300,
            results,
            1,
            0x11223344);

    BAHAMUT_REQUIRE(packet.has_value(), "item search results body packet should build");

    BAHAMUT_REQUIRE(HasOpcode(*packet, bahamut::protocol::MapServerOpcode::ItemSearchResultsBody), "item search results body should preserve opcode");
    BAHAMUT_REQUIRE(packet->header.sourceId == 0x300, "item search results body should preserve source actor");
    BAHAMUT_REQUIRE((packet->gameMessage.has_value() && packet->gameMessage->timestamp == 0x11223344), "item search results body should preserve timestamp");
    BAHAMUT_REQUIRE(packet->header.subpacketSize == 0x228, "item search results body should preserve subpacket size");
    BAHAMUT_REQUIRE(packet->payload.size() == bahamut::protocol::map::kItemSearchResultsBodyPayloadSize, "item search results body should use payload size");
    BAHAMUT_REQUIRE(ReadUInt32At(packet->payload, bahamut::protocol::map::kItemSearchResultsBodyCountOffset) == 2, "item search results body should write chunk count");
    BAHAMUT_REQUIRE(ReadUInt32At(packet->payload, bahamut::protocol::map::kItemSearchResultsBodyItemIdsOffset) == 202, "item search results body should write first item id from offset");
    BAHAMUT_REQUIRE(ReadUInt32At(packet->payload, bahamut::protocol::map::kItemSearchResultsBodyItemIdsOffset + sizeof(std::uint32_t)) == 303, "item search results body should write second item id from offset");
    BAHAMUT_REQUIRE(ReadUInt32At(packet->payload, bahamut::protocol::map::kItemSearchResultsBodyItemCountsOffset) == 4, "item search results body should write first item count");
    BAHAMUT_REQUIRE(ReadUInt32At(packet->payload, bahamut::protocol::map::kItemSearchResultsBodyItemCountsOffset + sizeof(std::uint32_t)) == 8, "item search results body should write second item count");
    BAHAMUT_REQUIRE(ReadUInt32At(packet->payload, bahamut::protocol::map::kItemSearchResultsBodyItemIdsOffset + (2 * sizeof(std::uint32_t))) == 0, "item search results body should zero unused item id rows");
}

TEST_CASE("Item search results body packet clamps to capacity", "[common][search-packet]")
{
    std::vector<bahamut::protocol::map::ItemSearchResult> results;
    for (std::uint32_t index = 0; index < 70; ++index)
    {
        results.push_back({ 1000 + index, 2000 + index });
    }

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildItemSearchResultsBodyPacket(0x300, results, 3);

    BAHAMUT_REQUIRE(packet.has_value(), "large item search results body packet should build");

    const std::size_t lastItemIdOffset =
        bahamut::protocol::map::kItemSearchResultsBodyItemIdsOffset + ((bahamut::protocol::map::kItemSearchResultsBodyCapacity - 1) * sizeof(std::uint32_t));
    const std::size_t lastItemCountOffset =
        bahamut::protocol::map::kItemSearchResultsBodyItemCountsOffset + ((bahamut::protocol::map::kItemSearchResultsBodyCapacity - 1) * sizeof(std::uint32_t));

    BAHAMUT_REQUIRE(ReadUInt32At(packet->payload, bahamut::protocol::map::kItemSearchResultsBodyCountOffset) == bahamut::protocol::map::kItemSearchResultsBodyCapacity, "item search results body should clamp count to capacity");
    BAHAMUT_REQUIRE(ReadUInt32At(packet->payload, bahamut::protocol::map::kItemSearchResultsBodyItemIdsOffset) == 1003, "item search results body should start at requested offset");
    BAHAMUT_REQUIRE(ReadUInt32At(packet->payload, lastItemIdOffset) == 1066, "item search results body should write last clamped item id");
    BAHAMUT_REQUIRE(ReadUInt32At(packet->payload, lastItemCountOffset) == 2066, "item search results body should write last clamped item count");
}

TEST_CASE("Item search results body packet allows an empty offset", "[common][search-packet]")
{
    std::array<bahamut::protocol::map::ItemSearchResult, 1> results = { { { 101, 2 } } };

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildItemSearchResultsBodyPacket(0x300, results, 4);

    BAHAMUT_REQUIRE(packet.has_value(), "empty item search results body packet should build");

    BAHAMUT_REQUIRE(ReadUInt32At(packet->payload, bahamut::protocol::map::kItemSearchResultsBodyCountOffset) == 0, "empty item search results body should write zero count");
    BAHAMUT_REQUIRE(ReadUInt32At(packet->payload, bahamut::protocol::map::kItemSearchResultsBodyItemIdsOffset) == 0, "empty item search results body should zero item rows");
    BAHAMUT_REQUIRE(ReadUInt32At(packet->payload, bahamut::protocol::map::kItemSearchResultsBodyItemCountsOffset) == 0, "empty item search results body should zero count rows");
}

TEST_CASE("Item search results end packet builds its shape", "[common][search-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildItemSearchResultsEndPacket(0x300, 0x11223344);

    BAHAMUT_REQUIRE(packet.has_value(), "item search results end packet should build");

    BAHAMUT_REQUIRE(HasOpcode(*packet, bahamut::protocol::MapServerOpcode::ItemSearchResultsEnd), "item search results end should preserve opcode");
    BAHAMUT_REQUIRE(packet->header.sourceId == 0x300, "item search results end should preserve source actor");
    BAHAMUT_REQUIRE((packet->gameMessage.has_value() && packet->gameMessage->timestamp == 0x11223344), "item search results end should preserve timestamp");
    BAHAMUT_REQUIRE(packet->header.subpacketSize == 0x28, "item search results end should preserve subpacket size");
    BAHAMUT_REQUIRE(packet->payload.size() == bahamut::protocol::map::kItemSearchResultsEndPayloadSize, "item search results end should use payload size");
    BAHAMUT_REQUIRE(IsZeroFilled(*packet), "item search results end should zero payload");
}

TEST_CASE("Item search close packet builds its shape", "[common][search-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildItemSearchClosePacket(0x300, 0x11223344);

    BAHAMUT_REQUIRE(packet.has_value(), "item search close packet should build");

    BAHAMUT_REQUIRE(HasOpcode(*packet, bahamut::protocol::MapServerOpcode::ItemSearchClose), "item search close should preserve opcode");
    BAHAMUT_REQUIRE(packet->header.sourceId == 0x300, "item search close should preserve source actor");
    BAHAMUT_REQUIRE((packet->gameMessage.has_value() && packet->gameMessage->timestamp == 0x11223344), "item search close should preserve timestamp");
    BAHAMUT_REQUIRE(packet->header.subpacketSize == 0x28, "item search close should preserve subpacket size");
    BAHAMUT_REQUIRE(packet->payload.size() == bahamut::protocol::map::kItemSearchClosePayloadSize, "item search close should use payload size");
    BAHAMUT_REQUIRE(IsZeroFilled(*packet), "item search close should zero payload");
}

TEST_CASE("Retainer result update packet builds its shape", "[common][search-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildRetainerResultUpdatePacket(0x300, 0x11223344);

    BAHAMUT_REQUIRE(packet.has_value(), "retainer result update packet should build");

    BAHAMUT_REQUIRE(HasOpcode(*packet, bahamut::protocol::MapServerOpcode::RetainerResultUpdate), "retainer result update should preserve opcode");
    BAHAMUT_REQUIRE(packet->header.sourceId == 0x300, "retainer result update should preserve source actor");
    BAHAMUT_REQUIRE((packet->gameMessage.has_value() && packet->gameMessage->timestamp == 0x11223344), "retainer result update should preserve timestamp");
    BAHAMUT_REQUIRE(packet->header.subpacketSize == 0x28, "retainer result update should preserve subpacket size");
    BAHAMUT_REQUIRE(packet->payload.size() == bahamut::protocol::map::kRetainerResultUpdatePayloadSize, "retainer result update should use payload size");
    BAHAMUT_REQUIRE(IsZeroFilled(*packet), "retainer result update should zero payload");
}

TEST_CASE("Retainer result body packet builds its shape", "[common][search-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildRetainerResultBodyPacket(0x300, 0x11223344);

    BAHAMUT_REQUIRE(packet.has_value(), "retainer result body packet should build");

    BAHAMUT_REQUIRE(HasOpcode(*packet, bahamut::protocol::MapServerOpcode::RetainerResultBody), "retainer result body should preserve opcode");
    BAHAMUT_REQUIRE(packet->header.sourceId == 0x300, "retainer result body should preserve source actor");
    BAHAMUT_REQUIRE((packet->gameMessage.has_value() && packet->gameMessage->timestamp == 0x11223344), "retainer result body should preserve timestamp");
    BAHAMUT_REQUIRE(packet->header.subpacketSize == 0x28, "retainer result body should preserve subpacket size");
    BAHAMUT_REQUIRE(packet->payload.size() == bahamut::protocol::map::kRetainerResultBodyPayloadSize, "retainer result body should use payload size");
    BAHAMUT_REQUIRE(IsZeroFilled(*packet), "retainer result body should zero payload");
}

TEST_CASE("Retainer result end packet builds its shape", "[common][search-packet]")
{
    std::optional<bahamut::protocol::SubPacket> success =
        bahamut::protocol::map::BuildRetainerResultEndPacket(0x300, true, 0x55667788);
    std::optional<bahamut::protocol::SubPacket> failure =
        bahamut::protocol::map::BuildRetainerResultEndPacket(0x300, false);

    BAHAMUT_REQUIRE((success.has_value() && failure.has_value()), "retainer result end packets should build");

    const std::size_t flagOffset =
        bahamut::protocol::map::kRetainerResultEndSuccessOffset;

    BAHAMUT_REQUIRE(HasOpcode(*success, bahamut::protocol::MapServerOpcode::RetainerResultEnd), "retainer result end should preserve opcode");
    BAHAMUT_REQUIRE(success->header.sourceId == 0x300, "retainer result end should preserve source actor");
    BAHAMUT_REQUIRE((success->gameMessage.has_value() && success->gameMessage->timestamp == 0x55667788), "retainer result end should preserve timestamp");
    BAHAMUT_REQUIRE(success->header.subpacketSize == 0x38, "retainer result end should preserve subpacket size");
    BAHAMUT_REQUIRE(success->payload.size() == bahamut::protocol::map::kRetainerResultEndPayloadSize, "retainer result end should use payload size");
    BAHAMUT_REQUIRE(success->payload[flagOffset] == 1, "retainer result end should write true success flag");
    BAHAMUT_REQUIRE(failure->payload[flagOffset] == 0, "retainer result end should write false success flag");
    BAHAMUT_REQUIRE((success->payload[flagOffset - 1] == 0 && success->payload.back() == 0), "retainer result end should zero non-flag bytes");
}

TEST_CASE("Retainer search history packet builds its header shape", "[common][search-packet]")
{
    std::optional<bahamut::protocol::SubPacket> ended =
        bahamut::protocol::map::BuildRetainerSearchHistoryPacket(0x300, 3, true, 0x11223344);
    std::optional<bahamut::protocol::SubPacket> open =
        bahamut::protocol::map::BuildRetainerSearchHistoryPacket(0x300, 0, false);

    BAHAMUT_REQUIRE((ended.has_value() && open.has_value()), "retainer search history packets should build");

    BAHAMUT_REQUIRE(HasOpcode(*ended, bahamut::protocol::MapServerOpcode::RetainerSearchHistory), "retainer search history should preserve opcode");
    BAHAMUT_REQUIRE(ended->header.sourceId == 0x300, "retainer search history should preserve source actor");
    BAHAMUT_REQUIRE((ended->gameMessage.has_value() && ended->gameMessage->timestamp == 0x11223344), "retainer search history should preserve timestamp");
    BAHAMUT_REQUIRE(ended->header.subpacketSize == 0x120, "retainer search history should preserve subpacket size");
    BAHAMUT_REQUIRE(ended->payload.size() == bahamut::protocol::map::kRetainerSearchHistoryPayloadSize, "retainer search history should use payload size");
    BAHAMUT_REQUIRE(ReadUInt16At(ended->payload, bahamut::protocol::map::kRetainerSearchHistoryCountOffset) == 3, "retainer search history should write count");
    BAHAMUT_REQUIRE(ended->payload[bahamut::protocol::map::kRetainerSearchHistoryEndedOffset] == bahamut::protocol::map::kRetainerSearchHistoryEndedValue, "retainer search history should write ended marker");
    BAHAMUT_REQUIRE(ReadUInt16At(open->payload, bahamut::protocol::map::kRetainerSearchHistoryCountOffset) == 0, "open retainer search history should write zero count");
    BAHAMUT_REQUIRE(open->payload[bahamut::protocol::map::kRetainerSearchHistoryEndedOffset] == 0, "open retainer search history should clear ended marker");
    BAHAMUT_REQUIRE((ended->payload[bahamut::protocol::map::kRetainerSearchHistoryFirstRowOffset] == 0 && ended->payload[bahamut::protocol::map::kRetainerSearchHistoryFirstRowOffset + 1] == 0 && ended->payload[bahamut::protocol::map::kRetainerSearchHistoryFirstRowOffset + 5] == 0), "retainer search history should leave placeholder row bytes zero");
}

} // namespace

TEST_CASE("player search parses the native profile offsets", "[common][search][search-packet]")
{
    using namespace bahamut::protocol;
    std::vector<std::uint8_t> data(552, 0);
    data[8]           = 22;
    data[0x0B]        = 9;
    data[0x0E]        = 2;
    data[0x0F]        = 1;
    data[0x14]        = 'a';
    data[0x214]       = 22;
    const auto packet = MakeGameMessageSubPacket(0x01DC, 0x100, data);
    REQUIRE(packet);
    const auto parsed = map::ParsePlayerSearchProfilePacket(*packet);
    REQUIRE(parsed);
    CHECK(parsed->preferredClass == 22);
    CHECK(parsed->regionMask == 9);
    CHECK(parsed->status == 258);
    CHECK(parsed->comment == "a");
    CHECK(parsed->classes[0] == 22);
    CHECK(ClassifyMapClientPacket(*packet) == MapClientPacketKind::PlayerSearchProfile);
    std::fill(data.begin() + 0x14, data.begin() + 0x214, 'x');
    REQUIRE(MakeGameMessageSubPacket(0x01DC, 0x100, data));
    CHECK_FALSE(map::ParsePlayerSearchProfilePacket(*MakeGameMessageSubPacket(0x01DC, 0x100, data)));
}

TEST_CASE("player search parses all documented filter tags", "[common][search][search-packet]")
{
    using namespace bahamut::protocol;
    const std::vector<std::uint8_t> tags = { 7, 4, 0, 1, 22, 3, 1, 5, 1, 8, 2, 0, 6, 0xD9, 0x59, 2, 1, 50 };
    std::vector<std::uint8_t>       data(264, 0);
    data[4] = static_cast<std::uint8_t>(tags.size());
    std::copy(tags.begin(), tags.end(), data.begin() + 8);
    const auto packet = MakeGameMessageSubPacket(0x01DD, 0x100, data);
    REQUIRE(packet);
    const auto query = map::ParsePlayerSearchRequestPacket(*packet);
    REQUIRE(query);
    CHECK(query->statuses == std::vector<std::uint16_t>{ 4 });
    CHECK(query->classes == std::vector<std::uint8_t>{ 22 });
    CHECK(query->regions == std::vector<std::uint8_t>{ 1 });
    CHECK(query->grandCompanies == std::vector<std::uint8_t>{ 2 });
    CHECK(query->locations == std::vector<std::uint16_t>{ 23001 });
    CHECK(query->minimumLevel == 1);
    CHECK(query->maximumLevel == 50);
    CHECK(query->currentClassOnly);
    CHECK(ClassifyMapClientPacket(*packet) == MapClientPacketKind::PlayerSearchRequest);
    for (const auto opcode : { 0x01DE, 0x01DF })
    {
        const auto item = MakeGameMessageSubPacket(static_cast<std::uint16_t>(opcode), 0x100, data);
        REQUIRE(item);
        CHECK_FALSE(map::ParsePlayerSearchRequestPacket(*item));
        CHECK(ClassifyMapClientPacket(*item) == MapClientPacketKind::Unknown);
    }
}

TEST_CASE("player search language selector tests its own mask bit", "[common][search][search-packet]")
{
    using namespace bahamut::protocol;
    bahamut::protocol::game::support::PlayerSearchResult row;
    // Outside the selector range, so only the mask can match.
    row.clientLanguage = 0xFF;
    for (std::uint8_t bit = 0; bit < 4; ++bit)
    {
        row.regionMask = static_cast<std::uint8_t>(1U << bit);
        for (std::uint8_t selector = 0; selector < 4; ++selector)
        {
            map::PlayerSearchRequest query;
            query.regions = { selector };
            CHECK(map::MatchesPlayerSearch(query, row) == (selector == bit));
        }
    }
}

TEST_CASE("player search refuses truncated and unknown filters", "[common][search][search-packet]")
{
    using bahamut::protocol::map::ParsePlayerSearchFilters;
    CHECK_FALSE(ParsePlayerSearchFilters({}));
    std::vector<std::uint8_t> data(264, 0);
    data[4] = 1;
    data[8] = 7;
    CHECK_FALSE(ParsePlayerSearchFilters(data));
    data[4] = 2;
    data[8] = 4;
    CHECK_FALSE(ParsePlayerSearchFilters(data));
    data[4] = 0;
    data[5] = 1;
    CHECK_FALSE(ParsePlayerSearchFilters(data));
}

TEST_CASE("player search rows use the native stream header and stride", "[common][search][search-packet]")
{
    using namespace bahamut::protocol;
    std::vector<game::support::PlayerSearchResult> rows(11);
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        rows[i].name           = "Named Player";
        rows[i].preferredClass = static_cast<std::uint8_t>(i + 1);
        rows[i].regionMask     = 9;
        rows[i].grandCompany   = 2;
        rows[i].status         = 258;
        rows[i].currentZone    = 23001;
        rows[i].classLevels[0] = 22;
        rows[i].classLevels[1] = 17;
        rows[i].jobClasses[0]  = 26;
    }
    const auto packet = map::BuildPlayerSearchInfoResultPacket(0x100, 0x88776655, game::support::PlayerSearchCompletion::Begin, rows);
    REQUIRE(packet);
    REQUIRE(packet->payload.size() == 936);
    CHECK(ReadUInt32At(packet->payload, 0) == 0x88776655);
    CHECK(packet->payload[8] == 10);
    CHECK(packet->payload[10] == 1);
    CHECK(packet->payload[12] == 1);
    CHECK(packet->payload[12 + 3] == 9);
    CHECK(packet->payload[12 + 6] == 2);
    CHECK(ReadUInt16At(packet->payload, 12 + 8) == 258);
    CHECK(ReadUInt16At(packet->payload, 12 + 4) == 23001);
    CHECK(PayloadMatchesString(*packet, 12 + 12, "Named Player"));
    CHECK(packet->payload[12 + 0x2C + 1] == 17);
    CHECK(packet->payload[12 + 0x54] == 26);
    CHECK(packet->payload[12 + 9 * 92] == 10);
    CHECK(packet->payload[932] == 0);
    const auto tail = map::BuildPlayerSearchInfoResultPacket(0x100, 0x88776655, game::support::PlayerSearchCompletion::None, rows, 10);
    REQUIRE(tail);
    CHECK(tail->payload[8] == 1);
    CHECK(tail->payload[12] == 11);
}

TEST_CASE("player search comments encode big endian NUL inclusive records", "[common][search][search-packet]")
{
    using namespace bahamut::protocol;
    std::vector<game::support::PlayerSearchResult> rows(3);
    rows[1].comment   = "hello";
    rows[2].comment   = "next";
    const auto packet = map::BuildPlayerSearchCommentResultPacket(0x100, 7, game::support::PlayerSearchCompletion::Complete, rows, 1);
    REQUIRE(packet);
    REQUIRE(packet->payload.size() == 616);
    CHECK(ReadUInt32At(packet->payload, 0) == 7);
    CHECK(packet->payload[4] == 2);
    CHECK(packet->payload[6] == 2);
    CHECK(packet->payload[12] == 1);
    CHECK(packet->payload[13] == 0);
    CHECK(packet->payload[14] == 6);
    CHECK(PayloadMatchesString(*packet, 15, "hello"));
    CHECK(packet->payload[20] == 0);
    CHECK(packet->payload[21] == 2);
    CHECK(packet->payload[23] == 5);
    rows[0].comment.assign(700, 'x');
    const auto full = map::BuildPlayerSearchCommentResultPacket(0x100, 7, game::support::PlayerSearchCompletion::None, rows);
    REQUIRE(full);
    CHECK(full->payload[4] == 1);
    CHECK(full->payload[13] == 2);
    CHECK(full->payload[14] == 0x55);
    CHECK(full->payload[610] == 'x');
    CHECK(full->payload[611] == 0);
}

TEST_CASE("player search comments bound the signed count", "[common][search][search-packet]")
{
    using namespace bahamut::protocol;
    std::vector<game::support::PlayerSearchResult> rows(200);
    const auto                                     first = map::BuildPlayerSearchCommentResultPacket(0x100, 7, game::support::PlayerSearchCompletion::None, rows);
    const auto                                     last  = map::BuildPlayerSearchCommentResultPacket(0x100, 7, game::support::PlayerSearchCompletion::Complete, rows, 127);
    REQUIRE(first);
    REQUIRE(last);
    CHECK(first->payload[4] == 127);
    CHECK(first->payload[12] == 0);
    CHECK(last->payload[4] == 73);
    CHECK(last->payload[12] == 127);
    CHECK(last->payload[12 + 72 * 4] == 199);
    CHECK(last->payload[6] == 2);
}
