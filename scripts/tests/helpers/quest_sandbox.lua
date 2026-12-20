-----------------------------------
-- Quest Test Sandbox
-- Runs the Quest scene methods inside a spec's sandbox environment, so they
-- read that environment's fake callClientFunction, getStaticActor and bahamut
-- table instead of the host's.
-----------------------------------

if bahamut and bahamut.test and bahamut.test.questScene and bahamut.test.questScene.load then
    return bahamut.test.questScene
end

bahamut = bahamut or {}
bahamut.test = bahamut.test or {}
bahamut.test.questScene = bahamut.test.questScene or {}

local scenePath = 'scripts/globals/interaction/quest_scene.lua'

-- The scene methods as a table, their chunk bound to env. A name env lacks
-- falls back to the host, since a sandbox env need not carry ipairs or unpack.
local function methodsFor(env)
    local chunk, err = loadfile(scenePath)
    assert(chunk, err)
    local methods = {}
    setfenv(chunk, setmetatable({ Quest = methods },
        {
            __index = function(_, key)
                local value = env[key]
                if value ~= nil then
                    return value
                end

                return _G[key]
            end,
        }))
    chunk()
    return methods
end

-- For a stand-in definition: gives it the env-bound methods.
function bahamut.test.questScene.install(quest, env)
    for name, method in pairs(methodsFor(env)) do
        rawset(quest, name, method)
    end

    return quest
end

-- For a sandbox whose quest chunks use the real Quest: env.Quest builds real
-- definitions that carry the env-bound methods, so a chunk's factories and
-- handlers read the env's fakes, as its own locals do.
function bahamut.test.questScene.load(env)
    local methods = methodsFor(env)
    local class = setmetatable({}, { __index = Quest })
    class.new = function(_self, ...)
        local quest = Quest.new(Quest, ...)
        for name, method in pairs(methods) do
            rawset(quest, name, method)
        end

        return quest
    end

    rawset(env, 'Quest', class)
end

return bahamut.test.questScene
