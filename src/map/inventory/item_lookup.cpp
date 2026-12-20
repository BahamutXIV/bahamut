#include "inventory/item_lookup.h"

namespace bahamut::map
{

std::optional<std::size_t> FindItemSlot(
    const CharacterItemPackage& itemPackage,
    std::uint32_t               itemId)
{
    for (std::size_t index = 0; index < itemPackage.items.size(); ++index)
    {
        if (itemPackage.items[index].itemId == itemId &&
            itemPackage.items[index].quality == 1 &&
            itemPackage.items[index].quantity > 0 &&
            itemPackage.items[index].serverItemId != 0)
        {
            return index;
        }
    }

    return std::nullopt;
}

std::optional<std::size_t> FindNormalItemIndex(
    const CharacterCore& character,
    std::uint64_t        serverItemId)
{
    for (const CharacterItemPackage& itemPackage : character.itemPackages)
    {
        if (itemPackage.packageId != kCharacterItemPackageNormal)
        {
            continue;
        }

        for (std::size_t index = 0; index < itemPackage.items.size(); ++index)
        {
            if (itemPackage.items[index].serverItemId == serverItemId)
            {
                return index;
            }
        }

        return std::nullopt;
    }

    return std::nullopt;
}

} // namespace bahamut::map
