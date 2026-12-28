-- Doors that swing open for a player within openRadius yalms of the doorway on its floor, and
-- shut closeDelayMillis after nobody is left within holdRadius. Listing a door here is what makes
-- it open. Its spawn row must be a public six-value map-object door. A door may give x and z when
-- the doorway is not at its spawn row. Every value is CALIBRATION.
-- The open and clos aliases are retail.
-- xivl-decomp:docs/resource/ferry-door-schedulers.md, section "Public aliases and effects".
bahamut.approachDoors =
{
    scanIntervalMillis = 250,
    -- A client drops the animation until its door actor is ready.
    settleMillis = 1000,
    rules =
    {
        ferry = { openRadius = 7, holdRadius = 10, verticalTolerance = 8, closeDelayMillis = 2500 },
    },
    doors =
    {
        Ferry_Door1_Thantonoscea = { rule = 'ferry' },
        Ferry_Door2_Thantonoscea = { rule = 'ferry' },
        Ferry_Door1_Nosceatothan = { rule = 'ferry' },
        Ferry_Door2_Nosceatothan = { rule = 'ferry' },
    },
}
