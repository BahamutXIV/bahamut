-----------------------------------
-- City Guide Menus
-- Getting Started menu events for each city guide, keyed by NPC name.
-----------------------------------

bahamut = bahamut or {}
bahamut.cityGuides = bahamut.cityGuides or {}

bahamut.cityGuides.menus =
{
    Baderon =
    {
        actor = 'Trl0l1',
        start = 'processEventBaderonStart',
        topics = { 'processEvent640', 'processEvent650' },
    },

    Miounne =
    {
        actor = 'Trl0g1',
        start = 'processEventMiounneStart',
        topics = { 'processEvent225', 'processEvent230' },
    },

    Momodi =
    {
        actor = 'Trl0u1',
        start = 'processEventMomodiStart',
        topics = { 'processEvent235', 'processEvent240' },
    },
}
