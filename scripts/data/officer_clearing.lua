-----------------------------------
-- Officer Clearing
-- The An Officer and a Wise Man entry post and clearing landing, shared by its
-- field duty and quest script.
-----------------------------------

bahamut = bahamut or {}

bahamut.officerClearing =
{
    -- The entry trigger's post, at xivl-client-data:docs/quest-marker-rows.md (row 11150401).
    -- y, and the entry facing the hollow (Rh8A4LBYxls 3:03). The duty reads
    -- only x and z.
    post = { x = 669.000, y = 49.584, z = -606.000, rot = 1.571 },
    -- A server copy, no tracked evidence names the retail clearing instance.
    privateAreaType = 1,
    -- The clearing landing, facing Merlwyb short of the pair (Qx_ulIIe0fc 2:37-2:39).
    landing = { x = 635.000, y = 51.262, z = -607.000, rot = -0.983 },
}
