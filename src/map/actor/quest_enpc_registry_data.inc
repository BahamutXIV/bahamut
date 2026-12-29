// GENERATED from data/quest_enpc_conditions.yaml. Do not edit.
// Included directly inside namespace bahamut::map by quest_enpc_registry.cpp.
namespace detail
{

[[nodiscard]] inline std::vector<QuestEnpcRegistryEntry> MakeStarterQuestEnpcRegistryEntries()
{
    std::vector<QuestEnpcRegistryEntry> entries;
    entries.reserve(507);

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = kQuestEnpcYdaActorClassId;
        entry.uniqueId = "Yda";
        entry.flagGraphic = QuestFlagGraphic::Map;
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entry.conditions.noticeEventConditions.push_back({ 0, 0, "noticeEvent" });
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 30.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = kQuestEnpcPapalymoActorClassId;
        entry.uniqueId = "Papalymo";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entry.conditions.noticeEventConditions.push_back({ 0, 0, "noticeEvent" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000017;
        entry.uniqueId = "Farrimond";
        entry.altUniqueIds.push_back("Man0g1_Pa3_Farrimond");
        entry.altUniqueIds.push_back("Man0g1_Pa4_Farrimond");
        entry.altUniqueIds.push_back("Man2g0_Farrimond");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000683;
        entry.uniqueId = "Cecilia";
        entry.altUniqueIds.push_back("Man0g1_Pa3_Cecilia");
        entry.altUniqueIds.push_back("Man0g1_Pa4_Cecilia");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000680;
        entry.uniqueId = "Swethyna";
        entry.altUniqueIds.push_back("Man0g1_Swethyna_Echo");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000876;
        entry.uniqueId = "Tkebbe";
        entry.altUniqueIds.push_back("Man2g0_Tkebbe");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000951;
        entry.uniqueId = "Lonsygg";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1099046;
        entry.uniqueId = "Gridania_Opening_Exit";
        entry.altUniqueIds.push_back("Uldah_Opening_Exit");
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 30.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1099047;
        entry.uniqueId = "Gridania_Blocker1";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 30.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000438;
        entry.uniqueId = "Well_Traveled_Merchant";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000439;
        entry.uniqueId = "Tipsy_Adventurer";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000440;
        entry.uniqueId = "Cultivated_Tender";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000441;
        entry.uniqueId = "Anxious_Adventurer";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000442;
        entry.uniqueId = "Baby_Faced_Adventurer";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000443;
        entry.uniqueId = "Austere_Adventurer";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000444;
        entry.uniqueId = "Undignified_Adventurer";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000445;
        entry.uniqueId = "Shadowy_Traveler";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000446;
        entry.uniqueId = "Astute_Merchant";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000447;
        entry.uniqueId = "Voluptuous_Vixen";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000448;
        entry.uniqueId = "Indifferent_Passerby";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000449;
        entry.uniqueId = "Prattling_Adventurer";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000450;
        entry.uniqueId = "Lanky_Traveler";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000451;
        entry.uniqueId = "Grinning_Adventurer";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001652;
        entry.uniqueId = "Rostnsthal";
        entry.altUniqueIds.push_back("Exc306_Rostnsthal");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 30.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090025;
        entry.uniqueId = "Exit_Door";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 30.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000151;
        entry.uniqueId = "Hob";
        entry.altUniqueIds.push_back("Man2l0_Instance_Hob");
        entry.altUniqueIds.push_back("Man2l0_Echo_Hob");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1500004;
        entry.uniqueId = "Gert";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1500005;
        entry.uniqueId = "Lorhzant";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000261;
        entry.uniqueId = "Muscle_Bound_Deckhand";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000260;
        entry.uniqueId = "Pearly_Toothed_Porter";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1290002;
        entry.uniqueId = "Privatearea_Exit";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 30.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000042;
        entry.uniqueId = "Ascilia";
        entry.altUniqueIds.push_back("Man0u1_Ascilia_Echo");
        entry.altUniqueIds.push_back("Man1u0_Ascilia");
        entry.altUniqueIds.push_back("Man2u0_Ascilia_Coach");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 30.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000186;
        entry.uniqueId = "Warburton";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000840;
        entry.uniqueId = "Rururaji";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001490;
        entry.uniqueId = "Big_Bellied_Barker";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001491;
        entry.uniqueId = "Fretful_Farmhand";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001492;
        entry.uniqueId = "Debauched_Demoness";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001493;
        entry.uniqueId = "Dapper_Dan";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001494;
        entry.uniqueId = "Loutish_Lad";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001495;
        entry.uniqueId = "Gil_Digging_Mistress";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001496;
        entry.uniqueId = "Twittering_Tomboy";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001644;
        entry.uniqueId = "Stocky_Stranger";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090372;
        entry.uniqueId = "Exit_Trigger";
        entry.altUniqueIds.push_back("Blocker1");
        entry.altUniqueIds.push_back("Blocker2");
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090373;
        entry.uniqueId = "Opening_Stoper_Uldah";
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000401;
        entry.uniqueId = "Keen_Eyed_Merchant";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001042;
        entry.uniqueId = "High_Spirited_Fellow";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001044;
        entry.uniqueId = "Disreputable_Midlander";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001112;
        entry.uniqueId = "Long_Legged_Lady";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001645;
        entry.uniqueId = "Large_Lunged_Laborer";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001646;
        entry.uniqueId = "Tooth_Grinding_Traveler";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001647;
        entry.uniqueId = "Full_Lipped_Fille";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1500129;
        entry.uniqueId = "Yayatoki";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000841;
        entry.uniqueId = "Momodi";
        entry.altUniqueIds.push_back("Man1u0_Momodi");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000807;
        entry.uniqueId = "Man0u1_Qs_Overcompetitive_Adv";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000864;
        entry.uniqueId = "Otopa_Pottopa";
        entry.altUniqueIds.push_back("Man0u1_Qs_Otopa_Pottopa");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000936;
        entry.uniqueId = "Man0u1_Qs_Undaunted_Adventurer";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000937;
        entry.uniqueId = "Man0u1_Qs_Greedy_Merchant";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000938;
        entry.uniqueId = "Man0u1_Qs_Lionhearted_Adv";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000939;
        entry.uniqueId = "Man0u1_Qs_Spry_Salesman";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000940;
        entry.uniqueId = "Man0u1_Qs_Upbeat_Adventurer";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000941;
        entry.uniqueId = "Man0u1_Qs_Seemingly_Calm_Adv";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000948;
        entry.uniqueId = "Man0u1_Qs_Thancred";
        entry.altUniqueIds.push_back("Man1u0_Thancred");
        entry.altUniqueIds.push_back("Man1u0_Thancred_Funeral");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000950;
        entry.uniqueId = "Elecotte";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000635;
        entry.uniqueId = "Hnaufrid";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000863;
        entry.uniqueId = "Lulutsu";
        entry.altUniqueIds.push_back("Man0u1_Lulutsu_Lobby");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000962;
        entry.uniqueId = "Papawa";
        entry.altUniqueIds.push_back("Man0u1_Papawa_Lobby");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000965;
        entry.uniqueId = "Abylgo_Hamylgo";
        entry.altUniqueIds.push_back("Man0u1_Abylgo_Hamylgo");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000964;
        entry.uniqueId = "Fruhybolg";
        entry.altUniqueIds.push_back("Man0u1_Fruhybolg");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000967;
        entry.uniqueId = "Swerdahrm";
        entry.altUniqueIds.push_back("Man0u1_Swerdahrm");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000969;
        entry.uniqueId = "Man0u1_Qmhalawi";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001020;
        entry.uniqueId = "Man0u1_Undefeated_Gladiator";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000995;
        entry.uniqueId = "Man0u1_Poorly_Outfitted_Glad";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000999;
        entry.uniqueId = "Man0u1_Disheartened_Gladiator";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000997;
        entry.uniqueId = "Man0u1_Aggrieved_Gladiator";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090283;
        entry.uniqueId = "Man0u1_Arena_Gate_Trig";
        entry.altUniqueIds.push_back("Man0u1_Coliseum_Entry_Trig");
        entry.altUniqueIds.push_back("Man1u0_Room_Trig");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entry.conditions.noticeEventConditions.push_back({ 0, 1, "noticeEvent" });
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 12.0F, false, false, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090286;
        entry.uniqueId = "Man0u1_Stairs_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, false, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090288;
        entry.uniqueId = "Man0u1_Stage_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, false, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000861;
        entry.uniqueId = "Linette";
        entry.altUniqueIds.push_back("Man0u1_Linette_Scene");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000637;
        entry.uniqueId = "Shilgen";
        entry.altUniqueIds.push_back("Man0u1_Shilgen");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001203;
        entry.uniqueId = "Tyago_Moui";
        entry.altUniqueIds.push_back("Man0u1_Tyago_Moui");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001286;
        entry.uniqueId = "Man0u1_Nittma_Guttma";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001054;
        entry.uniqueId = "Man0u1_Corguevais_Scene";
        entry.altUniqueIds.push_back("Man0u1_Corguevais_Echo");
        entry.altUniqueIds.push_back("Man1u0_Corguevais");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000842;
        entry.uniqueId = "Man0u1_Flhaminn_Teach";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 103, "emoteDefault1" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 108, "emoteDefault2" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 121, "emoteDefault3" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 125, "emoteDefault4" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 140, "emoteDefault5" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 135, "emoteDefault6" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000038;
        entry.uniqueId = "Man0u1_Flhaminn_Echo";
        entry.altUniqueIds.push_back("Man1u0_Flhaminn");
        entry.altUniqueIds.push_back("Man1u0_Flhaminn_Bridge");
        entry.altUniqueIds.push_back("Man2u0_Flhaminn_Coach");
        entry.altUniqueIds.push_back("Man2u0_Flhaminn_Sickroom");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001283;
        entry.uniqueId = "Man0u1_Manic_Miner";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 103, "emoteDefault1" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 108, "emoteDefault2" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 121, "emoteDefault3" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 125, "emoteDefault4" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 140, "emoteDefault5" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 135, "emoteDefault6" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001284;
        entry.uniqueId = "Man0u1_Maddened_Miner";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 103, "emoteDefault1" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 108, "emoteDefault2" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 121, "emoteDefault3" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 125, "emoteDefault4" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 140, "emoteDefault5" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 135, "emoteDefault6" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001287;
        entry.uniqueId = "Man0u1_Maudlin_Miner";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001288;
        entry.uniqueId = "Man0u1_Mocking_Miner";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001289;
        entry.uniqueId = "Man0u1_Monitoring_Miner";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001290;
        entry.uniqueId = "Man0u1_Displeased_Dancer";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000690;
        entry.uniqueId = "Man0u1_Muscular_Miner";
        entry.altUniqueIds.push_back("Man0u1_Muscular_Miner_Ward");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000981;
        entry.uniqueId = "Man0u1_Closefisted_Woman";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000895;
        entry.uniqueId = "Man0u1_Astonished_Adv";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000857;
        entry.uniqueId = "Man0u1_Popokkuli";
        entry.altUniqueIds.push_back("Popokkuli");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000858;
        entry.uniqueId = "Man0u1_Seserukka";
        entry.altUniqueIds.push_back("Seserukka");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090285;
        entry.uniqueId = "Gate_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 10.0F, false, false, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090077;
        entry.uniqueId = "Man0u1_Camp_Echo_Trig";
        entry.altUniqueIds.push_back("Man1u0_Bridge_Trig");
        entry.conditions.noticeEventConditions.push_back({ 0, 1, "noticeEvent" });
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 10.0F, false, false, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000808;
        entry.uniqueId = "Man0u1_Untidy_Outlander";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000809;
        entry.uniqueId = "Man0u1_Malnourished_Midlander";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000817;
        entry.uniqueId = "Man0u1_Helpless_Hyur";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000597;
        entry.uniqueId = "Nogeloix";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000634;
        entry.uniqueId = "Kylene";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090119;
        entry.uniqueId = "Ward_Door";
        entry.conditions.noticeEventConditions.push_back({ 0, 1, "noticeEvent" });
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, false, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090121;
        entry.uniqueId = "Man0u1_Seq100_Trig";
        entry.conditions.noticeEventConditions.push_back({ 0, 1, "noticeEvent" });
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 2.0F, false, false, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090120;
        entry.uniqueId = "Man0u1_Seq105_Trig";
        entry.conditions.noticeEventConditions.push_back({ 0, 1, "noticeEvent" });
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 2.0F, false, false, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000689;
        entry.uniqueId = "Man0u1_Slowwitted_Miner";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000699;
        entry.uniqueId = "Man0u1_Qualmish_Miner";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001207;
        entry.uniqueId = "Man0u1_Worrisome_Assistant";
        entry.altUniqueIds.push_back("Man2u0_Worrisome_Assistant");
        entry.altUniqueIds.push_back("Man2u0_Worrisome_Assistant2");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001210;
        entry.uniqueId = "Man0u1_Wellwashed_Leech";
        entry.altUniqueIds.push_back("Man2u0_Wellwashed_Leech");
        entry.altUniqueIds.push_back("Man2u0_Wellwashed_Leech2");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1600040;
        entry.uniqueId = "Pamisolaux";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1600042;
        entry.uniqueId = "Nortmoen";
        entry.altUniqueIds.push_back("Man0u1_Nortmoen");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000001;
        entry.uniqueId = "Yshtola";
        entry.altUniqueIds.push_back("Man2l0_Echo2_Yshtola");
        entry.altUniqueIds.push_back("Man1l0_Echo_Yshtola");
        entry.altUniqueIds.push_back("Com0l5_Yshtola_Bridge");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000075;
        entry.uniqueId = "Crapulous_Adventurer";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000076;
        entry.uniqueId = "Duplicitous_Trader";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000077;
        entry.uniqueId = "Debonair_Pirate";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000098;
        entry.uniqueId = "Onyx_Haired_Adventurer";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000099;
        entry.uniqueId = "Skittish_Adventurer";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000100;
        entry.uniqueId = "Relaxing_Adventurer";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000137;
        entry.uniqueId = "Man0l1_Baderon";
        entry.altUniqueIds.push_back("Baderon");
        entry.altUniqueIds.push_back("Man1l0_Echo_Baderon");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000167;
        entry.uniqueId = "Mytesyn";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001643;
        entry.uniqueId = "Cocksure_Cockswain";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001649;
        entry.uniqueId = "Sententious_Sellsword";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001650;
        entry.uniqueId = "Solicitous_Sellsword";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000138;
        entry.uniqueId = "Charlys";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000152;
        entry.uniqueId = "Isaudorel";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000472;
        entry.uniqueId = "Merlzirn";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090001;
        entry.uniqueId = "Msk_Trigger";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 30.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000096;
        entry.uniqueId = "Man0l1_Nervous_Barracuda";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000097;
        entry.uniqueId = "Man0l1_Intimidating_Barracuda";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000107;
        entry.uniqueId = "Man0l1_Overeager_Barracuda";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000108;
        entry.uniqueId = "Man0l1_Sophisticated_Barracuda";
        entry.altUniqueIds.push_back("Man1l0_Echo2_Sophisticated_Cuda");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000109;
        entry.uniqueId = "Man0l1_Smirking_Barracuda";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000142;
        entry.uniqueId = "Man0l1_Mannskoen";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000161;
        entry.uniqueId = "Totoruto";
        entry.altUniqueIds.push_back("Man0l1_Totoruto");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000869;
        entry.uniqueId = "Man0l1_Adventurer1";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000870;
        entry.uniqueId = "Man0l1_Adventurer2";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000871;
        entry.uniqueId = "Man0l1_Adventurer3";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090003;
        entry.uniqueId = "Echo_Exit_Trigger";
        entry.altUniqueIds.push_back("Push_Msk");
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 30.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000153;
        entry.uniqueId = "Nnmulika";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000155;
        entry.uniqueId = "Man0l1_Fsh_Sisipu";
        entry.altUniqueIds.push_back("Sisipu");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 105, "emoteDefault1" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 107, "emoteDefault2" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 129, "emoteDefault3" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 128, "emoteDefault4" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 118, "emoteDefault5" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 116, "emoteDefault6" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090004;
        entry.uniqueId = "Seafld0_Push_Limsa_Entrance";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 30.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090006;
        entry.uniqueId = "FSH_Trigger";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 30.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000156;
        entry.uniqueId = "Man0l1_Fld1_Sisipu";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000091;
        entry.uniqueId = "Man0l1_Fld1_Windworn_Corpse";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000092;
        entry.uniqueId = "Man0l1_Fld1_Glassyeyed_Corpse";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000378;
        entry.uniqueId = "Man0l1_Fld1_Fearstricken_Corpse";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000144;
        entry.uniqueId = "Bodenolf";
        entry.altUniqueIds.push_back("Man0l1_Bodenolf");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000145;
        entry.uniqueId = "Man0l1_Hnaanza";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000111;
        entry.uniqueId = "Man0l1_Tattooed_Pirate";
        entry.altUniqueIds.push_back("Com0l5_Tattooed_Pirate");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000135;
        entry.uniqueId = "Iofa";
        entry.altUniqueIds.push_back("Man0l1_Iofa");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000176;
        entry.uniqueId = "Man0l1_Mimidoa";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000163;
        entry.uniqueId = "Joellaut";
        entry.altUniqueIds.push_back("Man0l1_Joellaut");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000247;
        entry.uniqueId = "Man0l1_Werner";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000267;
        entry.uniqueId = "Hihine";
        entry.altUniqueIds.push_back("Man0l1_Hihine");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000268;
        entry.uniqueId = "Trinne";
        entry.altUniqueIds.push_back("Man0l1_Trinne");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090007;
        entry.uniqueId = "Man0l1_Trigger_Armbsm";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 30.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000230;
        entry.uniqueId = "Miounne";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000458;
        entry.uniqueId = "Vkorolon";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000562;
        entry.uniqueId = "Wispily_Whiskered_Woodworker";
        entry.altUniqueIds.push_back("Man2g0_Wispily_Woodworker");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001057;
        entry.uniqueId = "Amiable_Adventurer";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001058;
        entry.uniqueId = "Morose_Merchant";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001059;
        entry.uniqueId = "Narrow_Eyed_Adventurer";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001060;
        entry.uniqueId = "Well_Bundled_Adventurer";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001062;
        entry.uniqueId = "Beaming_Adventurer";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001648;
        entry.uniqueId = "Unconcerned_Passerby";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000231;
        entry.uniqueId = "Hereward";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000234;
        entry.uniqueId = "Man0g1_Soileine";
        entry.altUniqueIds.push_back("Man0g1_Soileine_Echo");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000033;
        entry.uniqueId = "Man0g1_Oapppesi_Echo";
        entry.altUniqueIds.push_back("Man2g0_Oapppesi_Hold");
        entry.altUniqueIds.push_back("Man2g0_Oapppesi_Fane");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000009;
        entry.uniqueId = "Man0g1_Yda_Echo";
        entry.altUniqueIds.push_back("Man2g0_Yda_Fane");
        entry.altUniqueIds.push_back("Man2g0_Yda_Festival");
        entry.altUniqueIds.push_back("Man2g0_Yda_Echo");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000010;
        entry.uniqueId = "Man0g1_Papalymo_Echo";
        entry.altUniqueIds.push_back("Man2g0_Papalymo_Fane");
        entry.altUniqueIds.push_back("Man2g0_Papalymo_Festival");
        entry.altUniqueIds.push_back("Man2g0_Papalymo_Echo");
        entry.altUniqueIds.push_back("Com0g5_Papalymo_City");
        entry.altUniqueIds.push_back("Com0g5_Papalymo_Field");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000372;
        entry.uniqueId = "Man0g1_Ingram_Echo";
        entry.altUniqueIds.push_back("Cnj306_Ingram");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000460;
        entry.uniqueId = "Man0g1_Hetzkin_Echo";
        entry.altUniqueIds.push_back("Man0g1_Hetzkin_Fane");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000513;
        entry.uniqueId = "Man0g1_Gugula_Echo";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000737;
        entry.uniqueId = "Man0g1_Biddy_Echo";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000956;
        entry.uniqueId = "Man0g1_Challinie_Echo";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090200;
        entry.uniqueId = "Man0g1_Cnj_Trig";
        entry.altUniqueIds.push_back("Man0g1_Cnj_Trig_2");
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 12.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000236;
        entry.uniqueId = "Opyltyl";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000410;
        entry.uniqueId = "Man0g1_Aunillie_Drill";
        entry.altUniqueIds.push_back("Man0g1_Aunillie_Chat");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entry.conditions.noticeEventConditions.push_back({ 0, 0, "noticeEvent" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 108, "emoteDefault1" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000409;
        entry.uniqueId = "Man0g1_Nicollaux_Drill";
        entry.altUniqueIds.push_back("Man0g1_Nicollaux_Chat");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entry.conditions.noticeEventConditions.push_back({ 0, 0, "noticeEvent" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 107, "emoteDefault1" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000239;
        entry.uniqueId = "Man0g1_Sansa_Drill";
        entry.altUniqueIds.push_back("Man0g1_Sansa_Chat");
        entry.altUniqueIds.push_back("Com0g5_Sansa");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entry.conditions.noticeEventConditions.push_back({ 0, 0, "noticeEvent" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 105, "emoteDefault1" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000238;
        entry.uniqueId = "Man0g1_Powle_Drill";
        entry.altUniqueIds.push_back("Man0g1_Powle_Chat");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entry.conditions.noticeEventConditions.push_back({ 0, 0, "noticeEvent" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 106, "emoteDefault1" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000412;
        entry.uniqueId = "Man0g1_Ryd_Drill";
        entry.altUniqueIds.push_back("Man0g1_Ryd_Chat");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entry.conditions.noticeEventConditions.push_back({ 0, 0, "noticeEvent" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 101, "emoteDefault1" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000411;
        entry.uniqueId = "Man0g1_Elyn_Drill";
        entry.altUniqueIds.push_back("Man0g1_Elyn_Chat");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entry.conditions.noticeEventConditions.push_back({ 0, 0, "noticeEvent" });
        entry.conditions.emoteEventConditions.push_back({ 4, 0, 122, "emoteDefault1" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000237;
        entry.uniqueId = "Man0g1_Fufucha_Drill";
        entry.altUniqueIds.push_back("Man0g1_Fufucha_Chat");
        entry.altUniqueIds.push_back("Man2g0_Fufucha");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090201;
        entry.uniqueId = "Man0g1_Kids_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 12.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090202;
        entry.uniqueId = "Man0g1_Gate_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 25.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090203;
        entry.uniqueId = "Man0g1_Stump_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 12.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090204;
        entry.uniqueId = "Man0g1_Stump_Exit_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 15.0F, true, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090046;
        entry.uniqueId = "Man0g1_Btn_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 12.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000242;
        entry.uniqueId = "Willelda";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000243;
        entry.uniqueId = "Burchard";
        entry.altUniqueIds.push_back("Man0g1_Pa3_Burchard");
        entry.altUniqueIds.push_back("Man0g1_Pa4_Burchard");
        entry.altUniqueIds.push_back("Man2g0_Burchard");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000681;
        entry.uniqueId = "Nuala";
        entry.altUniqueIds.push_back("Man0g1_Pa3_Nuala");
        entry.altUniqueIds.push_back("Man0g1_Pa4_Nuala");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000015;
        entry.uniqueId = "Man0g1_Pa3_Tkebbe";
        entry.altUniqueIds.push_back("Man0g1_Pa4_Tkebbe");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000682;
        entry.uniqueId = "Man0g1_Pa3_Mansel";
        entry.altUniqueIds.push_back("Man0g1_Pa4_Mansel");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000741;
        entry.uniqueId = "Man0g1_Pa3_Jijimaya";
        entry.altUniqueIds.push_back("Man0g1_Pa4_Jijimaya");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000734;
        entry.uniqueId = "Man0g1_Pa3_Langloisiert";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000733;
        entry.uniqueId = "Man0g1_Pa3_Turstin";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000735;
        entry.uniqueId = "Man0g1_Pa3_Helbhanth";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000738;
        entry.uniqueId = "Man0g1_Pa3_Pasdevillet";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000465;
        entry.uniqueId = "Anaidjaa";
        entry.altUniqueIds.push_back("Man1g0_Anaidjaa_Echo");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000014;
        entry.uniqueId = "Man1g0_Fye_Echo";
        entry.altUniqueIds.push_back("Man2g0_Fye_Fane");
        entry.altUniqueIds.push_back("Man2g0_Fye_Festival");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000240;
        entry.uniqueId = "Man1g0_Zezekuta_Echo";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000466;
        entry.uniqueId = "Frances";
        entry.altUniqueIds.push_back("Man1g0_Frances_Echo");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000822;
        entry.uniqueId = "Caplan";
        entry.altUniqueIds.push_back("Man1g0_Caplan_Echo");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000622;
        entry.uniqueId = "Decima";
        entry.altUniqueIds.push_back("Man1g0_Decima_Echo");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000623;
        entry.uniqueId = "Chalyo_Tamlyo";
        entry.altUniqueIds.push_back("Man1g0_Chalyo_Tamlyo_Echo");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000823;
        entry.uniqueId = "Ulmhylt";
        entry.altUniqueIds.push_back("Man1g0_Ulmhylt_Echo");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000826;
        entry.uniqueId = "Man1g0_Squealing_Sprat_Echo";
        entry.altUniqueIds.push_back("Man2g0_Squealing_Sprat");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000824;
        entry.uniqueId = "Man1g0_Sugar_Schoolgirl_Echo";
        entry.altUniqueIds.push_back("Man2g0_Sugarstrung_Girl");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000827;
        entry.uniqueId = "Man1g0_Deserted_Daughter_Echo";
        entry.altUniqueIds.push_back("Man1g0_Deserted_Daughter_Echo2");
        entry.altUniqueIds.push_back("Man2g0_Deserted_Daughter");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000828;
        entry.uniqueId = "Man1g0_Troublesome_Tomboy_Echo";
        entry.altUniqueIds.push_back("Man1g0_Troublesome_Tomboy_Echo2");
        entry.altUniqueIds.push_back("Man2g0_Troublesome_Tomboy");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000463;
        entry.uniqueId = "Nonolato";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090170;
        entry.uniqueId = "Man1g0_Crp_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090171;
        entry.uniqueId = "Man1g0_Orchard_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090172;
        entry.uniqueId = "Man1g0_Btn_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090173;
        entry.uniqueId = "Man1g0_Stump_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090174;
        entry.uniqueId = "Man1g0_Stump_Echo_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090175;
        entry.uniqueId = "Man1g0_Arc_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000942;
        entry.uniqueId = "Man1u0_Ruminating_Elezen";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000943;
        entry.uniqueId = "Man1u0_Well_Dressed_Midlander";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000944;
        entry.uniqueId = "Man1u0_Queerly_Coordinated_Lala";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000945;
        entry.uniqueId = "Man1u0_Silver_Haired_Seductress";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000946;
        entry.uniqueId = "Man1u0_Waxen_Faced_Widower";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000947;
        entry.uniqueId = "Man1u0_Lumbering_Lalafell";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000862;
        entry.uniqueId = "Gagaruna";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001462;
        entry.uniqueId = "Qata_Nelhah";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001455;
        entry.uniqueId = "Mammet";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000651;
        entry.uniqueId = "Popori";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001504;
        entry.uniqueId = "Man1u0_Kochacha";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001505;
        entry.uniqueId = "Man1u0_Patient_Crow";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001506;
        entry.uniqueId = "Man1u0_Gwenolie";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001507;
        entry.uniqueId = "Man1u0_Raginhart";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001867;
        entry.uniqueId = "Man1u0_Niellefresne";
        entry.altUniqueIds.push_back("Man1u0_Niellefresne_Funeral");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000040;
        entry.uniqueId = "Man1u0_Popokkuli";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000041;
        entry.uniqueId = "Man1u0_Seserukka";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000855;
        entry.uniqueId = "Man1u0_Qoqoba";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000039;
        entry.uniqueId = "Man1u0_Greinfarr";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000293;
        entry.uniqueId = "Deaustie";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000846;
        entry.uniqueId = "Yayake";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001424;
        entry.uniqueId = "Gegeissa";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001214;
        entry.uniqueId = "Man1u0_Downcast_Derelict";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001215;
        entry.uniqueId = "Man1u0_Swollen_Eyed_Strumpet";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000887;
        entry.uniqueId = "Man1u0_Zssapa";
        entry.altUniqueIds.push_back("Z_Ssapa");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001145;
        entry.uniqueId = "Sinette";
        entry.altUniqueIds.push_back("Man1u0_Sinette");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001216;
        entry.uniqueId = "Man1u0_Ailing_Roegadyn";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000046;
        entry.uniqueId = "Gogofu";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090114;
        entry.uniqueId = "Gambhall_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 2.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090045;
        entry.uniqueId = "Man1u0_Thauma_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090047;
        entry.uniqueId = "Man1u0_Thauma2_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090075;
        entry.uniqueId = "Man1u0_Flhaminn_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000183;
        entry.uniqueId = "Man2l0_Echo_Cuda1";
        entry.conditions.talkEventConditions.push_back({ 1, 0, "talkDefault" });
        entry.conditions.noticeEventConditions.push_back({ 1, 0, "noticeEvent" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000184;
        entry.uniqueId = "Man2l0_Echo_Cuda2";
        entry.conditions.talkEventConditions.push_back({ 1, 0, "talkDefault" });
        entry.conditions.noticeEventConditions.push_back({ 1, 0, "noticeEvent" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090386;
        entry.uniqueId = "Docks_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090098;
        entry.uniqueId = "Man2l0_Echo_Eventdoor1";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 2.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090099;
        entry.uniqueId = "Man2l0_Echo_Eventdoor2";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 2.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090085;
        entry.uniqueId = "Man2l0_Echo_Push_Dutystart";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090086;
        entry.uniqueId = "Man2l0_Seafld2_Push";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090087;
        entry.uniqueId = "Man2l0_Seafld3_Push";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090082;
        entry.uniqueId = "Man1l0_Seafld1_Push";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090118;
        entry.uniqueId = "Man2u0_Sickroom_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 2.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090144;
        entry.uniqueId = "Man2u0_Ward_Exit_Trig";
        entry.altUniqueIds.push_back("Man2u0_Corridor_Exit_Trig");
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090141;
        entry.uniqueId = "Man2u0_Sickroom_Exit_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090168;
        entry.uniqueId = "Man2u0_Phrontistery_Exit_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090169;
        entry.uniqueId = "Man2u0_Blackbrush_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090253;
        entry.uniqueId = "Arrzaneth_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090131;
        entry.uniqueId = "Man2u0_Crypt_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 2.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001277;
        entry.uniqueId = "Man2u0_Chapeaued_Chap";
        entry.altUniqueIds.push_back("Man2u0_Chapeaued_Chap2");
        entry.altUniqueIds.push_back("Merchward_Chapeaued_Chap");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000047;
        entry.uniqueId = "Hahayo";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000374;
        entry.uniqueId = "Rorojaru";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000235;
        entry.uniqueId = "Man2g0_Fight_Oapppesi";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1700030;
        entry.uniqueId = "Man2g0_Soileine_Echo";
        entry.altUniqueIds.push_back("Man2g0_Soileine_Echo_25");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000744;
        entry.uniqueId = "Man2g0_Disquieted_Lancer";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000745;
        entry.uniqueId = "Man2g0_Enthusiastic_Archer";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000746;
        entry.uniqueId = "Man2g0_Embittered_Archer";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000747;
        entry.uniqueId = "Man2g0_Disconcert_Conjurer";
        entry.altUniqueIds.push_back("Man2g0_Disconcert_Conj_25");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000748;
        entry.uniqueId = "Man2g0_Silky_Conjurer";
        entry.altUniqueIds.push_back("Man2g0_Silky_Conjurer_25");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000743;
        entry.uniqueId = "Man2g0_Wise_Conjurer";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000749;
        entry.uniqueId = "Man2g0_Enigmatic_Conjurer";
        entry.altUniqueIds.push_back("Man2g0_Enigmatic_Conj_25");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000754;
        entry.uniqueId = "Man2g0_Niall";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001873;
        entry.uniqueId = "Man2g0_Ursbaen";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000016;
        entry.uniqueId = "Man2g0_Ngolbb";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000023;
        entry.uniqueId = "Man2g0_Handeloup";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000024;
        entry.uniqueId = "Man2g0_Grinnaux";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000825;
        entry.uniqueId = "Man2g0_Orphan";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000756;
        entry.uniqueId = "Man2g0_Aging_Elezen";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000755;
        entry.uniqueId = "Man2g0_Respectable_Roe";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000757;
        entry.uniqueId = "Man2g0_Urbane_Elezen";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001488;
        entry.uniqueId = "Man2g0_Merry_Old_Matron";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001489;
        entry.uniqueId = "Man2g0_Wellgroomed_Woman";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001486;
        entry.uniqueId = "Man2g0_Goodwife";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001485;
        entry.uniqueId = "Man2g0_Overanimated_Hyur";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001487;
        entry.uniqueId = "Man2g0_Fastidious_Fellow";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090178;
        entry.uniqueId = "Man2g0_Cnj_Guild_Trig";
        entry.altUniqueIds.push_back("Man206_Nineivies_Trig");
        entry.altUniqueIds.push_back("Man300_Mesa_Trig");
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090179;
        entry.uniqueId = "Man2g0_Amphitheatre_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090180;
        entry.uniqueId = "Man2g0_Echo_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001469;
        entry.uniqueId = "Eldid";
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000326;
        entry.uniqueId = "Cicely";
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000843;
        entry.uniqueId = "Merchward_Minfilia";
        entry.altUniqueIds.push_back("Man206_Ws_Minfilia");
        entry.altUniqueIds.push_back("Man300_Ws_Minfilia");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001046;
        entry.uniqueId = "Merchward_Tataru";
        entry.altUniqueIds.push_back("Man206_Ws_Tataru");
        entry.altUniqueIds.push_back("Man300_Ws_Tataru");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090160;
        entry.uniqueId = "Merchward_Exit_Door";
        entry.altUniqueIds.push_back("Man206_Ws_Exit_Door");
        entry.altUniqueIds.push_back("Man300_Pw_Exit_Door");
        entry.altUniqueIds.push_back("Man300_Pw2_Exit_Door");
        entry.altUniqueIds.push_back("Man300_Ws_Exit_Door");
        entry.pushEnabledByDefault = true;
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 3.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090161;
        entry.uniqueId = "Merchward_Office_W_Door";
        entry.altUniqueIds.push_back("Man206_Ws_Office_W_Door");
        entry.altUniqueIds.push_back("Man300_Pw_Office_W_Door");
        entry.altUniqueIds.push_back("Man300_Pw2_Office_W_Door");
        entry.altUniqueIds.push_back("Man300_Ws_Office_W_Door");
        entry.pushEnabledByDefault = true;
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 3.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090162;
        entry.uniqueId = "Merchward_Office_E_Door";
        entry.altUniqueIds.push_back("Man206_Ws_Office_E_Door");
        entry.altUniqueIds.push_back("Man300_Pw_Office_E_Door");
        entry.altUniqueIds.push_back("Man300_Pw2_Office_E_Door");
        entry.altUniqueIds.push_back("Man300_Ws_Office_E_Door");
        entry.pushEnabledByDefault = true;
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 3.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090265;
        entry.uniqueId = "Market_Entrance_Uldah";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090177;
        entry.uniqueId = "Man206_Gridania_Snpc_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001228;
        entry.uniqueId = "Merchward_Satzfloh";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001229;
        entry.uniqueId = "Merchward_Percevains";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001230;
        entry.uniqueId = "Merchward_Una_Tayuun";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001274;
        entry.uniqueId = "Merchward_Rough_Fellow";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001275;
        entry.uniqueId = "Merchward_Red_Shoed_Rascal";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001276;
        entry.uniqueId = "Merchward_Abs_Gladiator";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001278;
        entry.uniqueId = "Merchward_Barratrous_Bucc";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001279;
        entry.uniqueId = "Merchward_Softhearted_Sept";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001280;
        entry.uniqueId = "Merchward_Indigo_Archer";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001281;
        entry.uniqueId = "Merchward_Loam_Lady";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001282;
        entry.uniqueId = "Merchward_Uncomf_Brute";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001373;
        entry.uniqueId = "Merchward_Sahja_Zhwan";
        entry.altUniqueIds.push_back("Man206_Ws_Sahja_Zhwan");
        entry.altUniqueIds.push_back("Man300_Ws_Sahja_Zhwan");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001374;
        entry.uniqueId = "Merchward_Nenekani";
        entry.altUniqueIds.push_back("Man206_Ws_Nenekani");
        entry.altUniqueIds.push_back("Man300_Ws_Nenekani");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001375;
        entry.uniqueId = "Merchward_Godfrey";
        entry.altUniqueIds.push_back("Man206_Ws_Godfrey");
        entry.altUniqueIds.push_back("Man300_Ws_Godfrey");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001376;
        entry.uniqueId = "Merchward_Fenana";
        entry.altUniqueIds.push_back("Man206_Ws_Fenana");
        entry.altUniqueIds.push_back("Man300_Ws_Fenana");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001377;
        entry.uniqueId = "Merchward_Nonoru";
        entry.altUniqueIds.push_back("Man206_Ws_Nonoru");
        entry.altUniqueIds.push_back("Man300_Ws_Nonoru");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001378;
        entry.uniqueId = "Merchward_Seranelien";
        entry.altUniqueIds.push_back("Man206_Ws_Seranelien");
        entry.altUniqueIds.push_back("Man300_Ws_Seranelien");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001085;
        entry.uniqueId = "Man206_Ws_Almxio";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001086;
        entry.uniqueId = "Man206_Ws_Zoxio";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001178;
        entry.uniqueId = "Man206_Ws_Diluxio";
        entry.altUniqueIds.push_back("Man300_Pw_Diluxio");
        entry.altUniqueIds.push_back("Man300_Pw2_Diluxio");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001237;
        entry.uniqueId = "Flaxio";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001238;
        entry.uniqueId = "Dokixia";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000934;
        entry.uniqueId = "Titinin";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000955;
        entry.uniqueId = "Naida_Zamaida";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001445;
        entry.uniqueId = "Singleton";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090058;
        entry.uniqueId = "Pgl200_Gsm_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090042;
        entry.uniqueId = "Pgl200_Pgl_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090199;
        entry.uniqueId = "Pgl200_Coin_1";
        entry.altUniqueIds.push_back("Pgl200_Coin_2");
        entry.altUniqueIds.push_back("Pgl200_Coin_3");
        entry.altUniqueIds.push_back("Pgl200_Coin_4");
        entry.altUniqueIds.push_back("Pgl200_Coin_5");
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001009;
        entry.uniqueId = "Melisie";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001256;
        entry.uniqueId = "Gunnulf";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001012;
        entry.uniqueId = "Shamani_Lohmani";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001007;
        entry.uniqueId = "Halstein";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001257;
        entry.uniqueId = "Heibert";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001260;
        entry.uniqueId = "Ipaghlo";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000952;
        entry.uniqueId = "Pgl200_Sultry_Strumpet";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000953;
        entry.uniqueId = "Pgl200_Beauteous_Beauty";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000954;
        entry.uniqueId = "Pgl200_Esperaunce";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000101;
        entry.uniqueId = "Man1l0_Echo_Adventurer";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000102;
        entry.uniqueId = "Man1l0_Echo_Whispering_Adv";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000103;
        entry.uniqueId = "Man1l0_Echo_Unapproach_Adv";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000104;
        entry.uniqueId = "Man1l0_Echo_Fishsmelling_Adv";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000105;
        entry.uniqueId = "Man1l0_Echo_Spearwielding_Adv";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000182;
        entry.uniqueId = "Man1l0_Echo2_Hulking_Cuda";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000110;
        entry.uniqueId = "Man1l0_Echo2_Frightened_Cuda";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000112;
        entry.uniqueId = "Man1l0_Echo2_Zealous_Pirate";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000113;
        entry.uniqueId = "Man1l0_Echo2_Enraged_Pirate";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000088;
        entry.uniqueId = "Man1l0_Echo2_Pine_Scented_Pirate";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000089;
        entry.uniqueId = "Man1l0_Echo2_Baritone_Pirate";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000190;
        entry.uniqueId = "Man1l0_Echo2_Bayard";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000087;
        entry.uniqueId = "Man1l0_Echo2_Disgruntled_Pirate";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000120;
        entry.uniqueId = "Man1l0_Echo3_Assessor2";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000121;
        entry.uniqueId = "Man1l0_Echo3_Assessor";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000160;
        entry.uniqueId = "Man1l0_Echo3_Haldberk";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000178;
        entry.uniqueId = "Man1l0_Echo3_Lilina";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000115;
        entry.uniqueId = "Man1l0_Echo3_Voluptuous_Pirate";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000118;
        entry.uniqueId = "Man1l0_Echo3_Peacockish_Pirate";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000868;
        entry.uniqueId = "Man1l0_Echo3_Coquettish_Pirate";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000117;
        entry.uniqueId = "Man1l0_Echo3_Thewy_Pirate";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000119;
        entry.uniqueId = "Man1l0_Echo3_Freckled_Pirate";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000197;
        entry.uniqueId = "Man1l0_Echo3_Ivan";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000003;
        entry.uniqueId = "Waekbyrt";
        entry.altUniqueIds.push_back("Man1l0_Echo2_Waekbyrt");
        entry.altUniqueIds.push_back("Exc306_Waekbyrt");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000150;
        entry.uniqueId = "Ptahjha";
        entry.altUniqueIds.push_back("Man1l0_Echo3_Ptahjha");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000008;
        entry.uniqueId = "Man1l0_Echo3_Merodaulyn";
        entry.conditions.talkEventConditions.push_back({ 1, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090080;
        entry.uniqueId = "Man1l0_Echo_Push";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090081;
        entry.uniqueId = "Man1l0_Echo2_Push";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 1.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090083;
        entry.uniqueId = "Man1l0_Echo3_Push_Lower";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090084;
        entry.uniqueId = "Man1l0_Echo3_Push_Upper";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090247;
        entry.uniqueId = "Man200_Quicksand_Trig";
        entry.altUniqueIds.push_back("Man200_Quicksand2_Trig");
        entry.altUniqueIds.push_back("Man200_Quicksand3_Trig");
        entry.altUniqueIds.push_back("Man200_Drowning_Wench_Trig");
        entry.altUniqueIds.push_back("Man200_Drowning_Wench2_Trig");
        entry.altUniqueIds.push_back("Man200_Drowning_Wench3_Trig");
        entry.altUniqueIds.push_back("Man200_Carline_Canopy_Trig");
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 10.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001047;
        entry.uniqueId = "Man300_Pw_Hedyn";
        entry.altUniqueIds.push_back("Man300_Pw2_Hedyn");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001179;
        entry.uniqueId = "Man300_Pw_Lanxio";
        entry.altUniqueIds.push_back("Man300_Pw2_Lanxio");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001380;
        entry.uniqueId = "Man300_Pw_Yoyoka";
        entry.altUniqueIds.push_back("Man300_Pw2_Yoyoka");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001381;
        entry.uniqueId = "Man300_Pw_Cliaux";
        entry.altUniqueIds.push_back("Man300_Pw2_Cliaux");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001382;
        entry.uniqueId = "Man300_Pw_Cenmin";
        entry.altUniqueIds.push_back("Man300_Pw2_Cenmin");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001383;
        entry.uniqueId = "Man300_Pw_Maucolyn";
        entry.altUniqueIds.push_back("Man300_Pw2_Maucolyn");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001384;
        entry.uniqueId = "Man300_Pw_Memezofu";
        entry.altUniqueIds.push_back("Man300_Pw2_Memezofu");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001385;
        entry.uniqueId = "Man300_Pw_Nyxia";
        entry.altUniqueIds.push_back("Man300_Pw2_Nyxia");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001386;
        entry.uniqueId = "Man300_Pw_Gonaxia";
        entry.altUniqueIds.push_back("Man300_Pw2_Gonaxia");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001387;
        entry.uniqueId = "Man300_Pw_Zexia";
        entry.altUniqueIds.push_back("Man300_Pw2_Zexia");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001388;
        entry.uniqueId = "Man300_Pw_Pannixia";
        entry.altUniqueIds.push_back("Man300_Pw2_Pannixia");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001389;
        entry.uniqueId = "Man300_Pw_Daxia";
        entry.altUniqueIds.push_back("Man300_Pw2_Daxia");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001050;
        entry.uniqueId = "Man300_Nananoby";
        entry.altUniqueIds.push_back("Man300_Pw2_Nananoby");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090241;
        entry.uniqueId = "Man300_Drybone_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090181;
        entry.uniqueId = "Man304_Soil_1";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090182;
        entry.uniqueId = "Man304_Soil_2";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090183;
        entry.uniqueId = "Man304_Soil_3";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090184;
        entry.uniqueId = "Man304_Soil_4";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090185;
        entry.uniqueId = "Man304_Soil_5";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090186;
        entry.uniqueId = "Man304_Ws_Hall_Trig";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 3.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000812;
        entry.uniqueId = "Merchward_Troubled_Trader";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001379;
        entry.uniqueId = "Merchward_Burly_Voiced_Brute";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001015;
        entry.uniqueId = "Merchward_Nonchalant_Goldsmith";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000835;
        entry.uniqueId = "Merchward_Soil_Scented_Botanist";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001222;
        entry.uniqueId = "Merchward_Stern_Faced_Sea_Wolf";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090187;
        entry.uniqueId = "Man308_Gold_Court_Trigger";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090188;
        entry.uniqueId = "Man308_Paglthan_Gate_Trigger";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090189;
        entry.uniqueId = "Man308_Paglthan_Approach_Trigger";
        entry.altUniqueIds.push_back("Man308_Cave_Exit_Trigger");
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001390;
        entry.uniqueId = "Man308_Cloudy_Eyed_Prisoner";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001391;
        entry.uniqueId = "Man308_Emotionless_Prisoner";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1700004;
        entry.uniqueId = "Man308_Tempered_Lalafell_Maid";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1700003;
        entry.uniqueId = "Man308_Tempered_Elezen";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1700002;
        entry.uniqueId = "Man308_Tempered_Midlander";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090190;
        entry.uniqueId = "Man402_Nine_Ivies_Trigger";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001239;
        entry.uniqueId = "Man402_Wounded_Rebel_Warrior";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1060022;
        entry.uniqueId = "Louisoix";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1500198;
        entry.uniqueId = "Flame_Aubrey";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1500200;
        entry.uniqueId = "Serpent_Fulke";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1500199;
        entry.uniqueId = "Storm_Guincum";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001628;
        entry.uniqueId = "Gc_1001628";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001629;
        entry.uniqueId = "Q_Walcher";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001447;
        entry.uniqueId = "Taylor";
        entry.altUniqueIds.push_back("Com0u5_Taylor");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001448;
        entry.uniqueId = "Walhbert";
        entry.altUniqueIds.push_back("Com0u5_Walhbert");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001449;
        entry.uniqueId = "Spiraling path";
        entry.altUniqueIds.push_back("Com0u5_Spiraling_Path");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1060009;
        entry.uniqueId = "Com0u5_Urianger_Dock";
        entry.altUniqueIds.push_back("Com0l5_Urianger");
        entry.altUniqueIds.push_back("Com0g5_Urianger_Field");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090191;
        entry.uniqueId = "Man406_Revenants_Toll_Trigger";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000477;
        entry.uniqueId = "Man406_Resistance_Leader";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000478;
        entry.uniqueId = "Man406_Resistance_Hf";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000479;
        entry.uniqueId = "Man406_Resistance_Rd";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000480;
        entry.uniqueId = "Man406_Resistance_Rrm";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000481;
        entry.uniqueId = "Man406_Resistance_Bb";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000483;
        entry.uniqueId = "Man406_Resistance_Hf2";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001392;
        entry.uniqueId = "Nomomo";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000932;
        entry.uniqueId = "Slyhhia";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000587;
        entry.uniqueId = "Keelty";
        entry.altUniqueIds.push_back("Arc300_Keelty_Owls_Nest");
        entry.altUniqueIds.push_back("Arc300_Keelty_Aftermath");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000504;
        entry.uniqueId = "Telent";
        entry.altUniqueIds.push_back("Com0g5_Telent");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000505;
        entry.uniqueId = "Cnj300_Morys_Lifemend";
        entry.altUniqueIds.push_back("Cnj300_Morys_Forest_Border");
        entry.altUniqueIds.push_back("Cnj306_Morys");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000370;
        entry.uniqueId = "Gc_1000370";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000573;
        entry.uniqueId = "Newly_Outfitted_Knight";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000168;
        entry.uniqueId = "Prudentia";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000169;
        entry.uniqueId = "Pulmia";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000292;
        entry.uniqueId = "Cul300_Thickset_Tailor";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000063;
        entry.uniqueId = "Gerulf";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000170;
        entry.uniqueId = "Rsushmo";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000065;
        entry.uniqueId = "Frailoise";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000004;
        entry.uniqueId = "Nunuba";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000173;
        entry.uniqueId = "Maisie";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000201;
        entry.uniqueId = "Rerenasu";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000599;
        entry.uniqueId = "Jmoldva";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001076;
        entry.uniqueId = "Gla300_Yoyobina";
        entry.altUniqueIds.push_back("Gla306_Yoyobina_Second");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000601;
        entry.uniqueId = "Gla306_Echo_Challenger";
        entry.altUniqueIds.push_back("Gla306_Echo_Challenger_Second");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000402;
        entry.uniqueId = "Dreues";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000403;
        entry.uniqueId = "Lnc300_Brazen_Broker";
        entry.altUniqueIds.push_back("Lnc306_Brazen_Broker");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1700010;
        entry.uniqueId = "Min300_Coach_Driver";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000604;
        entry.uniqueId = "Min300_Nenekko_Eshtaime";
        entry.altUniqueIds.push_back("Min306_Nenekko_Border");
        entry.altUniqueIds.push_back("Min306_Nenekko_Stop1");
        entry.altUniqueIds.push_back("Min306_Nenekko_Stop2");
        entry.altUniqueIds.push_back("Min306_Nenekko_Stop3");
        entry.altUniqueIds.push_back("Min306_Nenekko_Docks");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000603;
        entry.uniqueId = "Pgl300_Hurrey";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001013;
        entry.uniqueId = "Pgl306_Lewena_Handmaiden";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000847;
        entry.uniqueId = "Illofii";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000607;
        entry.uniqueId = "Thm300_Ossuary_Rival";
        entry.altUniqueIds.push_back("Thm306_Wreck_Rival");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001008;
        entry.uniqueId = "Thm300_Smith_Trigger";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090008;
        entry.uniqueId = "Pgl306_Silver_Bazaar_Trigger";
        entry.altUniqueIds.push_back("Arc200_Fence_Trigger");
        entry.altUniqueIds.push_back("Lnc300_Caravan_Trigger");
        entry.altUniqueIds.push_back("Lnc306_Caravan_Trigger");
        entry.altUniqueIds.push_back("Cnj300_Amberscale_Trigger");
        entry.altUniqueIds.push_back("Thm200_Vengeance_Trigger");
        entry.altUniqueIds.push_back("Fsh306_Stairs_Trigger");
        entry.altUniqueIds.push_back("Fsh300_Barrel_Trigger_A");
        entry.altUniqueIds.push_back("Fsh300_Barrel_Trigger_B");
        entry.altUniqueIds.push_back("Fsh300_Barrel_Trigger_C");
        entry.altUniqueIds.push_back("Fsh300_Barrel_Trigger_D");
        entry.altUniqueIds.push_back("Min300_Buried_Box");
        entry.altUniqueIds.push_back("Min306_Sildih_View");
        entry.altUniqueIds.push_back("Min306_Dig_S1A");
        entry.altUniqueIds.push_back("Min306_Dig_S1B");
        entry.altUniqueIds.push_back("Min306_Dig_S2A");
        entry.altUniqueIds.push_back("Min306_Dig_S2B");
        entry.altUniqueIds.push_back("Min306_Dig_S3A");
        entry.altUniqueIds.push_back("Min306_Dig_S3B");
        entry.altUniqueIds.push_back("Cul300_Alley_Trigger");
        entry.altUniqueIds.push_back("Cul306_64_Trigger");
        entry.altUniqueIds.push_back("Cul306_Bethel_Trigger");
        entry.altUniqueIds.push_back("Cul306_Ramp_Trigger");
        entry.altUniqueIds.push_back("Cul200_Finale_Trigger");
        entry.altUniqueIds.push_back("Gla306_Stands_Trigger");
        entry.altUniqueIds.push_back("Gla306_Silver_Bazaar_Trigger");
        entry.altUniqueIds.push_back("Com0u1_Urianger_Trigger");
        entry.altUniqueIds.push_back("Com0g1_Urianger_Trigger");
        entry.altUniqueIds.push_back("Com0l1_Urianger_Trigger");
        entry.altUniqueIds.push_back("Com0u4_Battle_Entry");
        entry.altUniqueIds.push_back("Com0u4_Docks_Entry");
        entry.altUniqueIds.push_back("Com0u5_Battle_Entry");
        entry.altUniqueIds.push_back("Com0u5_Royal_Promenade");
        entry.altUniqueIds.push_back("Com0u6_Battle_Entry");
        entry.altUniqueIds.push_back("Com0g4_Battle_Entry");
        entry.altUniqueIds.push_back("Com0l4_Battle_Entry");
        entry.altUniqueIds.push_back("Com0l4_Glade_Entry");
        entry.altUniqueIds.push_back("Com0l5_Battle_Entry");
        entry.altUniqueIds.push_back("Com0g5_Ceremony");
        entry.altUniqueIds.push_back("Com0g5_Battle_Entry");
        entry.altUniqueIds.push_back("Arc300_Owls_Nest");
        entry.altUniqueIds.push_back("Arc300_Ambush_Entry");
        entry.altUniqueIds.push_back("Arc306_Keelty_Search");
        entry.altUniqueIds.push_back("Arc306_Guild_Return");
        entry.altUniqueIds.push_back("Exc306_First_Door");
        entry.altUniqueIds.push_back("Exc306_Barrel");
        entry.altUniqueIds.push_back("Exc306_Guild_Entry");
        entry.altUniqueIds.push_back("Exc306_Lounge");
        entry.altUniqueIds.push_back("Exc306_Deck");
        entry.altUniqueIds.push_back("Exc306_Second_Door");
        entry.altUniqueIds.push_back("Cnj306_Fane_Entry");
        entry.altUniqueIds.push_back("Cnj306_Amberscale");
        entry.altUniqueIds.push_back("Cnj306_Escort_Entry");
        entry.altUniqueIds.push_back("Cnj306_Wolf_Entry");
        entry.altUniqueIds.push_back("War0j1_Battle_Entry");
        entry.altUniqueIds.push_back("Blm0j1_Battle_Entry");
        entry.altUniqueIds.push_back("Mnk0j1_Battle_Entry");
        entry.altUniqueIds.push_back("Pld0j1_Battle_Entry");
        entry.altUniqueIds.push_back("Drg0j1_Battle_Entry");
        entry.altUniqueIds.push_back("Brd0j1_Battle_Entry");
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001334;
        entry.uniqueId = "Radulf";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001631;
        entry.uniqueId = "Gc_1001631";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001632;
        entry.uniqueId = "Gc_1001632";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001633;
        entry.uniqueId = "Gc_1001633";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1099528;
        entry.uniqueId = "Com0g6_Battle_Entry";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 3.0F, false, false, false });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1099531;
        entry.uniqueId = "Com0g6_Stillglade_Entry";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 3.0F, false, false, false });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001568;
        entry.uniqueId = "Com0l5_Merlwyb";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001740;
        entry.uniqueId = "Com0l5_Hot_Headed_Pirate";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000053;
        entry.uniqueId = "Com0l5_Slaiboli";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000054;
        entry.uniqueId = "Com0l5_Syhrdaeg";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000351;
        entry.uniqueId = "Zanthael";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000020;
        entry.uniqueId = "Com0g6_Lewin";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001572;
        entry.uniqueId = "Com0g6_Cid";
        entry.altUniqueIds.push_back("Com0u6_Cid_Landing");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000185;
        entry.uniqueId = "Com0u5_Thancred_Dock";
        entry.altUniqueIds.push_back("Com0u5_Thancred_Final");
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001741;
        entry.uniqueId = "Com0u5_Sophiane";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001742;
        entry.uniqueId = "Com0u5_Blanhylt";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001743;
        entry.uniqueId = "Com0u5_Aleyn";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001744;
        entry.uniqueId = "Com0u5_Ufhiroh";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001745;
        entry.uniqueId = "Com0u5_Sedodo";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001731;
        entry.uniqueId = "Com0u6_Ebolaff";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001733;
        entry.uniqueId = "Com0u6_Jijina";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001732;
        entry.uniqueId = "Com0u6_Saelbmoht";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001754;
        entry.uniqueId = "Com0u6_Violenne";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1500208;
        entry.uniqueId = "Com0u6_Stangyth";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001717;
        entry.uniqueId = "Com0u6_Goodife";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000829;
        entry.uniqueId = "Com0g5_Odhinek";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000565;
        entry.uniqueId = "Com0g5_Ceinguled";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000701;
        entry.uniqueId = "Com0g5_Zuzupoja";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1060011;
        entry.uniqueId = "Gc_1060011";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001578;
        entry.uniqueId = "Com0l4_Nymiene";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001579;
        entry.uniqueId = "Com0l4_Aergfloh";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001102;
        entry.uniqueId = "Sandre";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090193;
        entry.uniqueId = "Etc1g0_Watcher_1";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090194;
        entry.uniqueId = "Etc1g0_Watcher_2";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090195;
        entry.uniqueId = "Etc1g0_Watcher_3";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000512;
        entry.uniqueId = "Maroile";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001729;
        entry.uniqueId = "Kokosamu";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090196;
        entry.uniqueId = "Etc1g1_Extinguished_Hearth_1";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090197;
        entry.uniqueId = "Etc1g1_Extinguished_Hearth_2";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1090198;
        entry.uniqueId = "Etc1g1_Extinguished_Hearth_3";
        entry.conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, true, true });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000586;
        entry.uniqueId = "Arc300_Vairemont";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000090;
        entry.uniqueId = "Neale";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1060028;
        entry.uniqueId = "Curious_Gorge";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1060035;
        entry.uniqueId = "Lalai";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1060036;
        entry.uniqueId = "Kazagg_Chah";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1060037;
        entry.uniqueId = "Dozol_Meloc";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1060038;
        entry.uniqueId = "269th_Order_Mendicant_Da_Za";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1060033;
        entry.uniqueId = "Erik";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1060042;
        entry.uniqueId = "Jenlyns";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000569;
        entry.uniqueId = "Haurtefert";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1002001;
        entry.uniqueId = "Alberic";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1000830;
        entry.uniqueId = "Georjeaux";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1060039;
        entry.uniqueId = "Jehantel";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    {
        QuestEnpcRegistryEntry entry;
        entry.actorClassId = 1001936;
        entry.uniqueId = "Pukno_Poki";
        entry.conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        entries.push_back(std::move(entry));
    }

    return entries;
}

} // namespace detail
