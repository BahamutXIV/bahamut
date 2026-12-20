#include "appearance_packing.h"

#include "db/row_readers.h"

#include <cstddef>

namespace bahamut::map
{

CharacterAppearance MakeActorAppearance(const ActorAppearanceColumns& columns)
{
    CharacterAppearance appearance;
    appearance.baseId  = columns.base;
    appearance.modelId = columns.base;

    const auto set = [&appearance](CharacterAppearanceSlot slot, std::uint32_t value)
    {
        appearance.appearanceIds[static_cast<std::size_t>(slot)] = value;
    };

    set(CharacterAppearanceSlot::Size, columns.size);
    set(CharacterAppearanceSlot::ColorInfo,
        PackColorInfo(
            static_cast<std::uint16_t>(columns.skinColor),
            static_cast<std::uint16_t>(columns.hairColor),
            static_cast<std::uint16_t>(columns.eyeColor)));
    set(CharacterAppearanceSlot::FaceInfo,
        PackFaceInfo(
            static_cast<std::uint8_t>(columns.characteristics),
            static_cast<std::uint8_t>(columns.characteristicsColor),
            static_cast<std::uint8_t>(columns.faceType),
            static_cast<std::uint8_t>(columns.ears),
            static_cast<std::uint8_t>(columns.faceMouth),
            static_cast<std::uint8_t>(columns.faceFeatures),
            static_cast<std::uint8_t>(columns.faceNose),
            static_cast<std::uint8_t>(columns.faceEyeShape),
            static_cast<std::uint8_t>(columns.faceIrisSize),
            static_cast<std::uint8_t>(columns.faceEyebrows)));
    set(CharacterAppearanceSlot::HighlightHair,
        PackHighlightHair(
            static_cast<std::uint16_t>(columns.hairHighlightColor),
            static_cast<std::uint16_t>(columns.hairVariation),
            static_cast<std::uint16_t>(columns.hairStyle)));
    set(CharacterAppearanceSlot::Voice, columns.voice);

    set(CharacterAppearanceSlot::MainHand, columns.mainHand);
    set(CharacterAppearanceSlot::OffHand, columns.offHand);
    set(CharacterAppearanceSlot::SpMainHand, columns.spMainHand);
    set(CharacterAppearanceSlot::SpOffHand, columns.spOffHand);
    set(CharacterAppearanceSlot::Throwing, columns.throwing);
    set(CharacterAppearanceSlot::Pack, columns.pack);
    set(CharacterAppearanceSlot::Pouch, columns.pouch);

    set(CharacterAppearanceSlot::HeadGear, columns.head);
    set(CharacterAppearanceSlot::BodyGear, columns.body);
    set(CharacterAppearanceSlot::LegsGear, columns.legs);
    set(CharacterAppearanceSlot::HandsGear, columns.hands);
    set(CharacterAppearanceSlot::FeetGear, columns.feet);
    set(CharacterAppearanceSlot::WaistGear, columns.waist);

    set(CharacterAppearanceSlot::NeckGear, columns.neck);
    set(CharacterAppearanceSlot::LeftEar, columns.leftEar);
    set(CharacterAppearanceSlot::RightEar, columns.rightEar);
    set(CharacterAppearanceSlot::RightRingFinger, columns.rightFinger);
    set(CharacterAppearanceSlot::LeftRingFinger, columns.leftFinger);
    set(CharacterAppearanceSlot::RightIndexFinger, columns.rightIndex);
    set(CharacterAppearanceSlot::LeftIndexFinger, columns.leftIndex);

    return appearance;
}

// Column names match sql/actor_class_graphic.sql.
ActorAppearanceColumns ReadActorAppearanceColumns(const db::ResultSet& rset)
{
    ActorAppearanceColumns columns;
    columns.base                 = ReadUInt32OrZero(rset, "base");
    columns.size                 = ReadUInt32OrZero(rset, "size");
    columns.hairStyle            = ReadUInt32OrZero(rset, "hair_style");
    columns.hairHighlightColor   = ReadUInt32OrZero(rset, "hair_highlight_color");
    columns.hairVariation        = ReadUInt32OrZero(rset, "hair_variation");
    columns.faceType             = ReadUInt32OrZero(rset, "face_type");
    columns.characteristics      = ReadUInt32OrZero(rset, "characteristics");
    columns.characteristicsColor = ReadUInt32OrZero(rset, "characteristics_color");
    columns.faceEyebrows         = ReadUInt32OrZero(rset, "face_eyebrows");
    columns.faceIrisSize         = ReadUInt32OrZero(rset, "face_iris_size");
    columns.faceEyeShape         = ReadUInt32OrZero(rset, "face_eye_shape");
    columns.faceNose             = ReadUInt32OrZero(rset, "face_nose");
    columns.faceFeatures         = ReadUInt32OrZero(rset, "face_features");
    columns.faceMouth            = ReadUInt32OrZero(rset, "face_mouth");
    columns.ears                 = ReadUInt32OrZero(rset, "ears");
    columns.hairColor            = ReadUInt32OrZero(rset, "hair_color");
    columns.skinColor            = ReadUInt32OrZero(rset, "skin_color");
    columns.eyeColor             = ReadUInt32OrZero(rset, "eye_color");
    columns.voice                = ReadUInt32OrZero(rset, "voice");
    columns.mainHand             = ReadUInt32OrZero(rset, "main_hand");
    columns.offHand              = ReadUInt32OrZero(rset, "off_hand");
    columns.spMainHand           = ReadUInt32OrZero(rset, "sp_main_hand");
    columns.spOffHand            = ReadUInt32OrZero(rset, "sp_off_hand");
    columns.throwing             = ReadUInt32OrZero(rset, "throwing");
    columns.pack                 = ReadUInt32OrZero(rset, "pack");
    columns.pouch                = ReadUInt32OrZero(rset, "pouch");
    columns.head                 = ReadUInt32OrZero(rset, "head");
    columns.body                 = ReadUInt32OrZero(rset, "body");
    columns.legs                 = ReadUInt32OrZero(rset, "legs");
    columns.hands                = ReadUInt32OrZero(rset, "hands");
    columns.feet                 = ReadUInt32OrZero(rset, "feet");
    columns.waist                = ReadUInt32OrZero(rset, "waist");
    columns.neck                 = ReadUInt32OrZero(rset, "neck");
    columns.leftEar              = ReadUInt32OrZero(rset, "left_ear");
    columns.rightEar             = ReadUInt32OrZero(rset, "right_ear");
    columns.leftIndex            = ReadUInt32OrZero(rset, "left_index");
    columns.rightIndex           = ReadUInt32OrZero(rset, "right_index");
    columns.leftFinger           = ReadUInt32OrZero(rset, "left_finger");
    columns.rightFinger          = ReadUInt32OrZero(rset, "right_finger");
    return columns;
}

} // namespace bahamut::map
