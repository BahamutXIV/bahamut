-----------------------------------
-- Template: Populace Shop Salesman
-----------------------------------

local firstEquipmentId = 3900000
local lastEquipmentId = 9999999
-- Percent of the sheet price by quality: +1, +2 and +3.
local qualitySellPercent = { [2] = 110, [3] = 125, [4] = 150 }

local shopInfo =
{
    [bahamut.enpcClass.JOSSY] = { 34, 36, 0, 1016 },
    [bahamut.enpcClass.JOELLAUT] = { 49, 31, 0, 1017 },
    [bahamut.enpcClass.LOUVIAUNE] = { 74, -8, 0, 1019 },
    [bahamut.enpcClass.SMYDHAEMR] = { 44, 30, 0, 1018 },
    [bahamut.enpcClass.RELUCTANT_BOAR] = { 266, -1, 0, 5001 },
    [bahamut.enpcClass.RZALIKKO] = { 267, -1, 0, 5002 },
    [bahamut.enpcClass.ISAULDE] = { 268, -1, 0, 5003 },
    [bahamut.enpcClass.FRAGEORLOIX] = { 269, -1, 0, 5004 },
    [bahamut.enpcClass.KEAIRA] = { 269, -1, 0, 5005 },
    [bahamut.enpcClass.WALDHERE] = { 270, -1, 0, 5006 },
    [bahamut.enpcClass.CONAYN] = { 266, -8, 0, 5001 },
    [bahamut.enpcClass.DREST] = { 267, -8, 0, 5002 },
    [bahamut.enpcClass.ODIBRAND] = { 268, -8, 0, 5003 },
    [bahamut.enpcClass.SEBURGA] = { 269, -8, 0, 5004 },
    [bahamut.enpcClass.KYNEBURG] = { 269, -8, 0, 5005 },
    [bahamut.enpcClass.URITH] = { 270, -8, 0, 5006 },
    [bahamut.enpcClass.IRON_THUNDER] = { 266, -8, 0, 5001 },
    [bahamut.enpcClass.BROENFOHC] = { 267, -8, 0, 5002 },
    [bahamut.enpcClass.FAEZGHIM] = { 268, -8, 0, 5003 },
    [bahamut.enpcClass.GSUMBLA] = { 269, -8, 0, 5004 },
    [bahamut.enpcClass.TZANZA] = { 269, -8, 0, 5005 },
    [bahamut.enpcClass.SHAYLEE] = { 270, -8, 0, 5006 },
    [bahamut.enpcClass.DUVICAUROIX] = { 317, -8, 0, 1013 },
    [bahamut.enpcClass.ROELLE] = { 320, -8, 0, 1013 },
    [bahamut.enpcClass.PIENNE] = { 321, -8, 0, 1012 },
    [bahamut.enpcClass.GURUMI_BORLUMI] = { 322, -8, 0, 2017 },
    [bahamut.enpcClass.GOGORIYO] = { 324, -8, 0, 1012 },
    [bahamut.enpcClass.ZAWAWA] = { 327, -8, 0, 1012 },
    [bahamut.enpcClass.WDOYAGHA] = { 332, -8, 0, 1013 },
    [bahamut.enpcClass.WJHIMEI] = { 331, -8, 0, 2017 },
    [bahamut.enpcClass.DIVING_EAGLE] = { 328, -8, 0, 2017 },
    [bahamut.enpcClass.UCHTRED] = { 281, -8, 4, 5122 },
    [bahamut.enpcClass.OSCARLET] = { 281, -8, 4, 5118 },
    [bahamut.enpcClass.SESERIKKU] = { 281, -8, 4, 5120 },
    [bahamut.enpcClass.SYSLEY] = { 6, -8, 0, 1006 },
    [bahamut.enpcClass.TETEU] = { 7, -8, 0, 1007 },
    [bahamut.enpcClass.ARNALD] = { 8, -8, 0, 1008 },
    [bahamut.enpcClass.EOSILIE] = { 9, -8, 0, 1009 },
    [bahamut.enpcClass.ZUZUDESU] = { 10, -8, 0, 1010 },
    [bahamut.enpcClass.PNDOLOBO] = { 11, -8, 0, 1011 },
    [bahamut.enpcClass.NYSTBYRM] = { 12, -8, 0, 1012 },
    [bahamut.enpcClass.KIKIMO] = { 13, -8, 0, 1013 },
    [bahamut.enpcClass.SGNAYAK] = { 14, -8, 0, 1014 },
    [bahamut.enpcClass.FOUSQUENET] = { 15, -8, 0, 1015 },
    [bahamut.enpcClass.HOLASFHIS] = { 1, -8, 0, 1001 },
    [bahamut.enpcClass.ZRANMAIA] = { 2, -8, 0, 1002 },
    [bahamut.enpcClass.KERRICH] = { 3, -8, 0, 1003 },
    [bahamut.enpcClass.LEFLEDA] = { 4, -8, 0, 1004 },
    [bahamut.enpcClass.SUNGYVE] = { 5, -8, 0, 1005 },
    [bahamut.enpcClass.OSGAR] = { 39, 29, 0, 2020 },
    [bahamut.enpcClass.SPAERFEDAR] = { 59, 33, 0, 2021 },
    [bahamut.enpcClass.GUNZELIN] = { 75, -8, 0, 2022 },
    [bahamut.enpcClass.STANILDE] = { 77, -8, 0, 2010 },
    [bahamut.enpcClass.MATHEONIEN] = { 78, -8, 0, 2011 },
    [bahamut.enpcClass.GAGAULU] = { 79, -8, 0, 2012 },
    [bahamut.enpcClass.AHLDIYRN] = { 80, -8, 0, 2013 },
    [bahamut.enpcClass.FOININE] = { 81, -8, 0, 2014 },
    [bahamut.enpcClass.MUMUKO] = { 82, -8, 0, 2015 },
    [bahamut.enpcClass.HUMPHREY] = { 83, -8, 0, 2016 },
    [bahamut.enpcClass.ZELIA] = { 84, -8, 0, 2017 },
    [bahamut.enpcClass.WULFTHRYTH] = { 85, -8, 0, 2018 },
    [bahamut.enpcClass.BEAUDEFOIN] = { 86, -8, 0, 2019 },
    [bahamut.enpcClass.LITTLEJOHN] = { 87, -8, 0, 2001 },
    [bahamut.enpcClass.TWYRMOHT] = { 88, -8, 0, 2003 },
    [bahamut.enpcClass.ANIMUILI] = { 89, -8, 0, 2002 },
    [bahamut.enpcClass.BKONBALHA] = { 90, -8, 0, 2004 },
    [bahamut.enpcClass.GOLDYVE] = { 91, -8, 0, 2005 },
    [bahamut.enpcClass.RODERIC] = { 92, -8, 0, 2006 },
    [bahamut.enpcClass.YOLAINE] = { 93, -8, 0, 2007 },
    [bahamut.enpcClass.ZAESOEYA] = { 94, -8, 0, 2008 },
    [bahamut.enpcClass.JEMIMI] = { 69, 35, 0, 3020 },
    [bahamut.enpcClass.PAMISOLAUX] = { 54, 32, 0, 3019 },
    [bahamut.enpcClass.NORBETTAUX] = { 64, 34, 0, 3021 },
    [bahamut.enpcClass.NORTMOEN] = { 76, -8, 0, 3022 },
    [bahamut.enpcClass.PSONJHA] = { 96, -8, 0, 3009 },
    [bahamut.enpcClass.ALLENAURE] = { 97, -8, 0, 3010 },
    [bahamut.enpcClass.ELGIVA] = { 98, -8, 0, 3011 },
    [bahamut.enpcClass.DOESDORNN] = { 99, -8, 0, 3012 },
    [bahamut.enpcClass.BARRYN] = { 100, -8, 0, 3013 },
    [bahamut.enpcClass.TATAROGA] = { 101, -8, 0, 3014 },
    [bahamut.enpcClass.HELENA] = { 102, -8, 0, 3016 },
    [bahamut.enpcClass.GUGUDI] = { 103, -8, 0, 3015 },
    [bahamut.enpcClass.JOHANNES] = { 104, -8, 0, 3017 },
    [bahamut.enpcClass.QUILOUD] = { 105, -8, 0, 3004 },
    [bahamut.enpcClass.EORMENGILD] = { 106, -8, 0, 3007 },
    [bahamut.enpcClass.FABRELLET] = { 107, -8, 0, 3018 },
    [bahamut.enpcClass.ROSERETTE] = { 108, -8, 0, 3006 },
    [bahamut.enpcClass.WYSSLORH] = { 109, -8, 0, 3005 },
    [bahamut.enpcClass.ZAGYLSWERD] = { 110, -8, 0, 3002 },
    [bahamut.enpcClass.WNHALKI] = { 111, -8, 0, 3003 },
    [bahamut.enpcClass.PIMELLE] = { 112, -8, 0, 3001 },
    [bahamut.enpcClass.GERRALDIEUX] = { 95, -8, 0, 2009 },
    [bahamut.enpcClass.BENEDICT] = { 113, -8, 0, 3008 },
    [bahamut.enpcClass.NCANAGO] = { 114, -8, 0, 4001 },
    [bahamut.enpcClass.HFUDZOL] = { 235, -8, 0, 2023 },
    [bahamut.enpcClass.TIPHINA] = { 236, -8, 0, 1020 },
    [bahamut.enpcClass.WAWAPO] = { 237, -8, 0, 3023 },
    [bahamut.enpcClass.GRILLAIRMAIS] = { 238, -8, 0, 5007 },
    [bahamut.enpcClass.SYNEYHIL] = { 239, -8, 0, 5007 },
    [bahamut.enpcClass.TETETOKA] = { 240, -1, 0, 5007 },
    [bahamut.enpcClass.TEMPLETON] = { 241, -8, 0, 5008 },
    [bahamut.enpcClass.THORA] = { 242, -8, 0, 5008 },
    [bahamut.enpcClass.AMENIE] = { 243, -8, 0, 5008 },
    [bahamut.enpcClass.THRYDWULF] = { 244, -8, 1, 5009 },
    [bahamut.enpcClass.AYLARD] = { 245, -8, 1, 5015 },
    [bahamut.enpcClass.ROUSTEBANT] = { 246, -8, 1, 5021 },
    [bahamut.enpcClass.DOELLE] = { 247, -8, 1, 5027 },
    [bahamut.enpcClass.GWAHAII] = { 248, -8, 1, 5033 },
    [bahamut.enpcClass.NONOSU] = { 249, -8, 1, 5039 },
    [bahamut.enpcClass.JEULERAND] = { 250, -8, 1, 5045 },
    [bahamut.enpcClass.ULRIC] = { 251, -8, 1, 5051 },
    [bahamut.enpcClass.ADRI] = { 252, -8, 1, 5057 },
    [bahamut.enpcClass.MARCELAIN] = { 253, -8, 1, 5063 },
    [bahamut.enpcClass.SREDA] = { 254, -8, 1, 5069 },
    [bahamut.enpcClass.VOYCE] = { 255, -8, 1, 5075 },
    [bahamut.enpcClass.ROSAMUND] = { 256, -8, 1, 5081 },
    [bahamut.enpcClass.QUIMPERAIN] = { 257, -8, 1, 5087 },
    [bahamut.enpcClass.REREMAKI] = { 258, -8, 1, 5093 },
    [bahamut.enpcClass.EMINNE] = { 259, -8, 1, 5099 },
    [bahamut.enpcClass.DBHONJA] = { 260, -8, 1, 5105 },
    [bahamut.enpcClass.UNSYNWILF] = { 261, -8, 1, 5111 },
    [bahamut.enpcClass.AEDUIN] = { 263, -8, 0, 2024 },
    [bahamut.enpcClass.TNOGGYA] = { 264, -8, 0, 1021 },
    [bahamut.enpcClass.WAEKSATZ] = { 265, -8, 0, 3024 },
    [bahamut.enpcClass.DANYELL] = { 281, -8, 0, 1005 },
    [bahamut.enpcClass.EDWYN] = { 281, -8, 0, 2009 },
    [bahamut.enpcClass.FAWKES] = { 281, -8, 0, 4001 },
    [bahamut.enpcClass.ZEZERAGI] = { 281, -8, 0, 4002 },
    [bahamut.enpcClass.ZEHKREPF] = { 281, -8, 0, 2009 },
    [bahamut.enpcClass.ZAGYLHAEMR] = { 281, -2, 2, 0 },
    [bahamut.enpcClass.YUJAJA] = { 281, -8, 0, 2009 },
    [bahamut.enpcClass.WUNTHYML] = { 281, -8, 0, 3008 },
    [bahamut.enpcClass.WISTSUNN] = { 281, -8, 0, 3008 },
    [bahamut.enpcClass.WAEBAHCT] = { 281, -8, 3, 0 },
    [bahamut.enpcClass.ULALA] = { 281, -8, 0, 3008 },
    [bahamut.enpcClass.TYLSWAEN] = { 281, -3, 2, 0 },
    [bahamut.enpcClass.SYNNOVE] = { 281, -8, 0, 4001 },
    [bahamut.enpcClass.RAIH_KAATAPOH] = { 281, -8, 0, 2009 },
    [bahamut.enpcClass.PRIORFAIX] = { 281, -8, 0, 4002 },
    [bahamut.enpcClass.POPONAGU] = { 281, -8, 0, 4001 },
    [bahamut.enpcClass.NORLAISE] = { 281, -8, 0, 2009 },
    [bahamut.enpcClass.NAIH_KHAMAZOM] = { 281, -2, 3, 0 },
    [bahamut.enpcClass.MONTORGAINS] = { 281, -8, 0, 3008 },
    [bahamut.enpcClass.MAENNE] = { 281, -8, 0, 2009 },
    [bahamut.enpcClass.LOGEDANREL] = { 281, -8, 0, 3008 },
    [bahamut.enpcClass.HIHIYAJA] = { 281, -8, 0, 1005 },
    [bahamut.enpcClass.HAWU_BAJIHRI] = { 281, -8, 0, 3008 },
    -- Welcome text 281 follows the other field merchants (CALIBRATION).
    [bahamut.enpcClass.HAHS_PANIPAHR] = { 281, -8, 0, 1005 },
    [bahamut.enpcClass.GANELON] = { 281, -1, 3, 0 },
    [bahamut.enpcClass.FOLCARD] = { 281, -8, 0, 4001 },
    [bahamut.enpcClass.ETGAR] = { 281, -1, 2, 0 },
    [bahamut.enpcClass.DAUID] = { 281, -8, 0, 1005 },
    [bahamut.enpcClass.AYLUFA] = { 281, -8, 0, 1005 },
    [bahamut.enpcClass.PAPAWAZU] = { 281, -8, 0, 1005 },

}


local shopRange =
{ -- shopRangeStart, shopRangeEnd
    [101] = { 101001, 101010 },
    [102] = { 102001, 102010 },
    [103] = { 103001, 103010 },
    [104] = { 104001, 104010 },
    [105] = { 105001, 105010 },
    [106] = { 106001, 106010 },
    [107] = { 107001, 107010 },
    [108] = { 108001, 108017 },
    [109] = { 109001, 109015 },
    [110] = { 110001, 110018 },
    [111] = { 111001, 111018 },
    [112] = { 112001, 112018 },
    [113] = { 113001, 113019 },
    [114] = { 114001, 114015 },
    [115] = { 115001, 115015 },
    [116] = { 116001, 116010 },
    [117] = { 117001, 117010 },
    [118] = { 118001, 118010 },
    [120] = { 120001, 120012 },
    [121] = { 121001, 121012 },
    [122] = { 122001, 122012 },
    [123] = { 123001, 123012 },
    [124] = { 124001, 124012 },
    [125] = { 125001, 125012 },
    [126] = { 126001, 126012 },
    [127] = { 127001, 127012 },
    [128] = { 128001, 128012 },
    [129] = { 129001, 129016 },
    [130] = { 130001, 130012 },
    [131] = { 131001, 131012 },
    [132] = { 132001, 132012 },
    [133] = { 133001, 133012 },
    [134] = { 134001, 134016 },
    [135] = { 135001, 135012 },
    [136] = { 136001, 136012 },
    [137] = { 137001, 137012 },
    [138] = { 138001, 138012 },
    [139] = { 139001, 139012 },
    [140] = { 140001, 140012 },
    [141] = { 141001, 141012 },
    [142] = { 142001, 142012 },
    [143] = { 143001, 143016 },
    [144] = { 144001, 144018 },
    [145] = { 1071001, 1071002 },
    [146] = { 1072001, 1072006 },
    [1001] = { 1001001, 1001008 },
    [1002] = { 1002001, 1002008 },
    [1003] = { 1003001, 1003007 },
    [1004] = { 1004001, 1004002 },
    [1005] = { 1005001, 1005017 },
    [1006] = { 1006001, 1006006 },
    [1007] = { 1007001, 1007010 },
    [1008] = { 1008001, 1008009 },
    [1009] = { 1009001, 1009012 },
    [1010] = { 1010001, 1010014 },
    [1011] = { 1011001, 1011010 },
    [1012] = { 1012001, 1012007 },
    [1013] = { 1013001, 1013011 },
    [1014] = { 1014001, 1014006 },
    [1015] = { 1015001, 1015007 },
    [1016] = { 1016001, 1016016 },
    [1017] = { 1018001, 1018010 },
    [1018] = { 1017001, 1017013 },
    [1019] = { 1019001, 1019005 },
    [1020] = { 1066001, 1066004 },
    [1021] = { 1069001, 1069005 },
    [2001] = { 1020001, 1020008 },
    [2002] = { 1021001, 1021006 },
    [2003] = { 1022001, 1022007 },
    [2004] = { 1023001, 1023008 },
    [2005] = { 1024001, 1024003 },
    [2006] = { 1025001, 1025008 },
    [2007] = { 1026001, 1026006 },
    [2008] = { 1027001, 1027004 },
    [2009] = { 1028001, 1028016 },
    [2010] = { 1029001, 1029009 },
    [2011] = { 1030001, 1030008 },
    [2012] = { 1031001, 1031010 },
    [2013] = { 1032001, 1032010 },
    [2014] = { 1033001, 1033012 },
    [2015] = { 1034001, 1034015 },
    [2016] = { 1035001, 1035013 },
    [2017] = { 1036001, 1036006 },
    [2018] = { 1037001, 1037006 },
    [2019] = { 1038001, 1038008 },
    [2020] = { 1039001, 1039009 },
    [2021] = { 1040001, 1040010 },
    [2022] = { 1041001, 1041005 },
    [2023] = { 1065001, 1065006 },
    [2024] = { 1068001, 1068006 },
    [3001] = { 1042001, 1042008 },
    [3002] = { 1043001, 1043008 },
    [3003] = { 1044001, 1044008 },
    [3004] = { 1045001, 1045008 },
    [3005] = { 1046001, 1046010 },
    [3006] = { 1047001, 1047008 },
    [3007] = { 1048001, 1048006 },
    [3008] = { 1049001, 1049016 },
    [3009] = { 1050001, 1050013 },
    [3010] = { 1051001, 1051008 },
    [3011] = { 1052001, 1052009 },
    [3012] = { 1053001, 1053010 },
    [3013] = { 1054001, 1054006 },
    [3014] = { 1055001, 1055013 },
    [3015] = { 1056001, 1056005 },
    [3016] = { 1057001, 1057008 },
    [3017] = { 1058001, 1058011 },
    [3018] = { 1059001, 1059007 },
    [3019] = { 1060001, 1060011 },
    [3020] = { 1061001, 1061014 },
    [3021] = { 1062001, 1062016 },
    [3022] = { 1063001, 1063004 },
    [3023] = { 1067001, 1067008 },
    [3024] = { 1070001, 1070004 },
    [4001] = { 1064001, 1064011 },
    [4002] = { 1064001, 1064011 },
    [5001] = { 2001001, 2001018 },
    [5002] = { 2002001, 2002006 },
    [5003] = { 2003001, 2003010 },
    [5004] = { 2004001, 2004009 },
    [5005] = { 2005001, 2005010 },
    [5006] = { 2006001, 2006012 },
    [5007] = { 2007001, 2007010 },
    [5008] = { 2008001, 2008016 },
    [5009] = { 2009001, 2009007 },
    [5010] = { 2009101, 2009104 },
    [5011] = { 2009201, 2009204 },
    [5012] = { 2009301, 2009304 },
    [5013] = { 2009401, 2009404 },
    [5014] = { 2009501, 2009504 },
    [5015] = { 2010001, 2010004 },
    [5016] = { 2010101, 2010104 },
    [5017] = { 2010201, 2010204 },
    [5018] = { 2010301, 2010304 },
    [5019] = { 2010401, 2010404 },
    [5020] = { 2010501, 2010504 },
    [5021] = { 2011001, 2011004 },
    [5022] = { 2011101, 2011104 },
    [5023] = { 2011201, 2011204 },
    [5024] = { 2011301, 2011304 },
    [5025] = { 2011401, 2011404 },
    [5026] = { 2011501, 2011504 },
    [5027] = { 2012001, 2012007 },
    [5028] = { 2012101, 2012104 },
    [5029] = { 2012201, 2012204 },
    [5030] = { 2012301, 2012304 },
    [5031] = { 2012401, 2012404 },
    [5032] = { 2012501, 2012504 },
    [5033] = { 2013001, 2013004 },
    [5034] = { 2013101, 2013104 },
    [5035] = { 2013201, 2013204 },
    [5036] = { 2013301, 2013304 },
    [5037] = { 2013401, 2013404 },
    [5038] = { 2013501, 2013504 },
    [5039] = { 2014001, 2014007 },
    [5040] = { 2014101, 2014104 },
    [5041] = { 2014201, 2014204 },
    [5042] = { 2014301, 2014304 },
    [5043] = { 2014401, 2014404 },
    [5044] = { 2014501, 2014504 },
    [5045] = { 2015001, 2015007 },
    [5046] = { 2015101, 2015104 },
    [5047] = { 2015201, 2015204 },
    [5048] = { 2015301, 2015304 },
    [5049] = { 2015401, 2015404 },
    [5050] = { 2015501, 2015504 },
    [5051] = { 2016001, 2016006 },
    [5052] = { 2016101, 2016104 },
    [5053] = { 2016201, 2016204 },
    [5054] = { 2016301, 2016304 },
    [5055] = { 2016401, 2016404 },
    [5056] = { 2016501, 2016504 },
    [5057] = { 2017001, 2017006 },
    [5058] = { 2017101, 2017104 },
    [5059] = { 2017201, 2017204 },
    [5060] = { 2017301, 2017304 },
    [5061] = { 2017401, 2017404 },
    [5062] = { 2017501, 2017504 },
    [5063] = { 2018001, 2018006 },
    [5064] = { 2018101, 2018104 },
    [5065] = { 2018201, 2018204 },
    [5066] = { 2018301, 2018304 },
    [5067] = { 2018401, 2018404 },
    [5068] = { 2018501, 2018504 },
    [5069] = { 2019001, 2019006 },
    [5070] = { 2019101, 2019104 },
    [5071] = { 2019201, 2019204 },
    [5072] = { 2019301, 2019304 },
    [5073] = { 2019401, 2019404 },
    [5074] = { 2019501, 2019504 },
    [5075] = { 2020001, 2020006 },
    [5076] = { 2020101, 2020104 },
    [5077] = { 2020201, 2020204 },
    [5078] = { 2020301, 2020304 },
    [5079] = { 2020401, 2020404 },
    [5080] = { 2020501, 2020504 },
    [5081] = { 2021001, 2021006 },
    [5082] = { 2021101, 2021104 },
    [5083] = { 2021201, 2021204 },
    [5084] = { 2021301, 2021304 },
    [5085] = { 2021401, 2021404 },
    [5086] = { 2021501, 2021504 },
    [5087] = { 2022001, 2022006 },
    [5088] = { 2022101, 2022104 },
    [5089] = { 2022201, 2022204 },
    [5090] = { 2022301, 2022304 },
    [5091] = { 2022401, 2022404 },
    [5092] = { 2022501, 2022504 },
    [5093] = { 2023001, 2023006 },
    [5094] = { 2023101, 2023104 },
    [5095] = { 2023201, 2023204 },
    [5096] = { 2023301, 2023304 },
    [5097] = { 2023401, 2023404 },
    [5098] = { 2023501, 2023504 },
    [5099] = { 2024001, 2024006 },
    [5100] = { 2024101, 2024104 },
    [5101] = { 2024201, 2024204 },
    [5102] = { 2024301, 2024304 },
    [5103] = { 2024401, 2024404 },
    [5104] = { 2024501, 2024504 },
    [5105] = { 2025001, 2025006 },
    [5106] = { 2025101, 2025104 },
    [5107] = { 2025201, 2025204 },
    [5108] = { 2025301, 2025304 },
    [5109] = { 2025401, 2025404 },
    [5110] = { 2025501, 2025504 },
    [5111] = { 2026001, 2026006 },
    [5112] = { 2026101, 2026104 },
    [5113] = { 2026201, 2026204 },
    [5114] = { 2026301, 2026304 },
    [5115] = { 2026401, 2026404 },
    [5116] = { 2026501, 2026504 },
    [5117] = { 2026601, 2026606 },
    [5118] = { 2026701, 2026708 },
    [5119] = { 2026801, 2026808 },
    [5120] = { 2026901, 2026908 },
    [5121] = { 2027001, 2027008 },
    [5122] = { 2027101, 2027110 },
    [5123] = { 2027201, 2027211 },
}



local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    -- Keep npcId local because callClientFunction yields between concurrent shop sessions.
    local npcId = npc:getActorClassId()

    if shopInfo[npcId] == nil then
        local errorMsg = string.format('This PopulaceShopSalesman actor has no shop set. Actor Class Id: %s', npcId)
        player:sendMessage(bahamut.messageType.SYSTEM_ERROR, '', errorMsg)
        player:endEvent()
        return
    end

    local welcomeText = 1
    local menuId = shopInfo[npcId][2]
    local shopCategory = shopInfo[npcId][3]

    local itemShop = 0
    local classShop = 1
    local weaponShop = 2
    local armorShop = 3
    local hamletShop = 4

    local weaponShopPack = { 5001, 5002, 5007, 5008 }
    local armorShopPack = { 5004, 5005, 5006, 5003 }

    local menuBuy = 1
    local menuBuyCount = 1 -- For Shops with multiple buying categories
    local menuSell = 2
    local menuFacility = 3
    local menuTutorial = 4
    local menuClose = -3
    local menuHasFacility = false
    local menuHasTutorial = false

    local shopPack = shopInfo[npcId][4] -- Starting value for the shopPack of the current NPC Actor
    local chosenShopPackage = 0         -- Var to send to entity.openShopMenu() once desired shopPack is determined
    local choice

    callClientFunction(player, 'welcomeTalk', shopInfo[npcId][welcomeText], player)

    while true do
        if shopCategory == itemShop then
            choice = callClientFunction(player, 'selectMode', menuId)
            menuHasFacility = true
            menuHasTutorial = true
        elseif shopCategory == classShop then
            choice = callClientFunction(player, 'selectModeOfClassVendor')
            menuBuyCount = 6
            menuSell = 0
        elseif shopCategory == weaponShop then
            choice = callClientFunction(player, 'selectModeOfMultiWeaponVendor', menuId)
            menuBuyCount = 4
            menuSell = 0
        elseif shopCategory == armorShop then
            choice = callClientFunction(player, 'selectModeOfMultiArmorVendor', menuId)
            menuBuyCount = 4
            menuSell = 0
        elseif shopCategory == hamletShop then
            choice = callClientFunction(player, 'selectMode', menuId)

            local hamletRegion = shopPack
            local hamletPackAleport = { 5117, 5122, 5123 }
            local hamletPackHyrstmill = { 5117, 5118, 5119 }
            local hamletPackGoldenBazaar = { 5117, 5120, 5121 }
            local hamletLevel = 3            -- Server calibration

            if hamletRegion == 5122 then     -- Aleport
                shopPack = hamletPackAleport[hamletLevel] or 5117
            elseif hamletRegion == 5118 then -- Hyrstmill
                shopPack = hamletPackHyrstmill[hamletLevel] or 5117
            elseif hamletRegion == 5120 then -- The Golden Bazaar
                shopPack = hamletPackGoldenBazaar[hamletLevel] or 5117
            end
        end

        if choice and (choice >= menuBuy and choice <= menuBuyCount) then
            if shopCategory == weaponShop then
                chosenShopPackage = weaponShopPack[choice]
            elseif shopCategory == armorShop then
                chosenShopPackage = armorShopPack[choice]
            else
                chosenShopPackage = ((shopPack - 1) + choice)
            end

            entity.openShopMenu(
                player,
                menuId,
                chosenShopPackage,
                shopRange[chosenShopPackage][1],
                shopRange[chosenShopPackage][2],
                bahamut.item.GIL
            )
        elseif choice == menuSell then
            if not entity.openSellMenu(player) then
                return
            end
        elseif (choice == menuFacility) and (menuHasFacility == true) then
            if menuId > 0 then
                local classFacility = (shopInfo[npcId][1] + 1) or 35
                local facilityChoice = callClientFunction(player, 'selectFacility', nil, classFacility, 3)

                if facilityChoice == 1 or facilityChoice == 2 or facilityChoice == 3 then
                    if bahamut.crafting ~= nil and type(bahamut.crafting.purchase) == 'function' then
                        bahamut.crafting.purchase(player, npc, facilityChoice)
                    end
                end
            end
        elseif (choice == menuTutorial) and (menuHasTutorial == true) then
            callClientFunction(player, 'startTutorial', nil, menuId)
        end

        if choice == menuClose or choice == nil then
            break
        end
    end

    callClientFunction(player, 'finishTalkTurn', player)
    player:endEvent()
end



entity.openShopMenu = function(player, menuId, shopPack, itemRangeStart, itemRangeEnd, shopCurrency)
    callClientFunction(player, 'openShopBuy', player, shopPack, shopCurrency)

    while true do
        local buyResult, quantity = callClientFunction(player, 'selectShopBuy', player)

        if buyResult == 0 or buyResult == nil then
            callClientFunction(player, 'closeShopBuy', player)
            break
        end

        if itemRangeStart and itemRangeEnd then
            local itemChosen = (itemRangeStart - 1) + buyResult

            if itemChosen < itemRangeStart or itemChosen > itemRangeEnd then
                player:sendMessage(bahamut.messageType.SYSTEM_ERROR, '', '[ERROR] Client selected item exceeds the valid range.')
                callClientFunction(player, 'finishTalkTurn', player)
                player:endEvent()
                return
            end

            -- Shop slots resolve through data/shops. See trade-transactions.md.
            local buyCount = quantity or 1
            local entry = getShopItem(itemChosen)
            if entry ~= nil then
                if not (type(buyCount) == 'number' and buyCount % 1 == 0 and buyCount >= 1 and entry.price * buyCount <= 4294967295) then
                    player:sendMessage(bahamut.messageType.SYSTEM_ERROR, '', '[ERROR] Client selected an invalid purchase quantity.')
                    callClientFunction(player, 'finishTalkTurn', player)
                    player:endEvent()
                    return
                end

                bahamut.shop.purchaseItem(player, bahamut.inventoryLocation.NORMAL, entry.itemId, buyCount, entry.itemQuality, entry.price * buyCount, shopCurrency)
            end
        end
    end
end



-- Returns false when a bad selection has already ended the event.
entity.openSellMenu = function(player)
    -- The sale widget numbers packages one above the server.
    -- xivl-client-scripts:docs/shop-sell-widget-contract.md
    -- xivl-decomp:docs/script/status-attributes-key-items.md Native package numbering and publication
    local sellPackages =
    {
        [1] = bahamut.inventoryLocation.NORMAL,
        [100] = bahamut.inventoryLocation.CURRENCY,
    }
    local offer

    callClientFunction(player, 'openShopSell', player)

    while true do
        local sellResult, sellQuantity, sellState, sellPackage, sellItemSlot =
            callClientFunction(player, 'selectShopSell', player)

        if sellResult == nil then
            callClientFunction(player, 'closeShopSell', player)
            return true
        end

        if sellState == 1 then
            offer = nil

            local location = sellPackages[sellPackage]
            local itemToSell = location and player:getItemPackage(location):getItemAtSlot(sellItemSlot - 1)
            if itemToSell == nil then
                callClientFunction(player, 'closeShopSell', player)
                callClientFunction(player, 'finishTalkTurn', player)
                player:endEvent()
                return false
            end

            local itemPrice = getItemData(itemToSell.itemId).sellPrice

            -- Gil and unpriced rows get no quote, which leaves the sale window open.
            if itemToSell.itemId ~= bahamut.item.GIL and itemPrice > 0 then
                -- The client's quote: xivl-client-scripts:docs/item-sell-price-contract.md.
                local percent = qualitySellPercent[itemToSell.quality] or 100
                if itemToSell.itemId >= firstEquipmentId and itemToSell.itemId <= lastEquipmentId then
                    percent = percent + 10 * (itemToSell.materiaCount or 0)
                end

                itemPrice = math.floor(itemPrice * percent / 100)

                offer =
                {
                    package = sellPackage,
                    location = location,
                    slot = sellItemSlot,
                    itemId = itemToSell.itemId,
                    quality = itemToSell.quality,
                    materiaCount = itemToSell.materiaCount,
                    price = itemPrice,
                }
                callClientFunction(player, 'informSellPrice', sellPackage, sellItemSlot, itemPrice)
            end
        elseif sellState == nil then
            -- The row must still hold the materia the quote counted.
            local held = offer and player:getItemPackage(offer.location):getItemAtSlot(sellItemSlot - 1)
            if offer and offer.package == sellPackage and offer.slot == sellItemSlot and
                held and held.materiaCount == offer.materiaCount then
                bahamut.shop.sellItem(player, offer.itemId, sellQuantity, offer.quality, offer.price,
                    sellItemSlot - 1, bahamut.item.GIL, offer.location)
            end

            offer = nil
        end
    end
end

return entity
