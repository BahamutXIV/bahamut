-----------------------------------
-- Spec: Quest Grammar Entity Sandbox
-----------------------------------

dofile('scripts/enum/quest.lua')
dofile('scripts/enum/enpc_class.lua')
dofile('scripts/enum/quest_icon.lua')
dofile('scripts/enum/journal_marker.lua')

describe('converted quest grammar under the entity sandbox', function()
    local fixture =
    'src/test/tests/fixtures/lua/quest_grammar/quests/Sandbox_Parity_Quest.lua'
    local entity = bahamut.test.msq.entity

    it('drives a converted beat through the completion shorthand', function()
        local env, rec, player, actor = entity.makeSandbox()
        local quest = entity.loadEntity(fixture, env)

        assert(quest.questId == bahamut.quest.side.THE_USUAL_SUSPECT,
            'the sandbox constructor records the declared quest id')

        entity.drive(quest, player, actor)

        assert(rec.vars['Quest[' .. quest.questId .. ']ToldTheTale'] == 1,
            'the player form of a flag write must reach the owned handle')
        assert(entity.callsContain(rec, 'transition:fixture:told'),
            'the completion shorthand must reach the engine transition; calls: '
            .. table.concat(rec.calls, ','))
        assert(rec.transitionCause == 'coroutineComplete' and rec.prog == 1,
            'the shorthand must carry the armed provenance and advance Prog')
        assert(entity.callsContain(rec, 'updateENpcs') and
            entity.callsContain(rec, 'endEvent'),
            'the beat must reach the handle operations it declares')
    end)

    it('drives the section declarations a converted file writes', function()
        local env, rec, player = entity.makeSandbox()
        local quest = entity.loadEntity(fixture, env)
        local section = quest.sections[1]

        assert(#quest.sections == 1 and #quest.offers == 1,
            'both declaration literals must survive the load')
        assert(section.check(player, 0) == true,
            'a literal check reads the player form of its flag')
        assert(quest.offers[1][bahamut.zone.ULDAH]['Broker'].eventName ==
            'processEventFixture000',
            'an offers literal keeps its declared action')

        local zone = section[bahamut.zone.ULDAH]
        assert(zone['Broker'].eventName == 'processEventFixture001',
            'a bare NPC action carries the event it was declared with')
        zone.onFinish['processEventFixture001'](
            player, {}, player:getQuest(quest.questId))
        assert(rec.vars['Quest[' .. quest.questId .. ']MetTheBroker'] == 1,
            'setFlagAction must write the declared CharVar in the sandbox')
        assert(section.check(player, 0) == false,
            'the written flag must close its own section')
    end)

    it('fills the framework defaults of a tutorial declaration', function()
        local env, _rec, player = entity.makeSandbox()
        local quest = entity.loadEntity(fixture, env)

        assert(quest.openingTutorial.finalEvent == 'processEventFixture002',
            'the declaration must survive the load')
        assert(quest.openingTutorial.getQuest(player).questId == quest.questId,
            'the sandbox must fill the default tutorial lookup')
        assert(type(quest.openingTutorial.delegate) == 'function',
            'the sandbox must fill the default tutorial delegate')
    end)

    it('resolves enum members the sandbox does not list itself', function()
        local env = entity.makeSandbox()
        local sandboxed = env.bahamut

        assert(sandboxed.quest.side.THE_USUAL_SUSPECT ==
            bahamut.quest.side.THE_USUAL_SUSPECT,
            'a side-quest id must resolve from the loaded enum')
        assert(sandboxed.enpcClass.CECILIA == bahamut.enpcClass.CECILIA and
            bahamut.enpcClass.CECILIA ~= 0,
            'an ENpc member must resolve to its loaded id')
        assert(sandboxed.journalMarker.courtInTheSands.MOMODI ==
            bahamut.journalMarker.courtInTheSands.MOMODI,
            'a marker namespace must resolve from the loaded enum')
        assert(sandboxed.zone.GRIDANIA == 155 and
            sandboxed.zone.WEST_SHROUD == bahamut.zone.WEST_SHROUD,
            'a listed zone keeps its value and an unlisted one resolves')

        local ok, err = pcall(function() return sandboxed.enpcClass.NOT_AN_ENPC end)
        assert(not ok and tostring(err):find('bahamut.enpcClass.NOT_AN_ENPC is not a member of the loaded enum', 1, true),
            'an unknown ENpc member must raise rather than answer a stand-in: ' .. tostring(err))

        ok, err = pcall(function() return sandboxed.journalMarker.notAQuest end)
        assert(not ok and tostring(err):find('bahamut.journalMarker.notAQuest is not a member of the loaded enum', 1, true),
            'an unknown marker namespace must raise rather than answer a stand-in: ' .. tostring(err))
    end)
end)
