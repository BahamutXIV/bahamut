-----------------------------------
-- func: partystate hp|mp|tp <amount> [leader] | effect <effect> [power] [duration] [tier] [tick] [leader] | deleffect <effect> [leader] | raise [leader]
-- desc: Applies one state change to each member of the leader's party, else the caller's. Members on another map process are reported, not changed.
-----------------------------------

---@type BahamutGmCommand
local commandObject       = {}

commandObject.cmdprops    =
{
    permission = 4,
    parameters = 's',
}

local usage               = 'hp|mp|tp <amount> [leader] | effect <effect> [power] [duration] [tier] [tick] [leader]'
    .. ' | deleffect <effect> [leader] | raise [leader]'
local fail                = bahamut.gmCommands.usageReporter('partystate', usage)

-- The most status effects an actor holds: the wire's status slot count (kSetActorStatusAllCount).
local STATUS_EFFECT_SLOTS = 20

-- Each returns the refusal for one member, or nil when the change may be requested.
local function refuseDead(member)
    if not member:isAlive() then
        return member:getName() .. ' is currently dead.'
    end
end

local function refuseAlive(member)
    if not member:isDead() then
        return member:getName() .. ' is not dead.'
    end
end

-- A member at the slot limit has no room for an effect it does not hold, and the
-- world refuses the add for the whole dispatch.
local function refuseFullStatusEffects(member, fields)
    local effects = member.statusEffects:getEffects()
    if #effects < STATUS_EFFECT_SLOTS then
        return
    end

    for _, effect in ipairs(effects) do
        if effect.id == fields.effectId then
            return
        end
    end

    return member:getName() .. ' has no free status effect slot.'
end

-- Each pool verb reads one whole number from 0 to the 32-bit limit and refuses a dead member.
local function poolVerb(label, set)
    return
    {
        parse = function(values)
            local amount = tonumber(values[1])
            if amount == nil or amount < 0 or amount ~= math.floor(amount) then
                return nil, label .. ' must be a whole number of at least 0' .. bahamut.gmCommands.got(values[1]) .. '.'
            end

            if amount > bahamut.utils.MAX_UINT32 then
                return nil, string.format('%s must be a whole number from 0 to %d%s.',
                    label, bahamut.utils.MAX_UINT32, bahamut.gmCommands.got(values[1]))
            end

            return amount
        end,
        valueCount = 1,
        refuse = refuseDead,
        apply = function(member, amount)
            set(member, amount)
            return string.format("Requested %s's %s set to %d.", member:getName(), label, amount)
        end,
    }
end

-- parse reads the verb's values and returns a request or nil and the refusal;
-- valueCount is how many tokens it takes, nil for the leading numbers of an effect.
local verbs =
{
    hp = poolVerb('HP', function(member, amount) member:setHP(amount) end),
    mp = poolVerb('MP', function(member, amount) member:setMP(amount) end),
    tp = poolVerb('TP', function(member, amount) member:setTP(amount) end),
    effect =
    {
        parse = function(values)
            if #values == 0 then
                return nil, 'An effect id is required.'
            end

            return bahamut.gmCommands.parseEffectFields(values, 1)
        end,
        refuse = refuseFullStatusEffects,
        apply = function(member, fields)
            member:addStatusEffect(fields.effectId, fields.tier, fields.power, fields.duration, fields.tick)
            return string.format('Requested effect %d on %s.', fields.effectId, member:getName())
        end,
    },
    deleffect =
    {
        parse = function(values)
            if values[1] == nil then
                return nil, 'An effect id is required.'
            end

            return bahamut.gmCommands.parseEffectId(values[1])
        end,
        valueCount = 1,
        apply = function(member, effectId)
            member:removeStatusEffect(effectId)
            return string.format('Requested removing effect %d from %s.', effectId, member:getName())
        end,
    },
    raise =
    {
        parse = function()
            return true
        end,
        valueCount = 0,
        refuse = refuseAlive,
        apply = function(member)
            member:raise()
            return string.format('Requested a raise for %s.', member:getName())
        end,
    },
}

-- Splits the tokens after the verb into the verb's values and the leader's name.
local function splitValues(verb, tokens)
    local count = verb.valueCount
    if count == nil then
        count = 0
        while tokens[count + 1] ~= nil and tonumber(tokens[count + 1]) ~= nil do
            count = count + 1
        end
    end

    local values = {}
    for index = 1, count do
        values[index] = tokens[index]
    end

    local leader = table.concat(tokens, ' ', count + 1)
    return values, leader ~= '' and leader or nil
end

function commandObject.onTrigger(player, argument)
    local tokens = {}
    for token in string.gmatch(argument or '', '%S+') do
        table.insert(tokens, token)
    end

    local verbName = table.remove(tokens, 1)
    if verbName == nil then
        fail(player, 'A party state verb is required.')
        return
    end

    local verb = verbs[string.lower(verbName)]
    if verb == nil then
        fail(player, string.format('Unknown party state verb "%s".', verbName))
        return
    end

    local values, leaderName = splitValues(verb, tokens)
    local request, problem = verb.parse(values)
    if request == nil then
        fail(player, problem)
        return
    end

    local roster = bahamut.gmCommands.partyRoster(player, 'partystate', leaderName)
    if roster == nil then
        return
    end

    local applied, refused = 0, 0
    for _, entry in ipairs(roster.members) do
        local member, refusal = bahamut.gmCommands.partyMember(player, entry)
        if member ~= nil and verb.refuse ~= nil then
            refusal = verb.refuse(member, request)
        end

        if refusal ~= nil then
            bahamut.gmCommands.error(player, 'partystate', refusal)
            refused = refused + 1
        else
            bahamut.gmCommands.info(player, 'partystate', verb.apply(member, request))
            applied = applied + 1
        end
    end

    bahamut.gmCommands.info(player, 'partystate', string.format('Requested %d, refused %d.', applied, refused))
end

return commandObject
