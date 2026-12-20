-----------------------------------
-- Spec: Parley board rules
-----------------------------------

describe('parley board rules', function()
    local parley
    local TOPICS
    local PICKED_KEY

    setup(function()
        dofile('scripts/enum/parley.lua')
        dofile('scripts/globals/parley.lua')
        parley = bahamut.parley
        TOPICS =
        {
            parley.topic.GLADIATORS,
            parley.topic.ARCHERS,
            parley.topic.PUGILISTS,
            parley.topic.CONJURERS,
            parley.topic.WIND_CRYSTAL,
            parley.topic.CURSED_GLADIUS,
            parley.topic.MYSTERIOUS_SQUARE_SHIELD,
            parley.topic.SECRET_COTTON_FIELD,
            parley.topic.HATCHET_FORGOTTEN_IN_FOREST,
            parley.topic.BLOOD_STAINED_WEATHERED_SAW,
            parley.topic.IXALI_ATROCITIES,
        }
        PICKED_KEY = parley.topic.ARCHERS
    end)

    local function isTopic(key)
        for _, topic in ipairs(TOPICS) do
            if topic == key then
                return true
            end
        end

        return false
    end

    local function isTileValue(value)
        for _, allowed in ipairs(parley.TILE_VALUES) do
            if allowed == value then
                return true
            end
        end

        return false
    end

    local function newBoard(tiles, fillerValue)
        local board = {}
        for slot = 1, 12 do
            local tile = tiles[slot]
            if tile ~= nil then
                board[slot] = { key = tile.key, icon = 0, value = tile.value }
            else
                board[slot] = { key = 9000 + slot, icon = 0, value = fillerValue or 6 }
            end
        end

        return board
    end

    local function newGameWith(board, seed)
        local game = parley.newGame({ topics = TOPICS, seed = seed or 7 })
        game.board = board
        return game
    end

    local function snapshot(board)
        local parts = {}
        for slot = 1, 12 do
            local tile = board[slot]
            parts[slot] = tile and (tostring(tile.key) .. '/' .. tostring(tile.icon)
                .. '/' .. tostring(tile.value)) or '-'
        end

        return table.concat(parts, ',')
    end

    local function joined(list)
        local parts = {}
        for index, value in ipairs(list or {}) do
            parts[index] = tostring(value)
        end

        return '{' .. table.concat(parts, ',') .. '}'
    end

    local function assertSlots(got, expected, label)
        assert(#got == #expected, label .. ': expected ' .. joined(expected) .. ', got ' .. joined(got))
        for index = 1, #expected do
            assert(got[index] == expected[index],
                label .. ': expected ' .. joined(expected) .. ', got ' .. joined(got))
        end
    end

    local function assertOpen(open, expected, label)
        assert(type(open) == 'table', label .. ': openAbilities answers a list of five')
        for index = 1, 5 do
            -- The client compares each flag with == false, so a number or nil never counts.
            assert(type(open[index]) == 'boolean' and open[index] == expected[index],
                label .. ': ability ' .. index .. ' should be ' .. tostring(expected[index])
                .. ', got ' .. tostring(open[index]))
        end
    end

    it('numbers the slots row by row, four to a row', function()
        local expected =
        {
            { slot = 1,  row = 1, column = 1 },
            { slot = 4,  row = 1, column = 4 },
            { slot = 5,  row = 2, column = 1 },
            { slot = 12, row = 3, column = 4 },
        }
        for _, case in ipairs(expected) do
            local row, column = parley.slotRowColumn(case.slot)
            assert(row == case.row and column == case.column,
                'slot ' .. case.slot .. ' should be row ' .. case.row .. ', column '
                .. case.column .. ', got ' .. tostring(row) .. ', ' .. tostring(column))
        end
    end)

    -- Guards the 1.23b claim rule (tutorial row 40425): a pick takes the
    -- same-topic tiles sharing its row or column, and a diagonal tile stays.
    it('claims the same topic along the picked row and column', function()
        local board = newBoard(
            {
                [1] = { key = PICKED_KEY, value = 10 },
                [2] = { key = PICKED_KEY, value = 10 },
                [6] = { key = PICKED_KEY, value = 10 },
                [8] = { key = PICKED_KEY, value = 10 },
                [10] = { key = PICKED_KEY, value = 10 },
            })
        assertSlots(parley.clusterFor(board, 6), { 2, 6, 8, 10 }, 'picking slot 6')
    end)

    it('never claims a neighbour of a neighbour', function()
        local board = newBoard(
            {
                [1] = { key = PICKED_KEY, value = 10 },
                [2] = { key = PICKED_KEY, value = 10 },
                [6] = { key = PICKED_KEY, value = 10 },
                [7] = { key = PICKED_KEY, value = 10 },
            })
        assertSlots(parley.clusterFor(board, 1), { 1, 2 }, 'picking slot 1')
    end)

    -- Guards the calibrated values: the ledgers fit these.
    it('carries the calibrated tile values, objective and combo step', function()
        assertSlots(parley.TILE_VALUES, { 6, 8, 10, 12, 14, 16 }, 'TILE_VALUES')
        assert(parley.OBJECTIVE == 49, 'the objective is 49, got ' .. tostring(parley.OBJECTIVE))
        assert(parley.COMBO_STEP == 0.25, 'the combo step is 0.25, got ' .. tostring(parley.COMBO_STEP))
        assert(parley.TURNS == 13, 'a game runs thirteen turns, got ' .. tostring(parley.TURNS))
    end)

    it('deals and refills only the calibrated values, both ends included', function()
        local seen = {}
        local dealt = 0
        local function inspect(tile, label)
            dealt = dealt + 1
            assert(isTileValue(tile.value), label .. ' dealt value ' .. tostring(tile.value))
            assert(isTopic(tile.key), label .. ' dealt key ' .. tostring(tile.key) .. ' outside the pool')
            assert(tile.icon == parley.topicIcon[tile.key],
                label .. ' carries the icon of its topic ' .. tostring(tile.key))
            seen[tile.value] = true
        end

        for seed = 1, 10 do
            local game = parley.newGame({ topics = TOPICS, seed = seed })
            for slot = 1, 12 do
                inspect(game.board[slot], 'seed ' .. seed .. ' slot ' .. slot)
            end

            while not game.finished do
                local side = parley.isPlayerTurn(game) and parley.side.PLAYER or parley.side.OPPONENT
                local result = parley.applyPick(game, parley.opponentChoice(game), side)
                for _, refill in ipairs(result.refills) do
                    inspect(refill.tile, 'seed ' .. seed .. ' refill ' .. refill.slot)
                end
            end
        end

        assert(dealt > 12 * 10, 'the replayed games refill tiles as well as dealing them')
        assert(seen[6] and seen[16], 'the draws reach both ends of the value set')
    end)

    -- Guards the calibrated combo curve, ledger by ledger, and
    -- the Double Down doubling.
    it('scores the taken values times one plus a quarter per extra tile, rounded', function()
        local cases =
        {
            { values = { 6 },              points = 6 },
            { values = { 16 },             points = 16 },
            { values = { 10, 14 },         points = 30 },
            { values = { 6, 16 },          points = 28 },
            { values = { 8, 10, 12 },      points = 45 },
            { values = { 16, 16, 16 },     points = 72 },
            { values = { 14, 14, 14, 14 }, points = 98 },
            { values = { 16, 16, 16, 16 }, points = 112 },
        }
        for _, case in ipairs(cases) do
            local tiles = {}
            local slots = {}
            for index, value in ipairs(case.values) do
                tiles[index] = { key = PICKED_KEY, value = value }
                slots[index] = index
            end

            local label = joined(case.values)
            local board = newBoard(tiles)
            assert(parley.scoreCluster(board, slots, false) == case.points,
                label .. ' scores ' .. case.points .. ', got '
                .. tostring(parley.scoreCluster(board, slots, false)))

            local game = newGameWith(newBoard(tiles))
            local result = parley.applyPick(game, 1, parley.side.PLAYER)
            assertSlots(result.slots, slots, label .. ' picked from slot 1')
            assert(result.count == #slots and result.points == case.points,
                label .. ' picked from slot 1 scores ' .. case.points .. ', got '
                .. tostring(result.points))
        end

        local single = newBoard({ [1] = { key = PICKED_KEY, value = 12 } })
        assert(parley.scoreCluster(single, { 1 }, true) == 24,
            'a doubled single 12 scores 24')
    end)

    -- Guards the slide the client's code 26 copies replay: moves run left to
    -- right into the gaps, and only the freed right-hand slots refill.
    it('slides the remaining tiles of the row left and refills the right', function()
        local board = newBoard(
            {
                [2] = { key = PICKED_KEY, value = 10 },
                [3] = { key = PICKED_KEY, value = 12 },
            })
        local before = snapshot(board)
        local first = board[1]
        local fourth = board[4]
        local game = newGameWith(board)

        local result = parley.applyPick(game, 2, parley.side.PLAYER)

        assertSlots(result.slots, { 2, 3 }, 'the pick at slot 2')
        assert(#result.moves == 1 and result.moves[1].to == 2 and result.moves[1].from == 4,
            'the one move is slot 4 into slot 2')
        assert(#result.refills == 2 and result.refills[1].slot == 3 and result.refills[2].slot == 4,
            'the refills are slots 3 and 4, in that order')
        assert(game.board[1].key == first.key and game.board[1].value == first.value,
            'the tile left of the gap stays put')
        assert(game.board[2].key == fourth.key and game.board[2].value == fourth.value,
            'slot 2 holds the tile that slid from slot 4')
        for index, refill in ipairs(result.refills) do
            local tile = game.board[refill.slot]
            assert(tile ~= nil and tile.key == refill.tile.key and tile.value == refill.tile.value,
                'refill ' .. index .. ' is the tile now in slot ' .. refill.slot)
            assert(isTopic(tile.key) and isTileValue(tile.value),
                'refill ' .. index .. ' is drawn from the pool and the value set')
        end

        local after = snapshot(game.board)
        local function rowsTwoAndThree(text)
            local parts = {}
            for part in text:gmatch('[^,]+') do
                parts[#parts + 1] = part
            end

            return table.concat(parts, ',', 5, 12)
        end
        assert(rowsTwoAndThree(after) == rowsTwoAndThree(before), 'rows 2 and 3 are untouched')
        assert(result.historyIndex == 1 and result.totalBefore == 0 and result.total == result.points,
            'the first pick fills history row 1 and adds its points')
    end)

    it('floors the total at zero and still reports the opponent\'s full points', function()
        local game = newGameWith(newBoard({ [1] = { key = PICKED_KEY, value = 12 } }))
        game.turn = 2
        game.total = 5
        local result = parley.applyPick(game, 1, parley.side.OPPONENT)
        assert(result.points == 12, 'the opponent pick reports its full 12 points, got '
            .. tostring(result.points))
        assert(result.totalBefore == 5 and result.total == 0 and game.total == 0,
            'the total floors at 0, got ' .. tostring(game.total))
        assert(result.crossedObjective == false, 'an opponent pick never crosses the objective')
    end)

    -- Guards the "on your way to victory" line: it fires on the pick that
    -- reaches the objective, never on one that starts at or above it.
    it('marks only the player pick that lifts the total to the objective', function()
        local cases =
        {
            { from = 43, value = 6,  to = 49, crossed = true },
            { from = 44, value = 13, to = 57, crossed = true },
            { from = 49, value = 12, to = 61, crossed = false },
        }
        for _, case in ipairs(cases) do
            local game = newGameWith(newBoard({ [1] = { key = PICKED_KEY, value = case.value } }))
            game.total = case.from
            local result = parley.applyPick(game, 1, parley.side.PLAYER)
            assert(game.total == case.to, case.from .. ' plus ' .. case.value .. ' reads '
                .. case.to .. ', got ' .. tostring(game.total))
            assert(result.crossedObjective == case.crossed,
                'a pick from ' .. case.from .. ' to ' .. case.to .. ' crosses: '
                .. tostring(case.crossed))
        end
    end)

    it('picks the opponent\'s richest cluster, ties to the lowest slot', function()
        local pairBoard = newBoard(
            {
                [1] = { key = parley.topic.GLADIATORS, value = 16 },
                [5] = { key = PICKED_KEY, value = 10 },
                [6] = { key = PICKED_KEY, value = 10 },
            })
        local pairGame = newGameWith(pairBoard)
        pairGame.turn = 2
        assert(parley.opponentChoice(pairGame) == 5,
            'the pair worth 25 beats the single 16, from its lower slot, got '
            .. tostring(parley.opponentChoice(pairGame)))

        local tieBoard = newBoard(
            {
                [3] = { key = parley.topic.GLADIATORS, value = 14 },
                [9] = { key = parley.topic.CONJURERS, value = 14 },
            })
        local tieGame = newGameWith(tieBoard)
        tieGame.turn = 2
        assert(parley.opponentChoice(tieGame) == 3,
            'two singles of 14 tie, and the lower slot wins, got '
            .. tostring(parley.opponentChoice(tieGame)))
    end)

    it('opens Double Down and Wipe from the third player turn and drops each after use', function()
        local game = parley.newGame({ topics = TOPICS, seed = 11 })
        local none = { false, false, false, false, false }
        game.turn = 1
        assertOpen(parley.openAbilities(game), none, 'player turn 1')
        game.turn = 3
        assertOpen(parley.openAbilities(game), none, 'player turn 2')
        game.turn = 5
        assert(parley.playerTurnNumber(game) == 3, 'game turn 5 is the player\'s third')
        assertOpen(parley.openAbilities(game), { false, true, false, true, false }, 'player turn 3')

        parley.useAbility(game, parley.ability.DOUBLE_DOWN)
        assertOpen(parley.openAbilities(game), { false, false, false, true, false },
            'after Double Down')
        parley.useAbility(game, parley.ability.WIPE)
        assertOpen(parley.openAbilities(game), none, 'after Wipe')
        game.turn = 7
        assertOpen(parley.openAbilities(game), none, 'a later turn after both are spent')
    end)

    it('doubles only the next player pick and disarms on a timeout', function()
        local game = newGameWith(newBoard(
            {
                [1] = { key = PICKED_KEY, value = 12 },
            }))
        game.turn = 5
        local used = parley.useAbility(game, parley.ability.DOUBLE_DOWN)
        assert(used.kind == 'doubleDown' and game.doubleDownArmed == true, 'Double Down arms')

        local doubled = parley.applyPick(game, 1, parley.side.PLAYER)
        assert(doubled.doubled == true and doubled.points == 24,
            'the armed pick of one 12 scores 24, got ' .. tostring(doubled.points))
        assert(game.doubleDownArmed == false, 'the doubled pick disarms it')

        game.board = newBoard({ [1] = { key = PICKED_KEY, value = 12 } })
        local opponent = parley.applyPick(game, 1, parley.side.OPPONENT)
        assert(opponent.doubled == false and opponent.points == 12, 'the opponent pick is not doubled')
        game.board = newBoard({ [1] = { key = PICKED_KEY, value = 12 } })
        local following = parley.applyPick(game, 1, parley.side.PLAYER)
        assert(following.doubled == false and following.points == 12,
            'the next player pick is not doubled')

        local timed = parley.newGame({ topics = TOPICS, seed = 13 })
        timed.turn = 5
        parley.useAbility(timed, parley.ability.DOUBLE_DOWN)
        assert(parley.skipTurn(timed) == true, 'a timeout reports the armed Double Down')
        assert(timed.doubleDownArmed == false and timed.turn == 6,
            'the timeout disarms it and passes the turn')
        assert(not parley.skipTurn(timed), 'a timeout with nothing armed reports nothing')
    end)

    it('redeals all twelve tiles on Wipe', function()
        local game = parley.newGame({ topics = TOPICS, seed = 17 })
        game.turn = 5
        local used = parley.useAbility(game, parley.ability.WIPE)
        assert(used.kind == 'wipe' and #used.refills == 12, 'Wipe reports twelve refills')
        local covered = {}
        for _, refill in ipairs(used.refills) do
            covered[refill.slot] = (covered[refill.slot] or 0) + 1
            local tile = game.board[refill.slot]
            assert(tile.key == refill.tile.key and tile.value == refill.tile.value,
                'the refill for slot ' .. refill.slot .. ' is the tile on the board')
            assert(isTopic(tile.key) and isTileValue(tile.value),
                'the refill for slot ' .. refill.slot .. ' is drawn from the pool and the value set')
        end

        for slot = 1, 12 do
            assert(covered[slot] == 1, 'Wipe refills slot ' .. slot .. ' exactly once')
        end

        assert(game.turn == 5, 'an ability does not spend the turn')
        assert(parley.useAbility(game, parley.ability.WIPE).kind == 'unavailable',
            'Wipe is spent after one use')
    end)

    it('answers unavailable for Reversal, Shuffle, ability 5 and a spent or early ability', function()
        local game = parley.newGame({ topics = TOPICS, seed = 19 })
        game.turn = 5
        local before = snapshot(game.board)
        for _, ability in ipairs({ parley.ability.REVERSAL, parley.ability.SHUFFLE, parley.ability.UNNAMED }) do
            assert(parley.useAbility(game, ability).kind == 'unavailable',
                'ability ' .. ability .. ' is unavailable')
        end

        assert(snapshot(game.board) == before and game.doubleDownArmed == false,
            'an unavailable ability changes nothing')

        parley.useAbility(game, parley.ability.DOUBLE_DOWN)
        game.doubleDownArmed = false
        assert(parley.useAbility(game, parley.ability.DOUBLE_DOWN).kind == 'unavailable',
            'a spent Double Down is unavailable')
        assert(game.doubleDownArmed == false, 'a spent Double Down does not arm again')

        local early = parley.newGame({ topics = TOPICS, seed = 23 })
        early.turn = 3
        assert(parley.useAbility(early, parley.ability.DOUBLE_DOWN).kind == 'unavailable',
            'Double Down is unavailable before the player\'s third turn')
    end)

    it('ends after thirteen turns with the player on the odd ones', function()
        local game = parley.newGame({ topics = TOPICS, seed = 29 })
        assert(game.turns == 13 and game.turn == 1 and game.finished == false,
            'a new game opens on turn 1 of 13')
        local playerTurns = 0
        for turn = 1, 13 do
            assert(game.turn == turn and not game.finished, 'turn ' .. turn .. ' is still open')
            local isPlayer = turn % 2 == 1
            assert(parley.isPlayerTurn(game) == isPlayer,
                'turn ' .. turn .. ' belongs to the ' .. (isPlayer and 'player' or 'opponent'))
            if isPlayer then
                playerTurns = playerTurns + 1
            end

            parley.applyPick(game, parley.opponentChoice(game),
                isPlayer and parley.side.PLAYER or parley.side.OPPONENT)
        end

        assert(game.finished == true, 'the thirteenth pick ends the game')
        assert(playerTurns == 7, 'the player moves seven times')
    end)

    -- Guards the win line (tutorial row 40426): reaching the objective wins.
    it('wins at the objective and not one short of it', function()
        local game = parley.newGame({ topics = TOPICS, seed = 31 })
        assert(game.objective == 49, 'the default objective is 49')
        game.total = 49
        assert(parley.isWon(game) == true, 'a total of 49 wins')
        game.total = 48
        assert(parley.isWon(game) == false, 'a total of 48 loses')

        game.total = 150
        assert(parley.gaugeValue(game) == parley.GAUGE_MAX and parley.GAUGE_MAX == 100,
            'the negotiation gauge stops at its maximum of 100')
        assert(parley.achievementValue(game) == 49, 'the achievement gauge stops at the objective')
    end)

    it('replays a game exactly from its seed and pick sequence', function()
        local picks = { 1, 5, 12, 3, 7, 9, 2, 6, 11, 4, 8, 10, 1 }
        local function play(seed)
            local game = parley.newGame({ topics = TOPICS, seed = seed })
            local trace = { snapshot(game.board) }
            for index, slot in ipairs(picks) do
                if index == 5 then
                    parley.useAbility(game, parley.ability.DOUBLE_DOWN)
                elseif index == 7 then
                    local wiped = parley.useAbility(game, parley.ability.WIPE)
                    trace[#trace + 1] = 'wipe:' .. tostring(#wiped.refills)
                end

                local side = parley.isPlayerTurn(game) and parley.side.PLAYER or parley.side.OPPONENT
                local result = parley.applyPick(game, slot, side)
                trace[#trace + 1] = table.concat(
                    {
                        joined(result.slots),
                        tostring(result.points),
                        tostring(result.total),
                        tostring(result.doubled),
                        snapshot(game.board),
                    }, '|')
            end

            trace[#trace + 1] = 'total:' .. tostring(game.total)
            return table.concat(trace, '\n')
        end

        local first = play(12345)
        local second = play(12345)
        assert(first == second, 'the same seed and picks replay the same game')

        local other = parley.newGame({ topics = TOPICS, seed = 54321 })
        local same = parley.newGame({ topics = TOPICS, seed = 12345 })
        assert(snapshot(other.board) ~= snapshot(same.board), 'another seed deals another board')
    end)

    -- Guards the icon each topic key carries onto the board: the negotiation
    -- sheet's column 2 for 10xx and 20xx, the anecdote's item icon for 30xx.
    it('maps every Toll topic to its icon', function()
        local icons =
        {
            [1002] = 206,
            [1003] = 203,
            [1007] = 207,
            [1008] = 205,
            [1022] = 233,
            [1023] = 234,
            [2001] = 134,
            [2002] = 135,
            [2007] = 152,
            [2010] = 163,
            [3007] = 70096,
            [3014] = 60246,
            [3016] = 70248,
            [3018] = 70148,
            [3021] = 70190,
            [3034] = 70198,
            [3036] = 70073,
        }
        for key, icon in pairs(icons) do
            assert(parley.topicIcon[key] == icon, 'topic ' .. key .. ' carries icon ' .. icon
                .. ', got ' .. tostring(parley.topicIcon[key]))
        end
    end)

    -- Guards the Lord Errant board: the class rows 1004 and 1029-1041 and the
    -- lore rows 2006-2013 read negotiationItem column 2 like the Toll rows.
    it('maps every Lord Errant topic to its icon', function()
        local icons =
        {
            [1004] = 204,
            [1029] = 212,
            [1030] = 209,
            [1031] = 216,
            [1032] = 213,
            [1033] = 211,
            [1034] = 210,
            [1035] = 215,
            [1036] = 214,
            [1039] = 217,
            [1040] = 218,
            [1041] = 219,
            [2006] = 151,
            [2008] = 153,
            [2009] = 162,
            [2011] = 164,
            [2012] = 165,
            [2013] = 166,
        }
        for key, icon in pairs(icons) do
            assert(parley.topicIcon[key] == icon, 'topic ' .. key .. ' carries icon ' .. icon
                .. ', got ' .. tostring(parley.topicIcon[key]))
        end
    end)

    -- Guards the registry a reloaded quest tree writes into: the second
    -- registration replaces the first, and a nameless actor finds nothing.
    it('replaces a handler by unique id and finds nothing for a nil id', function()
        local probe = 'spec_parley_registry_probe'
        local first = { tribe = 'first' }
        local second = { tribe = 'second' }
        local ok, err = pcall(function()
            assert(parley.register(probe, first) == true, 'the first registration is taken')
            assert(parley.handlerFor(probe) == first, 'the first handler answers')
            assert(parley.register(probe, second) == true, 'the second registration is taken')
            assert(parley.handlerFor(probe) == second, 'the second handler replaces the first')
            assert(parley.handlerFor(nil) == nil, 'a nil unique id finds no handler')
            assert(parley.register(nil, first) == false, 'a nil unique id is refused')
        end)
        parley.handlers[probe] = nil
        assert(ok, err)
    end)
end)
