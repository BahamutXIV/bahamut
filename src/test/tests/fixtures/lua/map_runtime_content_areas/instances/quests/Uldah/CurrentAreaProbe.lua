local contentObject = {}

-- currentArea matches getZone functions but is a distinct table.
function contentObject.onCreate(player, area, director)
    _G.CURRENT_AREA_PRESENT = player.currentArea and 1 or 0

    local viaField = player.currentArea:createContentArea(
        'Court', 'SimpleContent30079', 0)
    local viaMethod = player:getZone():createContentArea(
        'Court', 'SimpleContent30079', 0)
    _G.CURRENT_AREA_CREATE_ID = viaField and viaField.contentAreaId or -1
    _G.GET_ZONE_CREATE_ID = viaMethod and viaMethod.contentAreaId or -1
end

return contentObject
