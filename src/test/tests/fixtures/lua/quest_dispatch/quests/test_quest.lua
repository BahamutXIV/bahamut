-- Fixture: populates bahamut.quest._byQuestId and
-- bahamut.director._byClassPath directly so the C++ cache-lookup
-- helpers can be tested without depending on Actor /
-- Quest / Director auto-load. (Those interaction
-- classes live in scripts/globals/interaction/; the LuaHost fixture
-- ctor only loads what is under tests/fixtures/lua/quest_dispatch/.)
bahamut = bahamut or {}
bahamut.quest = bahamut.quest or {}
bahamut.quest._byQuestId = bahamut.quest._byQuestId or {}
bahamut.director = bahamut.director or {}
bahamut.director._byClassPath = bahamut.director._byClassPath or {}

local quest = {}
quest.questId = 8001
quest.directorClassPath = 'Test/TestDirector'
quest.onCreateContentArea = function(player) return 42 end

bahamut.quest._byQuestId[8001] = quest
bahamut.director._byClassPath['Test/TestDirector'] = quest
