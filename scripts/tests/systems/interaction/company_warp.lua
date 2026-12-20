-----------------------------------
-- Spec: Company Warp
-----------------------------------

describe('Company warp production event', function()
    local function startWarp()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 230,
                x = -425.374,
                y = 42.000,
                z = 368.128,
            })
        p.warpActor = p.app:scriptActorId(230, 'Storm_Private_Gardner')
        assert(p.warpActor ~= 0, 'the production warp actor must exist')
        return p
    end

    local function assertOpen(p)
        p:assertZone(230)
        for index = 1, #p.last.clientSends do
            assert(p.last.clientSends[index].opcode ~= 0x0131,
                'the warp event must remain open until a numeric menu reply')
        end
    end

    it('keeps an empty callback parked until the numeric destination arrives', function()
        local p = startWarp()
        p:trigger(p.warpActor, 'talkDefault', 'talk')
            :expectSucceeded():expectEventFn('eventAskMainMenu')
        assertOpen(p)

        p:advanceEvent():expectSucceeded():expectNoEventFn('eventAskMainMenu')
        assertOpen(p)

        p:advanceEvent(2):expectSucceeded():expectEnd():assertZone(133)
        assert(#p.last.zoneInClientSends > 0, 'the accepted choice must perform the zone handoff')
    end)

    it('ends refusal and invalid replies without a warp', function()
        local p = startWarp()
        for _, reply in ipairs({ 0, -3, 9, '2' }) do
            p:trigger(p.warpActor, 'talkDefault', 'talk')
                :expectSucceeded():expectEventFn('eventAskMainMenu')
            assertOpen(p)
            p:advanceEvent(reply):expectSucceeded():expectEnd():assertZone(230)
            assert(#p.last.zoneInClientSends == 0, 'refusal must not produce a zone handoff')

            local ends = 0
            for index = 1, #p.last.clientSends do
                if p.last.clientSends[index].opcode == 0x0131 then
                    ends = ends + 1
                end
            end

            assert(ends == 1, 'the menu must end exactly once')
        end
    end)
end)
