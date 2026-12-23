#include "packets/support/chara_info.h"

#include "data/enums/class_name.h"
#include "data/enums/initial_town.h"
#include "data/enums/tribe.h"
#include "packets/support/wire_util.h"
#include "protocol/byte_buffer.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>
#include <span>
#include <vector>

namespace bahamut::protocol::lobby
{
namespace
{

// The 18 selectable creation classes = the real 1.x ClassJob ids in
// client-data xtx_text_skillName.csv (2=Pugilist ... 41=Fisher); the
// Cut weapon skills 5, 6, and 10 are not selectable. Tribe ids span 1 through 15.
constexpr std::array<ClassId, 18> kStarterClasses = {
    ClassId::Pug, ClassId::Gla, ClassId::Mrd, ClassId::Arc, ClassId::Lnc, ClassId::Thm, ClassId::Cnj, ClassId::Crp, ClassId::Bsm, ClassId::Arm, ClassId::Gsm, ClassId::Ltw, ClassId::Wvr, ClassId::Alc, ClassId::Cul, ClassId::Min, ClassId::Btn, ClassId::Fsh
};

bool IsStarterClass(std::uint32_t currentClass)
{
    return std::find(kStarterClasses.begin(), kStarterClasses.end(), static_cast<ClassId>(currentClass)) != kStarterClasses.end();
}

bool IsTribe(std::uint32_t tribe)
{
    return static_cast<Tribe>(tribe) >= Tribe::MidlanderMale && static_cast<Tribe>(tribe) <= Tribe::HellsguardMale;
}

bool IsInitialTown(std::uint32_t initialTown)
{
    return static_cast<InitialTown>(initialTown) >= InitialTown::LimsaLominsa && static_cast<InitialTown>(initialTown) <= InitialTown::Uldah;
}

// The character select screen rejects a guardian of 0 or a nameday outside
// these bounds, and names twelve guardians.
bool IsGuardianAndNameday(const CharaInfo& charaInfo)
{
    return charaInfo.guardian >= 1 && charaInfo.guardian <= 12 && charaInfo.birthMonth >= 1 && charaInfo.birthMonth <= 12 && charaInfo.birthDay >= 1 && charaInfo.birthDay <= 32;
}

bool IsValidDecodedCharaInfo(const CharaInfo& charaInfo)
{
    return IsTribe(charaInfo.tribe) && IsStarterClass(charaInfo.currentClass) && IsInitialTown(charaInfo.initialTown) && IsGuardianAndNameday(charaInfo);
}

std::optional<std::uint8_t> DecodeBase64Value(char character)
{
    if (character >= 'A' && character <= 'Z')
    {
        return static_cast<std::uint8_t>(character - 'A');
    }

    if (character >= 'a' && character <= 'z')
    {
        return static_cast<std::uint8_t>(character - 'a' + 26);
    }

    if (character >= '0' && character <= '9')
    {
        return static_cast<std::uint8_t>(character - '0' + 52);
    }

    if (character == '+' || character == '-')
    {
        return 62;
    }

    if (character == '/' || character == '_')
    {
        return 63;
    }

    return std::nullopt;
}

std::optional<std::vector<std::uint8_t>> DecodeUrlSafeBase64(std::string_view encoded)
{
    if (!IsAscii(encoded) || encoded.empty() || encoded.size() % 4 != 0)
    {
        return std::nullopt;
    }

    std::vector<std::uint8_t> decoded;
    decoded.reserve((encoded.size() / 4) * 3);

    bool sawPadding = false;
    for (std::size_t index = 0; index < encoded.size(); index += 4)
    {
        std::array<std::uint8_t, 4> values       = {};
        std::size_t                 paddingCount = 0;

        for (std::size_t quartetIndex = 0; quartetIndex < values.size(); ++quartetIndex)
        {
            char character = encoded[index + quartetIndex];
            if (character == '=')
            {
                ++paddingCount;
                sawPadding           = true;
                values[quartetIndex] = 0;
                continue;
            }

            if (sawPadding)
            {
                return std::nullopt;
            }

            std::optional<std::uint8_t> value = DecodeBase64Value(character);
            if (!value.has_value())
            {
                return std::nullopt;
            }

            values[quartetIndex] = *value;
        }

        if (paddingCount > 2 || (paddingCount > 0 && index + 4 != encoded.size()) || (paddingCount == 1 && encoded[index + 3] != '=') || (paddingCount == 2 && (encoded[index + 2] != '=' || encoded[index + 3] != '=')))
        {
            return std::nullopt;
        }

        std::uint32_t bits = (static_cast<std::uint32_t>(values[0]) << 18) | (static_cast<std::uint32_t>(values[1]) << 12) | (static_cast<std::uint32_t>(values[2]) << 6) | static_cast<std::uint32_t>(values[3]);

        decoded.push_back(static_cast<std::uint8_t>((bits >> 16) & 0xFF));
        if (paddingCount < 2)
        {
            decoded.push_back(static_cast<std::uint8_t>((bits >> 8) & 0xFF));
        }

        if (paddingCount == 0)
        {
            decoded.push_back(static_cast<std::uint8_t>(bits & 0xFF));
        }
    }

    return decoded;
}

std::string EncodeUrlSafeBase64(std::span<const std::uint8_t> bytes)
{
    static constexpr char kAlphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

    std::string encoded;
    encoded.reserve(((bytes.size() + 2) / 3) * 4);

    for (std::size_t index = 0; index < bytes.size(); index += 3)
    {
        std::uint32_t octet0 = bytes[index];
        std::uint32_t octet1 = index + 1 < bytes.size() ? bytes[index + 1] : 0;
        std::uint32_t octet2 = index + 2 < bytes.size() ? bytes[index + 2] : 0;
        std::uint32_t bits   = (octet0 << 16) | (octet1 << 8) | octet2;

        encoded.push_back(kAlphabet[(bits >> 18) & 0x3F]);
        encoded.push_back(kAlphabet[(bits >> 12) & 0x3F]);
        encoded.push_back(index + 1 < bytes.size() ? kAlphabet[(bits >> 6) & 0x3F] : '=');
        encoded.push_back(index + 2 < bytes.size() ? kAlphabet[bits & 0x3F] : '=');
    }

    return encoded;
}

bool AppendUInt8(std::vector<std::uint8_t>& bytes, std::uint8_t value)
{
    bytes.push_back(value);
    return true;
}

bool AppendUInt16(std::vector<std::uint8_t>& bytes, std::uint16_t value)
{
    bytes.push_back(static_cast<std::uint8_t>(value & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    return true;
}

bool AppendUInt32(std::vector<std::uint8_t>& bytes, std::uint32_t value)
{
    bytes.push_back(static_cast<std::uint8_t>(value & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((value >> 16) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((value >> 24) & 0xFF));
    return true;
}

bool AppendAsciiWithNull(std::vector<std::uint8_t>& bytes, std::string_view value)
{
    if (!IsAscii(value))
    {
        return false;
    }

    for (char character : value)
    {
        bytes.push_back(static_cast<std::uint8_t>(character));
    }

    bytes.push_back(0);
    return true;
}

std::uint32_t PackFaceInfo(const CharaInfoAppearance& appearance)
{
    return (static_cast<std::uint32_t>(appearance.characteristics) & 0x1F) | ((static_cast<std::uint32_t>(appearance.characteristicsColor) & 0x07) << 5) | ((static_cast<std::uint32_t>(appearance.faceType) & 0x3F) << 8) | ((static_cast<std::uint32_t>(appearance.ears) & 0x03) << 14) | ((static_cast<std::uint32_t>(appearance.faceMouth) & 0x03) << 16) | ((static_cast<std::uint32_t>(appearance.faceFeatures) & 0x03) << 18) | ((static_cast<std::uint32_t>(appearance.faceNose) & 0x07) << 20) | ((static_cast<std::uint32_t>(appearance.faceEyeShape) & 0x07) << 23) | ((static_cast<std::uint32_t>(appearance.faceIrisSize) & 0x01) << 26) | ((static_cast<std::uint32_t>(appearance.faceEyebrows) & 0x07) << 27);
}

std::uint32_t PackColorInfo(const CharaInfoAppearance& appearance)
{
    // Mask each 10-bit component before shifting; the client stores the
    // word raw, so an over-range value bleeds into the next field at pack
    // time and read-side masking cannot undo it.
    return (static_cast<std::uint32_t>(appearance.skinColor) & 0x3FFU) | ((static_cast<std::uint32_t>(appearance.hairColor) & 0x3FFU) << 10) | ((static_cast<std::uint32_t>(appearance.eyeColor) & 0x3FFU) << 20);
}

std::uint32_t PackHairInfo(const CharaInfoAppearance& appearance)
{
    return (static_cast<std::uint32_t>(appearance.hairHighlightColor) & 0x1FU) | ((static_cast<std::uint32_t>(appearance.hairVariation) & 0x1FU) << 5) | ((static_cast<std::uint32_t>(appearance.hairStyle) & 0x3FFFFFU) << 10);
}

bool WriteCharacterListCharaInfo(
    std::vector<std::uint8_t>&        bytes,
    std::string_view                  characterName,
    const CharaInfo&                  charaInfo,
    [[maybe_unused]] std::string_view location1,
    [[maybe_unused]] std::string_view location2)
{
    const CharaInfoAppearance& appearance = charaInfo.appearance;
    return AppendUInt32(bytes, 0x000004C0) && AppendUInt32(bytes, 0x232327EA) && AppendUInt32(bytes, static_cast<std::uint32_t>(characterName.size() + 1)) && AppendAsciiWithNull(bytes, characterName) && AppendUInt32(bytes, 0x1C) && AppendUInt32(bytes, 0x04) && AppendUInt32(bytes, GetTribeModel(static_cast<std::uint8_t>(charaInfo.tribe))) && AppendUInt32(bytes, appearance.size) && AppendUInt32(bytes, PackColorInfo(appearance)) && AppendUInt32(bytes, PackFaceInfo(appearance)) && AppendUInt32(bytes, PackHairInfo(appearance)) && AppendUInt32(bytes, appearance.voice) && AppendUInt32(bytes, appearance.mainHand) && AppendUInt32(bytes, appearance.offHand) && AppendUInt32(bytes, 0) && AppendUInt32(bytes, 0) && AppendUInt32(bytes, 0) && AppendUInt32(bytes, 0) && AppendUInt32(bytes, 0) && AppendUInt32(bytes, appearance.head) && AppendUInt32(bytes, appearance.body) && AppendUInt32(bytes, appearance.legs) && AppendUInt32(bytes, appearance.hands) && AppendUInt32(bytes, appearance.feet) && AppendUInt32(bytes, appearance.waist) && AppendUInt32(bytes, appearance.neck) && AppendUInt32(bytes, appearance.rightEar) && AppendUInt32(bytes, appearance.leftEar) && AppendUInt32(bytes, appearance.rightIndex) && AppendUInt32(bytes, appearance.leftIndex) && AppendUInt32(bytes, appearance.rightFinger) && AppendUInt32(bytes, appearance.leftFinger);
}

} // namespace

bool CharaInfoParseResult::Succeeded() const
{
    return charaInfo.has_value() && error == PacketParseError::None;
}

CharaInfoParseResult ParseCharaInfoFromNewCharRequest(std::string_view encoded)
{
    std::optional<std::vector<std::uint8_t>> decoded = DecodeUrlSafeBase64(encoded);
    if (!decoded.has_value())
    {
        return { std::nullopt, PacketParseError::InvalidPayload };
    }

    if (decoded->size() < kCharaInfoNewCharMinimumDecodedSize)
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    ByteReader reader(*decoded);

    std::optional<std::uint32_t>             version              = reader.ReadUInt32();
    std::optional<std::uint32_t>             unknown1             = reader.ReadUInt32();
    std::optional<std::uint8_t>              tribe                = reader.ReadUInt8();
    std::optional<std::uint8_t>              size                 = reader.ReadUInt8();
    std::optional<std::uint16_t>             hairStyle            = reader.ReadUInt16();
    std::optional<std::uint8_t>              hairHighlightColor   = reader.ReadUInt8();
    std::optional<std::uint8_t>              hairVariation        = reader.ReadUInt8();
    std::optional<std::uint8_t>              faceType             = reader.ReadUInt8();
    std::optional<std::uint8_t>              characteristics      = reader.ReadUInt8();
    std::optional<std::uint8_t>              characteristicsColor = reader.ReadUInt8();
    std::optional<std::uint32_t>             unknown2             = reader.ReadUInt32();
    std::optional<std::uint8_t>              faceEyebrows         = reader.ReadUInt8();
    std::optional<std::uint8_t>              faceIrisSize         = reader.ReadUInt8();
    std::optional<std::uint8_t>              faceEyeShape         = reader.ReadUInt8();
    std::optional<std::uint8_t>              faceNose             = reader.ReadUInt8();
    std::optional<std::uint8_t>              faceFeatures         = reader.ReadUInt8();
    std::optional<std::uint8_t>              faceMouth            = reader.ReadUInt8();
    std::optional<std::uint8_t>              ears                 = reader.ReadUInt8();
    std::optional<std::uint16_t>             hairColor            = reader.ReadUInt16();
    std::optional<std::uint32_t>             unknown3             = reader.ReadUInt32();
    std::optional<std::uint16_t>             skinColor            = reader.ReadUInt16();
    std::optional<std::uint16_t>             eyeColor             = reader.ReadUInt16();
    std::optional<std::uint8_t>              voice                = reader.ReadUInt8();
    std::optional<std::uint8_t>              guardian             = reader.ReadUInt8();
    std::optional<std::uint8_t>              birthMonth           = reader.ReadUInt8();
    std::optional<std::uint8_t>              birthDay             = reader.ReadUInt8();
    std::optional<std::uint8_t>              currentClass         = reader.ReadUInt8();
    std::optional<std::uint8_t>              initialEquipSet      = reader.ReadUInt8();
    std::optional<std::uint32_t>             unknown4             = reader.ReadUInt32();
    std::optional<std::uint32_t>             unknown5             = reader.ReadUInt32();
    std::optional<std::uint32_t>             unknown6             = reader.ReadUInt32();
    std::optional<std::vector<std::uint8_t>> unknown7             = reader.ReadBytes(0x10);
    std::optional<std::uint8_t>              initialTown          = reader.ReadUInt8();

    if (!version.has_value() || !unknown1.has_value() || !tribe.has_value() || !size.has_value() || !hairStyle.has_value() || !hairHighlightColor.has_value() || !hairVariation.has_value() || !faceType.has_value() || !characteristics.has_value() || !characteristicsColor.has_value() || !unknown2.has_value() || !faceEyebrows.has_value() || !faceIrisSize.has_value() || !faceEyeShape.has_value() || !faceNose.has_value() || !faceFeatures.has_value() || !faceMouth.has_value() || !ears.has_value() || !hairColor.has_value() || !unknown3.has_value() || !skinColor.has_value() || !eyeColor.has_value() || !voice.has_value() || !guardian.has_value() || !birthMonth.has_value() || !birthDay.has_value() || !currentClass.has_value() || !initialEquipSet.has_value() || !unknown4.has_value() || !unknown5.has_value() || !unknown6.has_value() || !unknown7.has_value() || !initialTown.has_value())
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    CharaInfo info;
    info.tribe                           = *tribe;
    info.appearance.size                 = *size;
    info.appearance.hairStyle            = *hairStyle;
    info.appearance.hairHighlightColor   = *hairHighlightColor;
    info.appearance.hairVariation        = *hairVariation;
    info.appearance.faceType             = *faceType;
    info.appearance.characteristics      = *characteristics;
    info.appearance.characteristicsColor = *characteristicsColor;
    info.appearance.faceEyebrows         = *faceEyebrows;
    info.appearance.faceIrisSize         = *faceIrisSize;
    info.appearance.faceEyeShape         = *faceEyeShape;
    info.appearance.faceNose             = *faceNose;
    info.appearance.faceFeatures         = *faceFeatures;
    info.appearance.faceMouth            = *faceMouth;
    info.appearance.ears                 = *ears;
    info.appearance.hairColor            = *hairColor;
    info.appearance.skinColor            = *skinColor;
    info.appearance.eyeColor             = *eyeColor;
    info.appearance.voice                = *voice;
    info.guardian                        = *guardian;
    info.birthMonth                      = *birthMonth;
    info.birthDay                        = *birthDay;
    info.currentClass                    = *currentClass;
    info.initialTown                     = *initialTown;

    if (!IsValidDecodedCharaInfo(info))
    {
        return { std::nullopt, PacketParseError::InvalidPayload };
    }

    return { info, PacketParseError::None };
}

std::optional<std::string> BuildCharaInfoForCharaList(
    std::string_view characterName,
    const CharaInfo& charaInfo,
    std::string_view location1,
    std::string_view location2)
{
    if (!IsAscii(characterName) || !IsAscii(location1) || !IsAscii(location2) || characterName.size() + 1 > std::numeric_limits<std::uint32_t>::max() || location1.size() + 1 > std::numeric_limits<std::uint32_t>::max() || location2.size() + 1 > std::numeric_limits<std::uint32_t>::max())
    {
        return std::nullopt;
    }

    std::vector<std::uint8_t> bytes;
    bytes.reserve(kCharaInfoCharacterListBufferSize);

    if (!WriteCharacterListCharaInfo(bytes, characterName, charaInfo, location1, location2))
    {
        return std::nullopt;
    }

    for (std::size_t index = 0; index < 8; ++index)
    {
        AppendUInt8(bytes, 0);
    }

    if (!AppendUInt32(bytes, 1) || !AppendUInt32(bytes, 1) || !AppendUInt8(bytes, static_cast<std::uint8_t>(charaInfo.currentClass)) || !AppendUInt16(bytes, static_cast<std::uint16_t>(charaInfo.currentLevel)) || !AppendUInt8(bytes, static_cast<std::uint8_t>(charaInfo.currentJob)) || !AppendUInt16(bytes, 1) || !AppendUInt8(bytes, static_cast<std::uint8_t>(charaInfo.tribe)) || !AppendUInt32(bytes, 0xE22222AA) || !AppendUInt32(bytes, static_cast<std::uint32_t>(location1.size() + 1)) || !AppendAsciiWithNull(bytes, location1) || !AppendUInt32(bytes, static_cast<std::uint32_t>(location2.size() + 1)) || !AppendAsciiWithNull(bytes, location2) || !AppendUInt8(bytes, static_cast<std::uint8_t>(charaInfo.guardian)) || !AppendUInt8(bytes, static_cast<std::uint8_t>(charaInfo.birthMonth)) || !AppendUInt8(bytes, static_cast<std::uint8_t>(charaInfo.birthDay)) || !AppendUInt16(bytes, 0x17) || !AppendUInt32(bytes, 4) || !AppendUInt32(bytes, 4))
    {
        return std::nullopt;
    }

    for (std::size_t index = 0; index < 0x10; ++index)
    {
        AppendUInt8(bytes, 0);
    }

    if (!AppendUInt32(bytes, charaInfo.initialTown) || !AppendUInt32(bytes, charaInfo.initialTown))
    {
        return std::nullopt;
    }

    if (bytes.size() > kCharaInfoCharacterListBufferSize)
    {
        return std::nullopt;
    }

    bytes.resize(kCharaInfoCharacterListBufferSize, 0);
    return EncodeUrlSafeBase64(bytes);
}

std::uint32_t GetTribeModel(std::uint8_t tribe)
{
    switch (static_cast<Tribe>(tribe))
    {
        case Tribe::MidlanderFemale:
            return 2;
        case Tribe::WildwoodMale:
        case Tribe::DuskwightMale:
            return 3;
        case Tribe::WildwoodFemale:
        case Tribe::DuskwightFemale:
            return 4;
        case Tribe::PlainsfolkMale:
        case Tribe::DunesfolkMale:
            return 5;
        case Tribe::PlainsfolkFemale:
        case Tribe::DunesfolkFemale:
            return 6;
        case Tribe::SeekerOfTheSunFemale:
        case Tribe::KeeperOfTheMoonFemale:
            return 8;
        case Tribe::SeaWolfMale:
        case Tribe::HellsguardMale:
            return 7;
        case Tribe::HighlanderMale:
            return 9;
        case Tribe::MidlanderMale:
        default:
            return 1;
    }
}

} // namespace bahamut::protocol::lobby
