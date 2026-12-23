-----------------------------------
-- Spec: Actor onSpawn Call Sites
-----------------------------------

dofile('scripts/enum/enpc_class.lua')

describe('zone NPC onSpawn call sites', function()
    local oldDispatch

    before_each(function()
        oldDispatch = bahamut.questDispatch
    end)

    after_each(function()
        bahamut.questDispatch = oldDispatch
    end)

    local simpleEntries =
    {
        { path = 'scripts/zones/Gridania/npcs/Miounne.lua',                            name = 'Miounne' },
        { path = 'scripts/zones/Gridania/npcs/The_Roost_Bed.lua',                      name = 'The_Roost_Bed' },
        { path = 'scripts/zones/Gridania/npcs/Vkorolon.lua',                           name = 'Vkorolon' },
        { path = 'scripts/zones/Limsa_Lominsa/npcs/Bodenolf.lua',                      name = 'Bodenolf' },
        { path = 'scripts/zones/Limsa_Lominsa/npcs/FSH_Trigger.lua',                   name = 'FSH_Trigger' },
        { path = 'scripts/zones/Limsa_Lominsa/npcs/Man0l1_Baderon.lua',                name = 'Man0l1_Baderon' },
        { path = 'scripts/zones/Limsa_Lominsa/npcs/Man0l1_Bodenolf.lua',               name = 'Man0l1_Bodenolf' },
        { path = 'scripts/zones/Limsa_Lominsa/npcs/Man0l1_Hnaanza.lua',                name = 'Man0l1_Hnaanza' },
        { path = 'scripts/zones/Limsa_Lominsa/npcs/Man0l1_Trigger_Armbsm.lua',         name = 'Man0l1_Trigger_Armbsm' },
        { path = 'scripts/zones/Limsa_Lominsa/npcs/Mizzenmast_Bed.lua',                name = 'Mizzenmast_Bed' },
        { path = 'scripts/zones/Limsa_Lominsa/npcs/Mytesyn.lua',                       name = 'Mytesyn' },
        { path = 'scripts/zones/Limsa_Lominsa/npcs/Nnmulika.lua',                      name = 'Nnmulika' },
        { path = 'scripts/zones/Limsa_Lominsa/npcs/Baderon.lua',                       name = 'Baderon' },
        { path = 'scripts/zones/Lower_La_Noscea/npcs/Man0l1_Fld1_Sisipu.lua',          name = 'Man0l1_Fld1_Sisipu' },
        { path = 'scripts/zones/Lower_La_Noscea/npcs/Man0l1_Fld1_Windworn_Corpse.lua', name = 'Man0l1_Fld1_Windworn_Corpse' },
        { path = 'scripts/zones/Lower_La_Noscea/npcs/Ryssfloh.lua',                    name = 'Ryssfloh' },
        { path = 'scripts/zones/Uldah/npcs/Hourglass_Bed.lua',                         name = 'Hourglass_Bed' },
        { path = 'scripts/zones/Uldah/npcs/Kopuru_Fupuru.lua',                         name = 'Kopuru_Fupuru' },
        { path = 'scripts/zones/Uldah/npcs/Momodi.lua',                                name = 'Momodi' },
        { path = 'scripts/zones/Uldah/npcs/Otopa_Pottopa.lua',                         name = 'Otopa_Pottopa' },
        { path = 'scripts/actor_templates/populace/PopulaceStandard.lua',              name = 'PopulaceStandard' },
        { path = 'scripts/actor_templates/populace/PopulaceSnpcStandard.lua',          name = 'PopulaceSnpcStandard' },
        { path = 'scripts/actor_templates/object/ObjectBed.lua',                       name = 'ObjectBed' },
    }

    for _, entry in ipairs(simpleEntries) do
        it(entry.path .. ' applies its spawn graphic without arming a push', function()
            local calls = {}
            bahamut.questDispatch =
            {
                registerTopic = function(topic)
                    assert(topic.actorClassId == bahamut.enpcClass.MIOUNNE and topic.staticActor == 'Trl0g1')
                end,
                applySpawnGraphic = function(_player, _npc, name, clearUnmatched)
                    calls[#calls + 1] = { 'spawn', name, clearUnmatched }
                end,
            }
            local entity = dofile(entry.path)
            local player =
            {
                setEventStatus = function() calls[#calls + 1] = { 'setEventStatus' } end,
            }
            local npc = { actorName = entry.name }

            entity.onSpawn(player, npc)

            local sawSpawn, sawSetEventStatus
            for _, call in ipairs(calls) do
                if call[1] == 'spawn' then sawSpawn = call end

                if call[1] == 'setEventStatus' then sawSetEventStatus = true end
            end

            assert(sawSpawn and sawSpawn[3] == false,
                entry.path .. ' onSpawn must apply its spawn graphic with clearUnmatched = false')
            assert(sawSpawn and sawSpawn[2] == entry.name,
                entry.path .. ' onSpawn must apply its own actor name, got ' .. tostring(sawSpawn and sawSpawn[2]))
            assert(not sawSetEventStatus,
                entry.path .. ' onSpawn must not arm a push via setEventStatus')
        end)
    end

    -- Unlike the fixed triggers above, this entrance circle is walked by
    -- every player leaving the city, so it only arms when an active route
    -- (the Treasures of the Main escort section) actually claims it.
    local pushPath = 'scripts/zones/Lower_La_Noscea/npcs/Seafld0_Push_Limsa_Entrance.lua'

    local function runPushOnSpawn(routeFound)
        local calls = {}
        bahamut.questDispatch =
        {
            applySpawnGraphic = function(_player, _npc, name, clearUnmatched)
                calls[#calls + 1] = { 'spawn', name, clearUnmatched }
            end,
            findActiveRoute = function(_player, name)
                calls[#calls + 1] = { 'findActiveRoute', name }
                if routeFound then
                    return { entry = {} }
                end

                return nil
            end,
        }
        local entity = dofile(pushPath)
        local player =
        {
            setEventStatus = function(_self, _npc, trigger, active, armed)
                calls[#calls + 1] = { 'setEventStatus', trigger, active, armed }
            end,
        }
        local npc = { actorName = 'Seafld0_Push_Limsa_Entrance' }

        entity.onSpawn(player, npc)
        return calls
    end

    it(pushPath .. ' arms the push only when an active route claims it', function()
        local calls = runPushOnSpawn(true)
        local sawSpawn, sawStatus
        for _, call in ipairs(calls) do
            if call[1] == 'spawn' then sawSpawn = call end

            if call[1] == 'setEventStatus' then sawStatus = call end
        end

        assert(sawSpawn and sawSpawn[3] == false,
            'onSpawn must apply its spawn graphic with clearUnmatched = false')
        assert(sawStatus and sawStatus[3] == true and sawStatus[4] == 0x2,
            'onSpawn must arm the push when an active route claims it')
    end)

    it(pushPath .. ' leaves the push disarmed with no active route', function()
        local calls = runPushOnSpawn(false)
        local sawSpawn, sawStatus
        for _, call in ipairs(calls) do
            if call[1] == 'spawn' then sawSpawn = call end

            if call[1] == 'setEventStatus' then sawStatus = call end
        end

        assert(sawSpawn and sawSpawn[3] == false,
            'onSpawn must apply its spawn graphic with clearUnmatched = false')
        assert(sawStatus and sawStatus[3] == false and sawStatus[4] == 0x2,
            'onSpawn must leave the push disarmed with no active route')
    end)
end)
