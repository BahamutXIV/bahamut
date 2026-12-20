local contentObject = {}

-- getPlayers is an iterator. Mob and ally rosters are one-based arrays.
function contentObject.onUpdate(player, area, director)
    if not area then return end

    local playerCount = 0
    for member in area:getPlayers() do
        if member then playerCount = playerCount + 1 end
    end

    _G.ROSTER_PLAYERS = playerCount

    local mobs = area:getMobs()
    _G.ROSTER_MOBS = #mobs
    local allies = area:getAllies()
    _G.ROSTER_ALLIES = #allies

    if mobs[1] then
        _G.MOB1_ENGAGED = mobs[1]:isEngaged() and 1 or 0
        _G.MOB1_HP = mobs[1]:getHP()
        _G.MOB1_MAXHP = mobs[1]:getMaxHP()
        mobs[1]:setHP(7)
        mobs[1]:moveTo(1.0, 2.0, 3.0, 0.0, 2)
        mobs[1].enmityContainer.addBaseEnmity(player)
        mobs[1]:useSkillAt(23224, 5.0, 0.0, 7.0, 8000)
        mobs[1]:playAction(23369, 0x2100F000, 34241, 1)
    end

    if mobs[2] then
        mobs[2]:setAttackable(false)
        mobs[2]:setSubStatMode(0x40)
    end

    -- Each getPlayers call returns a fresh iterator.
    for member in area:getPlayers() do
        if member then
            _G.PLAYER_HP = member:getHP()
            _G.PLAYER_MAXHP = member:getMaxHP()
            _G.PLAYER_ENGAGED = member:isEngaged() and 1 or 0
            member:setHP(99)
            break
        end
    end
end

return contentObject
