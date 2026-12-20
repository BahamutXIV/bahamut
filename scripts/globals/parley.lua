-----------------------------------
-- Parley
-- The client renders the board; Bahamut owns the rules and selected values.
-- Four retail ledgers inform those choices but do not establish retail rules.
-- Client boundary and widget evidence: xivl-client-scripts:docs/parley-target-gate.md
-----------------------------------

bahamut = bahamut or {}
bahamut.parley = bahamut.parley or {}
bahamut.parley.handlers = bahamut.parley.handlers or {}

local parley = bahamut.parley

parley.ROWS = 3
parley.COLUMNS = 4
parley.SLOTS = 12
-- Even values keep the client's update-code-27 false-p5 halving whole.
parley.TILE_VALUES = { 6, 8, 10, 12, 14, 16 }
parley.COMBO_STEP = 0.25
-- Retail ledgers run 13 turns, 7 player and 6 opponent, player first and last
-- (Y_rJ4M19Bds 00:09:00 to 00:12:15, 6OEydPWGAUo 00:00:25 to 00:03:50).
parley.TURNS = 13
-- Retail turns average 13.8 to 15.8 s with no countdown; the gauge accepts
-- whatever maximum it is sent.
parley.TURN_SECONDS = 20
-- 49 fits every victory banner and every win.
parley.OBJECTIVE = 49
-- Update code 14 carries the gauge maximum.
parley.GAUGE_MAX = 100
-- Retail's first ability prompt follows player turn 4 (Y_rJ4M19Bds 00:14:35);
-- Bahamut opens abilities on turn 3.
parley.ABILITY_FIRST_PLAYER_TURN = 3
-- Client command row 29497 carries no range.
parley.RANGE = 15.0
-- No retail frame shows the ask-star count.
parley.DIFFICULTY_STARS = 3
-- Scheduler 0x1806A000 runs NpcBaseClass.say; Parley use is an upstream-probe
-- lead, not a verified retail rule.
parley.SCHEDULER_ID = 403087360

-- The 10xx and 20xx topic icons come from negotiationItem column 2.
-- The 30xx topics use item icons; Cotton Boll and Vintage Square Shield
-- are server-selected matches.
parley.topicIcon =
{
    [parley.topic.PUGILISTS] = parley.icon.PUGILIST,
    [parley.topic.GLADIATORS] = parley.icon.GLADIATOR,
    [parley.topic.ARCHERS] = parley.icon.ARCHER,
    [parley.topic.LANCERS] = parley.icon.LANCER,
    [parley.topic.THAUMATURGES] = parley.icon.THAUMATURGE,
    [parley.topic.CONJURERS] = parley.icon.CONJURER,
    [parley.topic.AMALJAA_HORRORS] = parley.icon.AMALJAA,
    [parley.topic.IXALI_ATROCITIES] = parley.icon.IXAL,
    [parley.topic.FIRE_CRYSTAL] = parley.icon.FIRE_CRYSTAL,
    [parley.topic.WIND_CRYSTAL] = parley.icon.WIND_CRYSTAL,
    [parley.topic.CURSED_GLADIUS] = parley.icon.BRONZE_GLADIUS,
    [parley.topic.SECRET_COTTON_FIELD] = parley.icon.COTTON_BOLL,
    [parley.topic.HATCHET_FORGOTTEN_IN_FOREST] = parley.icon.BRONZE_HATCHET,
    [parley.topic.MYSTERIOUS_SQUARE_SHIELD] = parley.icon.VINTAGE_SQUARE_SHIELD,
    [parley.topic.BLOOD_STAINED_WEATHERED_SAW] = parley.icon.WEATHERED_SAW,
    [parley.topic.RING_OF_A_DOMING_HAMMER] = parley.icon.BRONZE_DOMING_HAMMER,
    [parley.topic.CROSS_PEIN_HAMMER_ACCIDENT] = parley.icon.BRONZE_CROSS_PEIN_HAMMER,
    [parley.topic.MARAUDERS] = parley.icon.MARAUDER,
    [parley.topic.CARPENTERS] = parley.icon.CARPENTER,
    [parley.topic.BLACKSMITHS] = parley.icon.BLACKSMITH,
    [parley.topic.ARMORERS] = parley.icon.ARMORER,
    [parley.topic.GOLDSMITHS] = parley.icon.GOLDSMITH,
    [parley.topic.LEATHERWORKERS] = parley.icon.LEATHERWORKER,
    [parley.topic.WEAVERS] = parley.icon.WEAVER,
    [parley.topic.ALCHEMISTS] = parley.icon.ALCHEMIST,
    [parley.topic.CULINARIANS] = parley.icon.CULINARIAN,
    [parley.topic.MINERS] = parley.icon.MINER,
    [parley.topic.BOTANISTS] = parley.icon.BOTANIST,
    [parley.topic.FISHERS] = parley.icon.FISHER,
    [parley.topic.ULDAHN_HISTORY] = parley.icon.ULDAHN_HISTORY,
    [parley.topic.WATER_CRYSTAL] = parley.icon.WATER_CRYSTAL,
    [parley.topic.ICE_CRYSTAL] = parley.icon.ICE_CRYSTAL,
    [parley.topic.LIGHTNING_CRYSTAL] = parley.icon.LIGHTNING_CRYSTAL,
    [parley.topic.EARTH_CRYSTAL] = parley.icon.EARTH_CRYSTAL,
    [parley.topic.GIL] = parley.icon.GIL,
}

-- Park-Miller: every product stays below 2^53, so doubles hold it exactly.
function parley.newRandom(seed)
    local state = seed % 2147483647
    if state <= 0 then
        state = state + 2147483646
    end

    return function(count)
        state = (state * 16807) % 2147483647
        return state % count + 1
    end
end

-- The key draw comes before the value draw, so a seed replays the same board.
function parley.newTile(game)
    local key = game.topics[game.random(#game.topics)]
    local value = parley.TILE_VALUES[game.random(#parley.TILE_VALUES)]
    return { key = key, icon = parley.topicIcon[key] or parley.icon.NONE, value = value }
end

function parley.slotRowColumn(slot)
    return math.floor((slot - 1) / parley.COLUMNS) + 1, (slot - 1) % parley.COLUMNS + 1
end

-- Client row 40425 reads "share a row or column"; no flood fill.
function parley.clusterFor(board, slot)
    local picked = board[slot]
    if picked == nil then
        return {}
    end

    local row, column = parley.slotRowColumn(slot)
    local slots = {}
    for candidate = 1, parley.SLOTS do
        local tile = board[candidate]
        if tile ~= nil then
            local candidateRow, candidateColumn = parley.slotRowColumn(candidate)
            if candidate == slot or
                (tile.key == picked.key and (candidateRow == row or candidateColumn == column)) then
                slots[#slots + 1] = candidate
            end
        end
    end

    return slots
end

function parley.scoreCluster(board, slots, doubled)
    local sum = 0
    for _, slot in ipairs(slots) do
        local value = board[slot].value
        if doubled then
            value = value * 2
        end

        sum = sum + value
    end

    return math.floor(sum * (1 + parley.COMBO_STEP * (#slots - 1)) + 0.5)
end

-- Ascending destinations keep update code 26 copies from overwriting unread
-- slots.
function parley.applyPick(game, slot, side)
    local board = game.board
    local picked = board[slot]
    assert(picked ~= nil, 'parley.applyPick needs a tile at slot ' .. tostring(slot))

    local slots = parley.clusterFor(board, slot)
    local doubled = side == parley.side.PLAYER and game.doubleDownArmed == true
    local points = parley.scoreCluster(board, slots, doubled)
    if side == parley.side.PLAYER then
        game.doubleDownArmed = false
    end

    local totalBefore = game.total
    if side == parley.side.PLAYER then
        game.total = totalBefore + points
    else
        game.total = math.max(totalBefore - points, 0)
    end

    local crossedObjective = side == parley.side.PLAYER and
        totalBefore < game.objective and game.total >= game.objective

    for _, taken in ipairs(slots) do
        board[taken] = nil
    end

    local moves = {}
    local refills = {}
    for row = 1, parley.ROWS do
        local first = (row - 1) * parley.COLUMNS
        local destination = first + 1
        for column = 1, parley.COLUMNS do
            local source = first + column
            local tile = board[source]
            if tile ~= nil then
                if source ~= destination then
                    board[destination] = tile
                    board[source] = nil
                    moves[#moves + 1] = { to = destination, from = source }
                end

                destination = destination + 1
            end
        end

        for fill = destination, first + parley.COLUMNS do
            local tile = parley.newTile(game)
            board[fill] = tile
            refills[#refills + 1] = { slot = fill, tile = tile }
        end
    end

    game.historyIndex = game.historyIndex + 1
    game.turn = game.turn + 1
    game.finished = game.turn > game.turns

    return
    {
        side = side,
        slot = slot,
        slots = slots,
        count = #slots,
        key = picked.key,
        icon = picked.icon,
        points = points,
        doubled = doubled,
        historyIndex = game.historyIndex,
        moves = moves,
        refills = refills,
        totalBefore = totalBefore,
        total = game.total,
        crossedObjective = crossedObjective,
    }
end

-- Timeout returns whether Double Down was armed; the client still shows
-- doubled values.
function parley.skipTurn(game)
    local wasArmed = game.doubleDownArmed == true
    game.doubleDownArmed = false
    game.turn = game.turn + 1
    game.finished = game.turn > game.turns
    return wasArmed
end

-- Retail ledgers do not show greedy opponent play: one raised single tiles worth
-- 3 to 14; another took pairs above the pair cap of these tile values.
function parley.opponentChoice(game)
    local bestSlot = nil
    local bestScore = nil
    for slot = 1, parley.SLOTS do
        if game.board[slot] ~= nil then
            local score = parley.scoreCluster(game.board, parley.clusterFor(game.board, slot), false)
            if bestScore == nil or score > bestScore then
                bestSlot = slot
                bestScore = score
            end
        end
    end

    return bestSlot
end

function parley.isPlayerTurn(game)
    return game.turn % 2 == 1
end

function parley.playerTurnNumber(game)
    return math.floor((game.turn + 1) / 2)
end

-- The client tests all five boolean flags with == false.
function parley.openAbilities(game)
    local isOpen = parley.isPlayerTurn(game) and
        parley.playerTurnNumber(game) >= parley.ABILITY_FIRST_PLAYER_TURN
    return
    {
        [parley.ability.REVERSAL] = false,
        [parley.ability.DOUBLE_DOWN] = isOpen and not game.spent[parley.ability.DOUBLE_DOWN],
        [parley.ability.SHUFFLE] = false,
        [parley.ability.WIPE] = isOpen and not game.spent[parley.ability.WIPE],
        [parley.ability.UNNAMED] = false,
    }
end

function parley.useAbility(game, ability)
    if parley.openAbilities(game)[ability] ~= true then
        return { kind = 'unavailable' }
    end

    game.spent[ability] = true
    if ability == parley.ability.DOUBLE_DOWN then
        game.doubleDownArmed = true
        return { kind = 'doubleDown' }
    end

    local refills = {}
    for slot = 1, parley.SLOTS do
        local tile = parley.newTile(game)
        game.board[slot] = tile
        refills[#refills + 1] = { slot = slot, tile = tile }
    end

    return { kind = 'wipe', refills = refills }
end

function parley.gaugeValue(game)
    return math.min(game.total, parley.GAUGE_MAX)
end

function parley.achievementValue(game)
    return math.min(game.total, game.objective)
end

-- Client row 40426 treats totals at or above the objective as success.
function parley.isWon(game)
    return game.total >= game.objective
end

-- topics must be a nonempty list of xtx/negotiationItem keys.
function parley.newGame(options)
    assert(type(options) == 'table' and type(options.topics) == 'table' and #options.topics > 0,
        'parley.newGame needs a topic list')
    local game =
    {
        board = {},
        turn = 1,
        turns = options.turns or parley.TURNS,
        objective = options.objective or parley.OBJECTIVE,
        total = 0,
        topics = options.topics,
        random = parley.newRandom(options.seed or 1),
        spent = {},
        doubleDownArmed = false,
        historyIndex = 0,
        finished = false,
    }
    for slot = 1, parley.SLOTS do
        game.board[slot] = parley.newTile(game)
    end

    return game
end

-- Quest scripts register at load; a reload replaces the handler for its uniqueId.
-- A handler carries tribe, negotiationRow, displayNameId, topics, canParley(player),
-- shouldShowTutorial(player), shouldShowWinTutorial(player), onGameStarted(player)
-- and onGameEnded(player, outcome).
function bahamut.parley.register(uniqueId, handler)
    if type(uniqueId) ~= 'string' or type(handler) ~= 'table' then
        return false
    end

    bahamut.parley.handlers[uniqueId] = handler
    return true
end

function bahamut.parley.handlerFor(uniqueId)
    return uniqueId ~= nil and bahamut.parley.handlers[uniqueId] or nil
end
