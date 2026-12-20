-----------------------------------
-- Company Field Posts
-- The entry posts of the grand company field duties, shared by each duty's
-- quest script and its instance script.
-----------------------------------

bahamut = bahamut or {}

bahamut.companyFieldPosts =
{
    -- The field entry's post, also the duty's eject landing.
    appetiteForDestruction = { x = 1502.140, y = 20.818, z = -778.190, rot = 0.000 },
    -- The entry post. Retail leaves the winner standing where the fight ended
    -- (OxWLJFjNA60 4:25); the private-area return lands at the post instead.
    armsRace = { x = 1152.500, y = 311.774, z = -952.160, rot = 0.000 },
    -- The entry trigger's post, also the docks instance landing.
    -- Retail loads the winner into the docks instance
    -- (39DYCIm9NxY 6:25-6:29, Vi9uSWl11oc 9:07-9:09).
    burningMan = { x = -2166.420, y = 14.394, z = -426.450, rot = 0.000 },
    -- The entry trigger's post, at xivl-client-data:docs/quest-marker-rows.md (row 11150301).
    engineeringVictory = { x = 983.920, y = 64.457, z = -1566.650, rot = 0.000 },
    -- X/Z are quest marker 11170504 (xivl-client-data:docs/quest-marker-rows.md).
    -- y and rotation; the post is also where the duel's scene returns the player.
    knowYourEnemy = { x = -1597.000, y = 55.710, z = 251.000, rot = 0.000 },
    -- The entry trigger's post, at xivl-client-data:docs/quest-marker-rows.md (row 11160303).
    -- Retail leaves the winner standing where the fight ended
    -- (yryB7DxHg48 3:40); the private-area return lands at the post instead.
    mailMustGetThrough = { x = -636.610, y = 18.129, z = -2031.650, rot = 0.000 },
    -- The field entry's post (row 11160403), also the Rootslake instance landing and the return after the reward.
    theirFinestHour = { x = 1605.010, y = 0.125, z = 1275.280, rot = 0.000 },
}
