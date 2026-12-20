-----------------------------------
-- func: bringparty [leader]
-- desc: Moves each member of the leader's party, else the caller's, to the caller. Members on another map process are reported, not moved.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 4,
    parameters = 's',
}

function commandObject.onTrigger(player, argument)
    -- The world refuses every move while the caller stands in content or a
    -- private area, without saying so.
    if bahamut.gmCommands.inContentOrPrivateArea(player, player) then
        bahamut.gmCommands.error(player, 'bringparty', 'Leave the duty or private area first.')
        return
    end

    if bahamut.gmCommands.refuseUnreadyMove(player, 'bringparty') then
        return
    end

    local leaderName = string.match(argument or '', '^%s*(.-)%s*$')
    local roster = bahamut.gmCommands.partyRoster(player, 'bringparty',
        leaderName ~= '' and leaderName or nil)
    if roster == nil then
        return
    end

    local moved, refused = 0, 0
    local worldManager = getWorldManager()
    for _, entry in ipairs(roster.members) do
        if entry.actorId ~= player.actorId then
            local member, problem = bahamut.gmCommands.partyMember(player, entry)
            if member ~= nil then
                problem = bahamut.gmCommands.partyMoveProblem(player, member)
            end

            if problem ~= nil then
                bahamut.gmCommands.error(player, 'bringparty', problem)
                refused = refused + 1
            else
                worldManager:movePlayerToActor(member, player)
                bahamut.gmCommands.info(player, 'bringparty',
                    string.format('Requested moving %s to %s.', member:getName(), player:getName()))
                moved = moved + 1
            end
        end
    end

    bahamut.gmCommands.info(player, 'bringparty', string.format('Requested %d moves, refused %d.', moved, refused))
end

return commandObject
