-----------------------------------
-- Log Test Sandbox
-- The spec state has no host bahamut.log. bahamut.test.log.new returns a
-- stand-in with the same four writers; pass a table to record the lines.
-----------------------------------

bahamut = bahamut or {}
bahamut.test = bahamut.test or {}
bahamut.test.log = bahamut.test.log or {}

-- Each writer appends { level = ..., message = ... } to lines when given one.
function bahamut.test.log.new(lines)
    local log = {}
    for _, level in ipairs({ 'debug', 'info', 'warn', 'error' }) do
        log[level] = function(message)
            assert(type(message) == 'string', 'bahamut.log.' .. level .. ' takes a string')
            if lines ~= nil then
                lines[#lines + 1] = { level = level, message = message }
            end
        end
    end

    return log
end

return bahamut.test.log
