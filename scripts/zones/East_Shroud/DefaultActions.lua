-----------------------------------
-- Zone: East Shroud
-----------------------------------

bahamut.npc.loadZoneDefaults(
    {
        zoneIds =
        {
            bahamut.zone.EAST_SHROUD,
        },
        actor = bahamut.defaultActor.GRIDANIA,
        talk =
        {
            Arnott = 'defaultTalkWithArnott_001',
            Fraemhar = 'defaultTalkWithFraemhar_001',
            Gerolt = { eventName = 'defaultTalkWithLegendBsm_001', args = { 1 } },
            Lora = 'defaultTalkWithLora_001',
        },
    })
