-----------------------------------
-- Spec: the first class quest step that needs each gated or restored actor
-----------------------------------

if not (bahamut and bahamut.test and bahamut.test.walkthrough) then
    dofile('scripts/tests/helpers/walkthrough.lua')
end

dofile('scripts/enum/quest.lua')
dofile('scripts/enum/zone.lua')

local echo = 'PrivateAreaMasterPast'

local function walkAt(zoneId, questId, prog, privateArea, privateLevel)
    local p = bahamut.test.walkthrough.start(
        {
            zoneId = zoneId,
            quests = { { id = questId, phase = prog } },
            privateArea = privateArea,
            privateAreaType = privateLevel,
            gmLevel = 3,
        })
    p.player:seedCharVar('Quest[' .. questId .. ']Prog', prog)
    return p
end

local function touch(p, zoneId, uniqueId, push, privateArea, privateLevel)
    local actorId = p.app:scriptActorId(zoneId, uniqueId, privateArea or '', privateLevel or 0)
    assert(actorId ~= 0, uniqueId .. ' must resolve from production data')
    return p:trigger(actorId, push and 'pushDefault' or 'talkDefault', push and 'push' or 'talk')
        :expectSucceeded()
end

describe('class quest placement first steps', function()
    local archer = bahamut.quest.class.archer
    local fisher = bahamut.quest.class.fisher
    local gladiator = bahamut.quest.class.gladiator
    local pugilist = bahamut.quest.class.pugilist
    local conjurer = bahamut.quest.class.conjurer
    local marauder = bahamut.quest.class.marauder
    local zone = bahamut.zone

    local talks =
    {
        { 'Filling the Quiver',      archer.FILLING_THE_QUIVER,        0,  zone.GRIDANIA_206,      'Keelty',          'processEvent010' },
        { 'The Foreboding Forest',   archer.THE_FOREBODING_FOREST,     0,  zone.GRIDANIA_206,      'Keelty',          'processEvent010' },
        { 'There Can Be Only One',   archer.THERE_CAN_BE_ONLY_ONE,     45, zone.GRIDANIA_206,      'Keelty',          'processEvent040' },
        { 'The Beast of the Barrel', fisher.THE_BEAST_OF_THE_BARREL,   0,  zone.LIMSA_LOMINSA_230, 'Sisipu',          'processEvent010' },
        { 'Polishing the Mast',      fisher.POLISHING_THE_MAST,        25, zone.LIMSA_LOMINSA_230, 'Sisipu',          'processEvent040' },
        { 'Unalienable Rights',      gladiator.UNALIENABLE_RIGHTS,     40, zone.ULDAH_209,         'Gla300_Yoyobina', 'processEvent065' },
        { 'Thrill of the Fight',     gladiator.THRILL_OF_THE_FIGHT,    0,  zone.ULDAH_209,         'Gla300_Yoyobina', 'processEvent003' },
        { 'Here There Be Pirates',   pugilist.HERE_THERE_BE_PIRATES,   60, zone.ULDAH,             'Pgl300_Hurrey',   'processEvent060' },
        { 'Two Sides to Every Chip', pugilist.TWO_SIDES_TO_EVERY_CHIP, 0,  zone.ULDAH,             'Pgl300_Hurrey',   'processEvent020' },
        {
            'Good Knight Sweet Dreams',
            conjurer.GOOD_KNIGHT_SWEET_DREAMS,
            30,
            zone.COERTHAS_EASTERN_LOWLANDS,
            'Gc_1000370',
            'processEvent040',
        },
    }

    for _, case in ipairs(talks) do
        local title, questId, prog, zoneId, uniqueId, event = unpack(case)
        it(title .. ' talks to ' .. uniqueId, function()
            local p = walkAt(zoneId, questId, prog)
            touch(p, zoneId, uniqueId):expectDelegatedEvent(event)
        end)
    end

    -- Two-man Crew cannot be finished, so the quest is preloaded past its offer.
    it("Captain's Orders opens its first door", function()
        local p = walkAt(zone.LIMSA_LOMINSA_230, marauder.CAPTAINS_ORDERS, 0)
        touch(p, zone.LIMSA_LOMINSA_230, 'Exc306_First_Door', true)
            :expectDelegatedEvent('contentsJoinAskInBasaClass')
    end)

    it('The Call of Nature enters the fane', function()
        local p = walkAt(zone.GRIDANIA_206, conjurer.THE_CALL_OF_NATURE, 0)
        touch(p, zone.GRIDANIA_206, 'Cnj306_Fane_Entry', true):assertPrivateArea(echo, 0)
    end)

    it('The Call of Nature hears Ingram inside the fane', function()
        local p = walkAt(zone.GRIDANIA_206, conjurer.THE_CALL_OF_NATURE, 0, echo, 0)
        touch(p, zone.GRIDANIA_206, 'Cnj306_Ingram', false, echo, 0):expectDelegatedEvent('processEvent010')
    end)

    it('The Call of Nature reaches the wolf entry inside the private area', function()
        local p = walkAt(zone.CENTRAL_SHROUD, conjurer.THE_CALL_OF_NATURE, 60, echo, 0)
        touch(p, zone.CENTRAL_SHROUD, 'Cnj306_Wolf_Entry', true, echo, 0)
            :expectDelegatedEvent('contentsJoinAskInBasaClass')
    end)
end)
