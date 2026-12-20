-----------------------------------
-- Trust configuration
-- Local switches for the trust module. Restart the map service after editing.
-----------------------------------

return
{
    -- Recruiters use the client menus for the class choice and the dismissal
    -- prompt. The client calls are not verified against a retail client, so
    -- this ships off. Off, talking hires the persona's default class, or moves
    -- a hired persona to the next class in the cycle.
    useClientAsk = false,
}
