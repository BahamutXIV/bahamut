-----------------------------------
-- Market Districts
-----------------------------------

bahamut = bahamut or {}
bahamut.market = bahamut.market or {}

-- Place keys and script regions: xivl-decomp:docs/actor/retainer-ward-districts.md
bahamut.market.cities =
{
    { region = 202, firstPlaceKey = 1261 }, -- Limsa Lominsa
    { region = 204, firstPlaceKey = 2261 }, -- Gridania
    { region = 205, firstPlaceKey = 3261 }, -- Ul'dah
}

-- Server menu count, within the twenty named districts per city.
bahamut.market.districtCount = 20

function bahamut.market.getCityForDistrict(region, placeKey)
    for city, district in ipairs(bahamut.market.cities) do
        if region == district.region and type(placeKey) == 'number' and
            placeKey % 1 == 0 and placeKey >= district.firstPlaceKey and
            placeKey < district.firstPlaceKey + bahamut.market.districtCount then
            return city
        end
    end

    return nil
end

return bahamut.market
