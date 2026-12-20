-----------------------------------
-- All Saints' Wake
-- Server calendar, decoration and population policy.
-----------------------------------
bahamut.events = bahamut.events or {}
local event =
{
    state = bahamut.events.all_saints_wake and bahamut.events.all_saints_wake.state,
}
bahamut.events.all_saints_wake = event

-- Weather selects authored city conditions: xivl-decomp:docs/resource/city-seasonal-weather-selectors.md.
event.weatherId = 8027
event.musicId = bahamut.musicSong.ALL_SAINTS_WAKE
event.questId = 110800
event.basketClassId = 1200254
event.cookieItemId = 3010417
-- Grants, shared baskets, leases and first-trade completion.
event.correctCookies = 9
event.wrongCookies = 5
event.basketCookies = 3
event.basketLifetimeEorzeaMinutes = 20
event.impLeaseMillis = 120000
event.impFinalizeDelayMillis = 5000
-- Native Spl0i2 returns: xivl-client-scripts:docs/impish-impositions-client-contract.md, Runner menu and callback values.
event.prizes =
{
    { itemId = 8013301, cookieCost = 3,  menuReturn = 11 },
    { itemId = 8013302, cookieCost = 10, menuReturn = 12 },
    { itemId = 8013303, cookieCost = 50, menuReturn = 13 },
    { itemId = 8013304, cookieCost = 99, menuReturn = 14 },
}
-- Horizontal imp-to-imp and imp-to-basket minimum distances.
event.minimumImpDistance = 45
event.minimumBasketDistance = 6

-- Zone IDs address residents; layout IDs identify the public/interior client resources.
-- runnerName, runnerHome and imp/basket home coordinates define the authored population.
event.cities =
{
    {
        zones = { 133, 230 },
        layouts = { 121, 131 },
        runnerClassId = 1001789,
        runnerName = 'Ursielle',
        runnerZoneId = 230,
        impZoneId = 230,
        disguiseClasses = { 1001792, 1001793, 1001794 },
        impSlots = 3,
        runnerHome = { -437.483, 40.000, 289.494, -3.120 },
        homes =
        {
            { imp = { -785.340, 12.000, 221.665, 0.000 }, basket = { -786.662, 12.000, 224.638, 0.000 } },
            { imp = { -759.880, 11.654, 386.380, 2.371 }, basket = { -759.880, 11.788, 389.380, 2.371 } },
            { imp = { -513.663, 42.300, 35.116, 0.000 },  basket = { -515.392, 42.300, 32.780, 0.000 } },
            { imp = { -83.245, 30.000, 176.216, 0.000 },  basket = { -86.430, 29.889, 180.515, 0.000 } },
            { imp = { -400.142, 39.000, 419.611, 0.000 }, basket = { -402.235, 39.000, 421.009, 0.000 } },
            { imp = { -496.235, 40.202, 240.315, 0.000 }, basket = { -494.794, 40.000, 237.228, 0.000 } },
            { imp = { -274.172, 12.000, 192.991, 0.000 }, basket = { -270.078, 12.000, 193.316, 0.000 } },
            { imp = { -618.947, 28.797, -84.349, 0.000 }, basket = { -616.269, 29.283, -83.973, 0.000 } },
            { imp = { -640.001, 15.500, 236.690, 0.000 }, basket = { -643.795, 15.500, 237.826, 0.000 } },
            { imp = { -623.235, 4.000, 369.502, 0.000 },  basket = { -623.139, 4.000, 366.044, 0.000 } },
            { imp = { -495.793, 39.900, 356.793, 0.000 }, basket = { -498.515, 39.900, 358.028, 0.000 } },
            { imp = { -178.100, 15.003, 194.223, 0.000 }, basket = { -182.095, 15.003, 194.408, 0.000 } },
            { imp = { -411.411, 42.500, 332.415, 0.000 }, basket = { -409.394, 42.500, 335.829, 0.000 } },
            { imp = { -488.395, 42.500, 437.064, 0.000 }, basket = { -488.790, 42.500, 432.875, 0.000 } },
            { imp = { -572.520, 42.000, -23.281, 0.000 }, basket = { -570.270, 42.000, -21.060, 0.000 } },
            { imp = { -859.747, 4.000, 270.962, 0.000 },  basket = { -858.107, 4.000, 267.223, 0.000 } },
            { imp = { -495.531, 40.000, 300.638, 0.000 }, basket = { -495.031, 40.000, 304.546, 0.000 } },
            { imp = { -542.076, 18.000, 174.220, 0.000 }, basket = { -538.413, 18.000, 172.635, 0.000 } },
            { imp = { -712.439, 16.000, 239.349, 0.000 }, basket = { -708.440, 16.000, 239.430, 0.000 } },
            { imp = { -424.250, 42.002, 377.592, 0.000 }, basket = { -421.989, 42.215, 374.525, 0.000 } },
            { imp = { -472.483, 44.472, 395.233, 0.000 }, basket = { -473.487, 44.500, 398.857, 0.000 } },
            { imp = { -542.283, 42.000, 4.561, 0.000 },   basket = { -546.125, 42.000, 3.781, 0.000 } },
        },
    },
    {
        zones = { 155, 206 },
        layouts = { 321, 331 },
        runnerClassId = 1001790,
        runnerName = 'Mudede',
        runnerZoneId = 206,
        impZoneId = 206,
        disguiseClasses = { 1001795, 1001796, 1001797 },
        impSlots = 3,
        runnerHome = { 40.065, 10.328, -1292.779, -1.967 },
        homes =
        {
            { imp = { -81.320, 17.200, -1475.830, 0.000 },  basket = { -78.320, 17.200, -1475.830, 0.000 } },
            { imp = { -78.320, 17.312, -1481.830, 0.000 },  basket = { -78.320, 17.355, -1484.830, 0.000 } },
            { imp = { 151.730, 25.964, -1570.390, 0.000 },  basket = { 154.730, 25.812, -1570.390, 0.000 } },
            { imp = { -347.502, 6.243, -1691.836, 0.000 },  basket = { -344.632, 6.821, -1688.650, 0.000 } },
            { imp = { 228.211, 11.747, -1252.685, 0.000 },  basket = { 228.280, 12.000, -1255.684, 0.000 } },
            { imp = { -33.752, 7.875, -1248.716, 0.000 },   basket = { -37.035, 7.933, -1250.131, 0.000 } },
            { imp = { -96.060, 10.469, -1640.475, 0.000 },  basket = { -96.107, 9.962, -1636.697, 0.000 } },
            { imp = { -201.639, 24.324, -1408.177, 0.000 }, basket = { -197.325, 23.854, -1408.165, 0.000 } },
            { imp = { 43.225, 17.158, -1360.151, 0.000 },   basket = { 45.096, 16.713, -1357.740, 0.000 } },
            { imp = { 97.566, 12.702, -1228.486, 0.000 },   basket = { 96.194, 12.812, -1230.875, 0.000 } },
            { imp = { -97.788, 17.634, -1348.750, 0.000 },  basket = { -101.050, 17.975, -1349.803, 0.000 } },
            { imp = { 36.836, 9.905, -1269.958, 0.000 },    basket = { 39.929, 10.297, -1269.971, 0.000 } },
            { imp = { -309.550, 8.446, -1654.033, 0.000 },  basket = { -305.620, 8.789, -1652.778, 0.000 } },
            { imp = { 31.935, 12.042, -1315.015, 0.000 },   basket = { 29.582, 11.989, -1311.206, 0.000 } },
            { imp = { -25.897, 9.138, -1286.523, 0.000 },   basket = { -27.086, 8.979, -1282.027, 0.000 } },
            { imp = { 1.284, 8.750, -1261.331, 0.000 },     basket = { 2.944, 8.852, -1257.599, 0.000 } },
            { imp = { 81.920, 10.466, -1259.902, 0.000 },   basket = { 82.732, 10.446, -1255.588, 0.000 } },
            { imp = { -122.583, 16.035, -1332.183, 0.000 }, basket = { -118.834, 16.057, -1333.569, 0.000 } },
            { imp = { 13.379, 8.043, -1293.394, 0.000 },    basket = { 12.336, 7.898, -1296.622, 0.000 } },
            { imp = { 55.821, 11.277, -1252.891, 0.000 },   basket = { 59.723, 10.643, -1252.553, 0.000 } },
            { imp = { -330.632, 8.000, -1673.893, 0.000 },  basket = { -333.608, 8.000, -1676.857, 0.000 } },
            { imp = { -118.993, 17.869, -1359.801, 0.000 }, basket = { -115.092, 17.869, -1356.634, 0.000 } },
        },
    },
    {
        zones = { 175, 209 },
        layouts = { 421, 431 },
        runnerClassId = 1001791,
        runnerName = 'Yvane',
        runnerZoneId = 175,
        impZoneId = 209,
        disguiseClasses = { 1001798, 1001799, 1001800 },
        impSlots = 3,
        runnerHome = { -169.553, 192.000, 27.672, 0.000 },
        homes =
        {
            { imp = { 44.210, 195.741, 255.860, 0.000 },   basket = { 44.210, 195.701, 258.860, 0.000 } },
            { imp = { -96.630, 195.578, 321.100, 0.000 },  basket = { -93.630, 195.936, 321.100, 0.000 } },
            { imp = { -284.070, 206.350, 224.300, 0.000 }, basket = { -284.070, 206.350, 227.300, 0.000 } },
            { imp = { -136.674, 272.000, 150.796, 0.000 }, basket = { -138.127, 272.000, 154.552, 0.000 } },
            { imp = { -237.966, 200.001, 129.770, 0.000 }, basket = { -236.517, 200.000, 125.828, 0.000 } },
            { imp = { -190.741, 194.500, 187.650, 0.000 }, basket = { -193.295, 194.600, 186.683, 0.000 } },
            { imp = { -223.110, 198.000, 164.748, 0.000 }, basket = { -226.228, 198.206, 161.968, 0.000 } },
            { imp = { -131.742, 271.200, 178.056, 0.000 }, basket = { -129.728, 271.200, 176.284, 0.000 } },
            { imp = { -226.033, 196.000, 107.492, 0.000 }, basket = { -228.263, 196.000, 110.740, 0.000 } },
            { imp = { -240.811, 200.000, 153.708, 0.000 }, basket = { -239.806, 200.000, 157.514, 0.000 } },
            { imp = { -199.714, 195.009, 169.222, 0.000 }, basket = { -196.069, 195.022, 168.856, 0.000 } },
            { imp = { -180.565, 195.001, 175.527, 0.000 }, basket = { -184.195, 195.016, 175.018, 0.000 } },
            { imp = { -125.900, 201.695, 258.680, 0.000 }, basket = { -125.900, 201.595, 262.680, 0.000 } },
            { imp = { -120.080, 200.350, 278.560, 0.000 }, basket = { -120.080, 200.350, 282.560, 0.000 } },
            { imp = { -136.170, 201.765, 272.450, 0.000 }, basket = { -132.170, 201.948, 272.450, 0.000 } },
            { imp = { 61.190, 194.350, 255.570, 0.000 },   basket = { 65.190, 194.350, 255.570, 0.000 } },
            { imp = { -108.040, 194.350, 317.080, 0.000 }, basket = { -108.040, 194.350, 321.080, 0.000 } },
            { imp = { 50.720, 195.890, 262.320, 0.000 },   basket = { 50.720, 195.568, 266.320, 0.000 } },
            { imp = { 48.750, 194.748, 249.010, 0.000 },   basket = { 52.750, 194.403, 249.010, 0.000 } },
            { imp = { -130.310, 201.806, 278.120, 0.000 }, basket = { -130.310, 202.350, 282.120, 0.000 } },
            { imp = { -131.170, 201.550, 266.450, 0.000 }, basket = { -131.170, 201.946, 270.450, 0.000 } },
            { imp = { -100.340, 195.550, 314.780, 0.000 }, basket = { -96.340, 195.636, 314.780, 0.000 } },
        },
    },
}

-- Row identities: xivl-client-scripts:docs/impish-impositions-client-contract.md, Question bank and producer boundary.
-- Uniform selection; the answer (question + 1) plus two of the other four candidates, shuffled.
event.riddles =
{
    {
        bahamut.questText.impishImpositions.QUESTION_01,
        bahamut.questText.impishImpositions.ANSWER_01_1,
        bahamut.questText.impishImpositions.ANSWER_01_2,
        bahamut.questText.impishImpositions.ANSWER_01_3,
        bahamut.questText.impishImpositions.ANSWER_01_4,
        bahamut.questText.impishImpositions.ANSWER_01_5,
    },
    {
        bahamut.questText.impishImpositions.QUESTION_02,
        bahamut.questText.impishImpositions.ANSWER_02_1,
        bahamut.questText.impishImpositions.ANSWER_02_2,
        bahamut.questText.impishImpositions.ANSWER_02_3,
        bahamut.questText.impishImpositions.ANSWER_02_4,
        bahamut.questText.impishImpositions.ANSWER_02_5,
    },
    {
        bahamut.questText.impishImpositions.QUESTION_03,
        bahamut.questText.impishImpositions.ANSWER_03_1,
        bahamut.questText.impishImpositions.ANSWER_03_2,
        bahamut.questText.impishImpositions.ANSWER_03_3,
        bahamut.questText.impishImpositions.ANSWER_03_4,
        bahamut.questText.impishImpositions.ANSWER_03_5,
    },
    {
        bahamut.questText.impishImpositions.QUESTION_04,
        bahamut.questText.impishImpositions.ANSWER_04_1,
        bahamut.questText.impishImpositions.ANSWER_04_2,
        bahamut.questText.impishImpositions.ANSWER_04_3,
        bahamut.questText.impishImpositions.ANSWER_04_4,
        bahamut.questText.impishImpositions.ANSWER_04_5,
    },
    {
        bahamut.questText.impishImpositions.QUESTION_05,
        bahamut.questText.impishImpositions.ANSWER_05_1,
        bahamut.questText.impishImpositions.ANSWER_05_2,
        bahamut.questText.impishImpositions.ANSWER_05_3,
        bahamut.questText.impishImpositions.ANSWER_05_4,
        bahamut.questText.impishImpositions.ANSWER_05_5,
    },
    {
        bahamut.questText.impishImpositions.QUESTION_06,
        bahamut.questText.impishImpositions.ANSWER_06_1,
        bahamut.questText.impishImpositions.ANSWER_06_2,
        bahamut.questText.impishImpositions.ANSWER_06_3,
        bahamut.questText.impishImpositions.ANSWER_06_4,
        bahamut.questText.impishImpositions.ANSWER_06_5,
    },
    {
        bahamut.questText.impishImpositions.QUESTION_07,
        bahamut.questText.impishImpositions.ANSWER_07_1,
        bahamut.questText.impishImpositions.ANSWER_07_2,
        bahamut.questText.impishImpositions.ANSWER_07_3,
        bahamut.questText.impishImpositions.ANSWER_07_4,
        bahamut.questText.impishImpositions.ANSWER_07_5,
    },
    {
        bahamut.questText.impishImpositions.QUESTION_08,
        bahamut.questText.impishImpositions.ANSWER_08_1,
        bahamut.questText.impishImpositions.ANSWER_08_2,
        bahamut.questText.impishImpositions.ANSWER_08_3,
        bahamut.questText.impishImpositions.ANSWER_08_4,
        bahamut.questText.impishImpositions.ANSWER_08_5,
    },
    {
        bahamut.questText.impishImpositions.QUESTION_09,
        bahamut.questText.impishImpositions.ANSWER_09_1,
        bahamut.questText.impishImpositions.ANSWER_09_2,
        bahamut.questText.impishImpositions.ANSWER_09_3,
        bahamut.questText.impishImpositions.ANSWER_09_4,
        bahamut.questText.impishImpositions.ANSWER_09_5,
    },
    {
        bahamut.questText.impishImpositions.QUESTION_10,
        bahamut.questText.impishImpositions.ANSWER_10_1,
        bahamut.questText.impishImpositions.ANSWER_10_2,
        bahamut.questText.impishImpositions.ANSWER_10_3,
        bahamut.questText.impishImpositions.ANSWER_10_4,
        bahamut.questText.impishImpositions.ANSWER_10_5,
    },
    {
        bahamut.questText.impishImpositions.QUESTION_11,
        bahamut.questText.impishImpositions.ANSWER_11_1,
        bahamut.questText.impishImpositions.ANSWER_11_2,
        bahamut.questText.impishImpositions.ANSWER_11_3,
        bahamut.questText.impishImpositions.ANSWER_11_4,
        bahamut.questText.impishImpositions.ANSWER_11_5,
    },
    {
        bahamut.questText.impishImpositions.QUESTION_12,
        bahamut.questText.impishImpositions.ANSWER_12_1,
        bahamut.questText.impishImpositions.ANSWER_12_2,
        bahamut.questText.impishImpositions.ANSWER_12_3,
        bahamut.questText.impishImpositions.ANSWER_12_4,
        bahamut.questText.impishImpositions.ANSWER_12_5,
    },
    {
        bahamut.questText.impishImpositions.QUESTION_13,
        bahamut.questText.impishImpositions.ANSWER_13_1,
        bahamut.questText.impishImpositions.ANSWER_13_2,
        bahamut.questText.impishImpositions.ANSWER_13_3,
        bahamut.questText.impishImpositions.ANSWER_13_4,
        bahamut.questText.impishImpositions.ANSWER_13_5,
    },
    {
        bahamut.questText.impishImpositions.QUESTION_14,
        bahamut.questText.impishImpositions.ANSWER_14_1,
        bahamut.questText.impishImpositions.ANSWER_14_2,
        bahamut.questText.impishImpositions.ANSWER_14_3,
        bahamut.questText.impishImpositions.ANSWER_14_4,
        bahamut.questText.impishImpositions.ANSWER_14_5,
    },
    {
        bahamut.questText.impishImpositions.QUESTION_15,
        bahamut.questText.impishImpositions.ANSWER_15_1,
        bahamut.questText.impishImpositions.ANSWER_15_2,
        bahamut.questText.impishImpositions.ANSWER_15_3,
        bahamut.questText.impishImpositions.ANSWER_15_4,
        bahamut.questText.impishImpositions.ANSWER_15_5,
    },
    {
        bahamut.questText.impishImpositions.QUESTION_16,
        bahamut.questText.impishImpositions.ANSWER_16_1,
        bahamut.questText.impishImpositions.ANSWER_16_2,
        bahamut.questText.impishImpositions.ANSWER_16_3,
        bahamut.questText.impishImpositions.ANSWER_16_4,
        bahamut.questText.impishImpositions.ANSWER_16_5,
    },
    {
        bahamut.questText.impishImpositions.QUESTION_17,
        bahamut.questText.impishImpositions.ANSWER_17_1,
        bahamut.questText.impishImpositions.ANSWER_17_2,
        bahamut.questText.impishImpositions.ANSWER_17_3,
        bahamut.questText.impishImpositions.ANSWER_17_4,
        bahamut.questText.impishImpositions.ANSWER_17_5,
    },
    {
        bahamut.questText.impishImpositions.QUESTION_18,
        bahamut.questText.impishImpositions.ANSWER_18_5,
        bahamut.questText.impishImpositions.ANSWER_18_1,
        bahamut.questText.impishImpositions.ANSWER_18_4,
        bahamut.questText.impishImpositions.ANSWER_18_2,
        bahamut.questText.impishImpositions.ANSWER_18_3,
    },
    {
        bahamut.questText.impishImpositions.QUESTION_19,
        bahamut.questText.impishImpositions.ANSWER_19_1,
        bahamut.questText.impishImpositions.ANSWER_19_2,
        bahamut.questText.impishImpositions.ANSWER_19_3,
        bahamut.questText.impishImpositions.ANSWER_19_4,
        bahamut.questText.impishImpositions.ANSWER_19_5,
    },
    {
        bahamut.questText.impishImpositions.QUESTION_20,
        bahamut.questText.impishImpositions.ANSWER_20_1,
        bahamut.questText.impishImpositions.ANSWER_20_2,
        bahamut.questText.impishImpositions.ANSWER_20_3,
        bahamut.questText.impishImpositions.ANSWER_20_4,
        bahamut.questText.impishImpositions.ANSWER_20_5,
    },
}

function event.evaluate(mode, month, day, eorzeaHour)
    assert(mode == 'auto' or mode == 'on' or mode == 'off',
        'main.ALL_SAINTS_WAKE must be auto, on, or off')
    local active = mode == 'on' or mode == 'auto' and
        (month == 10 and day >= 18 or month == 11 and day <= 15)
    -- Journal night window: xivl-client-scripts:docs/impish-impositions-client-contract.md.
    return active, active and (eorzeaHour >= 19 or eorzeaHour < 5)
end

function event.definition()
    return event
end

function event.available(player)
    return player:getAllSaintsWakeState().active
end

return event
