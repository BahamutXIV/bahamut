#include "airship.h"
#include "inventory/item_package.h"
#include "ipc_structs.h"
#include "json.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <limits>
#include <random>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace bahamut::map
{
namespace
{

bool validSchedule(const AirshipSchedule& schedule)
{
    return schedule.cycleSeconds == 300U && schedule.departureSecond == 150U &&
           schedule.boardingCutoffSecond == 135U;
}

std::uint16_t HighestClassLevel(const CharacterClassLevels& levels)
{
    return std::max({ levels.pug, levels.gla, levels.mrd, levels.arc, levels.lnc, levels.thm, levels.cnj, levels.crp, levels.bsm, levels.arm, levels.gsm, levels.ltw, levels.wvr, levels.alc, levels.cul, levels.min, levels.btn, levels.fsh });
}

} // namespace

AirshipCatalog::AirshipCatalog(
    AirshipSchedule           schedule,
    AirshipAttendantClasses   attendants,
    std::uint32_t             landingExitChoice,
    std::vector<AirshipRoute> routes,
    std::vector<AirshipExit>  exits,
    std::vector<AirshipExit>  boarding)
: schedule_(schedule)
, attendants_(attendants)
, landingExitChoice_(landingExitChoice)
, routes_(std::move(routes))
, exits_(std::move(exits))
, boarding_(std::move(boarding))
{
    std::sort(routes_.begin(), routes_.end(), [](const auto& left, const auto& right)
              {
                  return std::tie(left.attendantActorClassId, left.destinationChoice) <
                         std::tie(right.attendantActorClassId, right.destinationChoice);
              });
    std::sort(exits_.begin(), exits_.end(), [](const auto& left, const auto& right)
              {
                  return left.zoneId < right.zoneId;
              });
    std::sort(boarding_.begin(), boarding_.end(), [](const auto& left, const auto& right)
              {
                  return left.zoneId < right.zoneId;
              });
}

bool AirshipCatalog::Valid() const
{
    if (!validSchedule(schedule_) || landingExitChoice_ == 0 ||
        routes_.size() != 6 || exits_.size() != 3 || boarding_.size() != 3)
    {
        return false;
    }
    std::array classes{ attendants_.faezbroes, attendants_.lionnellais, attendants_.hida, attendants_.wineburg, attendants_.stangyth, attendants_.lunnie };
    std::sort(classes.begin(), classes.end());
    if (classes.front() == 0 || std::adjacent_find(classes.begin(), classes.end()) != classes.end())
    {
        return false;
    }
    for (std::size_t index = 0; index < exits_.size(); ++index)
    {
        const AirshipExit& exit = exits_[index];
        if (exit.zoneId == 0 || !std::isfinite(exit.position.x) ||
            !std::isfinite(exit.position.y) || !std::isfinite(exit.position.z) ||
            !std::isfinite(exit.position.rotation) ||
            (index != 0 && exits_[index - 1].zoneId == exit.zoneId))
        {
            return false;
        }
        const AirshipExit& wait = boarding_[index];
        if (wait.zoneId != exit.zoneId || !std::isfinite(wait.position.x) || !std::isfinite(wait.position.y) ||
            !std::isfinite(wait.position.z) || !std::isfinite(wait.position.rotation))
        {
            return false;
        }
    }
    const std::array entryClasses{ attendants_.faezbroes, attendants_.lionnellais, attendants_.stangyth };
    for (const std::uint32_t entryClass : entryClasses)
    {
        if (std::count_if(routes_.begin(), routes_.end(), [entryClass](const auto& route)
                          {
                              return route.attendantActorClassId == entryClass;
                          }) != 2)
        {
            return false;
        }
    }
    for (std::size_t index = 0; index < routes_.size(); ++index)
    {
        const AirshipRoute& route = routes_[index];
        if (route.destinationChoice < 1 || route.destinationChoice > 3 ||
            Exit(route.destinationZoneId) == nullptr || route.departureScene.empty() ||
            route.arrivalScene.empty() || (route.ticketItemId.has_value() && *route.ticketItemId == 0) ||
            (index != 0 && routes_[index - 1].attendantActorClassId == route.attendantActorClassId &&
             routes_[index - 1].destinationChoice == route.destinationChoice))
        {
            return false;
        }
    }
    return true;
}

const AirshipSchedule& AirshipCatalog::Schedule() const noexcept
{
    return schedule_;
}

std::span<const AirshipRoute> AirshipCatalog::Routes() const noexcept
{
    return routes_;
}

const AirshipRoute* AirshipCatalog::Route(
    const std::uint32_t attendantActorClassId,
    const std::uint8_t  destinationChoice) const
{
    const auto found = std::find_if(routes_.begin(), routes_.end(), [attendantActorClassId, destinationChoice](const AirshipRoute& route)
                                    {
                                        return route.attendantActorClassId == attendantActorClassId &&
                                               route.destinationChoice == destinationChoice;
                                    });
    return found == routes_.end() ? nullptr : &*found;
}

const AirshipExit* AirshipCatalog::Exit(const std::uint32_t zoneId) const
{
    const auto found = std::find_if(exits_.begin(), exits_.end(), [zoneId](const AirshipExit& exit)
                                    {
                                        return exit.zoneId == zoneId;
                                    });
    return found == exits_.end() ? nullptr : &*found;
}

const AirshipExit* AirshipCatalog::Boarding(const std::uint32_t zoneId) const
{
    const auto found = std::find_if(boarding_.begin(), boarding_.end(), [zoneId](const AirshipExit& wait)
                                    {
                                        return wait.zoneId == zoneId;
                                    });
    return found == boarding_.end() ? nullptr : &*found;
}

bool AirshipQuoteResult::Succeeded() const noexcept
{
    return error == AirshipQuoteError::None && quote.has_value();
}

AirshipQuoteResult MakeAirshipQuote(
    const AirshipCatalog& catalog,
    const CharacterCore&  character,
    const std::uint32_t   attendantActorClassId,
    const std::uint8_t    destinationChoice,
    const bool            routeTicketAvailable,
    const bool            requireActiveLevel50)
{
    if (!catalog.Valid())
    {
        return { AirshipQuoteError::Refused, std::nullopt };
    }
    const AirshipRoute* route = catalog.Route(attendantActorClassId, destinationChoice);
    if (route == nullptr)
    {
        return { AirshipQuoteError::Refused, std::nullopt };
    }
    const std::uint16_t highest = HighestClassLevel(character.classLevels);
    if (highest == 0 || highest > 50)
    {
        return { AirshipQuoteError::Refused, std::nullopt };
    }
    if (requireActiveLevel50 && character.parameters.mainSkillLevel < 50)
    {
        return { AirshipQuoteError::Refused, std::nullopt };
    }
    const std::uint32_t fare = highest <= 25 ? 2500U : 100U * highest;
    AirshipPayment      payment{ AirshipPaymentKind::Gil, std::nullopt, fare };
    if (routeTicketAvailable && route->ticketItemId.has_value())
    {
        payment = { AirshipPaymentKind::Ticket, route->ticketItemId, 1U };
    }
    return { AirshipQuoteError::None,
             AirshipQuote{ *route, catalog.Exit(route->destinationZoneId)->position, highest, fare, payment } };
}

std::optional<std::int64_t> NextAirshipDepartureUtcMillis(
    const AirshipSchedule& schedule,
    const std::int64_t     nowUtcMillis)
{
    if (!validSchedule(schedule))
    {
        return std::nullopt;
    }
    std::int64_t wholeSeconds = nowUtcMillis / 1000;
    if (nowUtcMillis < 0 && nowUtcMillis % 1000 != 0)
    {
        --wholeSeconds;
    }
    std::int64_t cycleSecond = wholeSeconds % schedule.cycleSeconds;
    if (cycleSecond < 0)
    {
        cycleSecond += schedule.cycleSeconds;
    }
    std::int64_t secondsUntil = static_cast<std::int64_t>(schedule.departureSecond) - cycleSecond;
    if (cycleSecond > schedule.boardingCutoffSecond)
    {
        secondsUntil += schedule.cycleSeconds;
    }
    const std::int64_t delayMillis = secondsUntil * 1000;
    if (nowUtcMillis > std::numeric_limits<std::int64_t>::max() - delayMillis)
    {
        return std::nullopt;
    }
    return nowUtcMillis + delayMillis;
}

namespace
{

using common::Json;

template <typename T>
T Unsigned(const Json& object, const char* key)
{
    const Json& value = object.at(key);
    if (!value.is_number_unsigned() || value.get<std::uint64_t>() > std::numeric_limits<T>::max())
    {
        throw std::invalid_argument("airship integer width");
    }
    return value.get<T>();
}

Json itemMetadata(const CharacterInventoryItem& item)
{
    Json modifiers = nullptr;
    if (item.modifiers)
    {
        const auto& m = *item.modifiers;
        modifiers     = { { "durability", m.durability }, { "mainQuality", m.mainQuality }, { "subQuality", m.subQuality }, { "param1", m.param1 }, { "param2", m.param2 }, { "param3", m.param3 }, { "spiritbind", m.spiritbind }, { "materia", m.materia } };
    }
    Json dealing = nullptr;
    if (item.dealing)
    {
        const auto& d = *item.dealing;
        dealing       = { { "value", d.dealingValue }, { "mode", d.dealingMode }, { "attached1", d.dealingAttached1 }, { "attached2", d.dealingAttached2 }, { "attached3", d.dealingAttached3 }, { "tag", d.dealingTag }, { "bazaarMode", d.bazaarMode } };
    }
    return { { "modifiers", modifiers }, { "dealing", dealing } };
}

template <typename T, std::size_t N>
std::array<T, N> integerArray(const Json& value)
{
    if (!value.is_array() || value.size() != N)
    {
        throw std::invalid_argument("airship array width");
    }
    std::array<T, N> result{};
    for (std::size_t i = 0; i < N; ++i)
    {
        if (!value[i].is_number_unsigned() || value[i].get<std::uint64_t>() > std::numeric_limits<T>::max())
        {
            throw std::invalid_argument("airship array integer");
        }
        result[i] = value[i].get<T>();
    }
    return result;
}

void decodeMetadata(CharacterInventoryItem& item, const Json& object)
{
    const auto& m = object.at("modifiers");
    if (!m.is_null())
    {
        if (!m.is_object() || m.size() != 8)
        {
            throw std::invalid_argument("airship modifiers shape");
        }
        CharacterItemModifiers value;
        value.durability  = Unsigned<std::uint32_t>(m, "durability");
        value.mainQuality = Unsigned<std::uint8_t>(m, "mainQuality");
        value.subQuality  = integerArray<std::uint8_t, 3>(m.at("subQuality"));
        value.param1      = Unsigned<std::uint32_t>(m, "param1");
        value.param2      = Unsigned<std::uint32_t>(m, "param2");
        value.param3      = Unsigned<std::uint32_t>(m, "param3");
        value.spiritbind  = Unsigned<std::uint16_t>(m, "spiritbind");
        value.materia     = integerArray<std::uint16_t, 5>(m.at("materia"));
        item.modifiers    = value;
    }
    const auto& d = object.at("dealing");
    if (!d.is_null())
    {
        if (!d.is_object() || d.size() != 7)
        {
            throw std::invalid_argument("airship dealing shape");
        }
        item.dealing = CharacterItemDealing{
            Unsigned<std::uint8_t>(d, "value"), Unsigned<std::uint8_t>(d, "mode"), Unsigned<std::uint32_t>(d, "attached1"), Unsigned<std::uint32_t>(d, "attached2"), Unsigned<std::uint32_t>(d, "attached3"), Unsigned<std::uint8_t>(d, "tag"), Unsigned<std::uint8_t>(d, "bazaarMode")
        };
    }
}

} // namespace

bool AirshipOperationId::Valid() const noexcept
{
    return words[0] != 0 || words[1] != 0;
}

std::string AirshipOperationId::ToString() const
{
    constexpr char digits[] = "0123456789abcdef";
    std::string    result(32, '0');
    for (std::size_t word = 0; word < 2; ++word)
    {
        for (std::size_t nibble = 0; nibble < 16; ++nibble)
        {
            result[word * 16 + nibble] = digits[(words[word] >> (60 - nibble * 4)) & 15];
        }
    }
    return result;
}

std::optional<AirshipOperationId> AirshipOperationId::Parse(std::string_view value)
{
    if (value.size() != 32 || value.find_first_not_of("0123456789abcdef") != std::string_view::npos)
    {
        return std::nullopt;
    }
    AirshipOperationId result;
    for (std::size_t i = 0; i < 2; ++i)
    {
        const auto parsed = std::from_chars(value.data() + i * 16, value.data() + (i + 1) * 16, result.words[i], 16);
        if (parsed.ec != std::errc{} || parsed.ptr != value.data() + (i + 1) * 16)
        {
            return std::nullopt;
        }
    }
    return result.Valid() ? std::optional(result) : std::nullopt;
}

AirshipOperationId NewAirshipOperationId()
{
    std::random_device random;
    AirshipOperationId result;
    do
    {
        for (auto& word : result.words)
        {
            word = (std::uint64_t(random()) << 32) | random();
        }
    } while (!result.Valid());
    return result;
}

std::optional<AirshipPlacement> PendingAirshipLanding(
    const AirshipBooking& booking, const ipc::AirshipTransferContext& context)
{
    if (!ipc::ValidAirshipTransferContext(context, booking.characterId) ||
        booking.state != AirshipFinancialState::TransferPending ||
        booking.lastOperationKind != AirshipOperationKind::PrepareTransfer ||
        context.bookingIdWord0 != booking.bookingId.words[0] ||
        context.bookingIdWord1 != booking.bookingId.words[1] ||
        context.pendingVersion != booking.version ||
        context.pendingOperationIdWord0 != booking.lastOperationId.words[0] ||
        context.pendingOperationIdWord1 != booking.lastOperationId.words[1])
    {
        return std::nullopt;
    }
    AirshipPlacement landing;
    landing.zoneId    = booking.quote.route.destinationZoneId;
    landing.position  = booking.quote.destinationExit;
    landing.spawnType = kAirshipLandingSpawnType;
    return landing;
}

bool SameAirshipQuote(const AirshipQuote& a, const AirshipQuote& b)
{
    return a.route.attendantActorClassId == b.route.attendantActorClassId &&
           a.route.destinationChoice == b.route.destinationChoice && a.route.destinationZoneId == b.route.destinationZoneId &&
           a.route.ticketItemId == b.route.ticketItemId && a.route.departureScene == b.route.departureScene &&
           a.route.arrivalScene == b.route.arrivalScene && a.destinationExit.x == b.destinationExit.x &&
           a.destinationExit.y == b.destinationExit.y && a.destinationExit.z == b.destinationExit.z &&
           a.destinationExit.rotation == b.destinationExit.rotation && a.highestClassLevel == b.highestClassLevel &&
           a.gilFare == b.gilFare && a.payment.kind == b.payment.kind &&
           a.payment.ticketItemId == b.payment.ticketItemId && a.payment.amount == b.payment.amount;
}

std::string EncodeAirshipPaymentParts(std::span<const AirshipPaymentPart> parts)
{
    Json value = Json::array();
    for (std::size_t i = 0; i < parts.size(); ++i)
    {
        const auto& p               = parts[i];
        Json        row             = itemMetadata(p.originalItem);
        row["ordinal"]              = std::uint32_t(i);
        row["packageId"]            = p.packageId;
        row["originalSlot"]         = p.originalSlot;
        row["originalServerItemId"] = p.originalItem.serverItemId;
        row["itemId"]               = p.originalItem.itemId;
        row["quality"]              = p.originalItem.quality;
        row["originalQuantity"]     = p.originalItem.quantity;
        row["chargedQuantity"]      = p.chargedQuantity;
        row["maxStack"]             = p.maxStack;
        row["isRare"]               = p.isRare;
        row["isExclusive"]          = p.isExclusive;
        value.push_back(std::move(row));
    }
    return value.dump();
}

std::optional<std::vector<AirshipPaymentPart>> DecodeAirshipPaymentParts(std::string_view text)
{
    try
    {
        const Json value    = Json::parse(text);
        const auto normal   = GetCharacterItemPackageCapacity(kCharacterItemPackageNormal);
        const auto currency = GetCharacterItemPackageCapacity(kCharacterItemPackageCurrencyCrystals);
        if (!normal || !currency || !value.is_array() || value.empty() || value.size() > std::max(*normal, *currency))
        {
            return std::nullopt;
        }
        std::vector<AirshipPaymentPart> parts;
        for (const auto& row : value)
        {
            if (!row.is_object() || row.size() != 13 || Unsigned<std::uint32_t>(row, "ordinal") != parts.size() ||
                !row.at("isRare").is_boolean() || !row.at("isExclusive").is_boolean())
            {
                return std::nullopt;
            }
            AirshipPaymentPart p;
            p.packageId                 = Unsigned<std::uint16_t>(row, "packageId");
            p.originalSlot              = Unsigned<std::uint16_t>(row, "originalSlot");
            p.originalItem.serverItemId = Unsigned<std::uint64_t>(row, "originalServerItemId");
            p.originalItem.itemId       = Unsigned<std::uint32_t>(row, "itemId");
            p.originalItem.quality      = Unsigned<std::uint8_t>(row, "quality");
            p.originalItem.quantity     = Unsigned<std::uint32_t>(row, "originalQuantity");
            p.chargedQuantity           = Unsigned<std::uint32_t>(row, "chargedQuantity");
            p.maxStack                  = Unsigned<std::uint32_t>(row, "maxStack");
            p.isRare                    = row.at("isRare").get<bool>();
            p.isExclusive               = row.at("isExclusive").get<bool>();
            decodeMetadata(p.originalItem, row);
            if (p.originalItem.serverItemId == 0 || p.originalItem.itemId == 0 || p.chargedQuantity == 0 ||
                p.chargedQuantity > p.originalItem.quantity)
            {
                return std::nullopt;
            }
            parts.push_back(std::move(p));
        }
        return parts;
    }
    catch (const std::exception&)
    {
        return std::nullopt;
    }
}

std::string EncodeAirshipRefundParts(std::span<const AirshipRefundPart> parts)
{
    Json value = Json::array();
    for (const auto& p : parts)
    {
        value.push_back({ { "ordinal", p.ordinal }, { "packageId", p.packageId }, { "serverItemId", p.serverItemId }, { "quantity", p.quantity } });
    }
    return value.dump();
}

std::optional<std::vector<AirshipRefundPart>> DecodeAirshipRefundParts(std::string_view text)
{
    try
    {
        const Json value    = Json::parse(text);
        const auto normal   = GetCharacterItemPackageCapacity(kCharacterItemPackageNormal);
        const auto currency = GetCharacterItemPackageCapacity(kCharacterItemPackageCurrencyCrystals);
        if (!normal || !currency || !value.is_array() || value.size() > std::max(*normal, *currency))
        {
            return std::nullopt;
        }
        std::vector<AirshipRefundPart> parts;
        for (const auto& row : value)
        {
            if (!row.is_object() || row.size() != 4)
            {
                return std::nullopt;
            }
            AirshipRefundPart p{ Unsigned<std::uint32_t>(row, "ordinal"), Unsigned<std::uint16_t>(row, "packageId"), Unsigned<std::uint64_t>(row, "serverItemId"), Unsigned<std::uint32_t>(row, "quantity") };
            if (p.serverItemId == 0 || p.quantity == 0)
            {
                return std::nullopt;
            }
            parts.push_back(p);
        }
        return parts;
    }
    catch (const std::exception&)
    {
        return std::nullopt;
    }
}

bool ValidAirshipBooking(const AirshipBooking& b)
{
    const auto asciiScene = [](const std::string& scene)
    {
        return std::all_of(scene.begin(), scene.end(), [](unsigned char c)
                           {
                               return c > 0 && c < 128;
                           });
    };
    if (b.characterId == 0 || !b.bookingId.Valid() || !b.lastOperationId.Valid() || b.version == 0 ||
        b.originZoneId == 0 || b.departureUtcMillis < b.bookedUtcMillis ||
        unsigned(b.state) < 1 || unsigned(b.state) > 5 || unsigned(b.lastOperationKind) < 1 || unsigned(b.lastOperationKind) > 5 ||
        b.quote.route.attendantActorClassId == 0 || b.quote.route.destinationZoneId == 0 ||
        b.quote.route.destinationChoice < 1 || b.quote.route.destinationChoice > 3 ||
        b.quote.route.departureScene.empty() || b.quote.route.departureScene.size() > 64 ||
        b.quote.route.arrivalScene.empty() || b.quote.route.arrivalScene.size() > 64 ||
        !asciiScene(b.quote.route.departureScene) || !asciiScene(b.quote.route.arrivalScene) ||
        b.quote.route.ticketItemId == 0 ||
        !std::isfinite(b.quote.destinationExit.x) || !std::isfinite(b.quote.destinationExit.y) ||
        !std::isfinite(b.quote.destinationExit.z) || !std::isfinite(b.quote.destinationExit.rotation) ||
        b.quote.highestClassLevel == 0 || b.quote.highestClassLevel > 50 || b.paymentParts.empty() ||
        (b.quote.payment.kind != AirshipPaymentKind::Gil && b.quote.payment.kind != AirshipPaymentKind::Ticket))
    {
        return false;
    }
    const bool coherent = (b.state == AirshipFinancialState::Booked && b.lastOperationKind == AirshipOperationKind::Book) ||
                          (b.state == AirshipFinancialState::TransferPending && b.lastOperationKind == AirshipOperationKind::PrepareTransfer) ||
                          (b.state == AirshipFinancialState::RefundDue && b.lastOperationKind == AirshipOperationKind::MarkRefundDue) ||
                          (b.state == AirshipFinancialState::Refunded && b.lastOperationKind == AirshipOperationKind::Refund) ||
                          (b.state == AirshipFinancialState::Arrived && b.lastOperationKind == AirshipOperationKind::MarkArrived);
    if (!coherent)
    {
        return false;
    }
    const auto fare = b.quote.highestClassLevel <= 25 ? 2500U : 100U * b.quote.highestClassLevel;
    const bool gil  = b.quote.payment.kind == AirshipPaymentKind::Gil;
    if (b.quote.gilFare != fare || (gil && (b.quote.payment.ticketItemId || b.quote.payment.amount != fare)) ||
        (!gil && (!b.quote.route.ticketItemId || b.quote.payment.ticketItemId != b.quote.route.ticketItemId || b.quote.payment.amount != 1)))
    {
        return false;
    }
    std::uint64_t              sum = 0;
    std::vector<std::uint64_t> ids;
    std::vector<std::uint16_t> slots;
    const auto                 paymentCapacity = GetCharacterItemPackageCapacity(gil ? 99 : 0);
    if (!paymentCapacity || b.paymentParts.size() > *paymentCapacity)
    {
        return false;
    }
    for (const auto& p : b.paymentParts)
    {
        const auto capacity = GetCharacterItemPackageCapacity(p.packageId);
        if (p.packageId != (gil ? 99 : 0) || p.originalItem.itemId != (gil ? kGilItemId : *b.quote.payment.ticketItemId) ||
            p.originalItem.quality != 1 || p.originalItem.serverItemId == 0 || p.chargedQuantity == 0 ||
            !capacity || p.originalSlot >= *capacity || p.chargedQuantity > p.originalItem.quantity ||
            std::find(ids.begin(), ids.end(), p.originalItem.serverItemId) != ids.end() ||
            std::find(slots.begin(), slots.end(), p.originalSlot) != slots.end())
        {
            return false;
        }
        ids.push_back(p.originalItem.serverItemId);
        slots.push_back(p.originalSlot);
        sum += p.chargedQuantity;
    }
    if (sum != b.quote.payment.amount)
    {
        return false;
    }
    if (b.state != AirshipFinancialState::Refunded)
    {
        return b.refundParts.empty();
    }
    if (b.refundParts.size() != b.paymentParts.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < b.refundParts.size(); ++i)
    {
        if (b.refundParts[i].ordinal != i || b.refundParts[i].packageId != b.paymentParts[i].packageId ||
            b.refundParts[i].serverItemId == 0 || b.refundParts[i].quantity != b.paymentParts[i].chargedQuantity)
        {
            return false;
        }
    }
    return true;
}

} // namespace bahamut::map
