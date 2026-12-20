-----------------------------------
-- No-trust content
-- The battle tutorial openings fight beside story allies, so a player's
-- trusts are dismissed when one starts and cannot be summoned while it runs.
-----------------------------------

require('globals/interaction/content')

bahamut = bahamut or {}
bahamut.noTrustContent = bahamut.noTrustContent or {}

-- Sundered Skies (Gridania), Shapeless Melody (Limsa Lominsa) and Flowers for All (Ul'dah).
bahamut.noTrustContent.areaNames =
{
    'SimpleContent30010',
    'SimpleContent30002',
    'SimpleContent30079',
}

for _, areaName in ipairs(bahamut.noTrustContent.areaNames) do
    Content.declare(areaName, { noTrusts = true })
end
