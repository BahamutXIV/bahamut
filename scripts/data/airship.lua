-----------------------------------
-- Airship Route Catalog
-- City routes, passes, scenes, and landing points.
-----------------------------------

bahamut = bahamut or {}
bahamut.airship = bahamut.airship or {}

bahamut.airship.landingExitChoice = 30010
bahamut.airship.sceneEventName = 'airshipTravel'

bahamut.airship.schedule =
{
    cycleSeconds = 300,
    departureSecond = 150,
    boardingCutoffSecond = 135,
}

-- City dock ship ports play stt0 from arrival and end0 from departure of a repeating cycle.
-- xivl-decomp:docs/resource/ferry-door-schedulers.md, section "Scripted map-object selectors".
bahamut.airship.dock =
{
    cycleSeconds = 300,
    arrivalSecond = 110,
    departureSecond = 140,
    windowSeconds = 20,
    -- Placement names of the dock ship ports (layouts 131, 321 and 431).
    actors =
    {
        Limsa_Airship_Shipport = true,
        Gridania_Shipport = true,
        Uldah_Mapshipport_1 = true,
    },
}

bahamut.airship.attendantActorClass =
{
    FAEZBROES = 1500003,
    LIONNELLAIS = 1500055,
    HIDA = 1500056,
    WINEBURG = 1500207,
    STANGYTH = 1500208,
    LUNNIE = 1500209,
}

bahamut.airship.exits =
{
    [bahamut.zone.LIMSA_LOMINSA] = { x = -459.000, y = 91.500, z = 183.800, rot = 2.750 },
    [bahamut.zone.GRIDANIA] = { x = 67.685, y = -7.000, z = -1204.824, rot = 3.125 },
    [bahamut.zone.ULDAH_209] = { x = -119.067, y = 271.200, z = 169.496, rot = 0.250 },
}

-- Where a booked passenger waits for departure, in the origin city.
bahamut.airship.boarding =
{
    [bahamut.zone.LIMSA_LOMINSA] = { x = -472.000, y = 92.000, z = 194.000, rot = -0.300 },
    [bahamut.zone.GRIDANIA] = { x = 54.500, y = -7.000, z = -1199.000, rot = 0.000 },
    [bahamut.zone.ULDAH_209] = { x = -126.000, y = 271.200, z = 156.300, rot = -1.300 },
}

bahamut.airship.routes =
{
    [bahamut.airship.attendantActorClass.FAEZBROES] =
    {
        [bahamut.initialTown.GRIDANIA] =
        {
            zone = bahamut.zone.GRIDANIA,
            ticket = bahamut.item.AIRSHIP_PASS_GRD_LMS,
            departure = 'zep0l000',
            arrival = 'zep0g010',
        },
        [bahamut.initialTown.ULDAH] =
        {
            zone = bahamut.zone.ULDAH_209,
            ticket = bahamut.item.AIRSHIP_PASS_ULD_LMS,
            departure = 'zep0l000',
            arrival = 'zep0u010',
        },
    },
    [bahamut.airship.attendantActorClass.LIONNELLAIS] =
    {
        [bahamut.initialTown.LIMSA_LOMINSA] =
        {
            zone = bahamut.zone.LIMSA_LOMINSA,
            ticket = bahamut.item.AIRSHIP_PASS_GRD_LMS,
            departure = 'zep0g000',
            arrival = 'zep0l010',
        },
        [bahamut.initialTown.ULDAH] =
        {
            zone = bahamut.zone.ULDAH_209,
            departure = 'zep0g000',
            arrival = 'zep0u010',
        },
    },
    [bahamut.airship.attendantActorClass.STANGYTH] =
    {
        [bahamut.initialTown.LIMSA_LOMINSA] =
        {
            zone = bahamut.zone.LIMSA_LOMINSA,
            ticket = bahamut.item.AIRSHIP_PASS_ULD_LMS,
            departure = 'zep0u000',
            arrival = 'zep0l010',
        },
        [bahamut.initialTown.GRIDANIA] =
        {
            zone = bahamut.zone.GRIDANIA,
            departure = 'zep0u000',
            arrival = 'zep0g010',
        },
    },
}
