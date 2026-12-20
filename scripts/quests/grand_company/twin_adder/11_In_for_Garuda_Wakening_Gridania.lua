-----------------------------------
-- Quest: In for Garuda Wakening (Gridania)
-- Quest ID: 111630
-- Quest Actor: Gcg104 (the client loads Gcl104)
-- Seq 0: investigate the winds at Quarrymill
-- Seq 5: report to Louisoix, who hands over the Vortex Catcher
-- Seq 10: enter the Howling Eye from the Ixali beastman aetheryte and beat Garuda
-- Seq 15: report to Louisoix
-- Seq 30: report to Serpent Lieutenant Fulke
-----------------------------------

-- The three companies share one script; the steps live in quests/grand_company/common/in_for_garuda_wakening.lua.
return bahamut.inForGarudaWakening.new(bahamut.quest.grandCompany.twinAdder.IN_FOR_GARUDA_WAKENING_GRIDANIA)
