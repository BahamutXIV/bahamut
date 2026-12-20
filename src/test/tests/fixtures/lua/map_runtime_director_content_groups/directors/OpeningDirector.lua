function main(director, contentGroup)
    local players = director:getPlayerMembers()
    local Papalymo = getWorldManager():getActorInWorldByUniqueId('Papalymo')

    contentGroup:addMember(players[1])
    contentGroup:addMember(director)
    contentGroup:addMember(Papalymo)
end
