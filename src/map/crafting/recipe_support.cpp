#include "recipe_support.h"

#include <cctype>

namespace bahamut::map::crafting
{

[[nodiscard]] std::vector<std::uint8_t> RecipeCraftersForJob(const std::string& job)
{
    std::string folded;
    for (char character : job)
    {
        if (character != ' ' && character != '\t')
        {
            folded.push_back(static_cast<char>(
                std::toupper(static_cast<unsigned char>(character))));
        }
    }
    if (folded == "A" || folded == "CRP")
    {
        return { 29 };
    }
    if (folded == "B" || folded == "BSM")
    {
        return { 30 };
    }
    if (folded == "C" || folded == "ARM")
    {
        return { 31 };
    }
    if (folded == "D" || folded == "GSM")
    {
        return { 32 };
    }
    if (folded == "E" || folded == "LTW")
    {
        return { 33 };
    }
    if (folded == "F" || folded == "WVR")
    {
        return { 34 };
    }
    if (folded == "G" || folded == "ALC")
    {
        return { 35 };
    }
    if (folded == "H" || folded == "CUL")
    {
        return { 36 };
    }
    return {};
}

[[nodiscard]] DyeIngredients GetDyeIngredients(
    std::uint32_t                       resultItemId,
    std::uint32_t                       resultQuantity,
    std::uint32_t                       crystalId1,
    std::uint32_t                       crystalQuantity1,
    std::uint32_t                       crystalId2,
    std::uint32_t                       crystalQuantity2,
    const std::array<std::uint32_t, 8>& materials)
{
    DyeIngredients out;
    if (resultQuantity != 1 || crystalId1 != 0 || crystalQuantity1 != 0 ||
        crystalId2 != 0 || crystalQuantity2 != 0)
    {
        return out;
    }
    int count = 0;
    for (std::uint32_t material : materials)
    {
        if (material == 0)
        {
            continue;
        }
        ++count;
        if (material >= kFirstAllPurposeDyeItemId && material <= kLastAllPurposeDyeItemId)
        {
            if (out.dyeItemId != 0)
            {
                return DyeIngredients{};
            }
            out.dyeItemId = material;
        }
        else
        {
            if (out.equipmentItemId != 0)
            {
                return DyeIngredients{};
            }
            out.equipmentItemId = material;
        }
    }
    if (count == 2 && out.equipmentItemId != 0 && out.dyeItemId != 0 &&
        resultItemId != out.equipmentItemId)
    {
        out.isDyeRecipe = true;
    }
    return out;
}

[[nodiscard]] std::uint32_t HqResultItemId(std::uint32_t resultItemId)
{
    switch (resultItemId)
    {
        case 10011178:
            return 10011159;
        case 10011179:
            return 10011160;
        case 10011180:
            return 10011161;
        case 10011181:
            return 10011162;
        case 10011182:
            return 10011163;
        case 10011183:
            return 10011164;
        case 10011184:
            return 10011165;
        case 10011185:
            return 10011166;
        case 10011186:
            return 10011167;
        case 10011187:
            return 10011168;
        case 10011188:
            return 10011169;
        case 10011189:
            return 10011170;
        case 10011190:
            return 10011171;
        case 10011191:
            return 10011172;
        case 10011192:
            return 10011173;
        case 10011193:
            return 10011174;
        case 10011194:
            return 10011175;
        case 10011195:
            return 10011176;
        case 10011196:
            return 10011177;
        default:
            return resultItemId;
    }
}

} // namespace bahamut::map::crafting
