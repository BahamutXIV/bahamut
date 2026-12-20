-----------------------------------
-- Quest: It Kills with Fire (Gridania)
-- Quest ID: 111616
-- Quest Actor: Gcg101 (the client loads Gcl101)
-- Wiki: https://bahamut.miraheze.org/wiki/It_Kills_with_Fire
-- Seq 0: find Louisoix at Apkallus Falls; he hands over the receptacle
-- Seq 1: kill the six beasts for their echo crystals
-- Seq 2: report to Louisoix, who merges the crystals
-- Seq 3: take the Inferno Flambeau from Voidtongue Ahzabb Chah
-- Seq 4: report to Louisoix for the raid briefing
-- Seq 5: speak to Louisoix to enter the Bowl of Embers and beat Ifrit
-- Seq 6: report to Louisoix after the fight
-- Seq 7: report to Serpent Lieutenant Fulke
-- Seq 8: completed
-----------------------------------

-- The three companies share one script; the steps live in quests/grand_company/common/it_kills_with_fire.lua.
return bahamut.itKillsWithFire.new(bahamut.quest.grandCompany.twinAdder.IT_KILLS_WITH_FIRE_GRIDANIA)
