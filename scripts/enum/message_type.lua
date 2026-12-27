-----------------------------------
-- Message Types
-- GENERATED from src/common/protocol/game/c2s/0x0003_chat.h; names pinned in data/enums/message_type.yaml. Do not edit.
-----------------------------------

bahamut = bahamut or {}

---@enum bahamut.messageType
bahamut.messageType =
{
    NONE           = 0,
    SAY            = 1,
    SHOUT          = 2,
    TELL           = 3,
    PARTY          = 4,
    CUSTOM_EMOTE   = 25,
    GENERAL_INFO   = 29,
    SYSTEM         = 32,
    SYSTEM_ERROR   = 33,
    -- Lua-only: no C++ name; wire meaning unresolved.
    LINKSHELL1     = 5,
    LINKSHELL2     = 6,
    LINKSHELL3     = 7,
    LINKSHELL4     = 8,
    LINKSHELL5     = 9,
    LINKSHELL6     = 10,
    LINKSHELL7     = 11,
    LINKSHELL8     = 12,
    SAY_SPAM       = 22,
    SHOUT_SPAM     = 23,
    TELL_SPAM      = 24,
    EMOTE_SPAM     = 26,
    STANDARD_EMOTE = 27,
    URGENT_MESSAGE = 28,
    NPC_DIALOGUE   = 35,
    NPC_LINKSHELL  = 39,
    SYNTHESIS      = 70,
    GATHERING      = 72,
}
