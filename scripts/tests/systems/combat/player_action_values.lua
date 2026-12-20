-----------------------------------
-- Spec: Player Action Values
-----------------------------------

describe('player action values', function()
    local function loadValues()
        local env = { bahamut = {}, math = math }
        local function load(path)
            local chunk = assert(loadfile('scripts/' .. path .. '.lua'))
            setfenv(chunk, env)
            return chunk()
        end

        load('enum/trait')
        load('enum/modifier')
        load('enum/item')
        load('enum/equipment')
        load('enum/status_effect')
        load('globals/job_utils/white_mage')
        return env.bahamut, load
    end

    it('floors Stoneskin absorb with trait 27364 at 398 potency', function()
        local values, load = loadValues()
        local stoneskin = load('actions/spells/stoneskin')
        assert(values.trait.ENHANCED_STONESKIN == 27364)
        local traited = false
        local caster =
        {
            hasTrait = function(id)
                assert(id == 27364)
                return traited
            end,
            getMod = function(id)
                assert(id == values.modifier.ENHANCEMENT_MAGIC_POTENCY)
                return 398
            end,
        }
        local applied
        local action =
        {
            doAction = function() end,
            tryStatus = function(source, target, params)
                applied = params.statusMagnitude
            end,
        }
        stoneskin.onSpellCast(caster, {}, {}, action, {})
        assert(applied == 624)
        traited = true
        stoneskin.onSpellCast(caster, {}, {}, action, {})
        assert(applied == 781)
    end)

    it('uses only Healers Boots in slot 14 for Regen', function()
        local values, load = loadValues()
        local whiteMage = load('globals/job_utils/white_mage')
        assert(values.item.HEALERS_BOOTS == 8081806)
        local equippedItem, equippedSlot
        local caster =
        {
            getMod = function() return 398 end,
            hasItemEquippedInSlot = function(item, slot)
                assert(item == values.item.HEALERS_BOOTS and slot == values.equipmentSlot.FEET)
                return item == equippedItem and slot == equippedSlot
            end,
        }
        for _, case in ipairs(
            {
                { item = 0,                            slot = values.equipmentSlot.FEET, expected = 140 },
                { item = values.item.HEALERS_CULOTTES, slot = values.equipmentSlot.FEET, expected = 140 },
                { item = values.item.HEALERS_BOOTS,    slot = values.equipmentSlot.LEGS, expected = 140 },
                { item = values.item.HEALERS_BOOTS,    slot = values.equipmentSlot.FEET, expected = 175 },
            }) do
            equippedItem, equippedSlot = case.item, case.slot
            local params = {}
            whiteMage.applyRegen(caster, params)
            assert(params.statusMagnitude == case.expected)
            assert(params.statusTick == 3)
        end
    end)

    it('grants HP Boost per target and the song booster only to the bard', function()
        local values, load = loadValues()
        local bard = load('globals/job_utils/bard')
        local function actor(id)
            local effects = {}
            return
            {
                actorId = id,
                effects = effects,
                statusEffects =
                {
                    addStatusEffect = function(id, tier, magnitude, duration, tick)
                        assert(effects[id] == nil)
                        effects[id] = { tier, magnitude, duration, tick }
                    end,
                },
            }
        end

        local caster, first, second = actor(0x100), actor(0x101), actor(0x102)
        bard.useBattleVoice(caster, first, {})
        bard.useBattleVoice(caster, second, {})
        assert(next(caster.effects) == nil)
        local selfTarget = { actorId = caster.actorId, statusEffects = caster.statusEffects }
        bard.useBattleVoice(caster, selfTarget, {})
        for _, target in ipairs({ caster, first, second }) do
            local hp = target.effects[values.statusEffect.HP_BOOST]
            assert(hp[1] == 1 and hp[2] == 0 and hp[3] == 60 and hp[4] == 0)
        end

        local song = caster.effects[values.statusEffect.BATTLE_VOICE]
        assert(song[1] == 1 and song[2] == 0 and song[3] == 30 and song[4] == 0)
        assert(first.effects[values.statusEffect.BATTLE_VOICE] == nil)
        assert(second.effects[values.statusEffect.BATTLE_VOICE] == nil)
    end)
end)
