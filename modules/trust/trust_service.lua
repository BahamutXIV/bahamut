-----------------------------------
-- Trust service
-- Hire, class change, dismiss, list and restore on top of the trust player
-- methods. Loaded by init.lua, which passes the rules table, the gear chooser
-- and the configuration.
--
-- Hires live in the leader's char vars. A spawn is a recorded action, so the
-- new trust's id is unknown in the same dispatch. Later dispatches find the
-- trusts by persona name, which is the trust's display name.
-----------------------------------

return function(rules, gear, config)
    local service = {}

    -- The party size a leader and trusts must stay under.
    local PARTY_MAX = 8

    -- The GM party set: { persona id, job id }.
    service.partySet = { { 1, 16 }, { 2, 15 }, { 3, 27 }, { 4, 27 }, { 5, 26 }, { 7, 15 } }

    local function system(player, message)
        player:sendMessage(bahamut.messageType.SYSTEM, '', message)
    end

    local function refuse(player, message)
        player:sendMessage(bahamut.messageType.SYSTEM_ERROR, '', message)
    end

    local function say(player, persona, key, classId)
        player:sendMessage(bahamut.messageType.SAY, persona.name, rules.line(persona, key, classId))
    end

    local function readHires(player)
        return rules.readHires(function(name) return player:getCharVar(name) end)
    end

    local function writeHires(player, hires)
        rules.writeHires(hires, function(name, value) player:setCharVar(name, value) end)
    end

    -----------------------------------
    -- Party state
    -----------------------------------

    -- The caller's trusts in summon order, with display name and persona, if any.
    local function trustsOf(player)
        local trusts = {}
        for _, trustId in ipairs(player:getTrusts()) do
            local actor = player:getActorInInstance(trustId)
            local name = actor and actor:getName() or ''
            trusts[#trusts + 1] = { id = trustId, name = name, persona = rules.personaByName(name) }
        end

        return trusts
    end

    local function trustFor(trusts, personaId)
        for _, trust in ipairs(trusts) do
            if trust.persona and trust.persona.id == personaId then
                return trust
            end
        end

        return nil
    end

    -- Real members of the leader's party besides the leader, or nil when the
    -- leader has no party.
    local function otherMembers(player, trusts)
        local roster = player:getPartyRoster()
        if not roster then
            return nil
        end

        local trustIds = {}
        for _, trust in ipairs(trusts) do
            trustIds[trust.id] = true
        end

        local selfId = player:getID()
        local others = 0
        for _, member in ipairs(roster.members) do
            if member.actorId ~= selfId and not trustIds[member.actorId] then
                others = others + 1
            end
        end

        return others
    end

    -- A member of another leader's party hosts no trusts.
    local function isGuestInParty(player)
        return player:getPartyRoster() ~= nil and not player:isPartyLeader()
    end

    local function spawnSpec(persona, classOrJobId, characterLevel)
        local loadout = gear.loadout(persona.id, classOrJobId, characterLevel)
        loadout.account = rules.ACCOUNT
        loadout.name = persona.name
        return loadout
    end

    local function spawn(player, persona, classOrJobId)
        local spec = spawnSpec(persona, classOrJobId, player:getLevel())
        return player:spawnTrust(spec)
    end

    local function refit(player, trust, persona, classOrJobId)
        local loadout = gear.loadout(persona.id, classOrJobId, player:getLevel())
        return player:setTrustLoadout(trust.id, loadout)
    end

    -- Spawns a persona, or refits it when a trust of that name is already here.
    -- Returns whether it worked and whether a spawn was recorded.
    local function bring(player, trusts, persona, classOrJobId)
        local trust = trustFor(trusts, persona.id)
        if trust then
            return refit(player, trust, persona, classOrJobId), false
        end

        local ok = spawn(player, persona, classOrJobId)
        return ok, ok
    end

    -----------------------------------
    -- Operations
    -----------------------------------

    -- Hires a persona as a class or job. Returns nil on success or the refusal.
    -- getTrusts lists a spawn only on a later dispatch, so a caller hiring
    -- several in one dispatch passes the spawns it has already recorded as
    -- pending. The second result is true when this hire recorded a spawn.
    function service.hire(player, personaId, classOrJobId, pending)
        local persona = rules.getPersona(personaId)
        if player:isTrust() then
            return "A companion can't hire a companion."
        end

        if not persona then
            return "That adventurer isn't available."
        end

        if not rules.isClassOrJob(classOrJobId) then
            return "That adventurer can't take up that class."
        end

        local hires = readHires(player)
        if rules.findHire(hires, persona.id) then
            return string.format('%s is already with you.', persona.name)
        end

        if isGuestInParty(player) then
            return 'Only the party leader can hire companions.'
        end

        local level = rules.trustLevel(player:getLevel())
        if #hires >= rules.limitForLevel(level) then
            return rules.limitMessage(level, #hires)
        end

        local trusts = trustsOf(player)
        local trustCount = #trusts + (pending or 0)
        if trustCount >= rules.MAX_HIRES then
            return string.format('Your party is full: you already have %s. Dismiss one first.', rules.companions(trustCount))
        end

        if (otherMembers(player, trusts) or 0) + 1 + trustCount >= PARTY_MAX then
            return 'Your party is full (8 members). Dismiss a companion first.'
        end

        local ok, spawned = bring(player, trusts, persona, classOrJobId)
        if not ok then
            return string.format("%s can't join you right now.", persona.name)
        end

        hires[#hires + 1] = { personaId = persona.id, classId = classOrJobId }
        writeHires(player, hires)
        return nil, spawned
    end

    -- Returns nil on success or the refusal.
    function service.changeClass(player, personaId, classOrJobId)
        local persona = rules.getPersona(personaId)
        if not persona then
            return "That adventurer isn't available."
        end

        if not rules.isClassOrJob(classOrJobId) then
            return "That adventurer can't take up that class."
        end

        local hires = readHires(player)
        local hire = rules.findHire(hires, persona.id)
        if not hire then
            return string.format("%s isn't with you.", persona.name)
        end

        -- A benched hire only changes its stored class.
        local trust = trustFor(trustsOf(player), persona.id)
        if trust and not refit(player, trust, persona, classOrJobId) then
            return string.format("%s can't take up that class right now.", persona.name)
        end

        hire.classId = classOrJobId
        writeHires(player, hires)
        return nil
    end

    -- Returns the persona's name and its hire, or nil and the refusal.
    function service.dismiss(player, personaId)
        local persona = rules.getPersona(personaId)
        if not persona then
            return nil, "That adventurer isn't available."
        end

        local hires = readHires(player)
        local hire, index = rules.findHire(hires, persona.id)
        if not hire then
            return nil, string.format("%s isn't with you.", persona.name)
        end

        local trust = trustFor(trustsOf(player), persona.id)
        if trust then
            player:despawnTrust(trust.id)
        end

        table.remove(hires, index)
        writeHires(player, hires)
        return persona.name, hire
    end

    -- Returns how many trusts were here.
    function service.dismissAll(player)
        local count = player:clearTrusts()
        writeHires(player, {})
        return count
    end

    -- Despawns every trust and keeps the hires. Returns how many trusts were here.
    function service.releaseAll(player)
        return player:clearTrusts()
    end

    -- Dismisses the caller's trust named by an Oust target, a name or an
    -- actor id. Returns true when the target was one of the caller's trusts.
    function service.kick(player, target)
        local trusts = trustsOf(player)
        if #trusts == 0 or target == nil then
            return false
        end

        local wantedId = tonumber(target)
        local wantedName = wantedId == nil and rules.normalize(target) or nil
        for _, trust in ipairs(trusts) do
            if (wantedId ~= nil and trust.id == wantedId) or (wantedName ~= nil and wantedName ~= '' and rules.normalize(trust.name) == wantedName) then
                player:despawnTrust(trust.id)
                if trust.persona then
                    local hires = readHires(player)
                    local _, index = rules.findHire(hires, trust.persona.id)
                    if index then
                        table.remove(hires, index)
                        writeHires(player, hires)
                    end
                end

                system(player, string.format('%s leaves your party.', trust.name ~= '' and trust.name or 'Your companion'))
                return true
            end
        end

        return false
    end

    -- Spawns stored hires within the level limit that are not here and benches
    -- hires beyond it with a notice. refitPresent also re-applies class, level
    -- and gear to the trusts that stay.
    local function reconcile(player, refitPresent)
        local hires = readHires(player)
        if #hires == 0 or isGuestInParty(player) then
            return
        end

        local level = rules.trustLevel(player:getLevel())
        local allowed = rules.limitForLevel(level)
        local trusts = trustsOf(player)
        local members = (otherMembers(player, trusts) or 0) + 1 + #trusts
        for index, hire in ipairs(hires) do
            local persona = rules.getPersona(hire.personaId)
            local trust = trustFor(trusts, persona.id)
            if index > allowed then
                if trust then
                    player:despawnTrust(trust.id)
                    system(player, rules.benchMessage(persona.name, level))
                end
            elseif trust then
                if refitPresent then
                    refit(player, trust, persona, hire.classId)
                end
            elseif members >= PARTY_MAX or not spawn(player, persona, hire.classId) then
                refuse(player, string.format("%s can't join you right now.", persona.name))
            else
                members = members + 1
            end
        end
    end

    -- On zone-in: summons the stored hires the party does not already hold.
    function service.restore(player)
        reconcile(player, false)
    end

    -- On a level or class change: refits the trusts and benches or restores hires.
    function service.sync(player)
        reconcile(player, true)
    end

    -----------------------------------
    -- Recruiter talk
    -----------------------------------

    local function announceHire(player, persona, classOrJobId)
        say(player, persona, 'hired', classOrJobId)
        system(player, string.format('%s joins your party as a %s.', persona.name, rules.className(classOrJobId)))
    end

    -- The class menu. Returns a class id, or nil for Quit. The client call is
    -- unverified, so the module switch config.useClientAsk guards it.
    local function askClass(player)
        local choice = callClientFunction(player, 'ask', getStaticActor('Noc000'), 57, 8, 0, 3, 2, 4, 8, 7, 23, 22)
        return rules.menuClass[choice]
    end

    -- The yes or no dismissal prompt. Returns true on Yes.
    local function askDismiss(player)
        return callClientFunction(player, 'ask', getWorldMaster(), 25144, 2) == 1
    end

    local function talkUnhired(player, persona)
        say(player, persona, 'greet')
        local classId = persona.defaultClass
        if config.useClientAsk then
            classId = askClass(player)
        end

        if not classId then
            return
        end

        local err = service.hire(player, persona.id, classId)
        if err then
            refuse(player, err)
        else
            announceHire(player, persona, classId)
        end
    end

    local function talkHired(player, persona, hire)
        say(player, persona, 'greetHired', hire.classId)
        if not config.useClientAsk then
            local classId = rules.nextClass(hire.classId)
            local err = service.changeClass(player, persona.id, classId)
            if err then
                refuse(player, err)
                return
            end

            say(player, persona, 'change', classId)
            system(player, string.format('%s now fights as a %s. Talk again to change class; use Oust in the party list to dismiss.',
                persona.name, rules.className(classId)))
            return
        end

        local classId = askClass(player)
        if classId == nil then
            if askDismiss(player) then
                local name = service.dismiss(player, persona.id)
                if name then
                    say(player, persona, 'dismiss', hire.classId)
                    system(player, string.format('%s leaves your party.', name))
                end
            end
        elseif classId == hire.classId then
            say(player, persona, 'same', classId)
        else
            local err = service.changeClass(player, persona.id, classId)
            if err then
                refuse(player, err)
            else
                say(player, persona, 'change', classId)
            end
        end
    end

    -- Handles a talk event at a recruiter. Chat only; the menus are behind
    -- config.useClientAsk.
    function service.talk(player, personaId, triggerName)
        local persona = rules.getPersona(personaId)
        if triggerName == 'talkDefault' and persona then
            local hire = rules.findHire(readHires(player), persona.id)
            if hire then
                talkHired(player, persona, hire)
            else
                talkUnhired(player, persona)
            end
        end

        player:endEvent()
    end

    -----------------------------------
    -- GM command
    -----------------------------------

    local function list(player)
        local hires = readHires(player)
        local level = rules.trustLevel(player:getLevel())
        local allowed = rules.limitForLevel(level)
        local trusts = trustsOf(player)

        system(player, string.format('Companions: %d of %d hired at level %d.', #hires, allowed, level))
        for _, persona in ipairs(rules.personas) do
            local hire, index = rules.findHire(hires, persona.id)
            local state
            if not hire then
                state = string.format('available, default %s', rules.className(persona.defaultClass))
            else
                local suffix = ''
                if index > allowed then
                    suffix = ', waiting for a higher level'
                elseif not trustFor(trusts, persona.id) then
                    suffix = ', not summoned'
                end

                state = string.format('hired as %s%s', rules.className(hire.classId), suffix)
            end

            system(player, string.format('%s (%s): %s', persona.name, persona.race, state))
        end
    end

    -- Owner orders: attack uses the caller's cursor target.
    local ORDER_VERBS = { attack = true, heel = true, stay = true, guard = true, release = true }

    local function orderText(verb, targetName)
        if verb == 'attack' then
            return string.format('attacks %s.', targetName)
        elseif verb == 'heel' then
            return 'comes to heel.'
        elseif verb == 'stay' then
            return 'holds position.'
        elseif verb == 'guard' then
            return 'guards this spot.'
        end

        return 'returns to following you.'
    end

    -- Gives one order to a persona's trust, or to every trust for 'all'. Returns
    -- a sentence for the usage reporter when the input is malformed.
    local function order(player, rest)
        -- A persona may be a full name, so the verb is the first word after the first that is one.
        local words = {}
        for word in string.gmatch(rest, '%S+') do
            words[#words + 1] = word
        end

        local verb, who, extra
        for index = 2, #words do
            if ORDER_VERBS[string.lower(words[index])] then
                verb = string.lower(words[index])
                who = table.concat(words, ' ', 1, index - 1)
                extra = table.concat(words, ' ', index + 1)
                break
            end
        end

        if not verb then
            return 'Usage: order <persona|all> <attack|heel|stay|guard [radius]|release>.'
        end

        local spec = { kind = verb }
        local targetName = ''
        if verb == 'attack' then
            local target = player:getCursorTarget()
            if not target then
                refuse(player, 'Target a monster first.')
                return nil
            end

            spec.target = target:getID()
            targetName = target:getName()
        elseif verb == 'guard' and extra ~= '' then
            spec.radius = tonumber(extra)
            if not spec.radius or spec.radius < 1 or spec.radius > 30 then
                return 'A guard radius is 1 to 30.'
            end
        end

        local trusts = trustsOf(player)
        local picked = {}
        if rules.normalize(who) == 'all' then
            picked = trusts
        else
            local persona = rules.findPersona(who)
            if not persona then
                return string.format('Unknown companion "%s".', who)
            end

            local trust = trustFor(trusts, persona.id)
            if trust then
                picked[1] = trust
            end
        end

        local given = 0
        for _, trust in ipairs(picked) do
            if player:orderTrust(trust.id, spec) then
                given = given + 1
                if trust.persona then
                    system(player, string.format('%s %s', trust.persona.name, orderText(verb, targetName)))
                end
            end
        end

        if given == 0 then
            refuse(player, 'No companion is here to take that order.')
        end

        return nil
    end

    -----------------------------------
    -- GM verbs
    -----------------------------------

    local GM_LEVEL = 3

    local function gmOnly(player, verb)
        if player:getGmLevel() >= GM_LEVEL then
            return true
        end

        refuse(player, string.format('%s needs GM level %d.', verb, GM_LEVEL))
        return false
    end

    local function trim(value)
        return string.match(value, '^%s*(.-)%s*$')
    end

    local function integerIn(text, low, high)
        local value = tonumber(text)
        if value == nil or value ~= math.floor(value) or value < low or value > high then
            return nil
        end

        return value
    end

    local function got(text)
        return text == '' and '' or string.format(' (got "%s")', text)
    end

    -- spawn <account> | <name> | <class> | <level> [| <job>]: a trust built
    -- from any saved character, outside the persona hires.
    local function spawnFromCharacter(player, text)
        if string.find(text, '%c') ~= nil then
            return 'A trust argument cannot hold control characters.'
        end

        local fields = {}
        for piece in string.gmatch(text .. '|', '([^|]*)|') do
            fields[#fields + 1] = trim(piece)
        end

        if #fields < 4 or #fields > 5 then
            return 'spawn needs an account, a name, a class and a level.'
        end

        if fields[1] == '' or fields[2] == '' then
            return 'The account and name cannot be empty.'
        end

        local classId = integerIn(fields[3], 1, 255)
        if classId == nil then
            return 'The class must be 1 to 255' .. got(fields[3]) .. '.'
        end

        local level = integerIn(fields[4], 1, 50)
        if level == nil then
            return 'The level must be 1 to 50' .. got(fields[4]) .. '.'
        end

        local jobId = 0
        if fields[5] ~= nil then
            jobId = integerIn(fields[5], 0, 255)
            if jobId == nil then
                return 'The job must be 0 to 255' .. got(fields[5]) .. '.'
            end
        end

        if not player:spawnTrust({ account = fields[1], name = fields[2], classId = classId, jobId = jobId, level = level }) then
            refuse(
                player,
                'The request was refused. A caller holds at most 7 trusts, and none inside a battle tutorial.'
            )
            return nil
        end

        system(player, string.format('Requested a trust of %s.', fields[2]))
        return nil
    end

    -- Runs one !trust line. Returns a sentence for the usage reporter when the
    -- input is malformed; refusals of valid input are sent here.
    function service.run(player, argument)
        local verb, rest = string.match(argument or '', '^%s*(%S+)%s*(.-)%s*$')
        verb = verb and string.lower(verb) or 'list'
        rest = rest or ''

        if verb == 'list' then
            list(player)
            return nil
        end

        if verb == 'order' then
            return order(player, rest)
        end

        if verb == 'spawn' then
            if not gmOnly(player, verb) then
                return nil
            end

            return spawnFromCharacter(player, rest)
        end

        if verb == 'ids' or verb == 'clear' then
            if rest ~= '' then
                return string.format('"%s" takes no arguments.', verb)
            end

            if not gmOnly(player, verb) then
                return nil
            end

            if verb == 'clear' then
                system(player, string.format('Requested dismissing %d trusts.', player:clearTrusts()))
            else
                local ids = player:getTrusts()
                local parts = {}
                for _, id in ipairs(ids) do
                    parts[#parts + 1] = string.format('0x%X', id)
                end

                system(player, string.format('%d trusts%s%s.', #ids, #ids > 0 and ': ' or '', table.concat(parts, ', ')))
            end

            return nil
        end

        if verb == 'off' then
            service.dismissAll(player)
            system(player, 'Companions dismissed.')
            return nil
        end

        if verb == 'party' then
            -- Removed trusts leave the party roster only after the World confirms,
            -- so replacements cannot follow a clear in the same dispatch.
            if #trustsOf(player) > 0 then
                refuse(player, 'Companions are already with you. Run "!trust off" first, then "!trust party".')
                return nil
            end

            service.dismissAll(player)
            local hired = 0
            local pending = 0
            for _, entry in ipairs(service.partySet) do
                local persona = rules.getPersona(entry[1])
                local err, spawned = service.hire(player, entry[1], entry[2], pending)
                if err then
                    refuse(player, string.format('%s: %s', persona.name, err))
                else
                    hired = hired + 1
                    if spawned then
                        pending = pending + 1
                    end
                end
            end

            system(player, string.format('%s hired at level %d.', rules.companions(hired), rules.trustLevel(player:getLevel())))
            return nil
        end

        if verb == 'dismiss' then
            if rest == '' then
                return 'A persona name or "all" is required.'
            end

            if rules.normalize(rest) == 'all' then
                local count = #readHires(player)
                service.dismissAll(player)
                if count == 0 then
                    refuse(player, 'You have no companions.')
                else
                    system(player, string.format('%s dismissed.', rules.companions(count)))
                end

                return nil
            end

            local persona = rules.findPersona(rest)
            if not persona then
                return string.format('Unknown companion "%s".', rest)
            end

            local name, result = service.dismiss(player, persona.id)
            if name then
                say(player, persona, 'dismiss', result.classId)
                system(player, string.format('%s leaves your party.', name))
            else
                refuse(player, result)
            end

            return nil
        end

        if verb ~= 'hire' and verb ~= 'class' then
            return string.format('Unknown trust verb "%s".', verb)
        end

        local personaText, classId = rules.splitPersonaAndClass(rest)
        if personaText == '' then
            return 'A persona name is required.'
        end

        local persona = rules.findPersona(personaText)
        if not persona then
            return string.format('Unknown companion "%s".', personaText)
        end

        if verb == 'class' then
            if not classId then
                return 'A class or job is required, such as GLA or PLD.'
            end

            local err = service.changeClass(player, persona.id, classId)
            if err then
                refuse(player, err)
            else
                say(player, persona, 'change', classId)
            end

            return nil
        end

        classId = classId or persona.defaultClass
        local err = service.hire(player, persona.id, classId)
        if err then
            refuse(player, err)
        else
            announceHire(player, persona, classId)
        end

        return nil
    end

    return service
end
