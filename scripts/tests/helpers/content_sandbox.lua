-----------------------------------
-- Content Test Sandbox
-- Runs the content base class inside a spec's sandbox environment, so the
-- base reads that environment's fake sendSignal and proxy bahamut table
-- instead of the host's.
-----------------------------------

if bahamut and bahamut.test and bahamut.test.content and bahamut.test.content.load then
    return bahamut.test.content
end

bahamut = bahamut or {}
bahamut.test = bahamut.test or {}
bahamut.test.content = bahamut.test.content or {}

local basePath = 'scripts/globals/interaction/content.lua'

-- Loads the base into env and returns its Content and Instance classes. The
-- env must carry error, type, pairs, math, setmetatable, rawget and rawset,
-- a bahamut table, and a sendSignal if the duty raises signals. It gains the
-- host's ipairs and unpack when it lacks them. The helpers read
-- getWorldMaster and getWorldManager from the env at call time, so those stay
-- the spec's fakes.
function bahamut.test.content.load(env)
    local chunk, err = loadfile(basePath)
    assert(chunk, err)
    setfenv(chunk, env)
    for _, name in ipairs({ 'ipairs', 'unpack' }) do
        if rawget(env, name) == nil then
            rawset(env, name, _G[name])
        end
    end

    -- The base keeps an existing class across a reload, so an env reading
    -- through to the host would apply the host's class and its sendSignal.
    rawset(env, 'Content', false)
    rawset(env, 'Instance', false)
    -- A sandbox bahamut that proxies the host's would otherwise hand the base
    -- the host's run tables. A table that already holds content keeps it, so
    -- duties loaded into one world share their runs.
    local sandboxBahamut = rawget(env, 'bahamut')
    if type(sandboxBahamut) == 'table' and sandboxBahamut ~= bahamut then
        rawset(sandboxBahamut, 'content', rawget(sandboxBahamut, 'content') or {})
    end

    chunk()
    return env.Content, env.Instance
end

return bahamut.test.content
