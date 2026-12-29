DROP TABLE IF EXISTS `mob_skill_lists`;
CREATE TABLE IF NOT EXISTS `mob_skill_lists` (
  `skill_list_id` int(10) unsigned NOT NULL DEFAULT 0,
  `skill_id` int(10) unsigned NOT NULL DEFAULT 0,
  PRIMARY KEY (`skill_list_id`, `skill_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;

-- Skill list 2: bloodthirsty_wolf
INSERT INTO `mob_skill_lists` VALUES (2, 23144); -- foul_bite

-- Skill list 20: haughtpox_bloatbelly
INSERT INTO `mob_skill_lists` VALUES (20, 23311); -- bomb_toss
INSERT INTO `mob_skill_lists` VALUES (20, 23312); -- bomb_toss
INSERT INTO `mob_skill_lists` VALUES (20, 23315); -- firecracker_shower

-- Skill list 86: amalj_aa_scout_1043
INSERT INTO `mob_skill_lists` VALUES (86, 27110); -- pummel
INSERT INTO `mob_skill_lists` VALUES (86, 27111); -- concussive_blow
INSERT INTO `mob_skill_lists` VALUES (86, 27114); -- pounce
INSERT INTO `mob_skill_lists` VALUES (86, 27119); -- haymaker

-- Skill list 87: amalj_aa_ranger_1044
INSERT INTO `mob_skill_lists` VALUES (87, 27225); -- raging_strike
INSERT INTO `mob_skill_lists` VALUES (87, 27228); -- heavy_shot
INSERT INTO `mob_skill_lists` VALUES (87, 27233); -- piercing_arrow
INSERT INTO `mob_skill_lists` VALUES (87, 27259); -- light_shot

-- Skill list 88: fallen_pikeman_1310
INSERT INTO `mob_skill_lists` VALUES (88, 27269); -- true_thrust
INSERT INTO `mob_skill_lists` VALUES (88, 27273); -- heavy_thrust
INSERT INTO `mob_skill_lists` VALUES (88, 27275); -- impulse_drive
INSERT INTO `mob_skill_lists` VALUES (88, 27278); -- feint

-- Skill list 89: zaharak_illuminator_39804; spell list 2 casts fire and thunder, blizzard stays a list reference
INSERT INTO `mob_skill_lists` VALUES (89, 27300); -- dark_seal
INSERT INTO `mob_skill_lists` VALUES (89, 27301); -- resonance
INSERT INTO `mob_skill_lists` VALUES (89, 27308); -- blizzard
INSERT INTO `mob_skill_lists` VALUES (89, 27310); -- fire
INSERT INTO `mob_skill_lists` VALUES (89, 27313); -- thunder

-- Skill list 90: black_crow_cleaver_1066
INSERT INTO `mob_skill_lists` VALUES (90, 27190); -- heavy_swing
INSERT INTO `mob_skill_lists` VALUES (90, 27191); -- skull_sunder
INSERT INTO `mob_skill_lists` VALUES (90, 27193); -- brutal_swing
INSERT INTO `mob_skill_lists` VALUES (90, 27194); -- maim
INSERT INTO `mob_skill_lists` VALUES (90, 27196); -- path_of_the_storm
INSERT INTO `mob_skill_lists` VALUES (90, 27198); -- fracture
INSERT INTO `mob_skill_lists` VALUES (90, 27199); -- overpower

-- Skill list 91: black_crow_swashbuckler_1067
INSERT INTO `mob_skill_lists` VALUES (91, 27145); -- flash
INSERT INTO `mob_skill_lists` VALUES (91, 27150); -- fast_blade
INSERT INTO `mob_skill_lists` VALUES (91, 27151); -- flat_blade
INSERT INTO `mob_skill_lists` VALUES (91, 27152); -- savage_blade
INSERT INTO `mob_skill_lists` VALUES (91, 27154); -- riot_blade
INSERT INTO `mob_skill_lists` VALUES (91, 27156); -- shield_bash
INSERT INTO `mob_skill_lists` VALUES (91, 27158); -- phalanx

-- Skill list 93: emerald_bee_swarm
INSERT INTO `mob_skill_lists` VALUES (93, 23001); -- attack

-- Skill list 94
INSERT INTO `mob_skill_lists` VALUES (94, 23151); -- aetherial_wave

-- Skill list 95: war0j1_antling_worker. The actions are captured, the grouping is CALIBRATION.
INSERT INTO `mob_skill_lists` VALUES (95, 23003); -- attack
INSERT INTO `mob_skill_lists` VALUES (95, 23005); -- attack
INSERT INTO `mob_skill_lists` VALUES (95, 23226); -- trap_jaws

-- Skill list 96: blm0j1_guano_gnat. The actions are read from video, the grouping is CALIBRATION.
INSERT INTO `mob_skill_lists` VALUES (96, 23063); -- shockbreath
INSERT INTO `mob_skill_lists` VALUES (96, 23064); -- brundleflight
INSERT INTO `mob_skill_lists` VALUES (96, 23066); -- thunderstrike

-- Skill list 97: pld0j1_wandering_soldier. The action is read from video.
INSERT INTO `mob_skill_lists` VALUES (97, 23232); -- cloud_of_pestilence

-- Skill list 98: pld0j1_wandering_wisp. CALIBRATION: both actions.
INSERT INTO `mob_skill_lists` VALUES (98, 23258); -- stellar_flame
INSERT INTO `mob_skill_lists` VALUES (98, 23260); -- innernova

-- Skill list 99: mnk0j1_runagate_imp. 23117 and 23118 are left out, CALIBRATION.
INSERT INTO `mob_skill_lists` VALUES (99, 23116); -- impish_incantations
INSERT INTO `mob_skill_lists` VALUES (99, 23119); -- stardust

-- Skill list 5001
INSERT INTO `mob_skill_lists` VALUES (5001, 23094); -- level_5_petrify
INSERT INTO `mob_skill_lists` VALUES (5001, 23095); -- aural_vacuum
INSERT INTO `mob_skill_lists` VALUES (5001, 23096); -- tail_whip
INSERT INTO `mob_skill_lists` VALUES (5001, 23097); -- caterwaul
INSERT INTO `mob_skill_lists` VALUES (5001, 23379); -- death_march
INSERT INTO `mob_skill_lists` VALUES (5001, 23380); -- death_throes

-- Skill list 5002
INSERT INTO `mob_skill_lists` VALUES (5002, 23091); -- head_butt
INSERT INTO `mob_skill_lists` VALUES (5002, 23092); -- alpine_fury
INSERT INTO `mob_skill_lists` VALUES (5002, 23167); -- head_butt

-- Skill list 5003
INSERT INTO `mob_skill_lists` VALUES (5003, 23078); -- stampede
INSERT INTO `mob_skill_lists` VALUES (5003, 23079); -- hoofkick
INSERT INTO `mob_skill_lists` VALUES (5003, 23166); -- stampede

-- Skill list 5004
INSERT INTO `mob_skill_lists` VALUES (5004, 23226); -- trap_jaws
INSERT INTO `mob_skill_lists` VALUES (5004, 23227); -- stridulation
INSERT INTO `mob_skill_lists` VALUES (5004, 23228); -- mandible_bite
INSERT INTO `mob_skill_lists` VALUES (5004, 23229); -- formic_pheromones
INSERT INTO `mob_skill_lists` VALUES (5004, 23560); -- formic_pheromones

-- Skill list 5005
INSERT INTO `mob_skill_lists` VALUES (5005, 23208); -- yawn
INSERT INTO `mob_skill_lists` VALUES (5005, 23209); -- flying_marlin

-- Skill list 5006
INSERT INTO `mob_skill_lists` VALUES (5006, 23022); -- cold_gaze
INSERT INTO `mob_skill_lists` VALUES (5006, 23023); -- stone_gaze
INSERT INTO `mob_skill_lists` VALUES (5006, 23024); -- sand_breath
INSERT INTO `mob_skill_lists` VALUES (5006, 23025); -- heavy_stomp
INSERT INTO `mob_skill_lists` VALUES (5006, 23026); -- body_slam
INSERT INTO `mob_skill_lists` VALUES (5006, 23027); -- wall_of_scales

-- Skill list 5007: screaming_kalong, giant_bat
INSERT INTO `mob_skill_lists` VALUES (5007, 23048); -- ultrasonics
INSERT INTO `mob_skill_lists` VALUES (5007, 23049); -- blood_drain

-- Skill list 5008: lightning_beetle
INSERT INTO `mob_skill_lists` VALUES (5008, 23085); -- spoil
INSERT INTO `mob_skill_lists` VALUES (5008, 23259); -- blinding_burst

-- Skill list 5009
INSERT INTO `mob_skill_lists` VALUES (5009, 23155); -- reckless_charge
INSERT INTO `mob_skill_lists` VALUES (5009, 23156); -- bristle
INSERT INTO `mob_skill_lists` VALUES (5009, 23157); -- bellowing_grunt

-- Skill list 5010
INSERT INTO `mob_skill_lists` VALUES (5010, 23033); -- self-destruct
INSERT INTO `mob_skill_lists` VALUES (5010, 23034); -- combustion
INSERT INTO `mob_skill_lists` VALUES (5010, 23036); -- fast_burn
INSERT INTO `mob_skill_lists` VALUES (5010, 23628); -- self-destruct

-- Skill list 5011
INSERT INTO `mob_skill_lists` VALUES (5011, 23296); -- pulverizing_pound
INSERT INTO `mob_skill_lists` VALUES (5011, 23297); -- onrush
INSERT INTO `mob_skill_lists` VALUES (5011, 23298); -- seismic_rift
INSERT INTO `mob_skill_lists` VALUES (5011, 23299); -- sonorous_blast

-- Skill list 5012
INSERT INTO `mob_skill_lists` VALUES (5012, 23147); -- 1000_needles
INSERT INTO `mob_skill_lists` VALUES (5012, 23148); -- tender_thrust
INSERT INTO `mob_skill_lists` VALUES (5012, 23149); -- sun_spines
INSERT INTO `mob_skill_lists` VALUES (5012, 23413); -- 100_needles

-- Skill list 5013
INSERT INTO `mob_skill_lists` VALUES (5013, 23051); -- mortal_mist

-- Skill list 5014
INSERT INTO `mob_skill_lists` VALUES (5014, 23456); -- breath_of_the_lion
INSERT INTO `mob_skill_lists` VALUES (5014, 23457); -- voice_of_the_lion
INSERT INTO `mob_skill_lists` VALUES (5014, 23458); -- breath_of_the_dragon
INSERT INTO `mob_skill_lists` VALUES (5014, 23459); -- voice_of_the_dragon
INSERT INTO `mob_skill_lists` VALUES (5014, 23460); -- breath_of_the_ram
INSERT INTO `mob_skill_lists` VALUES (5014, 23461); -- voice_of_the_ram
INSERT INTO `mob_skill_lists` VALUES (5014, 23462); -- dissent_of_the_bat
INSERT INTO `mob_skill_lists` VALUES (5014, 23463); -- chaotic_chorus
INSERT INTO `mob_skill_lists` VALUES (5014, 23464); -- the_scorpions_sting

-- Skill list 5015
INSERT INTO `mob_skill_lists` VALUES (5015, 23114); -- cluster_geyser

-- Skill list 5016
INSERT INTO `mob_skill_lists` VALUES (5016, 23318); -- charged_whisker
INSERT INTO `mob_skill_lists` VALUES (5016, 23319); -- charged_whisker
INSERT INTO `mob_skill_lists` VALUES (5016, 23320); -- charged_whisker
INSERT INTO `mob_skill_lists` VALUES (5016, 23322); -- chaotic_eye
INSERT INTO `mob_skill_lists` VALUES (5016, 23323); -- whisker_charge
INSERT INTO `mob_skill_lists` VALUES (5016, 23324); -- whisker_charge
INSERT INTO `mob_skill_lists` VALUES (5016, 23410); -- whisker_charge
INSERT INTO `mob_skill_lists` VALUES (5016, 23411); -- whisker_charge
INSERT INTO `mob_skill_lists` VALUES (5016, 23412); -- whisker_charge

-- Skill list 5017
INSERT INTO `mob_skill_lists` VALUES (5017, 23476); -- 10-tonze_swipe
INSERT INTO `mob_skill_lists` VALUES (5017, 23477); -- 10-tonze_swing
INSERT INTO `mob_skill_lists` VALUES (5017, 23478); -- eye_of_the_beholder
INSERT INTO `mob_skill_lists` VALUES (5017, 23479); -- glower
INSERT INTO `mob_skill_lists` VALUES (5017, 23480); -- 100-tonze_swipe
INSERT INTO `mob_skill_lists` VALUES (5017, 23481); -- 100-tonze_swing
INSERT INTO `mob_skill_lists` VALUES (5017, 23482); -- 100-tonze_swing
INSERT INTO `mob_skill_lists` VALUES (5017, 23484); -- animal_instinct
INSERT INTO `mob_skill_lists` VALUES (5017, 23629); -- 100-tonze_swipe
INSERT INTO `mob_skill_lists` VALUES (5017, 23630); -- 100-tonze_swing

-- Skill list 5018
INSERT INTO `mob_skill_lists` VALUES (5018, 23288); -- caustic_blow
INSERT INTO `mob_skill_lists` VALUES (5018, 23289); -- deadly_thrust
INSERT INTO `mob_skill_lists` VALUES (5018, 23290); -- realm_shaker
INSERT INTO `mob_skill_lists` VALUES (5018, 23291); -- deadly_thrust
INSERT INTO `mob_skill_lists` VALUES (5018, 23294); -- sticky_web

-- Skill list 5019
INSERT INTO `mob_skill_lists` VALUES (5019, 23013); -- regurgitate
INSERT INTO `mob_skill_lists` VALUES (5019, 23014); -- rancid_belch
INSERT INTO `mob_skill_lists` VALUES (5019, 23015); -- rancid_belch
INSERT INTO `mob_skill_lists` VALUES (5019, 23016); -- rancid_belch
INSERT INTO `mob_skill_lists` VALUES (5019, 23017); -- fowl_stench
INSERT INTO `mob_skill_lists` VALUES (5019, 23018); -- fowl_stench
INSERT INTO `mob_skill_lists` VALUES (5019, 23019); -- fowl_stench
INSERT INTO `mob_skill_lists` VALUES (5019, 23020); -- regurgitate

-- Skill list 5020
INSERT INTO `mob_skill_lists` VALUES (5020, 23271); -- smoulder
INSERT INTO `mob_skill_lists` VALUES (5020, 23274); -- burning_cyclone
INSERT INTO `mob_skill_lists` VALUES (5020, 23276); -- flames_of_defiance
INSERT INTO `mob_skill_lists` VALUES (5020, 23278); -- serpentine_tail

-- Skill list 5021
INSERT INTO `mob_skill_lists` VALUES (5021, 23152); -- aetherial_barrier

-- Skill list 5022
INSERT INTO `mob_skill_lists` VALUES (5022, 23306); -- glossolalia

-- Skill list 5023
INSERT INTO `mob_skill_lists` VALUES (5023, 23087); -- germinate
INSERT INTO `mob_skill_lists` VALUES (5023, 23088); -- seedspray
INSERT INTO `mob_skill_lists` VALUES (5023, 23089); -- sough

-- Skill list 5024
INSERT INTO `mob_skill_lists` VALUES (5024, 23250); -- slumber_spores
INSERT INTO `mob_skill_lists` VALUES (5024, 23251); -- slumber_cloud
INSERT INTO `mob_skill_lists` VALUES (5024, 23254); -- queasy_spores
INSERT INTO `mob_skill_lists` VALUES (5024, 23255); -- hypha_whip
INSERT INTO `mob_skill_lists` VALUES (5024, 23256); -- queasy_cloud

-- Skill list 5025
INSERT INTO `mob_skill_lists` VALUES (5025, 23350); -- grim_cleaver
INSERT INTO `mob_skill_lists` VALUES (5025, 23351); -- grim_halo
INSERT INTO `mob_skill_lists` VALUES (5025, 23352); -- grim_fate
INSERT INTO `mob_skill_lists` VALUES (5025, 23353); -- corrupted_tail
INSERT INTO `mob_skill_lists` VALUES (5025, 23354); -- desolation
INSERT INTO `mob_skill_lists` VALUES (5025, 23355); -- shadow_burst
INSERT INTO `mob_skill_lists` VALUES (5025, 23356); -- ancient_wrath
INSERT INTO `mob_skill_lists` VALUES (5025, 23588); -- grim_fate
INSERT INTO `mob_skill_lists` VALUES (5025, 23590); -- desolation

-- Skill list 5026
INSERT INTO `mob_skill_lists` VALUES (5026, 23128); -- curse
INSERT INTO `mob_skill_lists` VALUES (5026, 23129); -- grave_reel

-- Skill list 5027: gigantoad_39008
INSERT INTO `mob_skill_lists` VALUES (5027, 23262); -- sticky_tongue
INSERT INTO `mob_skill_lists` VALUES (5027, 23263); -- ranine_stare
INSERT INTO `mob_skill_lists` VALUES (5027, 23264); -- slimy_secretion
INSERT INTO `mob_skill_lists` VALUES (5027, 23265); -- livid_lap
INSERT INTO `mob_skill_lists` VALUES (5027, 23266); -- gut_press
INSERT INTO `mob_skill_lists` VALUES (5027, 23269); -- ranine_glare

-- Skill list 5028
INSERT INTO `mob_skill_lists` VALUES (5028, 23064); -- brundleflight
INSERT INTO `mob_skill_lists` VALUES (5028, 23066); -- thunderstrike
INSERT INTO `mob_skill_lists` VALUES (5028, 23067); -- thunderwall
INSERT INTO `mob_skill_lists` VALUES (5028, 23068); -- thunderstorm

-- Skill list 5029: goblin_mugger
INSERT INTO `mob_skill_lists` VALUES (5029, 23311); -- bomb_toss
INSERT INTO `mob_skill_lists` VALUES (5029, 23312); -- bomb_toss
INSERT INTO `mob_skill_lists` VALUES (5029, 23313); -- hail_mary
INSERT INTO `mob_skill_lists` VALUES (5029, 23314); -- hail_mary
INSERT INTO `mob_skill_lists` VALUES (5029, 23315); -- firecracker_shower

-- Skill list 5030
INSERT INTO `mob_skill_lists` VALUES (5030, 23385); -- heavy_heel
INSERT INTO `mob_skill_lists` VALUES (5030, 23386); -- plaincracker
INSERT INTO `mob_skill_lists` VALUES (5030, 23387); -- boulder_clap
INSERT INTO `mob_skill_lists` VALUES (5030, 23388); -- landslide
INSERT INTO `mob_skill_lists` VALUES (5030, 23389); -- stone_skull
INSERT INTO `mob_skill_lists` VALUES (5030, 23390); -- molten_core
INSERT INTO `mob_skill_lists` VALUES (5030, 23393); -- true_grit
INSERT INTO `mob_skill_lists` VALUES (5030, 23638); -- heavy_heel
INSERT INTO `mob_skill_lists` VALUES (5030, 23639); -- plaincracker
INSERT INTO `mob_skill_lists` VALUES (5030, 23640); -- boulder_clap
INSERT INTO `mob_skill_lists` VALUES (5030, 23641); -- landslide

-- Skill list 5031
INSERT INTO `mob_skill_lists` VALUES (5031, 23211); -- violent_sneeze
INSERT INTO `mob_skill_lists` VALUES (5031, 23212); -- violent_sneeze
INSERT INTO `mob_skill_lists` VALUES (5031, 23214); -- violent_sneeze
INSERT INTO `mob_skill_lists` VALUES (5031, 23215); -- inhale

-- Skill list 5032
INSERT INTO `mob_skill_lists` VALUES (5032, 23081); -- shriek
INSERT INTO `mob_skill_lists` VALUES (5032, 23083); -- beak_snap

-- Skill list 5033: imperial_centurion
INSERT INTO `mob_skill_lists` VALUES (5033, 23217); -- deft_slash
INSERT INTO `mob_skill_lists` VALUES (5033, 23223); -- imperial_guard
INSERT INTO `mob_skill_lists` VALUES (5033, 23401); -- attrition

-- Skill list 5034
INSERT INTO `mob_skill_lists` VALUES (5034, 23116); -- impish_incantations
INSERT INTO `mob_skill_lists` VALUES (5034, 23117); -- impish_incantations
INSERT INTO `mob_skill_lists` VALUES (5034, 23118); -- impish_incantations
INSERT INTO `mob_skill_lists` VALUES (5034, 23119); -- stardust

-- Skill list 5035
INSERT INTO `mob_skill_lists` VALUES (5035, 23192); -- wind_claw
INSERT INTO `mob_skill_lists` VALUES (5035, 23193); -- updraft
INSERT INTO `mob_skill_lists` VALUES (5035, 23194); -- sunset_plumes
INSERT INTO `mob_skill_lists` VALUES (5035, 23195); -- swift_gust
INSERT INTO `mob_skill_lists` VALUES (5035, 23196); -- swift_gale
INSERT INTO `mob_skill_lists` VALUES (5035, 23394); -- wing_clipper
INSERT INTO `mob_skill_lists` VALUES (5035, 23586); -- sunset_plumes

-- Skill list 5036
INSERT INTO `mob_skill_lists` VALUES (5036, 23038); -- binding_tendrils
INSERT INTO `mob_skill_lists` VALUES (5036, 23039); -- numbing_tendrils

-- Skill list 5037: kobold_pickman
INSERT INTO `mob_skill_lists` VALUES (5037, 23184); -- titan's_soul
INSERT INTO `mob_skill_lists` VALUES (5037, 23185); -- titan's_anger
INSERT INTO `mob_skill_lists` VALUES (5037, 23187); -- titan's_boon
INSERT INTO `mob_skill_lists` VALUES (5037, 23396); -- firedamp
INSERT INTO `mob_skill_lists` VALUES (5037, 23397); -- titan's_heart
INSERT INTO `mob_skill_lists` VALUES (5037, 23398); -- titan's_boon

-- Skill list 5038: megalocrab
INSERT INTO `mob_skill_lists` VALUES (5038, 23133); -- claw_guard
INSERT INTO `mob_skill_lists` VALUES (5038, 23134); -- bubble_shower
INSERT INTO `mob_skill_lists` VALUES (5038, 23135); -- backclip
INSERT INTO `mob_skill_lists` VALUES (5038, 23403); -- sound_of_the_sea

-- Skill list 5039
INSERT INTO `mob_skill_lists` VALUES (5039, 23055); -- breakout
INSERT INTO `mob_skill_lists` VALUES (5039, 23056); -- spinout

-- Skill list 5041
INSERT INTO `mob_skill_lists` VALUES (5041, 23281); -- sour_breath
INSERT INTO `mob_skill_lists` VALUES (5041, 23282); -- vine_probe
INSERT INTO `mob_skill_lists` VALUES (5041, 23283); -- sweeping_lash
INSERT INTO `mob_skill_lists` VALUES (5041, 23284); -- tendril_tremor
INSERT INTO `mob_skill_lists` VALUES (5041, 23285); -- bad_breath
INSERT INTO `mob_skill_lists` VALUES (5041, 23286); -- sweet_breath

-- Skill list 5042
INSERT INTO `mob_skill_lists` VALUES (5042, 23041); -- double_smash
INSERT INTO `mob_skill_lists` VALUES (5042, 23042); -- elbow_drop
INSERT INTO `mob_skill_lists` VALUES (5042, 23043); -- inferno_drop
INSERT INTO `mob_skill_lists` VALUES (5042, 23044); -- bone_breaker
INSERT INTO `mob_skill_lists` VALUES (5042, 23046); -- primal_scream

-- Skill list 5043
INSERT INTO `mob_skill_lists` VALUES (5043, 23074); -- drop_kick
INSERT INTO `mob_skill_lists` VALUES (5043, 23075); -- deep_scratch
INSERT INTO `mob_skill_lists` VALUES (5043, 23076); -- soil_smear

-- Skill list 5044
INSERT INTO `mob_skill_lists` VALUES (5044, 23061); -- rage_of_the_deep
INSERT INTO `mob_skill_lists` VALUES (5044, 23062); -- feeding_frenzy
INSERT INTO `mob_skill_lists` VALUES (5044, 23402); -- mindwipe

-- Skill list 5045
INSERT INTO `mob_skill_lists` VALUES (5045, 23070); -- hair_ball

-- Skill list 5046
INSERT INTO `mob_skill_lists` VALUES (5046, 23261); -- hypernova

-- Skill list 5047
INSERT INTO `mob_skill_lists` VALUES (5047, 23058); -- backflip
INSERT INTO `mob_skill_lists` VALUES (5047, 23059); -- tail_chase

-- Skill list 5048
INSERT INTO `mob_skill_lists` VALUES (5048, 23204); -- kibosh
INSERT INTO `mob_skill_lists` VALUES (5048, 23205); -- sandspray
INSERT INTO `mob_skill_lists` VALUES (5048, 23206); -- misdirection

-- Skill list 5049
INSERT INTO `mob_skill_lists` VALUES (5049, 23028); -- foul_breath
INSERT INTO `mob_skill_lists` VALUES (5049, 23029); -- ripper_fang
INSERT INTO `mob_skill_lists` VALUES (5049, 23030); -- foul_breath
INSERT INTO `mob_skill_lists` VALUES (5049, 23031); -- scythe_tail

-- Skill list 5050: arbor_squirrel
INSERT INTO `mob_skill_lists` VALUES (5050, 23010); -- somersault_slash
INSERT INTO `mob_skill_lists` VALUES (5050, 23011); -- bark_to_arms
INSERT INTO `mob_skill_lists` VALUES (5050, 23012); -- nutshell

-- Skill list 5051
INSERT INTO `mob_skill_lists` VALUES (5051, 23159); -- thundervapor
INSERT INTO `mob_skill_lists` VALUES (5051, 23160); -- kinetic_pulse
INSERT INTO `mob_skill_lists` VALUES (5051, 23161); -- kinetic_pulse
INSERT INTO `mob_skill_lists` VALUES (5051, 23162); -- kinetic_pulse
INSERT INTO `mob_skill_lists` VALUES (5051, 23163); -- magnetic_pulse
INSERT INTO `mob_skill_lists` VALUES (5051, 23164); -- magnetic_pulse
INSERT INTO `mob_skill_lists` VALUES (5051, 23165); -- magnetic_pulse

-- Skill list 5052: wild_ewe
INSERT INTO `mob_skill_lists` VALUES (5052, 23239); -- lullaby

-- Skill list 5053
INSERT INTO `mob_skill_lists` VALUES (5053, 23099); -- viscous_discharge
INSERT INTO `mob_skill_lists` VALUES (5053, 23100); -- mucous_discharge
INSERT INTO `mob_skill_lists` VALUES (5053, 23347); -- mucous_discharge

-- Skill list 5054
INSERT INTO `mob_skill_lists` VALUES (5054, 23122); -- frenetic_flurry

-- Skill list 5056
INSERT INTO `mob_skill_lists` VALUES (5056, 23189); -- lay_of_the_leaves
INSERT INTO `mob_skill_lists` VALUES (5056, 23190); -- woodland_lullaby

-- Skill list 5057
INSERT INTO `mob_skill_lists` VALUES (5057, 23231); -- rot_breath
INSERT INTO `mob_skill_lists` VALUES (5057, 23232); -- cloud_of_pestilence

-- Skill list 5058
INSERT INTO `mob_skill_lists` VALUES (5058, 23439); -- bough_down
INSERT INTO `mob_skill_lists` VALUES (5058, 23440); -- switch_swipe
INSERT INTO `mob_skill_lists` VALUES (5058, 23441); -- switch_swipe
INSERT INTO `mob_skill_lists` VALUES (5058, 23442); -- canopy
INSERT INTO `mob_skill_lists` VALUES (5058, 23443); -- arboreal_storm
INSERT INTO `mob_skill_lists` VALUES (5058, 23444); -- rise_and_fall
INSERT INTO `mob_skill_lists` VALUES (5058, 23445); -- backhand_blow
INSERT INTO `mob_skill_lists` VALUES (5058, 23450); -- pinecone_bomb
INSERT INTO `mob_skill_lists` VALUES (5058, 23642); -- switch_swipe
INSERT INTO `mob_skill_lists` VALUES (5058, 23643); -- switch_swipe

-- Skill list 5059
INSERT INTO `mob_skill_lists` VALUES (5059, 23565); -- cermet_drill
INSERT INTO `mob_skill_lists` VALUES (5059, 23566); -- drill_cannon

-- Skill list 5060
INSERT INTO `mob_skill_lists` VALUES (5060, 23234); -- wing_cutter
INSERT INTO `mob_skill_lists` VALUES (5060, 23235); -- yolk_shower
INSERT INTO `mob_skill_lists` VALUES (5060, 23236); -- deafening_caw

-- Skill list 5061: skeleton_swordbearer
INSERT INTO `mob_skill_lists` VALUES (5061, 23245); -- magicked_skull
INSERT INTO `mob_skill_lists` VALUES (5061, 23246); -- shadow_sickle
INSERT INTO `mob_skill_lists` VALUES (5061, 23247); -- minions_of_the_pit
INSERT INTO `mob_skill_lists` VALUES (5061, 23346); -- soul_eater

-- Skill list 5062: bloodhound
INSERT INTO `mob_skill_lists` VALUES (5062, 23142); -- midnight_howl
INSERT INTO `mob_skill_lists` VALUES (5062, 23143); -- threatening_growl
INSERT INTO `mob_skill_lists` VALUES (5062, 23144); -- foul_bite
INSERT INTO `mob_skill_lists` VALUES (5062, 23145); -- sanguine_bite

-- Skill list 5063
INSERT INTO `mob_skill_lists` VALUES (5063, 23139); -- corrosive_spit
INSERT INTO `mob_skill_lists` VALUES (5063, 23140); -- brain_spike
INSERT INTO `mob_skill_lists` VALUES (5063, 23348); -- corrosive_spit

-- Skill list 6001
INSERT INTO `mob_skill_lists` VALUES (6001, 23116); -- impish_incantations
INSERT INTO `mob_skill_lists` VALUES (6001, 23117); -- impish_incantations
INSERT INTO `mob_skill_lists` VALUES (6001, 23118); -- impish_incantations
INSERT INTO `mob_skill_lists` VALUES (6001, 23119); -- stardust

-- Skill list 6002
INSERT INTO `mob_skill_lists` VALUES (6002, 23142); -- midnight_howl
INSERT INTO `mob_skill_lists` VALUES (6002, 23143); -- threatening_growl
INSERT INTO `mob_skill_lists` VALUES (6002, 23144); -- foul_bite
INSERT INTO `mob_skill_lists` VALUES (6002, 23145); -- sanguine_bite

-- Skill list 6003
INSERT INTO `mob_skill_lists` VALUES (6003, 23087); -- germinate
INSERT INTO `mob_skill_lists` VALUES (6003, 23088); -- seedspray
INSERT INTO `mob_skill_lists` VALUES (6003, 23089); -- sough

-- Skill list 6004
INSERT INTO `mob_skill_lists` VALUES (6004, 23033); -- self-destruct
INSERT INTO `mob_skill_lists` VALUES (6004, 23034); -- combustion
INSERT INTO `mob_skill_lists` VALUES (6004, 23036); -- fast_burn
INSERT INTO `mob_skill_lists` VALUES (6004, 23628); -- self-destruct

-- Skill list 6005
INSERT INTO `mob_skill_lists` VALUES (6005, 23155); -- reckless_charge
INSERT INTO `mob_skill_lists` VALUES (6005, 23156); -- bristle
INSERT INTO `mob_skill_lists` VALUES (6005, 23157); -- bellowing_grunt

-- Skill list 6006
INSERT INTO `mob_skill_lists` VALUES (6006, 23147); -- 1000_needles
INSERT INTO `mob_skill_lists` VALUES (6006, 23148); -- tender_thrust
INSERT INTO `mob_skill_lists` VALUES (6006, 23149); -- sun_spines
INSERT INTO `mob_skill_lists` VALUES (6006, 23413); -- 100_needles

-- Skill list 6007
INSERT INTO `mob_skill_lists` VALUES (6007, 23281); -- sour_breath
INSERT INTO `mob_skill_lists` VALUES (6007, 23282); -- vine_probe
INSERT INTO `mob_skill_lists` VALUES (6007, 23283); -- sweeping_lash
INSERT INTO `mob_skill_lists` VALUES (6007, 23284); -- tendril_tremor
INSERT INTO `mob_skill_lists` VALUES (6007, 23285); -- bad_breath
INSERT INTO `mob_skill_lists` VALUES (6007, 23286); -- sweet_breath

-- Skill list 6008
INSERT INTO `mob_skill_lists` VALUES (6008, 23139); -- corrosive_spit
INSERT INTO `mob_skill_lists` VALUES (6008, 23140); -- brain_spike
INSERT INTO `mob_skill_lists` VALUES (6008, 23348); -- corrosive_spit

-- Skill list 6009
INSERT INTO `mob_skill_lists` VALUES (6009, 23094); -- level_5_petrify
INSERT INTO `mob_skill_lists` VALUES (6009, 23095); -- aural_vacuum
INSERT INTO `mob_skill_lists` VALUES (6009, 23096); -- tail_whip
INSERT INTO `mob_skill_lists` VALUES (6009, 23097); -- caterwaul
INSERT INTO `mob_skill_lists` VALUES (6009, 23379); -- death_march
INSERT INTO `mob_skill_lists` VALUES (6009, 23380); -- death_throes

-- Skill list 6010
INSERT INTO `mob_skill_lists` VALUES (6010, 23239); -- lullaby

-- Skill list 6011
INSERT INTO `mob_skill_lists` VALUES (6011, 23091); -- head_butt
INSERT INTO `mob_skill_lists` VALUES (6011, 23092); -- alpine_fury
INSERT INTO `mob_skill_lists` VALUES (6011, 23167); -- head_butt

-- Skill list 6013
INSERT INTO `mob_skill_lists` VALUES (6013, 23061); -- rage_of_the_deep
INSERT INTO `mob_skill_lists` VALUES (6013, 23062); -- feeding_frenzy
INSERT INTO `mob_skill_lists` VALUES (6013, 23402); -- mindwipe

-- Skill list 6014
INSERT INTO `mob_skill_lists` VALUES (6014, 23013); -- regurgitate
INSERT INTO `mob_skill_lists` VALUES (6014, 23014); -- rancid_belch
INSERT INTO `mob_skill_lists` VALUES (6014, 23015); -- rancid_belch
INSERT INTO `mob_skill_lists` VALUES (6014, 23016); -- rancid_belch
INSERT INTO `mob_skill_lists` VALUES (6014, 23017); -- fowl_stench
INSERT INTO `mob_skill_lists` VALUES (6014, 23018); -- fowl_stench
INSERT INTO `mob_skill_lists` VALUES (6014, 23019); -- fowl_stench
INSERT INTO `mob_skill_lists` VALUES (6014, 23020); -- regurgitate

-- Skill list 6015
INSERT INTO `mob_skill_lists` VALUES (6015, 23296); -- pulverizing_pound
INSERT INTO `mob_skill_lists` VALUES (6015, 23297); -- onrush
INSERT INTO `mob_skill_lists` VALUES (6015, 23298); -- seismic_rift
INSERT INTO `mob_skill_lists` VALUES (6015, 23299); -- sonorous_blast

-- Skill list 6016
INSERT INTO `mob_skill_lists` VALUES (6016, 23439); -- bough_down
INSERT INTO `mob_skill_lists` VALUES (6016, 23440); -- switch_swipe
INSERT INTO `mob_skill_lists` VALUES (6016, 23441); -- switch_swipe
INSERT INTO `mob_skill_lists` VALUES (6016, 23442); -- canopy
INSERT INTO `mob_skill_lists` VALUES (6016, 23443); -- arboreal_storm
INSERT INTO `mob_skill_lists` VALUES (6016, 23444); -- rise_and_fall
INSERT INTO `mob_skill_lists` VALUES (6016, 23445); -- backhand_blow
INSERT INTO `mob_skill_lists` VALUES (6016, 23450); -- pinecone_bomb
INSERT INTO `mob_skill_lists` VALUES (6016, 23642); -- switch_swipe
INSERT INTO `mob_skill_lists` VALUES (6016, 23643); -- switch_swipe

-- Skill list 6017
INSERT INTO `mob_skill_lists` VALUES (6017, 23439); -- bough_down
INSERT INTO `mob_skill_lists` VALUES (6017, 23440); -- switch_swipe
INSERT INTO `mob_skill_lists` VALUES (6017, 23441); -- switch_swipe
INSERT INTO `mob_skill_lists` VALUES (6017, 23442); -- canopy
INSERT INTO `mob_skill_lists` VALUES (6017, 23443); -- arboreal_storm
INSERT INTO `mob_skill_lists` VALUES (6017, 23444); -- rise_and_fall
INSERT INTO `mob_skill_lists` VALUES (6017, 23445); -- backhand_blow
INSERT INTO `mob_skill_lists` VALUES (6017, 23450); -- pinecone_bomb
INSERT INTO `mob_skill_lists` VALUES (6017, 23642); -- switch_swipe
INSERT INTO `mob_skill_lists` VALUES (6017, 23643); -- switch_swipe

-- Skill list 6018
INSERT INTO `mob_skill_lists` VALUES (6018, 23311); -- bomb_toss
INSERT INTO `mob_skill_lists` VALUES (6018, 23312); -- bomb_toss
INSERT INTO `mob_skill_lists` VALUES (6018, 23313); -- hail_mary
INSERT INTO `mob_skill_lists` VALUES (6018, 23314); -- hail_mary
INSERT INTO `mob_skill_lists` VALUES (6018, 23315); -- firecracker_shower

-- Skill list 6019
INSERT INTO `mob_skill_lists` VALUES (6019, 23074); -- drop_kick
INSERT INTO `mob_skill_lists` VALUES (6019, 23075); -- deep_scratch
INSERT INTO `mob_skill_lists` VALUES (6019, 23076); -- soil_smear

-- Skill list 6020
INSERT INTO `mob_skill_lists` VALUES (6020, 23204); -- kibosh
INSERT INTO `mob_skill_lists` VALUES (6020, 23205); -- sandspray
INSERT INTO `mob_skill_lists` VALUES (6020, 23206); -- misdirection

-- Skill list 6021
INSERT INTO `mob_skill_lists` VALUES (6021, 23318); -- charged_whisker
INSERT INTO `mob_skill_lists` VALUES (6021, 23319); -- charged_whisker
INSERT INTO `mob_skill_lists` VALUES (6021, 23320); -- charged_whisker
INSERT INTO `mob_skill_lists` VALUES (6021, 23322); -- chaotic_eye
INSERT INTO `mob_skill_lists` VALUES (6021, 23323); -- whisker_charge
INSERT INTO `mob_skill_lists` VALUES (6021, 23324); -- whisker_charge
INSERT INTO `mob_skill_lists` VALUES (6021, 23410); -- whisker_charge
INSERT INTO `mob_skill_lists` VALUES (6021, 23411); -- whisker_charge
INSERT INTO `mob_skill_lists` VALUES (6021, 23412); -- whisker_charge

-- Skill list 6022
INSERT INTO `mob_skill_lists` VALUES (6022, 23192); -- wind_claw
INSERT INTO `mob_skill_lists` VALUES (6022, 23193); -- updraft
INSERT INTO `mob_skill_lists` VALUES (6022, 23194); -- sunset_plumes
INSERT INTO `mob_skill_lists` VALUES (6022, 23195); -- swift_gust
INSERT INTO `mob_skill_lists` VALUES (6022, 23196); -- swift_gale
INSERT INTO `mob_skill_lists` VALUES (6022, 23394); -- wing_clipper
INSERT INTO `mob_skill_lists` VALUES (6022, 23586); -- sunset_plumes

-- Skill list 6023
INSERT INTO `mob_skill_lists` VALUES (6023, 23226); -- trap_jaws
INSERT INTO `mob_skill_lists` VALUES (6023, 23227); -- stridulation
INSERT INTO `mob_skill_lists` VALUES (6023, 23228); -- mandible_bite
INSERT INTO `mob_skill_lists` VALUES (6023, 23229); -- formic_pheromones
INSERT INTO `mob_skill_lists` VALUES (6023, 23560); -- formic_pheromones

-- Skill list 6024
INSERT INTO `mob_skill_lists` VALUES (6024, 23133); -- claw_guard
INSERT INTO `mob_skill_lists` VALUES (6024, 23134); -- bubble_shower
INSERT INTO `mob_skill_lists` VALUES (6024, 23135); -- backclip
INSERT INTO `mob_skill_lists` VALUES (6024, 23403); -- sound_of_the_sea

-- Skill list 6025
INSERT INTO `mob_skill_lists` VALUES (6025, 23155); -- reckless_charge
INSERT INTO `mob_skill_lists` VALUES (6025, 23156); -- bristle
INSERT INTO `mob_skill_lists` VALUES (6025, 23157); -- bellowing_grunt

-- Skill list 6026
INSERT INTO `mob_skill_lists` VALUES (6026, 23064); -- brundleflight
INSERT INTO `mob_skill_lists` VALUES (6026, 23066); -- thunderstrike
INSERT INTO `mob_skill_lists` VALUES (6026, 23067); -- thunderwall
INSERT INTO `mob_skill_lists` VALUES (6026, 23068); -- thunderstorm

-- Skill list 6027
INSERT INTO `mob_skill_lists` VALUES (6027, 23058); -- backflip
INSERT INTO `mob_skill_lists` VALUES (6027, 23059); -- tail_chase

-- Skill list 6028
INSERT INTO `mob_skill_lists` VALUES (6028, 23250); -- slumber_spores
INSERT INTO `mob_skill_lists` VALUES (6028, 23251); -- slumber_cloud
INSERT INTO `mob_skill_lists` VALUES (6028, 23254); -- queasy_spores
INSERT INTO `mob_skill_lists` VALUES (6028, 23255); -- hypha_whip
INSERT INTO `mob_skill_lists` VALUES (6028, 23256); -- queasy_cloud

-- Skill list 6029
INSERT INTO `mob_skill_lists` VALUES (6029, 23074); -- drop_kick
INSERT INTO `mob_skill_lists` VALUES (6029, 23075); -- deep_scratch
INSERT INTO `mob_skill_lists` VALUES (6029, 23076); -- soil_smear

-- Skill list 6030
INSERT INTO `mob_skill_lists` VALUES (6030, 23133); -- claw_guard
INSERT INTO `mob_skill_lists` VALUES (6030, 23134); -- bubble_shower
INSERT INTO `mob_skill_lists` VALUES (6030, 23135); -- backclip
INSERT INTO `mob_skill_lists` VALUES (6030, 23403); -- sound_of_the_sea

-- Skill list 6031
INSERT INTO `mob_skill_lists` VALUES (6031, 23078); -- stampede
INSERT INTO `mob_skill_lists` VALUES (6031, 23079); -- hoofkick
INSERT INTO `mob_skill_lists` VALUES (6031, 23166); -- stampede

-- Skill list 6032
INSERT INTO `mob_skill_lists` VALUES (6032, 23099); -- viscous_discharge
INSERT INTO `mob_skill_lists` VALUES (6032, 23100); -- mucous_discharge
INSERT INTO `mob_skill_lists` VALUES (6032, 23347); -- mucous_discharge

-- Skill list 6033
INSERT INTO `mob_skill_lists` VALUES (6033, 23122); -- frenetic_flurry

-- Skill list 6034
INSERT INTO `mob_skill_lists` VALUES (6034, 23122); -- frenetic_flurry

-- Skill list 6035
INSERT INTO `mob_skill_lists` VALUES (6035, 23122); -- frenetic_flurry

-- Skill list 6036
INSERT INTO `mob_skill_lists` VALUES (6036, 23184); -- titan's_soul
INSERT INTO `mob_skill_lists` VALUES (6036, 23185); -- titan's_anger
INSERT INTO `mob_skill_lists` VALUES (6036, 23187); -- titan's_boon
INSERT INTO `mob_skill_lists` VALUES (6036, 23396); -- firedamp
INSERT INTO `mob_skill_lists` VALUES (6036, 23397); -- titan's_heart
INSERT INTO `mob_skill_lists` VALUES (6036, 23398); -- titan's_boon

-- Skill list 6037
INSERT INTO `mob_skill_lists` VALUES (6037, 23128); -- curse
INSERT INTO `mob_skill_lists` VALUES (6037, 23129); -- grave_reel

-- Skill list 6038
INSERT INTO `mob_skill_lists` VALUES (6038, 23022); -- cold_gaze
INSERT INTO `mob_skill_lists` VALUES (6038, 23023); -- stone_gaze
INSERT INTO `mob_skill_lists` VALUES (6038, 23024); -- sand_breath
INSERT INTO `mob_skill_lists` VALUES (6038, 23025); -- heavy_stomp
INSERT INTO `mob_skill_lists` VALUES (6038, 23026); -- body_slam
INSERT INTO `mob_skill_lists` VALUES (6038, 23027); -- wall_of_scales

-- Skill lists 7002, 7003, 7007, 7008: Path companion behaviors, bound as 7000 + class job by the engine
INSERT INTO `mob_skill_lists` VALUES (7002, 26677); -- light_strike
INSERT INTO `mob_skill_lists` VALUES (7002, 26615); -- concussive_blow
INSERT INTO `mob_skill_lists` VALUES (7002, 26618); -- haymaker
INSERT INTO `mob_skill_lists` VALUES (7002, 26624); -- jarring_strike
INSERT INTO `mob_skill_lists` VALUES (7002, 26616); -- concussive_blow_ii
INSERT INTO `mob_skill_lists` VALUES (7002, 26619); -- haymaker_ii
INSERT INTO `mob_skill_lists` VALUES (7003, 26857); -- light_stab
INSERT INTO `mob_skill_lists` VALUES (7003, 26792); -- red_lotus
INSERT INTO `mob_skill_lists` VALUES (7003, 26795); -- circle_slash
INSERT INTO `mob_skill_lists` VALUES (7003, 26798); -- phalanx
INSERT INTO `mob_skill_lists` VALUES (7003, 26793); -- red_lotus_ii
INSERT INTO `mob_skill_lists` VALUES (7003, 26796); -- circle_slash_ii
INSERT INTO `mob_skill_lists` VALUES (7007, 27578); -- close_shot
INSERT INTO `mob_skill_lists` VALUES (7007, 27512); -- puncture
INSERT INTO `mob_skill_lists` VALUES (7007, 27515); -- shadowbind
INSERT INTO `mob_skill_lists` VALUES (7007, 27513); -- puncture_ii
INSERT INTO `mob_skill_lists` VALUES (7007, 27516); -- shadowbind_ii
INSERT INTO `mob_skill_lists` VALUES (7008, 27757); -- heavy_thrust
INSERT INTO `mob_skill_lists` VALUES (7008, 27692); -- skewer
INSERT INTO `mob_skill_lists` VALUES (7008, 27697); -- moonrise
INSERT INTO `mob_skill_lists` VALUES (7008, 27710); -- doomspike
INSERT INTO `mob_skill_lists` VALUES (7008, 27693); -- skewer_ii
INSERT INTO `mob_skill_lists` VALUES (7008, 27698); -- moonrise_ii

-- Skill list 7101
INSERT INTO `mob_skill_lists` VALUES (7101, 23289); -- deadly_thrust
INSERT INTO `mob_skill_lists` VALUES (7101, 23291); -- deadly_thrust
INSERT INTO `mob_skill_lists` VALUES (7101, 23294); -- sticky_web

-- Skill list 7102
INSERT INTO `mob_skill_lists` VALUES (7102, 23289); -- deadly_thrust
INSERT INTO `mob_skill_lists` VALUES (7102, 23290); -- realm_shaker
INSERT INTO `mob_skill_lists` VALUES (7102, 23291); -- deadly_thrust
INSERT INTO `mob_skill_lists` VALUES (7102, 23294); -- sticky_web

-- Skill list 7200
INSERT INTO `mob_skill_lists` VALUES (7200, 23084); -- bombardier
INSERT INTO `mob_skill_lists` VALUES (7200, 23085); -- spoil
INSERT INTO `mob_skill_lists` VALUES (7200, 23086); -- seedvolley
INSERT INTO `mob_skill_lists` VALUES (7200, 23087); -- germinate
INSERT INTO `mob_skill_lists` VALUES (7200, 23088); -- seedspray
INSERT INTO `mob_skill_lists` VALUES (7200, 23089); -- sough

-- Skill list 7201
INSERT INTO `mob_skill_lists` VALUES (7201, 23244); -- doomwave
INSERT INTO `mob_skill_lists` VALUES (7201, 23245); -- magicked_skull
INSERT INTO `mob_skill_lists` VALUES (7201, 23246); -- shadow_sickle

-- Skill list 7202
INSERT INTO `mob_skill_lists` VALUES (7202, 23001); -- attack
INSERT INTO `mob_skill_lists` VALUES (7202, 23002); -- attack
INSERT INTO `mob_skill_lists` VALUES (7202, 23003); -- attack
INSERT INTO `mob_skill_lists` VALUES (7202, 23005); -- attack
INSERT INTO `mob_skill_lists` VALUES (7202, 23006); -- attack
INSERT INTO `mob_skill_lists` VALUES (7202, 23007); -- attack
