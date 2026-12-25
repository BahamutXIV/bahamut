-----------------------------------
-- Spec: Grand Company promotion
-----------------------------------

dofile('scripts/enum/grand_company.lua')
dofile('scripts/enum/enpc_class.lua')
dofile('scripts/enum/message_type.lua')

describe('Grand Company officer promotion', function()
    local oldCall
    local oldDispatch
    local officer
    local calls
    local player
    local npc
    local quote
    local outcome
    local choice
    local attempts

    before_each(function()
        oldCall = callClientFunction
        oldDispatch = bahamut.questDispatch
        bahamut.questDispatch = nil
        calls = {}
        attempts = 0
        choice = 1
        quote = { rank = 11, nextRank = 13, cost = 1000, affordable = true, admissible = true }
        outcome = { applied = true, rank = 13, balance = 250 }
        player =
        {
            gcCurrent = 1,
            quoteGrandCompanyPromotion = function(_, company)
                assert(company == 1)
                return quote
            end,
            promoteGrandCompany = function(_, company, rank)
                assert(company == 1 and rank == 11)
                attempts = attempts + 1
                calls[#calls + 1] = { 'native' }
                return outcome
            end,
            sendGameMessage = function(_, owner, row)
                calls[#calls + 1] = { 'refusal', row, owner }
            end,
            endEvent = function() calls[#calls + 1] = { 'end' } end,
        }
        npc = { getActorClassId = function() return bahamut.enpcClass.STORM_LIEUTENANT_GUINCUM end }
        callClientFunction = function(_, name, ...)
            calls[#calls + 1] = { name, ... }
            if name == 'eventTalkJoined' then return choice end
        end
        officer = dofile('scripts/actor_templates/populace/PopulaceCompanyOfficer.lua')
    end)

    after_each(function()
        callClientFunction = oldCall
        bahamut.questDispatch = oldDispatch
    end)

    it('presents only the native saved rank and balance', function()
        officer.onEventStarted(player, npc, 'talkDefault')
        assert(calls[2][1] == 'eventTalkJoined')
        assert(calls[2][2] == 11 and calls[2][3] == 13)
        assert(calls[2][4] == true and calls[2][5] == true)
        assert(calls[3][1] == 'native' and attempts == 1)
        assert(calls[4][1] == 'eventDoRankUp' and calls[4][2] == 13 and calls[4][3] == 13)
        assert(calls[5][1] == 'eventRankUpDone' and calls[5][2] == 13 and calls[5][3] == 250)
    end)

    it('passes native affordability as a boolean third argument', function()
        quote.affordable = false
        choice = -1
        officer.onEventStarted(player, npc, 'talkDefault')
        assert(calls[2][4] == false)
        assert(attempts == 0)
    end)

    it('does not submit cancellation', function()
        choice = -1
        officer.onEventStarted(player, npc, 'talkDefault')
        assert(attempts == 0 and calls[3][1] == 'eventTalkJoinedOnly')
    end)

    it('suppresses duty-gated and capped promotion choices', function()
        for _, rank in ipairs({ 17, 27, 31 }) do
            quote.rank = rank
            quote.admissible = false
            officer.onEventStarted(player, npc, 'talkDefault')
            assert(attempts == 0)
        end
    end)

    it('shows the company refusal row only for a native seal shortfall', function()
        outcome.applied = false
        outcome.refusal = 'insufficient_seals'
        officer.onEventStarted(player, npc, 'talkDefault')
        assert(calls[4][1] == 'refusal' and calls[4][2] == 39 and calls[4][3] == npc)
        assert(calls[5][1] == 'eventTalkJoinedOnly')
        for _, entry in ipairs(calls) do
            assert(entry[1] ~= 'eventDoRankUp' and entry[1] ~= 'eventRankUpDone')
        end
    end)

    it('ends non-funds refusals without seal text or success callbacks', function()
        for _, refusal in ipairs({ 'stale_state', 'unavailable', 'not_saved', 'unknown' }) do
            calls = {}
            outcome.applied = false
            outcome.refusal = refusal
            officer.onEventStarted(player, npc, 'talkDefault')
            assert(calls[4][1] == 'eventTalkJoinedOnly')
            assert(calls[#calls][1] == 'end')
            for _, entry in ipairs(calls) do
                assert(entry[1] ~= 'refusal' and entry[1] ~= 'eventDoRankUp' and entry[1] ~= 'eventRankUpDone')
            end
        end
    end)

    local function count(name)
        local found = 0
        for _, entry in ipairs(calls) do
            if entry[1] == name then found = found + 1 end
        end

        return found
    end

    it('plays the unfinished quest line at rank 27 only, without promoting', function()
        quote.admissible = false
        quote.prerequisiteMissing = true
        for _, rank in ipairs({ 27, 17 }) do
            calls = {}
            quote.rank = rank
            officer.onEventStarted(player, npc, 'talkDefault')
            assert(count('eventTalkQuestUncomplete') == (rank == 27 and 1 or 0))
            assert(attempts == 0)
        end
    end)

    it('plays the medal scenes when the seals leave the rank unchanged', function()
        quote.rank = 11
        quote.nextRank = 21
        outcome.rank = 11
        officer.onEventStarted(player, npc, 'talkDefault')
        assert(calls[4][1] == 'eventRankCategoryUpBefore' and calls[4][2] == 21)
        assert(calls[5][1] == 'eventRankCategoryUpAfter')
        assert(count('eventDoRankUp') == 0 and count('eventRankUpDone') == 0)
    end)

    it('keeps other companies exclusive', function()
        player.gcCurrent = 2
        officer.onEventStarted(player, npc, 'talkDefault')
        assert(calls[1][1] == 'eventTalkExclusive' and attempts == 0)
    end)
end)
