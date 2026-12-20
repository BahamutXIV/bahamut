-----------------------------------
-- Ally
-- Content-group ally AI hooks: aggro, engagement, and support behavior for
-- NPC allies fighting alongside a party.
-----------------------------------

bahamut = bahamut or {}
bahamut.ally = bahamut.ally or {}

-- Story allies deal half damage and never drop below 1 HP. No retail capture
-- backs these two values.
bahamut.ally.damagePercent = -50
bahamut.ally.hpFloor = 1

function bahamut.ally.applyStoryStats(ally)
    ally:setMod(bahamut.modifier.AUTO_ATTACK_DAMAGE, bahamut.ally.damagePercent)
    ally:setMod(bahamut.modifier.MINIMUM_HP_LOCK, bahamut.ally.hpFloor)
end

function bahamut.ally.onSpawn(ally, target)

end

function bahamut.ally.onEngage(ally, target)

end

function bahamut.ally.onAttack(ally, target, damage)

end

function bahamut.ally.onDamageTaken(ally, attacker, damage)

end

function bahamut.ally.onCombatTick(ally, target, tick, contentGroupCharas)
    bahamut.ally.helpPlayers(ally, contentGroupCharas)
end

function bahamut.ally.onDeath(ally, player, lastAttacker)

end

function bahamut.ally.onDespawn(ally)

end

function bahamut.ally.helpPlayers(ally, contentGroupCharas, pickRandomTarget)
    if contentGroupCharas and not ally.isEngaged() then
        for chara in contentGroupCharas do
            if chara then
                if chara.IsPlayer() then
                    if not ally.isEngaged() then
                        if chara.isEngaged() then
                            bahamut.ally.engageTarget(ally, chara.target, nil)
                            break
                        end
                    end
                elseif chara.IsMob() and chara.isEngaged() then
                    if not ally.isEngaged() then
                        bahamut.ally.engageTarget(ally, chara, nil)
                        break
                    end
                end
            end
        end
    end
end

function bahamut.ally.tryAggro(ally, contentGroupCharas)
    local count = 0
    if contentGroupCharas and not ally.isEngaged() then
        for i = 0, #contentGroupCharas - 1 do
            if contentGroupCharas[i] and ally then
                if contentGroupCharas[i].IsPlayer() then
                    if contentGroupCharas[i].target then
                        if ally.aiContainer:GetTargetFind():CanTarget(contentGroupCharas[i].target) and contentGroupCharas[i].target.IsMob() and contentGroupCharas[i].target.enmityContainer:hasEnmityForTarget(contentGroupCharas[i]) then
                            bahamut.ally.engageTarget(ally, contentGroupCharas[i].target, nil)
                            break
                        end
                    end
                elseif contentGroupCharas[i].IsMob() and contentGroupCharas[i].isEngaged() then
                    if not ally.isEngaged() then
                        bahamut.ally.engageTarget(ally, contentGroupCharas[i], nil)
                        break
                    end
                end
            end
        end
    end
end

function bahamut.ally.healPlayer(ally, player)

end

function bahamut.ally.supportAction(ally, player)

end

-----------------------------------
-- Opening skirmish
-- Call from onUpdate with a per-run state table the caller keeps, starting
-- empty. now is the run clock in seconds. The rules live in bahamut.duty.
-----------------------------------

function bahamut.ally.updateSkirmish(state, tankClassId, players, mobs, allies, now)
    if not state.duty then
        state.duty = bahamut.duty.new({ opening = true, tankClassId = tankClassId })
    end

    state.duty:update(now, players, mobs, allies)
end

-- Turns the engine's assist rules on or off for a player-side content NPC:
-- it joins fights its instance's players start and strikes only foes they hate.
function bahamut.ally.setAssist(ally, enabled)
    ally:setMobMod(bahamut.mobModifier.ALLY_ASSIST, enabled and 1 or 0)
end

function bahamut.ally.engageTarget(ally, target, contentGroupCharas)
    if contentGroupCharas then
        for chara in contentGroupCharas do
            if chara.IsMob() then
                if chara.allegiance ~= ally.allegiance then
                    ally.engage(chara)
                    break
                end
            end
        end
    elseif target then
        ally.engage(target)
        ally.enmityContainer.addBaseEnmity(target)
    end
end

-- Picks and holds a companion's target from mobs, keeping it in
-- state.companionTarget. A candidate needs a live position and options.eligible,
-- and must stand within options.range of the owner; the companion must stand
-- within options.leash of the owner. The nearest candidate wins, or the owner's
-- target under options.ownerTargetFirst. Losing a target clears enmity and heals the
-- companion before the next pick.
function bahamut.ally.assist(state, companion, owner, mobs, options)
    local isWithinLeash = bahamut.utils.horizontalDistance(owner.positionX, owner.positionZ,
        companion.positionX, companion.positionZ) <= options.leash
    local live = {}
    local liveById = {}
    local validById = {}
    local nearest = nil
    local nearestDistance = nil
    for i = 1, #mobs do
        local mob = mobs[i]
        if mob ~= nil and bahamut.utils.hasLivePosition(mob) then
            live[#live + 1] = mob
            liveById[mob.actorId] = mob
            if isWithinLeash and options.eligible(state, mob, owner)
                and bahamut.utils.horizontalDistance(mob.positionX, mob.positionZ, owner.positionX, owner.positionZ) <= options.range then
                validById[mob.actorId] = true
                local distance = bahamut.utils.horizontalDistance(
                    mob.positionX, mob.positionZ, companion.positionX, companion.positionZ)
                if nearestDistance == nil or distance < nearestDistance then
                    nearest = mob
                    nearestDistance = distance
                end
            end
        end
    end

    if options.ownerTargetFirst and owner.target ~= nil and validById[owner.target] then
        nearest = liveById[owner.target]
    end

    local targetId = state.companionTarget
    if (targetId ~= nil or companion:isEngaged())
        and (targetId == nil or not validById[targetId]) then
        if targetId == nil then
            for i = 1, #live do
                live[i]:removeEnmity(companion.actorId)
            end
        elseif liveById[targetId] ~= nil then
            liveById[targetId]:removeEnmity(companion.actorId)
        end

        companion:clearEnmity()
        companion:setHP(companion:getMaxHP())
        state.companionTarget = nil
    end

    if state.companionTarget == nil and nearest ~= nil then
        bahamut.ally.engageTarget(companion, nearest)
        state.companionTarget = nearest.actorId
    end
end

-- Moves a companion one step toward the owner when it trails by more than
-- leadDistance.
function bahamut.ally.follow(companion, owner, leadDistance, step)
    local distance = bahamut.utils.horizontalDistance(
        companion.positionX, companion.positionZ, owner.positionX, owner.positionZ)
    if distance <= leadDistance then
        return
    end

    local dx = (owner.positionX - companion.positionX) / distance
    local dz = (owner.positionZ - companion.positionZ) / distance
    local stepLength = math.min(step, distance)
    companion:moveTo(companion.positionX + dx * stepLength, owner.positionY, companion.positionZ + dz * stepLength,
        math.atan2(dx, dz), bahamut.actorState.ACTIVE)
end
