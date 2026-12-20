-----------------------------------
-- Spec: GM Schema Plumbing
-----------------------------------

describe('GM schema plumbing prerequisites', function()
    describe('default map settings', function()
        local function loadDefaultSettings(domain)
            local chunk = assert(loadfile('settings/default/' .. domain .. '.lua'))
            local env = {}
            setfenv(chunk, env)
            chunk()
            return env.bahamut.settings[domain]
        end

        it('declares the AUDIT_GM_CMD audit threshold', function()
            local map = loadDefaultSettings('map')
            assert(map.AUDIT_GM_CMD ~= nil,
                'settings/default/map.lua should declare AUDIT_GM_CMD')
            assert(type(map.AUDIT_GM_CMD) == 'number',
                'AUDIT_GM_CMD should be a number, got ' .. type(map.AUDIT_GM_CMD))
        end)

        it('ships audit logging disabled by default', function()
            local map = loadDefaultSettings('map')
            assert(map.AUDIT_GM_CMD == 0,
                'AUDIT_GM_CMD should default to 0, got ' .. tostring(map.AUDIT_GM_CMD))
        end)

        it('declares the battle system adjustment multipliers at retail baseline', function()
            local main = loadDefaultSettings('main')
            local keys =
            {
                'MOB_HP_MULT',
                'MOB_MP_MULT',
                'MOB_STATS_MULT',
                'MOB_TP_GAIN_MULT',
                'MOB_AUTO_ATTACK_MULT',
                'PLAYER_HP_MULT',
                'PLAYER_MP_MULT',
                'PLAYER_STATS_MULT',
                'PLAYER_TP_GAIN_MULT',
                'PLAYER_AUTO_ATTACK_MULT',
                'NM_HP_MULT',
                'NM_MP_MULT',
                'NM_STATS_MULT',
                'NM_TP_GAIN_MULT',
                'NM_AUTO_ATTACK_MULT',
            }
            assert(#keys == 15, 'the battle section should declare fifteen multipliers')
            for _, key in ipairs(keys) do
                assert(type(main[key]) == 'number',
                    key .. ' should be a number, got ' .. type(main[key]))
                assert(main[key] == 1.0,
                    key .. ' should default to 1.0, got ' .. tostring(main[key]))
            end
        end)

        it('declares the experience rate', function()
            local main = loadDefaultSettings('main')
            assert(main.EXP_RATE == 1.0,
                'EXP_RATE should default to 1.0, got ' .. tostring(main.EXP_RATE))
        end)
    end)
end)
