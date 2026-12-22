-----------------------------------
-- Job Gear Sets
-- Artifact armor and the named relic weapon of each job, from
-- xivl-client-data:docs/job-artifact-relic-rows.md (extraction 2012.09.19.0001).
-- Unfinished and Timeworn relic forms are not listed. A piece's slot is the
-- first fit point of the item's equipment code, as a bahamut.equipmentSlot;
-- code 38 (Artemis Bow) fits the main weapon point like code 37, and
-- code 36 (Curtana, main or sub weapon) takes the main weapon point.
-----------------------------------

bahamut = bahamut or {}

bahamut.jobGearSets =
{
    [bahamut.jobId.PLD] =
    {
        artifact =
        {
            { itemId = bahamut.item.GALLANT_CORONET,   slot = bahamut.equipmentSlot.HEAD },
            { itemId = bahamut.item.GALLANT_SURCOAT,   slot = bahamut.equipmentSlot.BODY },
            { itemId = bahamut.item.GALLANT_CUISSES,   slot = bahamut.equipmentSlot.LEGS },
            { itemId = bahamut.item.GALLANT_GAUNTLETS, slot = bahamut.equipmentSlot.HANDS },
            { itemId = bahamut.item.GALLANT_SOLLERETS, slot = bahamut.equipmentSlot.FEET },
        },
        relic =
        {
            { itemId = bahamut.item.CURTANA,     slot = bahamut.equipmentSlot.MAIN_HAND },
            { itemId = bahamut.item.HOLY_SHIELD, slot = bahamut.equipmentSlot.OFF_HAND },
        },
    },
    [bahamut.jobId.MNK] =
    {
        artifact =
        {
            { itemId = bahamut.item.TEMPLE_CIRCLET, slot = bahamut.equipmentSlot.HEAD },
            { itemId = bahamut.item.TEMPLE_CYCLAS,  slot = bahamut.equipmentSlot.BODY },
            { itemId = bahamut.item.TEMPLE_GASKINS, slot = bahamut.equipmentSlot.LEGS },
            { itemId = bahamut.item.TEMPLE_GLOVES,  slot = bahamut.equipmentSlot.HANDS },
            { itemId = bahamut.item.TEMPLE_BOOTS,   slot = bahamut.equipmentSlot.FEET },
        },
        relic =
        {
            { itemId = bahamut.item.SPHAIRAI, slot = bahamut.equipmentSlot.MAIN_HAND },
        },
    },
    [bahamut.jobId.WAR] =
    {
        artifact =
        {
            { itemId = bahamut.item.FIGHTERS_BURGEONET, slot = bahamut.equipmentSlot.HEAD },
            { itemId = bahamut.item.FIGHTERS_CUIRASS,   slot = bahamut.equipmentSlot.BODY },
            { itemId = bahamut.item.FIGHTERS_BREECHES,  slot = bahamut.equipmentSlot.LEGS },
            { itemId = bahamut.item.FIGHTERS_GAUNTLETS, slot = bahamut.equipmentSlot.HANDS },
            { itemId = bahamut.item.FIGHTERS_JACKBOOTS, slot = bahamut.equipmentSlot.FEET },
        },
        relic =
        {
            { itemId = bahamut.item.BRAVURA, slot = bahamut.equipmentSlot.MAIN_HAND },
        },
    },
    [bahamut.jobId.DRG] =
    {
        artifact =
        {
            { itemId = bahamut.item.DRACHEN_ARMET,     slot = bahamut.equipmentSlot.HEAD },
            { itemId = bahamut.item.DRACHEN_MAIL,      slot = bahamut.equipmentSlot.BODY },
            { itemId = bahamut.item.DRACHEN_BREECHES,  slot = bahamut.equipmentSlot.LEGS },
            { itemId = bahamut.item.DRACHEN_GAUNTLETS, slot = bahamut.equipmentSlot.HANDS },
            { itemId = bahamut.item.DRACHEN_GREAVES,   slot = bahamut.equipmentSlot.FEET },
        },
        relic =
        {
            { itemId = bahamut.item.GAE_BOLG, slot = bahamut.equipmentSlot.MAIN_HAND },
        },
    },
    [bahamut.jobId.BRD] =
    {
        artifact =
        {
            { itemId = bahamut.item.CHORAL_CHAPEAU,   slot = bahamut.equipmentSlot.HEAD },
            { itemId = bahamut.item.CHORAL_SHIRT,     slot = bahamut.equipmentSlot.BODY },
            { itemId = bahamut.item.CHORAL_TIGHTS,    slot = bahamut.equipmentSlot.LEGS },
            { itemId = bahamut.item.CHORAL_RINGBANDS, slot = bahamut.equipmentSlot.HANDS },
            { itemId = bahamut.item.CHORAL_SANDALS,   slot = bahamut.equipmentSlot.FEET },
        },
        relic =
        {
            { itemId = bahamut.item.ARTEMIS_BOW, slot = bahamut.equipmentSlot.MAIN_HAND },
        },
    },
    [bahamut.jobId.WHM] =
    {
        artifact =
        {
            { itemId = bahamut.item.HEALERS_CIRCLET,  slot = bahamut.equipmentSlot.HEAD },
            { itemId = bahamut.item.HEALERS_ROBE,     slot = bahamut.equipmentSlot.BODY },
            { itemId = bahamut.item.HEALERS_CULOTTES, slot = bahamut.equipmentSlot.LEGS },
            { itemId = bahamut.item.HEALERS_GLOVES,   slot = bahamut.equipmentSlot.HANDS },
            { itemId = bahamut.item.HEALERS_BOOTS,    slot = bahamut.equipmentSlot.FEET },
        },
        relic =
        {
            { itemId = bahamut.item.THYRUS, slot = bahamut.equipmentSlot.MAIN_HAND },
        },
    },
    [bahamut.jobId.BLM] =
    {
        artifact =
        {
            { itemId = bahamut.item.WIZARDS_PETASOS, slot = bahamut.equipmentSlot.HEAD },
            { itemId = bahamut.item.WIZARDS_COAT,    slot = bahamut.equipmentSlot.BODY },
            { itemId = bahamut.item.WIZARDS_TONBAN,  slot = bahamut.equipmentSlot.LEGS },
            { itemId = bahamut.item.WIZARDS_GLOVES,  slot = bahamut.equipmentSlot.HANDS },
            { itemId = bahamut.item.WIZARDS_CRAKOWS, slot = bahamut.equipmentSlot.FEET },
        },
        relic =
        {
            { itemId = bahamut.item.STARDUST_ROD, slot = bahamut.equipmentSlot.MAIN_HAND },
        },
    },
}
