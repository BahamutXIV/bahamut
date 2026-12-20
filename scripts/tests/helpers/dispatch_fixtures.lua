-----------------------------------
-- Dispatch Spec Fixtures
-----------------------------------

if bahamut and bahamut.test and bahamut.test.dispatch and bahamut.test.dispatch.loadQuest then
    return bahamut.test.dispatch
end

bahamut = bahamut or {}
bahamut.test = bahamut.test or {}
bahamut.test.dispatch = bahamut.test.dispatch or {}

-- Shared by the main_scenario dispatch_*.lua specs. Resets quest dispatch
-- (unless options.reset is false) and optionally reloads the tutorial flow
-- before loading the row's quest script.
local function loadDispatchQuest(row, options)
    options = options or {}
    if options.reset ~= false then
        bahamut.questDispatch.reset()
    end

    if options.tutorial then
        dofile('scripts/globals/tutorial.lua')
    end

    assert(type(row.questPath) == 'string', 'dispatch row must provide questPath')
    local chunk, err = loadfile(row.questPath)
    assert(chunk, err)
    return chunk()
end

bahamut.test.dispatch.loadQuest = loadDispatchQuest

-- Shared by the side city specs, which load their quest script through the
-- ambient environment rather than a fresh chunk.
local function loadDispatchScript(row)
    return dofile(row.questPath)
end

bahamut.test.dispatch.loadScript = loadDispatchScript

-- Returns the NPC entry, the zone table that holds it, and the owning section,
-- because a completion may sit on either the entry or the section.
local function npcRoute(quest, zoneId, name)
    for _, section in ipairs(quest.sections or {}) do
        local npcs = section[zoneId]
        local entry = npcs and npcs[name]
        if entry then
            -- A single-hook NPC declares its action directly; registration
            -- wraps it, so read both forms as the hook table they become.
            if bahamut.actionParser.isAction(entry) then
                entry = { onTrigger = entry }
            end

            return entry, npcs, section
        end
    end
end

bahamut.test.dispatch.npcRoute = npcRoute
