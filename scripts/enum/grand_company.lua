-----------------------------------
-- Grand Companies
-- GENERATED from data/enums/grand_company.yaml; names pinned in data/enums/grand_company.yaml. Do not edit.
-----------------------------------

bahamut = bahamut or {}

---@enum bahamut.grandCompany
bahamut.grandCompany =
{
    MAELSTROM       = 1,
    TWIN_ADDER      = 2,
    IMMORTAL_FLAMES = 3,
}

bahamut.grandCompany.sealItem =
{
    [bahamut.grandCompany.MAELSTROM] = 1000201, -- Storm Seal
    [bahamut.grandCompany.TWIN_ADDER] = 1000202, -- Serpent Seal
    [bahamut.grandCompany.IMMORTAL_FLAMES] = 1000203, -- Flame Seal
}

bahamut.grandCompany.promotionCap = 31 -- DESIGN: native promotion saves payment and rank together, through rank 31.

bahamut.grandCompany.promotion =
{
    [11] = { nextRank = 13, sealCost = 1000 },
    [13] = { nextRank = 15, sealCost = 1500 },
    [15] = { nextRank = 17, sealCost = 2000 },
    [17] = { nextRank = 21, sealCost = 2500 },
    [21] = { nextRank = 23, sealCost = 3000 },
    [23] = { nextRank = 25, sealCost = 3500 },
    [25] = { nextRank = 27, sealCost = 4000 },
    [27] = { nextRank = 31, sealCost = 25000 },
}

bahamut.grandCompany.rankSealCap =
{
    [0] = 0, -- None
    [11] = 10000, -- Private Third Class
    [13] = 15000, -- Private Second Class
    [15] = 20000, -- Private First Class
    [17] = 25000, -- Corporal
    [21] = 30000, -- Sergeant Third Class
    [23] = 35000, -- Sergeant Second Class
    [25] = 40000, -- Sergeant First Class
    [27] = 45000, -- Chief Sergeant
    [31] = 50000, -- Second Lieutenant
    [33] = 50000, -- First Lieutenant
    [35] = 50000, -- Captain
    [41] = 60000, -- Second Commander
    [43] = 60000, -- First Commander
    [45] = 60000, -- High Commander
    [51] = 70000, -- Rear Marshal
    [53] = 70000, -- Vice Marshal
    [55] = 70000, -- Marshal
    [57] = 70000, -- Grand Marshal
    [100] = 100000, -- Champion
    [111] = 0, -- Chief Admiral/Elder Seedseer/General
    [127] = 10000, -- Recruit
}
