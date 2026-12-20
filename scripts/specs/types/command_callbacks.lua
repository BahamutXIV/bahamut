---@meta
-----------------------------------
-- Spec: GM and Client Command Callbacks
-- Bahamut returned-table contracts for GM and client command scripts.
-- These declarations describe module tables consumed by the map Lua host.
-----------------------------------

---@class BahamutGmCommandProperties
---@field permission integer GM permission level read by GmCommandRegistry.
---@field parameters string Compact argument grammar read by GmCommandRegistry.

---@class BahamutGmCommand
---@field cmdprops BahamutGmCommandProperties
---@field onTrigger fun(player: BahamutPlayer, ...: any)

---@class BahamutClientCommand
---@field onEventStarted fun(player: BahamutPlayer, command: BahamutActor, triggerName: string, ...: any)
---@field onEventUpdate fun(player: BahamutPlayer, command: BahamutActor, step: integer, menuOptionSelected: integer, ...: any)
