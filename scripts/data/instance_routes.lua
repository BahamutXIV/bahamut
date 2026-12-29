-----------------------------------
-- Instance Routes
-- Shared content routes, entry contexts, and outcome signals.
-----------------------------------

bahamut = bahamut or {}
bahamut.instance = bahamut.instance or {}

bahamut.instance.lookup =
{
    SimpleContent30010 = 'Central_Shroud/Sundered_Skies',
    SimpleContentMan0g101 = 'Central_Shroud/Souls_Gone_Wild',
    SimpleContentMan0u102 = 'Central_Thanalan/Court_in_the_Sands',
    SimpleContentMan2u001 = 'Central_Thanalan/Calamity_Cometh',
    SimpleContentMan20601 = 'East_Shroud/Together_We_Stand',
    SimpleContentMan40201 = 'East_Shroud/Of_Men_They_Sing',
    SimpleContentMan30001 = 'Eastern_Thanalan/Toll_of_the_Warden',
    SimpleContentMan0l101 = 'Lower_La_Noscea/Treasures_of_the_Main',
    SimpleContent30002 = 'Rhotano_Sea/Shapeless_Melody',
    SimpleContentMan2l001 = 'Rhotano_Sea/Never_the_Twain_Shall_Meet',
    SimpleContent30079 = 'Uldah/Flowers_for_All',
    SimpleContent30080 = 'Merchants_Ward/Fade_to_White',
    SimpleContentMan30401 = 'Merchants_Ward/Forever_Taken',
    SimpleContentMan40601 = 'Merchants_Ward/Futures_Perfect',
    SimpleContentMan0u101 = 'Uldah/Court_in_the_Sands',
    SimpleContentMan30801 = 'Uldah/Lord_Errant',
    SimpleContentMan30802 = 'Southern_Thanalan/Lord_Errant',
    SimpleContentMan30803 = 'The_Bowl_of_Embers/Lord_Errant',
    SimpleContentMan40602 = 'Mor_Dhona/Futures_Perfect',
    SimpleContentMan40603 = 'Mor_Dhona/Futures_Perfect_Echo',
    SimpleContentMan40604 = 'Mor_Dhona/Futures_Perfect_Camp',
    SimpleContentMan2g001 = 'West_Shroud/Beckon_of_the_Elementals',
    SimpleContentCom0g101 = 'South_Shroud/Breaking_the_Seals',
    SimpleContentCom0l501 = 'Eastern_La_Noscea/An_Officer_and_a_Wise_Man',
    SimpleContentCom0g501 = 'South_Shroud/Their_Finest_Hour',
    SimpleContentCom0g601 = 'East_Shroud/Appetite_for_Destruction',
    SimpleContentCom0u501 = 'Western_Thanalan/Burning_Man',
    SimpleContentCom0u601 = 'Western_Thanalan/Know_Your_Enemy',
    SimpleContentCom0g401 = 'North_Shroud/The_Mail_Must_Get_Through',
    SimpleContentCom0l101 = 'Eastern_La_Noscea/The_Price_of_Integrity',
    SimpleContentCom0l401 = 'Eastern_La_Noscea/Engineering_Victory',
    SimpleContentCom0u101 = 'Western_Thanalan/Career_Opportunities',
    SimpleContentCom0u401 = 'Eastern_Thanalan/Arms_Race',
    SimpleContentGcLesserIfrit = 'The_Bowl_of_Embers/It_Kills_with_Fire',
    instanceRaidNormalIfrit = 'The_Bowl_of_Embers/Ifrit_Bleeds_We_Can_Kill_It',
    instanceRaidHyperIfrit = 'The_Bowl_of_Embers/Ifrit_Extreme',
    SimpleContentGcLesserGaruda = 'The_Howling_Eye/In_for_Garuda_Wakening',
    instanceRaidNormalGaruda = 'The_Howling_Eye/Taming_the_Tempest',
    SimpleContentGla20001 = 'Uldah/All_Bark_and_No_Bite',
    SimpleContentGla30001 = 'Gridania/Unalienable_Rights',
    SimpleContentGla30601 = 'Uldah/Thrill_of_the_Fight',
    SimpleContentGla30602 = 'Uldah/Thrill_of_the_Fight_Echo',
    SimpleContentPgl30001 = 'Limsa_Lominsa/Here_There_Be_Pirates',
    SimpleContentPgl20002 = 'Uldah/The_House_Always_Wins',
    SimpleContentPgl30601 = 'Western_Thanalan/Two_Sides_to_Every_Chip',
    SimpleContentArc20001 = 'North_Shroud/Filling_the_Quiver',
    SimpleContentCnj20001 = 'Central_Shroud/Dendrological_Duties',
    SimpleContentCnj30001 = 'Central_Shroud/Good_Knight_Sweet_Dreams',
    SimpleContentLnc20001 = 'Central_Shroud/A_Wailing_Welcome',
    SimpleContentLnc30001 = 'Central_Shroud/Culture_Shock',
    SimpleContentLnc30601 = 'Central_Shroud/Necessary_Evils',
    SimpleContentExc20001 = 'Western_La_Noscea/Bloody_Baptism',
    SimpleContentThm20001 = 'Western_Thanalan/The_Big_Payback',
    SimpleContentThm30001 = 'Lower_La_Noscea/Revelry_in_Rivalry',
    SimpleContentThm30601 = 'Western_Thanalan/Law_and_the_Order',
    SimpleContentArc30001 = 'North_Shroud/The_Foreboding_Forest',
    SimpleContentArc30601 = 'Central_Shroud/There_Can_Be_Only_One_Escape',
    SimpleContentArc30602 = 'Central_Shroud/There_Can_Be_Only_One',
    SimpleContentExc30601 = 'Limsa_Lominsa/Captains_Orders',
    SimpleContentExc30602 = 'Limsa_Lominsa/Captains_Orders_Victory',
    SimpleContentCnj30601 = 'North_Shroud/The_Call_of_Nature',
    SimpleContentCnj30602 = 'Central_Shroud/The_Call_of_Nature_Dreadwolves',
    SimpleContentWar0j101 = 'Western_Thanalan/Pride_and_Duty',
    SimpleContentBlm0j101 = 'Western_Thanalan/Hearing_Voices',
    SimpleContentMnk0j101 = 'Eastern_Thanalan/Brother_from_Another_Mother',
    SimpleContentPld0j101 = 'Western_Thanalan/Paladins_Pledge',
    SimpleContentDrg0j101 = 'East_Shroud/Eye_of_the_Dragon',
    SimpleContentBrd0j101 = 'South_Shroud/A_Song_of_Bards_and_Bowmen',
}

bahamut.instance.gmTutorialQuestVar = 'gm_instance_tutorial_quest'

bahamut.instance.entries =
{
    ['tutorial-gridania'] =
    {
        questId = bahamut.quest.mainScenario.SUNDERED_SKIES,
        questPhase = 5,
        zoneId = bahamut.zone.CENTRAL_SHROUD_166,
        contentScript = 'man0g01',
        contentName = 'SimpleContent30010',
        directorPath = 'Quest/QuestDirectorMan0g001',
        position = { 362.409, 4.000, -703.817, 1.542 },
        spawnType = 16,
    },
    ['tutorial-limsa'] =
    {
        questId = bahamut.quest.mainScenario.SHAPELESS_MELODY,
        questPhase = 5,
        zoneId = bahamut.zone.RHOTANO_SEA_193,
        contentScript = 'man0l01',
        contentName = 'SimpleContent30002',
        directorPath = 'Quest/QuestDirectorMan0l001',
        position = { -5.000, 16.350, 6.000, 0.500 },
        spawnType = 16,
    },
    ['tutorial-uldah'] =
    {
        questId = bahamut.quest.mainScenario.FLOWERS_FOR_ALL,
        questPhase = 5,
        zoneId = bahamut.zone.ULDAH_184,
        contentScript = 'man0u01',
        contentName = 'SimpleContent30079',
        directorPath = 'Quest/QuestDirectorMan0u001',
        position = { -24.340, 192.000, 34.220, 0.780 },
        spawnType = 16,
    },
}

bahamut.instance.outcomes =
{
    SimpleContent30002 =
    {
        winSignal = 'battleComplete',
    },
    SimpleContent30010 =
    {
        winSignal = 'battleComplete',
    },
    SimpleContent30079 =
    {
        winSignal = 'battleComplete',
    },
    SimpleContentArc20001 =
    {
        winSignal = 'arc200InvadersDefeated',
        canFail = true,
    },
    SimpleContentCnj20001 =
    {
        winSignal = 'cnj200CoywolvesDefeated',
        canFail = true,
    },
    SimpleContentCnj30001 =
    {
        winSignal = 'cnj300ElementalsDefeated',
        canFail = true,
    },
    SimpleContentCom0g101 =
    {
        winSignal = 'com0g1FamiliarDefeated',
        canFail = true,
    },
    SimpleContentCom0l101 =
    {
        winSignal = 'com0l1FamiliarDefeated',
        canFail = true,
    },
    SimpleContentCom0u101 =
    {
        winSignal = 'com0u1FamiliarDefeated',
        canFail = true,
    },
    SimpleContentExc20001 =
    {
        winSignal = 'exc200LemmingsDefeated',
        canFail = true,
    },
    SimpleContentGcLesserIfrit =
    {
        winSignal = 'itKillsWithFireIfritDefeated',
        canFail = true,
    },
    SimpleContentGla20001 =
    {
        winSignal = 'gla200ChallengerDefeated',
        canFail = true,
    },
    SimpleContentGla30001 =
    {
        winSignal = 'gla300JmoldvaDefeated',
        canFail = true,
    },
    SimpleContentGla30601 =
    {
        winSignal = 'gla306BladedancerDefeated',
        canFail = true,
    },
    SimpleContentGla30602 =
    {
        winSignal = 'gla306ChallengerDefeated',
        canFail = true,
    },
    SimpleContentLnc20001 =
    {
        winSignal = 'lnc200ChigoesDefeated',
        canFail = true,
    },
    SimpleContentLnc30001 =
    {
        winSignal = 'lnc300BeastsDefeated',
        canFail = true,
    },
    SimpleContentLnc30601 =
    {
        winSignal = 'lnc306ElementalDefeated',
        canFail = true,
    },
    SimpleContentMan0g101 =
    {
        winSignal = 'escortComplete',
        canFail = true,
    },
    SimpleContentMan0l101 =
    {
        winSignal = 'escortComplete',
        canFail = true,
    },
    SimpleContentMan2l001 =
    {
        winSignal = 'duelFought',
        canFail = true,
    },
    SimpleContentMan2g001 =
    {
        winSignal = 'spiritOfTheWoodDefeated',
        canFail = true,
    },
    SimpleContentMan2u001 =
    {
        winSignal = 'minemitesRouted',
        canFail = true,
    },
    SimpleContentMan20601 =
    {
        winSignal = 'man206PodlingDelivered',
        canFail = true,
    },
    SimpleContentMan30001 =
    {
        winSignal = 'man300TribesSettled',
        canFail = true,
    },
    SimpleContentMan30803 =
    {
        winSignal = 'man308AmaljaaDefeated',
        canFail = true,
    },
    SimpleContentMan40201 =
    {
        winSignal = 'man402ScoutRescued',
        canFail = true,
    },
    SimpleContentMan40602 =
    {
        winSignal = 'man406CenturionEscaped',
        canFail = true,
    },
    SimpleContentPgl30001 =
    {
        winSignal = 'pgl300DeckhandsDefeated',
        canFail = true,
    },
    SimpleContentPgl20002 =
    {
        winSignal = 'pgl200GladiatorDefeated',
        canFail = true,
    },
    SimpleContentPgl30601 =
    {
        winSignal = 'pgl306AlmstakersDefeated',
        canFail = true,
    },
    SimpleContentThm20001 =
    {
        winSignal = 'thm200GoatsDefeated',
        canFail = true,
    },
    SimpleContentThm30001 =
    {
        winSignal = 'thm300IgnisDefeated',
        canFail = true,
    },
    SimpleContentThm30601 =
    {
        winSignal = 'thm306RivalYielded',
        canFail = true,
    },
    SimpleContentArc30001 = { winSignal = 'arc300AmbushDefeated', canFail = true },
    SimpleContentArc30601 = { winSignal = 'arc306Escaped', canFail = true },
    SimpleContentArc30602 = { winSignal = 'arc306SiwardDefeated', canFail = true },
    SimpleContentExc30601 =
    {
        winSignal = 'exc306TimedEncounterEnded',
        canFail = true,
    },
    SimpleContentExc30602 =
    {
        winSignal = 'exc306CrewDefeated',
        canFail = true,
    },
    SimpleContentCnj30601 =
    {
        winSignal = 'cnj306EscortComplete',
        canFail = true,
    },
    SimpleContentCnj30602 =
    {
        winSignal = 'cnj306DreadwolvesDefeated',
        canFail = true,
    },
    SimpleContentWar0j101 =
    {
        winSignal = 'war0j1AntlingsDefeated',
        canFail = true,
    },
    SimpleContentBlm0j101 =
    {
        winSignal = 'blm0j1GnatsDefeated',
        canFail = true,
    },
    SimpleContentMnk0j101 =
    {
        winSignal = 'mnk0j1ImpsDefeated',
        canFail = true,
    },
    SimpleContentBrd0j101 =
    {
        winSignal = 'brd0j1ShirrersDefeated',
        canFail = true,
    },
    SimpleContentPld0j101 =
    {
        winSignal = 'pld0j1WanderersDefeated',
        canFail = true,
    },
    SimpleContentDrg0j101 =
    {
        winSignal = 'drg0j1EnemiesDefeated',
        canFail = true,
    },
}

bahamut.instance.cutscenes =
{
    man0g100 =
    {
        questId = bahamut.quest.mainScenario.SOULS_GONE_WILD,
        questPhase = 0,
        directorPath = 'Quest/QuestDirectorMan0g101',
        zoneId = bahamut.zone.GRIDANIA,
        privateArea = 'PrivateAreaMasterPast',
        privateAreaType = 1,
        eventName = 'noticeEvent',
        functionName = 'processEvent100',
    },
    man0g110 =
    {
        questId = bahamut.quest.mainScenario.SOULS_GONE_WILD,
        questPhase = 0,
        directorPath = 'Quest/QuestDirectorMan0g101',
        zoneId = bahamut.zone.GRIDANIA,
        privateArea = 'PrivateAreaMasterPast',
        privateAreaType = 2,
        eventName = 'noticeEvent',
        functionName = 'processEvent110',
    },
}
