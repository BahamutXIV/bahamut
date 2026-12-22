-----------------------------------
-- Ferry Route Catalog
-- Lower Decks and Vesper Bay boarding NPCs, the sailing schedule, the departure
-- scenes, the dock and deck positions and the visual windows of the crossing.
--
-- The retail manual documents the service through a counter NPC at each dock and
-- an automatic next departure. The timetable, fare and positions are unrecorded,
-- so every value is calibration unless a line cites its source.
-- xivl-client-scripts:docs/retail-ferry-service-finding.md
-----------------------------------

bahamut = bahamut or {}
bahamut.ferry = bahamut.ferry or {}

bahamut.ferry.boardingActorClass =
{
    LOWER_DECKS = 1500004, -- Gert
    VESPER_BAY = 1500109,  -- Sylviel
}

-- A 600 s cycle matching the dock ship visual, departing at its start. A passenger registered
-- after the cutoff takes the following departure.
-- xivl-decomp:docs/resource/ferry-door-schedulers.md, section "Scripted map-object selectors".
bahamut.ferry.schedule =
{
    cycleSeconds = 600,
    departureSecond = 0,
    boardingCutoffSeconds = 15,
    voyageSeconds = 540,
    arrivalNoticeSeconds = 30,
    departureSceneTimeoutSeconds = 180,
    arrivalFadeTimeoutSeconds = 15,
}

-- Row ids of the dftSrt text sheet. The strings are not tracked.
-- xivl-client-data:manifests/sheet_inventory.csv
bahamut.ferry.text =
{
    CASTING_OFF = 2,
    ARRIVING_LIMSA = 3,
    ARRIVING_VESPER_BAY = 4,
}

-- The deck steersman class and the static quest actor that owns the scene functions.
-- xivl-captures:studies/gamerescape-tables/derived/npc-client-crosscheck.csv
bahamut.ferry.steersmanActorClass = 1001291

-- The crossing zone is the deck of both ships: the ship at z < 0 sails from Limsa Lominsa, the
-- ship at z > 0 from Vesper Bay.
bahamut.ferry.deckZone = bahamut.zone.STRAIT_OF_MERLTHOR

-- Positions are { x, y, z, rotation }. The scene names are the retail departure scenes.
-- xivl-decomp:docs/resource/ferry-scene-inventory.md
-- The waiting pad, deck and landing positions. The landing is the destination dock's
-- waiting pad.
bahamut.ferry.routes =
{
    [bahamut.ferry.boardingActorClass.LOWER_DECKS] =
    {
        originZone = bahamut.zone.LIMSA_LOMINSA_230,
        scene = 'vsl0l010',
        waiting = { -812.644, 8.000, 234.744, -1.545 },
        deck = { 4.458, 11.750, -127.088, 1.592 },
        destinationZone = bahamut.zone.WESTERN_THANALAN,
        landing = { -2187.191, 14.600, -400.850, -0.047 },
        arrivalText = bahamut.ferry.text.ARRIVING_VESPER_BAY,
    },
    [bahamut.ferry.boardingActorClass.VESPER_BAY] =
    {
        originZone = bahamut.zone.WESTERN_THANALAN,
        scene = 'vsl0u010',
        waiting = { -2187.191, 14.600, -400.850, -0.047 },
        deck = { -4.141, 11.750, 128.004, -1.565 },
        destinationZone = bahamut.zone.LIMSA_LOMINSA_230,
        landing = { -812.644, 8.000, 234.744, -1.545 },
        arrivalText = bahamut.ferry.text.ARRIVING_LIMSA,
    },
}

-- Where dock door 2 sets a passenger down outside the dock, by dock zone.
bahamut.ferry.exits =
{
    [bahamut.zone.LIMSA_LOMINSA_230] = { -759.331, 12.000, 239.413, -0.869 },
    [bahamut.zone.WESTERN_THANALAN] = { -2181.066, 14.600, -415.158, 3.141 },
}

-- Where Lorhzant sets a passenger down after his talk.
bahamut.ferry.lorhzantExit = { -804.137, 8.000, 240.982, 1.563 }

-- Placement names of the animated dock ship ports and deck route-land objects, with the
-- route-land layout. The animation windows follow the client scheduler.
-- xivl-decomp:docs/resource/ferry-door-schedulers.md, section "Scripted map-object selectors".
bahamut.ferry.visuals =
{
    shipPorts =
    {
        Limsa_Shipport = true,
        Thanalan_Ferry_Shipport = true,
    },
    routeLand =
    {
        Ferry_Route_Nosceatothan = 5145,
        Ferry_Route_Thantonoscea = 5144,
    },
}

-- A deck door opens when a passenger comes within openRadius yalms on its floor and closes
-- closeDelayMillis after none remains within holdRadius. The wider hold radius keeps it from
-- chattering. The open and clos aliases are retail.
-- xivl-decomp:docs/resource/ferry-door-schedulers.md, section "Public aliases and effects".
bahamut.ferry.deckDoors =
{
    placements =
    {
        Ferry_Door1_Thantonoscea = true,
        Ferry_Door2_Thantonoscea = true,
        Ferry_Door1_Nosceatothan = true,
        Ferry_Door2_Nosceatothan = true,
    },
    openRadius = 7,
    holdRadius = 10,
    verticalTolerance = 8,
    closeDelayMillis = 2500,
    scanIntervalMillis = 250,
}
