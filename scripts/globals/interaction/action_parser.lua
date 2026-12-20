-----------------------------------
-- Action Parser
-- Shorthand-definition parsing only: converts a declaration-literal action
-- (event/message/lambda/door/sequence table) into a concrete action object.
-----------------------------------

bahamut = bahamut or {}
bahamut.actionParser = bahamut.actionParser or {}

local actionParser = bahamut.actionParser

require('globals/interaction/actions/action')
require('globals/interaction/actions/lambdaaction')
require('globals/interaction/actions/noaction')
require('globals/interaction/actions/event')
require('globals/interaction/actions/message')
require('globals/interaction/actions/sequence')

local function parseShorthand(definition)
    local info = definition.event or definition.cutscene
    if info ~= nil then
        local unpackFn = (table and table.unpack) or unpack
        local event = Event:new(info, unpackFn(definition.options or {}))
        if definition.actor ~= nil then event:actor(definition.actor) end

        return event
    end

    info = definition.text or definition.message
    if info ~= nil then
        local unpackFn = (table and table.unpack) or unpack
        local message = Message:new(info, unpackFn(definition.options or {}))
        if definition.face ~= nil then message:face(definition.face) end

        return message
    end

    if type(definition.lambda) == 'function' or type(definition.action) == 'function' then
        return LambdaAction:new(definition.lambda or definition.action)
    end

    if #definition > 0 and type(definition[1]) == 'table' then
        return Sequence:new(definition)
    end

    local door = definition.open
    if door == nil then door = definition.door end

    if door ~= nil then
        return LambdaAction:new(function()
            return door and -1 or 0
        end)
    end

    return nil
end

-- An action is told from a declaration table by the marker every action
-- constructor sets, with the perform method covering a hand-built one. Every
-- caller that has to make that distinction asks here.
function actionParser.isAction(value)
    return type(value) == 'table' and
        (value._isAction == true or type(value.perform) == 'function')
end

function actionParser.parseActionDef(actionDef)
    if type(actionDef) == 'function' then
        return actionDef
    end

    if type(actionDef) ~= 'table' then
        return nil
    end

    if actionDef.onTrigger then
        return nil
    end

    if actionParser.isAction(actionDef) then
        return actionDef
    end

    local action = parseShorthand(actionDef)
    if not action then return nil end

    return action
end
return actionParser
