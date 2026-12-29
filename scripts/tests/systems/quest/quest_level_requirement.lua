-----------------------------------
-- Spec: Quest Level Requirement
-----------------------------------

describe('Quest:meetsLevelRequirement eligibility matrix', function()
    -- Synthetic quest ids stay well above the retail id range so this spec
    -- never collides with a promoted row; each test registers its own
    -- _levelReqById entry directly, the same shape the codegen emits from
    -- data/quests.yaml, instead of depending on which real quest currently
    -- carries which eligibility type. Each test's body also calls
    -- Quest:new(questId), which registers into bahamut.quest._byQuestId as a
    -- side effect, so that key is saved and restored here too, or the
    -- synthetic quest would leak into every later spec.
    local function withLevelReq(questId, entry, body)
        local previousLevelReq = bahamut.quest._levelReqById[questId]
        local previousByQuestId = bahamut.quest._byQuestId[questId]
        bahamut.quest._levelReqById[questId] = entry
        local ok, err = pcall(body)
        bahamut.quest._levelReqById[questId] = previousLevelReq
        bahamut.quest._byQuestId[questId] = previousByQuestId
        if not ok then
            error(err, 0)
        end
    end

    local function makePlayer(overrides)
        local player =
        {
            getClassLevel = function() return 0 end,
            isDiscipleOfWar = function() return false end,
            isDiscipleOfMagic = function() return false end,
            isDiscipleOfLand = function() return false end,
            isDiscipleOfHand = function() return false end,
            getClass = function() return 0 end,
        }
        for key, value in pairs(overrides or {}) do
            player[key] = value
        end

        return player
    end

    it('type all passes and fails at the exact boundary level', function()
        withLevelReq(999101, { level = 20, eligibility = { type = 'all' } }, function()
            local quest = Quest:new(999101)
            local atLevel = makePlayer({ getClassLevel = function() return 20 end })
            assert(quest:meetsLevelRequirement(atLevel) == true,
                'a player at the exact required level should pass')

            local belowLevel = makePlayer({ getClassLevel = function() return 19 end })
            assert(quest:meetsLevelRequirement(belowLevel) == false,
                'a player one level below the requirement should fail')
        end)
    end)

    it('type discipline war_or_magic matches Disciples of War or Magic only', function()
        withLevelReq(999102,
            { level = 25, eligibility = { type = 'discipline', discipline = 'war_or_magic' } },
            function()
                local quest = Quest:new(999102)
                local warPlayer = makePlayer(
                    {
                        getClassLevel = function() return 25 end,
                        isDiscipleOfWar = function() return true end,
                    })
                assert(quest:meetsLevelRequirement(warPlayer) == true,
                    'an active Discipline of War should match war_or_magic')

                local magicPlayer = makePlayer(
                    {
                        getClassLevel = function() return 25 end,
                        isDiscipleOfMagic = function() return true end,
                    })
                assert(quest:meetsLevelRequirement(magicPlayer) == true,
                    'an active Discipline of Magic should match war_or_magic')

                local otherPlayer = makePlayer({ getClassLevel = function() return 25 end })
                assert(quest:meetsLevelRequirement(otherPlayer) == false,
                    'a non-War/Magic active class should not match war_or_magic')
            end)
    end)

    it('type discipline land matches Disciples of the Land only', function()
        withLevelReq(999103,
            { level = 18, eligibility = { type = 'discipline', discipline = 'land' } },
            function()
                local quest = Quest:new(999103)
                local landPlayer = makePlayer(
                    {
                        getClassLevel = function() return 18 end,
                        isDiscipleOfLand = function() return true end,
                    })
                assert(quest:meetsLevelRequirement(landPlayer) == true,
                    'an active Discipline of the Land should match land')

                local otherPlayer = makePlayer({ getClassLevel = function() return 18 end })
                assert(quest:meetsLevelRequirement(otherPlayer) == false,
                    'a non-Land active class should not match land')
            end)
    end)

    it('type discipline hand matches Disciples of the Hand only', function()
        withLevelReq(999104,
            { level = 12, eligibility = { type = 'discipline', discipline = 'hand' } },
            function()
                local quest = Quest:new(999104)
                local handPlayer = makePlayer(
                    {
                        getClassLevel = function() return 12 end,
                        isDiscipleOfHand = function() return true end,
                    })
                assert(quest:meetsLevelRequirement(handPlayer) == true,
                    'an active Discipline of the Hand should match hand')

                local otherPlayer = makePlayer({ getClassLevel = function() return 12 end })
                assert(quest:meetsLevelRequirement(otherPlayer) == false,
                    'a non-Hand active class should not match hand')
            end)
    end)

    it('the hand exclusion list rejects an excluded active class and passes others', function()
        -- Matches the retail 'Waking the Spirit' row: Disciples of the Hand
        -- excluding Culinarian (class id 36).
        withLevelReq(999105,
            {
                level = 18,
                eligibility =
                {
                    type = 'discipline',
                    discipline = 'hand',
                    excludingClassIds = { 36 },
                },
            },
            function()
                local quest = Quest:new(999105)
                local excludedPlayer = makePlayer(
                    {
                        getClassLevel = function() return 18 end,
                        isDiscipleOfHand = function() return true end,
                        getClass = function() return 36 end,
                    })
                assert(quest:meetsLevelRequirement(excludedPlayer) == false,
                    'an excluded active class should fail even when otherwise eligible')

                local allowedPlayer = makePlayer(
                    {
                        getClassLevel = function() return 18 end,
                        isDiscipleOfHand = function() return true end,
                        getClass = function() return 41 end,
                    })
                assert(quest:meetsLevelRequirement(allowedPlayer) == true,
                    'a non-excluded Hand class should pass')
            end)
    end)

    it('a class quest needs its class active, whatever the discipline allows', function()
        withLevelReq(999108,
            {
                level = 20,
                classId = bahamut.classId.GLA,
                eligibility = { type = 'discipline', discipline = 'war_or_magic' },
            },
            function()
                local quest = Quest:new(999108)
                local function warrior(classId)
                    return makePlayer(
                        {
                            getClassLevel = function() return 20 end,
                            isDiscipleOfWar = function() return true end,
                            getClass = function() return classId end,
                        })
                end

                assert(quest:meetsLevelRequirement(warrior(bahamut.classId.GLA)) == true,
                    'a level 20 Gladiator should pass the Gladiator quest')
                assert(quest:meetsLevelRequirement(warrior(bahamut.classId.MRD)) == false,
                    'a level 20 Marauder should not take the Gladiator quest')
            end)
    end)

    it('every promoted class quest names its class', function()
        local allBark = bahamut.quest._levelReqById[bahamut.quest.class.gladiator.ALL_BARK_AND_NO_BITE]
        assert(allBark ~= nil and allBark.classId == bahamut.classId.GLA,
            'All Bark and No Bite should require Gladiator')
    end)

    it('type class with a trailing-class level needs both classes and the first one active', function()
        withLevelReq(999109,
            {
                level = 30,
                eligibility =
                {
                    type = 'class',
                    classId = bahamut.classId.MRD,
                    secondaryClassId = bahamut.classId.GLA,
                    secondaryLevel = 15,
                },
            },
            function()
                local quest = Quest:new(999109)
                local function marauder(active, marauderLevel, gladiatorLevel)
                    local levels =
                    {
                        [bahamut.classId.MRD] = marauderLevel,
                        [bahamut.classId.GLA] = gladiatorLevel,
                    }
                    return makePlayer(
                        {
                            getClass = function() return active end,
                            getClassLevel = function(_, classId) return levels[classId or active] or 0 end,
                        })
                end

                assert(quest:meetsLevelRequirement(marauder(bahamut.classId.MRD, 30, 15)) == true,
                    'an active Marauder 30 with Gladiator 15 should pass')
                assert(quest:meetsLevelRequirement(marauder(bahamut.classId.MRD, 29, 15)) == false,
                    'Marauder 29 should fail')
                assert(quest:meetsLevelRequirement(marauder(bahamut.classId.MRD, 30, 14)) == false,
                    'Gladiator 14 should fail')
                assert(quest:meetsLevelRequirement(marauder(bahamut.classId.GLA, 30, 50)) == false,
                    'a Gladiator must switch to Marauder first')
            end)
    end)

    it('the Warrior unlock promotes its Gladiator level', function()
        local row = bahamut.quest._levelReqById[bahamut.quest.job.warrior.PRIDE_AND_DUTY_WILL_TAKE_YOU_FROM_THE_MOUNTAIN]
        assert(row.level == 30 and row.eligibility.classId == bahamut.classId.MRD and
            row.eligibility.secondaryClassId == bahamut.classId.GLA and row.eligibility.secondaryLevel == 15,
            'quest 111201 should need Marauder 30 and Gladiator 15')
    end)

    it('the Black Mage unlock needs Thaumaturge 30 and Pugilist 15 as a Thaumaturge', function()
        local quest = Quest:new(bahamut.quest.job.blackMage.HEARING_VOICES)
        local function meets(thaumaturge, pugilist, active)
            local levels = { [bahamut.classId.THM] = thaumaturge, [bahamut.classId.PUG] = pugilist }
            return quest:meetsLevelRequirement(makePlayer(
                {
                    getClassLevel = function(_, classId) return levels[classId or active or bahamut.classId.THM] or 0 end,
                    getClass = function() return active or bahamut.classId.THM end,
                }))
        end

        assert(meets(30, 15) == true)
        assert(meets(29, 15) == false, 'Thaumaturge 29 is too low')
        assert(meets(30, 14) == false, 'Pugilist 14 is too low')
        assert(meets(30, 15, bahamut.classId.PUG) == false, 'the Thaumaturge must be the active class')
    end)

    it('the Monk unlock needs Pugilist 30 and Lancer 15 as a Pugilist', function()
        local quest = Quest:new(bahamut.quest.job.monk.BROTHER_FROM_ANOTHER_MOTHER)
        local function meets(pugilist, lancer, active)
            local levels = { [bahamut.classId.PUG] = pugilist, [bahamut.classId.LNC] = lancer }
            return quest:meetsLevelRequirement(makePlayer(
                {
                    getClassLevel = function(_, classId) return levels[classId or active or bahamut.classId.PUG] or 0 end,
                    getClass = function() return active or bahamut.classId.PUG end,
                }))
        end

        assert(meets(30, 15) == true)
        assert(meets(29, 15) == false, 'Pugilist 29 is too low')
        assert(meets(30, 14) == false, 'Lancer 14 is too low')
        assert(meets(30, 15, bahamut.classId.LNC) == false, 'the Pugilist must be the active class')
    end)

    it('the Bard unlock promotes its Conjurer level', function()
        local row = bahamut.quest._levelReqById[bahamut.quest.job.bard.A_SONG_OF_BARDS_AND_BOWMEN]
        assert(row.level == 30 and row.eligibility.classId == bahamut.classId.ARC and
            row.eligibility.secondaryClassId == bahamut.classId.CNJ and row.eligibility.secondaryLevel == 15,
            'quest 111301 should need Archer 30 and Conjurer 15')
    end)

    it('the Paladin unlock needs an active Gladiator 30 with Conjurer 15', function()
        local quest = Quest:new(bahamut.quest.job.paladin.PALADINS_PLEDGE)
        local function gladiator(active, gladiatorLevel, conjurerLevel)
            local levels =
            {
                [bahamut.classId.GLA] = gladiatorLevel,
                [bahamut.classId.CNJ] = conjurerLevel,
            }
            return makePlayer(
                {
                    getClass = function() return active end,
                    getClassLevel = function(_, classId) return levels[classId or active] or 0 end,
                })
        end

        assert(quest:meetsLevelRequirement(gladiator(bahamut.classId.GLA, 30, 15)) == true,
            'an active Gladiator 30 with Conjurer 15 should pass')
        assert(quest:meetsLevelRequirement(gladiator(bahamut.classId.GLA, 29, 15)) == false,
            'Gladiator 29 should fail')
        assert(quest:meetsLevelRequirement(gladiator(bahamut.classId.GLA, 30, 14)) == false,
            'Conjurer 14 should fail')
        assert(quest:meetsLevelRequirement(gladiator(bahamut.classId.CNJ, 30, 50)) == false,
            'a Conjurer must switch to Gladiator first')
    end)

    it('the Dragoon unlock needs an active Lancer 30 and Pugilist 15', function()
        local questId = bahamut.quest.job.dragoon.EYE_OF_THE_DRAGON
        local previous = bahamut.quest._byQuestId[questId]
        local quest = Quest:new(questId)
        local function lancer(active, lancerLevel, pugilistLevel)
            local levels =
            {
                [bahamut.classId.LNC] = lancerLevel,
                [bahamut.classId.PUG] = pugilistLevel,
            }
            return makePlayer(
                {
                    getClass = function() return active end,
                    getClassLevel = function(_, classId) return levels[classId or active] or 0 end,
                })
        end

        local ok, err = pcall(function()
            assert(quest:meetsLevelRequirement(lancer(bahamut.classId.LNC, 30, 15)) == true,
                'an active Lancer 30 with Pugilist 15 should pass')
            assert(quest:meetsLevelRequirement(lancer(bahamut.classId.LNC, 29, 15)) == false,
                'Lancer 29 should fail')
            assert(quest:meetsLevelRequirement(lancer(bahamut.classId.LNC, 30, 14)) == false,
                'Pugilist 14 should fail')
            assert(quest:meetsLevelRequirement(lancer(bahamut.classId.PUG, 30, 50)) == false,
                'a Pugilist must switch to Lancer first')
        end)
        bahamut.quest._byQuestId[questId] = previous
        if not ok then
            error(err, 0)
        end
    end)

    it('type class asserts: the trailing-class threshold is unknown', function()
        withLevelReq(999106,
            {
                level = 35,
                eligibility =
                {
                    type = 'class',
                    classId = 4,
                    secondaryClassId = 3,
                },
            },
            function()
                local quest = Quest:new(999106)
                local ok, err = pcall(function()
                    return quest:meetsLevelRequirement(makePlayer(
                        {
                            getClassLevel = function() return 35 end,
                        }))
                end)
                assert(not ok, 'a named-class eligibility must fail closed, not gate')
                assert(err:find('999106', 1, true) ~= nil,
                    'the assert should name the failing quest id')
                assert(err:find('raw_text', 1, true) ~= nil,
                    'the assert should point at data/quests.yaml eligibility.raw_text')
            end)
    end)

    it('a quest id with no promoted requirement asserts', function()
        assert(bahamut.quest._levelReqById[999999] == nil,
            'this test id must not already carry a promoted requirement')
        local previousByQuestId = bahamut.quest._byQuestId[999999]
        local quest = Quest:new(999999)
        local ok, err = pcall(function()
            return quest:meetsLevelRequirement(makePlayer())
        end)
        bahamut.quest._byQuestId[999999] = previousByQuestId
        assert(not ok, 'a quest with no promoted level requirement must assert')
        assert(err:find('no promoted level requirement', 1, true) ~= nil,
            'the assert should explain the requirement was never promoted')
    end)

    it('type unclassified asserts', function()
        withLevelReq(999107,
            { level = 10, eligibility = { type = 'unclassified' } },
            function()
                local quest = Quest:new(999107)
                local ok, err = pcall(function()
                    return quest:meetsLevelRequirement(makePlayer())
                end)
                assert(not ok, 'an unclassified eligibility must assert, not guess')
                assert(err:find('unclassified', 1, true) ~= nil,
                    'the assert should name the unclassified eligibility')
            end)
    end)
end)
