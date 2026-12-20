-----------------------------------
-- func: weather <weather id or name>
-- desc: Sets weather by FFXIV 1.x weather id or canonical name.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 's',
}

local weatherIds       =
{
    CLEAR = bahamut.weather.CLEAR,
    FAIR = bahamut.weather.FAIR,
    CLOUDY = bahamut.weather.CLOUDY,
    FOGGY = bahamut.weather.FOGGY,
    WINDY = bahamut.weather.WINDY,
    BLUSTERY = bahamut.weather.BLUSTERY,
    RAINY = bahamut.weather.RAINY,
    SHOWERY = bahamut.weather.SHOWERY,
    THUNDERY = bahamut.weather.THUNDERY,
    STORMY = bahamut.weather.STORMY,
    DUSTY = bahamut.weather.DUSTY,
    SANDY = bahamut.weather.SANDY,
    HOT = bahamut.weather.HOT,
    BLISTERING = bahamut.weather.BLISTERING,
    SNOWY = bahamut.weather.SNOWY,
    WINTRY = bahamut.weather.WINTRY,
    GLOOMY = bahamut.weather.GLOOMY,
    SEASONAL = bahamut.weather.SEASONAL,
    ALL_SAINTS_WAKE = bahamut.weather.SEASONAL,
    STARLIGHT = 8033,
    PRIMAL = bahamut.weather.PRIMAL,
    SEASONAL_FIREWORKS = bahamut.weather.SEASONAL_FIREWORKS,
    DALAMUD = bahamut.weather.DALAMUD,
    AURORA = bahamut.weather.AURORA,
    DALAMUD_THUNDER = bahamut.weather.DALAMUD_THUNDER,
    DAY = bahamut.weather.DAY,
    TWILIGHT = bahamut.weather.TWILIGHT,
}

local fail             = bahamut.gmCommands.usageReporter('weather', '<weather id or name>')

local function weatherIdFor(value)
    local number = tonumber(value)
    if number ~= nil then
        if number ~= math.floor(number) then
            return nil
        end

        for _, id in pairs(weatherIds) do
            if id == number then
                return number
            end
        end

        return nil
    end

    local key = string.upper(value)
    key = string.gsub(key, '[%s_%-]', '')
    for name, id in pairs(weatherIds) do
        local normalizedName = string.gsub(name, '[%s_%-]', '')
        if normalizedName == key then
            return id
        end
    end

    return nil
end

function commandObject.onTrigger(player, argument)
    if argument == nil or argument == '' then
        fail(player, 'A weather id or name is required.')
        return
    end

    local weather = weatherIdFor(argument)
    if weather == nil or weather < 0 then
        fail(player, string.format('Unknown weather "%s".', argument))
        return
    end

    player:getZone():setWeather(weather, 1, player, false)
    bahamut.gmCommands.info(player, 'weather', string.format('Weather set to %d.', weather))
end

return commandObject
