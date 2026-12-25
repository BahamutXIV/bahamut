# Opcodes

Opcode ids and directions come from [`data/opcodes.json`](../../data/opcodes.json).
Names come from [`opcodes.h`](../../src/common/protocol/opcodes.h).
Packet links identify the canonical source file when one exists.

Regenerate with `python -m tools.codegen.build_opcode_reference`.

## Lobby serverbound

| Opcode | Name | Packet source |
|---:|---|---|
| `0x0003` | GetCharacters | [`src/lobby/packets/c2s/0x0003_get_characters.h`](../../src/lobby/packets/c2s/0x0003_get_characters.h) |
| `0x0004` | SelectCharacter | [`src/lobby/packets/c2s/0x0004_select_character.h`](../../src/lobby/packets/c2s/0x0004_select_character.h) |
| `0x0005` | Session | [`src/lobby/packets/c2s/0x0005_session.h`](../../src/lobby/packets/c2s/0x0005_session.h) |
| `0x0006` |  |  |
| `0x000B` | CharacterModify | [`src/lobby/packets/c2s/0x000b_character_modify.h`](../../src/lobby/packets/c2s/0x000b_character_modify.h) |
| `0x000F` | SelectCharacterConfirm |  |
| `0x01F5` |  |  |
| `0x01F6` |  |  |

## Lobby clientbound

| Opcode | Name | Packet source |
|---:|---|---|
| `0x0001` |  |  |
| `0x0002` | Error | [`src/lobby/packets/s2c/0x0002_error.h`](../../src/lobby/packets/s2c/0x0002_error.h) |
| `0x000C` | AccountList | [`src/lobby/packets/s2c/0x000c_account_list.h`](../../src/lobby/packets/s2c/0x000c_account_list.h) |
| `0x000D` | CharacterList | [`src/lobby/packets/s2c/0x000d_character_list.h`](../../src/lobby/packets/s2c/0x000d_character_list.h) |
| `0x000E` | CharaCreator | [`src/lobby/packets/s2c/0x000e_chara_creator.h`](../../src/lobby/packets/s2c/0x000e_chara_creator.h) |
| `0x000F` | SelectCharacterConfirm | [`src/lobby/packets/s2c/0x000f_select_character_confirm.h`](../../src/lobby/packets/s2c/0x000f_select_character_confirm.h) |
| `0x0010` |  |  |
| `0x0015` | WorldList | [`src/lobby/packets/s2c/0x0015_world_list.h`](../../src/lobby/packets/s2c/0x0015_world_list.h) |
| `0x0016` | ImportList | [`src/lobby/packets/s2c/0x0016_import_list.h`](../../src/lobby/packets/s2c/0x0016_import_list.h) |
| `0x0017` | RetainerList | [`src/lobby/packets/s2c/0x0017_retainer_list.h`](../../src/lobby/packets/s2c/0x0017_retainer_list.h) |
| `0x01F4` |  |  |
| `0x01F5` |  |  |

## World serverbound

| Opcode | Name | Packet source |
|---:|---|---|
| `0x0002` | Unknown0x02 | [`src/common/protocol/game/c2s/0x0002_unknown_0x02.h`](../../src/common/protocol/game/c2s/0x0002_unknown_0x02.h) |
| `0x0006` | Login | [`src/common/protocol/game/c2s/0x0006_login.h`](../../src/common/protocol/game/c2s/0x0006_login.h) |
| `0x00C8` | Tell | [`src/common/protocol/game/c2s/0x00c8_tell.h`](../../src/common/protocol/game/c2s/0x00c8_tell.h) |
| `0x00C9` | PartyChat | [`src/common/protocol/game/c2s/0x00c9_party_chat.h`](../../src/common/protocol/game/c2s/0x00c9_party_chat.h) |
| `0x012C` |  |  |
| `0x0133` | GroupWorkUpdate | [`src/common/protocol/game/c2s/0x0133_group_work_update.h`](../../src/common/protocol/game/c2s/0x0133_group_work_update.h) |

## World clientbound

| Opcode | Name | Packet source |
|---:|---|---|
| `0x0001` | Pong | [`src/common/protocol/game/s2c/0x0001_pong.h`](../../src/common/protocol/game/s2c/0x0001_pong.h) |
| `0x0002` | Unknown0x02 | [`src/common/protocol/game/s2c/0x0002_unknown_0x02.h`](../../src/common/protocol/game/s2c/0x0002_unknown_0x02.h) |
| `0x0003` | SendMessage | [`src/common/protocol/game/s2c/0x0003_send_message.h`](../../src/common/protocol/game/s2c/0x0003_send_message.h) |
| `0x00C8` |  |  |
| `0x00C9` | SelectedGroupChat | [`src/common/protocol/game/s2c/0x00c9_selected_group_chat.h`](../../src/common/protocol/game/s2c/0x00c9_selected_group_chat.h) |
| `0x00CA` | TellUndelivered | [`src/common/protocol/game/s2c/tell_undelivered.cpp`](../../src/common/protocol/game/s2c/tell_undelivered.cpp) |
| `0x017A` | SynchGroupWorkValues | [`src/common/protocol/game/s2c/0x017a_synch_group_work_values.h`](../../src/common/protocol/game/s2c/0x017a_synch_group_work_values.h) |
| `0x017C` | GroupHeader | [`src/common/protocol/game/s2c/0x017c_group_header.h`](../../src/common/protocol/game/s2c/0x017c_group_header.h) |
| `0x017D` | GroupMembersBegin | [`src/common/protocol/game/s2c/0x017d_group_members_begin.h`](../../src/common/protocol/game/s2c/0x017d_group_members_begin.h) |
| `0x017E` | GroupMembersEnd | [`src/common/protocol/game/s2c/0x017e_group_members_end.h`](../../src/common/protocol/game/s2c/0x017e_group_members_end.h) |
| `0x017F` | GroupMembersX08 | [`src/common/protocol/game/s2c/group_members.cpp`](../../src/common/protocol/game/s2c/group_members.cpp) |
| `0x0180` | GroupMembersX16 | [`src/common/protocol/game/s2c/group_members.cpp`](../../src/common/protocol/game/s2c/group_members.cpp) |
| `0x0181` | GroupMembersX32 | [`src/common/protocol/game/s2c/group_members.cpp`](../../src/common/protocol/game/s2c/group_members.cpp) |
| `0x0182` | GroupMembersX64 | [`src/common/protocol/game/s2c/group_members.cpp`](../../src/common/protocol/game/s2c/group_members.cpp) |
| `0x0188` | CreateNamedGroup | [`src/common/protocol/game/s2c/0x0188_create_named_group.h`](../../src/common/protocol/game/s2c/0x0188_create_named_group.h) |
| `0x0189` | CreateNamedGroupMultiple | [`src/common/protocol/game/s2c/0x0189_create_named_group_multiple.h`](../../src/common/protocol/game/s2c/0x0189_create_named_group_multiple.h) |

## Map serverbound

| Opcode | Name | Packet source |
|---:|---|---|
| `0x0001` | Ping | [`src/common/protocol/game/c2s/0x0001_ping.h`](../../src/common/protocol/game/c2s/0x0001_ping.h) |
| `0x0002` | Unknown0x02 | [`src/common/protocol/game/c2s/0x0002_unknown_0x02.h`](../../src/common/protocol/game/c2s/0x0002_unknown_0x02.h) |
| `0x0003` | Chat | [`src/common/protocol/game/c2s/0x0003_chat.h`](../../src/common/protocol/game/c2s/0x0003_chat.h) |
| `0x0004` |  |  |
| `0x0006` | Login | [`src/common/protocol/game/c2s/0x0006_login.h`](../../src/common/protocol/game/c2s/0x0006_login.h) |
| `0x0007` | ZoneInComplete | [`src/common/protocol/game/c2s/0x0007_zone_in_complete.h`](../../src/common/protocol/game/c2s/0x0007_zone_in_complete.h) |
| `0x00CA` | PositionUpdate | [`src/common/protocol/game/c2s/0x00ca_position_update.h`](../../src/common/protocol/game/c2s/0x00ca_position_update.h) |
| `0x00CC` | LockTarget | [`src/common/protocol/game/c2s/0x00cc_lock_target.h`](../../src/common/protocol/game/c2s/0x00cc_lock_target.h) |
| `0x00CD` | SetTarget | [`src/common/protocol/game/c2s/0x00cd_set_target.h`](../../src/common/protocol/game/c2s/0x00cd_set_target.h) |
| `0x00CE` | Unknown0xCE | [`src/common/protocol/game/c2s/0x00ce_unknown_0xce.h`](../../src/common/protocol/game/c2s/0x00ce_unknown_0xce.h) |
| `0x00CF` | CountdownRequest | [`src/common/protocol/game/c2s/0x00cf_countdown_request.h`](../../src/common/protocol/game/c2s/0x00cf_countdown_request.h) |
| `0x00D0` |  |  |
| `0x012D` | EventStart | [`src/common/protocol/game/c2s/0x012d_event_start.h`](../../src/common/protocol/game/c2s/0x012d_event_start.h) |
| `0x012E` | EventUpdate | [`src/common/protocol/game/c2s/0x012e_event_update.h`](../../src/common/protocol/game/c2s/0x012e_event_update.h) |
| `0x012F` | ActorWorkUpdate | [`src/common/protocol/game/c2s/0x012f_actor_work_update.h`](../../src/common/protocol/game/c2s/0x012f_actor_work_update.h) |
| `0x0130` |  |  |
| `0x0131` | ItemPackageRequest | [`src/common/protocol/game/c2s/0x0131_item_package_request.h`](../../src/common/protocol/game/c2s/0x0131_item_package_request.h) |
| `0x0132` |  |  |
| `0x0133` | GroupWorkUpdate | [`src/common/protocol/game/c2s/0x0133_group_work_update.h`](../../src/common/protocol/game/c2s/0x0133_group_work_update.h) |
| `0x0134` | SetPlayerTitle | [`src/common/protocol/game/c2s/0x0134_set_player_title.h`](../../src/common/protocol/game/c2s/0x0134_set_player_title.h) |
| `0x0135` | AchievementRateRequest | [`src/common/protocol/game/c2s/0x0135_achievement_rate_request.h`](../../src/common/protocol/game/c2s/0x0135_achievement_rate_request.h) |
| `0x01C3` | StartRecruitingRequest | [`src/common/protocol/game/c2s/0x01c3_start_recruiting_request.h`](../../src/common/protocol/game/c2s/0x01c3_start_recruiting_request.h) |
| `0x01C4` | EndRecruitingRequest | [`src/common/protocol/game/c2s/0x01c4_end_recruiting_request.h`](../../src/common/protocol/game/c2s/0x01c4_end_recruiting_request.h) |
| `0x01C5` | RecruiterStateRequest | [`src/common/protocol/game/c2s/0x01c5_recruiter_state_request.h`](../../src/common/protocol/game/c2s/0x01c5_recruiter_state_request.h) |
| `0x01C6` | RecruitingAccepted | [`src/common/protocol/game/c2s/0x01c6_recruiting_accepted.h`](../../src/common/protocol/game/c2s/0x01c6_recruiting_accepted.h) |
| `0x01C7` | RecruitmentSearchRequest | [`src/common/protocol/game/c2s/0x01c7_recruitment_search_request.h`](../../src/common/protocol/game/c2s/0x01c7_recruitment_search_request.h) |
| `0x01C8` | RecruitmentDetailsRequest | [`src/common/protocol/game/c2s/0x01c8_recruitment_details_request.h`](../../src/common/protocol/game/c2s/0x01c8_recruitment_details_request.h) |
| `0x01C9` | AddBlacklist | [`src/common/protocol/game/c2s/0x01c9_add_blacklist.h`](../../src/common/protocol/game/c2s/0x01c9_add_blacklist.h) |
| `0x01CA` | RemoveBlacklist | [`src/common/protocol/game/c2s/0x01ca_remove_blacklist.h`](../../src/common/protocol/game/c2s/0x01ca_remove_blacklist.h) |
| `0x01CB` | BlacklistRequest | [`src/common/protocol/game/c2s/0x01cb_blacklist_request.h`](../../src/common/protocol/game/c2s/0x01cb_blacklist_request.h) |
| `0x01CC` | AddFriendlist | [`src/common/protocol/game/c2s/0x01cc_add_friendlist.h`](../../src/common/protocol/game/c2s/0x01cc_add_friendlist.h) |
| `0x01CD` | RemoveFriendlist | [`src/common/protocol/game/c2s/0x01cd_remove_friendlist.h`](../../src/common/protocol/game/c2s/0x01cd_remove_friendlist.h) |
| `0x01CE` | FriendlistRequest | [`src/common/protocol/game/c2s/0x01ce_friendlist_request.h`](../../src/common/protocol/game/c2s/0x01ce_friendlist_request.h) |
| `0x01CF` | FriendStatusRequest | [`src/common/protocol/game/c2s/0x01cf_friend_status_request.h`](../../src/common/protocol/game/c2s/0x01cf_friend_status_request.h) |
| `0x01D0` | FaqListRequest | [`src/common/protocol/game/c2s/0x01d0_faq_list_request.h`](../../src/common/protocol/game/c2s/0x01d0_faq_list_request.h) |
| `0x01D1` | FaqBodyRequest | [`src/common/protocol/game/c2s/0x01d1_faq_body_request.h`](../../src/common/protocol/game/c2s/0x01d1_faq_body_request.h) |
| `0x01D2` | GMTicketIssuesRequest | [`src/common/protocol/game/c2s/0x01d2_gm_ticket_issues_request.h`](../../src/common/protocol/game/c2s/0x01d2_gm_ticket_issues_request.h) |
| `0x01D3` | StartGMTicketRequest | [`src/common/protocol/game/c2s/0x01d3_start_gm_ticket_request.h`](../../src/common/protocol/game/c2s/0x01d3_start_gm_ticket_request.h) |
| `0x01D4` | GMTicketRequest | [`src/common/protocol/game/c2s/0x01d4_gm_ticket_request.h`](../../src/common/protocol/game/c2s/0x01d4_gm_ticket_request.h) |
| `0x01D5` | GMSupportTicket | [`src/common/protocol/game/c2s/0x01d5_gm_support_ticket.h`](../../src/common/protocol/game/c2s/0x01d5_gm_support_ticket.h) |
| `0x01D6` | EndGMTicketRequest | [`src/common/protocol/game/c2s/0x01d6_end_gm_ticket_request.h`](../../src/common/protocol/game/c2s/0x01d6_end_gm_ticket_request.h) |
| `0x01D7` | ItemSearchRetainerRequest | [`src/common/protocol/game/c2s/0x01d7_item_search_retainer_request.h`](../../src/common/protocol/game/c2s/0x01d7_item_search_retainer_request.h) |
| `0x01D8` | ItemSearchListRequest | [`src/common/protocol/game/c2s/0x01d8_item_search_list_request.h`](../../src/common/protocol/game/c2s/0x01d8_item_search_list_request.h) |
| `0x01D9` | ItemSearchPriceRequest | [`src/common/protocol/game/c2s/0x01d9_item_search_price_request.h`](../../src/common/protocol/game/c2s/0x01d9_item_search_price_request.h) |
| `0x01DA` | ItemSearchHistoryRequest | [`src/common/protocol/game/c2s/0x01da_item_search_history_request.h`](../../src/common/protocol/game/c2s/0x01da_item_search_history_request.h) |
| `0x01DB` |  |  |
| `0x01DC` | PlayerSearchProfile | [`src/common/protocol/game/c2s/0x01dc_player_search_profile.h`](../../src/common/protocol/game/c2s/0x01dc_player_search_profile.h) |
| `0x01DD` | PlayerSearchRequest | [`src/common/protocol/game/c2s/0x01dd_player_search_request.h`](../../src/common/protocol/game/c2s/0x01dd_player_search_request.h) |
| `0x01DE` | ItemSearchPurchaseRequest | [`src/common/protocol/game/c2s/0x01de_item_search_purchase_request.h`](../../src/common/protocol/game/c2s/0x01de_item_search_purchase_request.h) |
| `0x01DF` | ItemSearchTextRequest | [`src/common/protocol/game/c2s/0x01df_item_search_text_request.h`](../../src/common/protocol/game/c2s/0x01df_item_search_text_request.h) |

## Map clientbound

| Opcode | Name | Packet source |
|---:|---|---|
| `0x0001` | Pong | [`src/common/protocol/game/s2c/0x0001_pong.h`](../../src/common/protocol/game/s2c/0x0001_pong.h) |
| `0x0002` | Unknown0x02 | [`src/common/protocol/game/s2c/0x0002_unknown_0x02.h`](../../src/common/protocol/game/s2c/0x0002_unknown_0x02.h) |
| `0x0003` | SendMessage | [`src/common/protocol/game/s2c/0x0003_send_message.h`](../../src/common/protocol/game/s2c/0x0003_send_message.h) |
| `0x0004` |  |  |
| `0x0005` | SetMap | [`src/common/protocol/game/s2c/0x0005_set_map.h`](../../src/common/protocol/game/s2c/0x0005_set_map.h) |
| `0x0006` | MassDeleteActorStart | [`src/common/protocol/game/s2c/0x0006_mass_delete_actor_start.h`](../../src/common/protocol/game/s2c/0x0006_mass_delete_actor_start.h) |
| `0x0007` | DeleteAllActors | [`src/common/protocol/game/s2c/0x0007_delete_all_actors.h`](../../src/common/protocol/game/s2c/0x0007_delete_all_actors.h) |
| `0x0008` | MassDeleteActorX11 | [`src/common/protocol/game/s2c/mass_delete_actor.cpp`](../../src/common/protocol/game/s2c/mass_delete_actor.cpp) |
| `0x0009` | MassDeleteActorX16 | [`src/common/protocol/game/s2c/mass_delete_actor.cpp`](../../src/common/protocol/game/s2c/mass_delete_actor.cpp) |
| `0x000A` | MassDeleteActorX32 | [`src/common/protocol/game/s2c/mass_delete_actor.cpp`](../../src/common/protocol/game/s2c/mass_delete_actor.cpp) |
| `0x000B` | MassDeleteActorX64 | [`src/common/protocol/game/s2c/mass_delete_actor.cpp`](../../src/common/protocol/game/s2c/mass_delete_actor.cpp) |
| `0x000C` | SetMusic | [`src/common/protocol/game/s2c/0x000c_set_music.h`](../../src/common/protocol/game/s2c/0x000c_set_music.h) |
| `0x000D` | SetWeather | [`src/common/protocol/game/s2c/0x000d_set_weather.h`](../../src/common/protocol/game/s2c/0x000d_set_weather.h) |
| `0x000E` | Logout | [`src/common/protocol/game/s2c/0x000e_logout.h`](../../src/common/protocol/game/s2c/0x000e_logout.h) |
| `0x000F` | Unknown0xF | [`src/common/protocol/game/s2c/0x000f_unknown_0xf.h`](../../src/common/protocol/game/s2c/0x000f_unknown_0xf.h) |
| `0x0010` | SetDalamud | [`src/common/protocol/game/s2c/0x0010_set_dalamud.h`](../../src/common/protocol/game/s2c/0x0010_set_dalamud.h) |
| `0x0011` | Quit | [`src/common/protocol/game/s2c/0x0011_quit.h`](../../src/common/protocol/game/s2c/0x0011_quit.h) |
| `0x00CA` | AddActor | [`src/common/protocol/game/s2c/0x00ca_add_actor.h`](../../src/common/protocol/game/s2c/0x00ca_add_actor.h) |
| `0x00CB` | RemoveActor | [`src/common/protocol/game/s2c/0x00cb_remove_actor.h`](../../src/common/protocol/game/s2c/0x00cb_remove_actor.h) |
| `0x00CC` | ActorInstantiate | [`src/common/protocol/game/s2c/0x00cc_actor_instantiate.h`](../../src/common/protocol/game/s2c/0x00cc_actor_instantiate.h) |
| `0x00CD` |  |  |
| `0x00CE` | SetActorPosition | [`src/common/protocol/game/s2c/0x00ce_set_actor_position.h`](../../src/common/protocol/game/s2c/0x00ce_set_actor_position.h) |
| `0x00CF` | MoveActorToPosition | [`src/common/protocol/game/s2c/0x00cf_move_actor_to_position.h`](../../src/common/protocol/game/s2c/0x00cf_move_actor_to_position.h) |
| `0x00D0` | SetActorSpeed | [`src/common/protocol/game/s2c/0x00d0_set_actor_speed.h`](../../src/common/protocol/game/s2c/0x00d0_set_actor_speed.h) |
| `0x00D2` |  |  |
| `0x00D3` | SetActorTargetAnimated | [`src/common/protocol/game/s2c/0x00d3_set_actor_target_animated.h`](../../src/common/protocol/game/s2c/0x00d3_set_actor_target_animated.h) |
| `0x00D4` |  |  |
| `0x00D5` |  |  |
| `0x00D6` | SetActorAppearance | [`src/common/protocol/game/s2c/0x00d6_set_actor_appearance.h`](../../src/common/protocol/game/s2c/0x00d6_set_actor_appearance.h) |
| `0x00D7` | Unknown0xD7 |  |
| `0x00D8` | SetActorBGProperties | [`src/common/protocol/game/s2c/0x00d8_set_actor_bg_properties.h`](../../src/common/protocol/game/s2c/0x00d8_set_actor_bg_properties.h) |
| `0x00D9` | PlayBGAnimation | [`src/common/protocol/game/s2c/0x00d9_play_bg_animation.h`](../../src/common/protocol/game/s2c/0x00d9_play_bg_animation.h) |
| `0x00DA` | Unknown0xDA | [`src/common/protocol/game/s2c/0x00da_unknown_0xda.h`](../../src/common/protocol/game/s2c/0x00da_unknown_0xda.h) |
| `0x00DB` | SetActorTarget | [`src/common/protocol/game/s2c/0x00db_set_actor_target.h`](../../src/common/protocol/game/s2c/0x00db_set_actor_target.h) |
| `0x00DC` |  |  |
| `0x00DD` |  |  |
| `0x00DE` | ResetHead | [`src/common/protocol/game/s2c/0x00de_reset_head.h`](../../src/common/protocol/game/s2c/0x00de_reset_head.h) |
| `0x00DF` |  |  |
| `0x00E1` | Unknown0xE1 | [`src/common/protocol/game/s2c/0x00e1_unknown_0xe1.h`](../../src/common/protocol/game/s2c/0x00e1_unknown_0xe1.h) |
| `0x00E2` | Unknown0xE2 | [`src/common/protocol/game/s2c/0x00e2_unknown_0xe2.h`](../../src/common/protocol/game/s2c/0x00e2_unknown_0xe2.h) |
| `0x00E3` | SetActorQuestGraphic | [`src/common/protocol/game/s2c/0x00e3_set_actor_quest_graphic.h`](../../src/common/protocol/game/s2c/0x00e3_set_actor_quest_graphic.h) |
| `0x00E4` | SetSheathedWeaponHidden | [`src/common/protocol/game/s2c/0x00e4_set_sheathed_weapon_hidden.h`](../../src/common/protocol/game/s2c/0x00e4_set_sheathed_weapon_hidden.h) |
| `0x00E5` | StartCountdown | [`src/common/protocol/game/s2c/0x00e5_start_countdown.h`](../../src/common/protocol/game/s2c/0x00e5_start_countdown.h) |
| `0x012C` |  |  |
| `0x012E` | SetTalkEventCondition | [`src/common/protocol/game/s2c/0x012e_set_talk_event_condition.h`](../../src/common/protocol/game/s2c/0x012e_set_talk_event_condition.h) |
| `0x012F` | KickEvent | [`src/common/protocol/game/s2c/0x012f_kick_event.h`](../../src/common/protocol/game/s2c/0x012f_kick_event.h) |
| `0x0130` | RunEventFunction | [`src/common/protocol/game/s2c/0x0130_run_event_function.h`](../../src/common/protocol/game/s2c/0x0130_run_event_function.h) |
| `0x0131` | EndEvent | [`src/common/protocol/game/s2c/0x0131_end_event.h`](../../src/common/protocol/game/s2c/0x0131_end_event.h) |
| `0x0132` | Unknown0x132 | [`src/common/protocol/game/s2c/0x0132_unknown_0x132.h`](../../src/common/protocol/game/s2c/0x0132_unknown_0x132.h) |
| `0x0133` | UserData | [`src/common/protocol/game/s2c/0x0133_user_data.h`](../../src/common/protocol/game/s2c/0x0133_user_data.h) |
| `0x0134` | SetActorState | [`src/common/protocol/game/s2c/0x0134_set_actor_state.h`](../../src/common/protocol/game/s2c/0x0134_set_actor_state.h) |
| `0x0135` |  |  |
| `0x0136` | SetEventStatus | [`src/common/protocol/game/s2c/0x0136_set_event_status.h`](../../src/common/protocol/game/s2c/0x0136_set_event_status.h) |
| `0x0137` | SetActorProperty | [`src/common/protocol/game/s2c/0x0137_set_actor_property.h`](../../src/common/protocol/game/s2c/0x0137_set_actor_property.h) |
| `0x0138` |  |  |
| `0x0139` | CommandResultX01 | [`src/common/protocol/game/s2c/command_results.cpp`](../../src/common/protocol/game/s2c/command_results.cpp) |
| `0x013A` | CommandResultX10 | [`src/common/protocol/game/s2c/command_results.cpp`](../../src/common/protocol/game/s2c/command_results.cpp) |
| `0x013B` | CommandResultX18 | [`src/common/protocol/game/s2c/command_results.cpp`](../../src/common/protocol/game/s2c/command_results.cpp) |
| `0x013C` | CommandResultX00 | [`src/common/protocol/game/s2c/0x013c_command_result_x00.h`](../../src/common/protocol/game/s2c/0x013c_command_result_x00.h) |
| `0x013D` | SetDisplayName | [`src/common/protocol/game/s2c/0x013d_set_display_name.h`](../../src/common/protocol/game/s2c/0x013d_set_display_name.h) |
| `0x0143` | DeleteGroup | [`src/common/protocol/game/s2c/0x0143_delete_group.h`](../../src/common/protocol/game/s2c/0x0143_delete_group.h) |
| `0x0144` | SetActorSubStat | [`src/common/protocol/game/s2c/0x0144_set_actor_sub_stat.h`](../../src/common/protocol/game/s2c/0x0144_set_actor_sub_stat.h) |
| `0x0145` | SetActorIcon | [`src/common/protocol/game/s2c/0x0145_set_actor_icon.h`](../../src/common/protocol/game/s2c/0x0145_set_actor_icon.h) |
| `0x0146` | InventorySetBegin | [`src/common/protocol/game/s2c/0x0146_inventory_set_begin.h`](../../src/common/protocol/game/s2c/0x0146_inventory_set_begin.h) |
| `0x0147` | InventorySetEnd | [`src/common/protocol/game/s2c/0x0147_inventory_set_end.h`](../../src/common/protocol/game/s2c/0x0147_inventory_set_end.h) |
| `0x0148` | InventoryListX01 | [`src/common/protocol/game/s2c/inventory_list.cpp`](../../src/common/protocol/game/s2c/inventory_list.cpp) |
| `0x0149` | InventoryListX08 | [`src/common/protocol/game/s2c/inventory_list.cpp`](../../src/common/protocol/game/s2c/inventory_list.cpp) |
| `0x014A` | InventoryListX16 | [`src/common/protocol/game/s2c/inventory_list.cpp`](../../src/common/protocol/game/s2c/inventory_list.cpp) |
| `0x014B` | InventoryListX32 | [`src/common/protocol/game/s2c/inventory_list.cpp`](../../src/common/protocol/game/s2c/inventory_list.cpp) |
| `0x014C` | InventoryListX64 | [`src/common/protocol/game/s2c/inventory_list.cpp`](../../src/common/protocol/game/s2c/inventory_list.cpp) |
| `0x014D` | LinkedItemListX01 | [`src/common/protocol/game/s2c/linked_item_list.cpp`](../../src/common/protocol/game/s2c/linked_item_list.cpp) |
| `0x014E` | LinkedItemListX08 | [`src/common/protocol/game/s2c/linked_item_list.cpp`](../../src/common/protocol/game/s2c/linked_item_list.cpp) |
| `0x014F` | LinkedItemListX16 | [`src/common/protocol/game/s2c/linked_item_list.cpp`](../../src/common/protocol/game/s2c/linked_item_list.cpp) |
| `0x0150` | LinkedItemListX32 | [`src/common/protocol/game/s2c/linked_item_list.cpp`](../../src/common/protocol/game/s2c/linked_item_list.cpp) |
| `0x0151` | LinkedItemListX64 | [`src/common/protocol/game/s2c/linked_item_list.cpp`](../../src/common/protocol/game/s2c/linked_item_list.cpp) |
| `0x0152` | InventoryRemoveX01 | [`src/common/protocol/game/s2c/inventory_remove.cpp`](../../src/common/protocol/game/s2c/inventory_remove.cpp) |
| `0x0153` | InventoryRemoveX08 | [`src/common/protocol/game/s2c/inventory_remove.cpp`](../../src/common/protocol/game/s2c/inventory_remove.cpp) |
| `0x0154` | InventoryRemoveX16 | [`src/common/protocol/game/s2c/inventory_remove.cpp`](../../src/common/protocol/game/s2c/inventory_remove.cpp) |
| `0x0155` | InventoryRemoveX32 | [`src/common/protocol/game/s2c/inventory_remove.cpp`](../../src/common/protocol/game/s2c/inventory_remove.cpp) |
| `0x0156` | InventoryRemoveX64 | [`src/common/protocol/game/s2c/inventory_remove.cpp`](../../src/common/protocol/game/s2c/inventory_remove.cpp) |
| `0x0157` | GameMessageWithActor1 | [`src/common/protocol/game/s2c/game_message_variants.cpp`](../../src/common/protocol/game/s2c/game_message_variants.cpp) |
| `0x0158` | GameMessageWithActor2 | [`src/common/protocol/game/s2c/game_message_variants.cpp`](../../src/common/protocol/game/s2c/game_message_variants.cpp) |
| `0x0159` | GameMessageWithActor3 | [`src/common/protocol/game/s2c/game_message_variants.cpp`](../../src/common/protocol/game/s2c/game_message_variants.cpp) |
| `0x015A` | GameMessageWithActor4 | [`src/common/protocol/game/s2c/game_message_variants.cpp`](../../src/common/protocol/game/s2c/game_message_variants.cpp) |
| `0x015B` | GameMessageWithActor5 | [`src/common/protocol/game/s2c/game_message_variants.cpp`](../../src/common/protocol/game/s2c/game_message_variants.cpp) |
| `0x015C` | GameMessageCustomSender1 | [`src/common/protocol/game/s2c/game_message_variants.cpp`](../../src/common/protocol/game/s2c/game_message_variants.cpp) |
| `0x015D` | GameMessageCustomSender2 | [`src/common/protocol/game/s2c/game_message_variants.cpp`](../../src/common/protocol/game/s2c/game_message_variants.cpp) |
| `0x015E` | GameMessageCustomSender3 | [`src/common/protocol/game/s2c/game_message_variants.cpp`](../../src/common/protocol/game/s2c/game_message_variants.cpp) |
| `0x015F` | GameMessageCustomSender4 | [`src/common/protocol/game/s2c/game_message_variants.cpp`](../../src/common/protocol/game/s2c/game_message_variants.cpp) |
| `0x0160` | GameMessageCustomSender5 | [`src/common/protocol/game/s2c/game_message_variants.cpp`](../../src/common/protocol/game/s2c/game_message_variants.cpp) |
| `0x0161` | GameMessageDisplayIdSender1 | [`src/common/protocol/game/s2c/game_message_variants.cpp`](../../src/common/protocol/game/s2c/game_message_variants.cpp) |
| `0x0162` | GameMessageDisplayIdSender2 | [`src/common/protocol/game/s2c/game_message_variants.cpp`](../../src/common/protocol/game/s2c/game_message_variants.cpp) |
| `0x0163` | GameMessageDisplayIdSender3 | [`src/common/protocol/game/s2c/game_message_variants.cpp`](../../src/common/protocol/game/s2c/game_message_variants.cpp) |
| `0x0164` | GameMessageDisplayIdSender4 | [`src/common/protocol/game/s2c/game_message_variants.cpp`](../../src/common/protocol/game/s2c/game_message_variants.cpp) |
| `0x0165` | GameMessageDisplayIdSender5 | [`src/common/protocol/game/s2c/game_message_variants.cpp`](../../src/common/protocol/game/s2c/game_message_variants.cpp) |
| `0x0166` | GameMessageWithoutActor1 | [`src/common/protocol/game/s2c/game_message_variants.cpp`](../../src/common/protocol/game/s2c/game_message_variants.cpp) |
| `0x0167` | GameMessageWithoutActor2 | [`src/common/protocol/game/s2c/game_message_variants.cpp`](../../src/common/protocol/game/s2c/game_message_variants.cpp) |
| `0x0168` | GameMessageWithoutActor3 | [`src/common/protocol/game/s2c/game_message_variants.cpp`](../../src/common/protocol/game/s2c/game_message_variants.cpp) |
| `0x0169` | GameMessageWithoutActor4 | [`src/common/protocol/game/s2c/game_message_variants.cpp`](../../src/common/protocol/game/s2c/game_message_variants.cpp) |
| `0x016A` | GameMessageWithoutActor5 | [`src/common/protocol/game/s2c/game_message_variants.cpp`](../../src/common/protocol/game/s2c/game_message_variants.cpp) |
| `0x016B` | SetNoticeEventCondition | [`src/common/protocol/game/s2c/0x016b_set_notice_event_condition.h`](../../src/common/protocol/game/s2c/0x016b_set_notice_event_condition.h) |
| `0x016C` | SetEmoteEventCondition | [`src/common/protocol/game/s2c/0x016c_set_emote_event_condition.h`](../../src/common/protocol/game/s2c/0x016c_set_emote_event_condition.h) |
| `0x016D` | InventoryBeginChange | [`src/common/protocol/game/s2c/0x016d_inventory_begin_change.h`](../../src/common/protocol/game/s2c/0x016d_inventory_begin_change.h) |
| `0x016E` | InventoryEndChange | [`src/common/protocol/game/s2c/0x016e_inventory_end_change.h`](../../src/common/protocol/game/s2c/0x016e_inventory_end_change.h) |
| `0x016F` | SetPushEventConditionWithCircle | [`src/common/protocol/game/s2c/0x016f_set_push_event_condition_with_circle.h`](../../src/common/protocol/game/s2c/0x016f_set_push_event_condition_with_circle.h) |
| `0x0170` | SetPushEventConditionWithFan | [`src/common/protocol/game/s2c/0x0170_set_push_event_condition_with_fan.h`](../../src/common/protocol/game/s2c/0x0170_set_push_event_condition_with_fan.h) |
| `0x0171` |  |  |
| `0x0172` |  |  |
| `0x0173` |  |  |
| `0x0174` |  |  |
| `0x0175` | SetPushEventConditionWithTriggerBox | [`src/common/protocol/game/s2c/0x0175_set_push_event_condition_with_trigger_box.h`](../../src/common/protocol/game/s2c/0x0175_set_push_event_condition_with_trigger_box.h) |
| `0x0176` |  |  |
| `0x0177` | SetActorStatus | [`src/common/protocol/game/s2c/0x0177_set_actor_status.h`](../../src/common/protocol/game/s2c/0x0177_set_actor_status.h) |
| `0x0179` | SetActorStatusAll | [`src/common/protocol/game/s2c/0x0179_set_actor_status_all.h`](../../src/common/protocol/game/s2c/0x0179_set_actor_status_all.h) |
| `0x017A` | SynchGroupWorkValues | [`src/common/protocol/game/s2c/0x017a_synch_group_work_values.h`](../../src/common/protocol/game/s2c/0x017a_synch_group_work_values.h) |
| `0x017B` | ChangeShadowActorFlag | [`src/common/protocol/game/s2c/0x017b_change_shadow_actor_flag.h`](../../src/common/protocol/game/s2c/0x017b_change_shadow_actor_flag.h) |
| `0x017C` | GroupHeader | [`src/common/protocol/game/s2c/0x017c_group_header.h`](../../src/common/protocol/game/s2c/0x017c_group_header.h) |
| `0x017D` | GroupMembersBegin | [`src/common/protocol/game/s2c/0x017d_group_members_begin.h`](../../src/common/protocol/game/s2c/0x017d_group_members_begin.h) |
| `0x017E` | GroupMembersEnd | [`src/common/protocol/game/s2c/0x017e_group_members_end.h`](../../src/common/protocol/game/s2c/0x017e_group_members_end.h) |
| `0x017F` | GroupMembersX08 | [`src/common/protocol/game/s2c/group_members.cpp`](../../src/common/protocol/game/s2c/group_members.cpp) |
| `0x0180` | GroupMembersX16 | [`src/common/protocol/game/s2c/group_members.cpp`](../../src/common/protocol/game/s2c/group_members.cpp) |
| `0x0181` | GroupMembersX32 | [`src/common/protocol/game/s2c/group_members.cpp`](../../src/common/protocol/game/s2c/group_members.cpp) |
| `0x0182` | GroupMembersX64 | [`src/common/protocol/game/s2c/group_members.cpp`](../../src/common/protocol/game/s2c/group_members.cpp) |
| `0x0183` | ContentMembersX08 | [`src/common/protocol/game/s2c/content_members.cpp`](../../src/common/protocol/game/s2c/content_members.cpp) |
| `0x0184` | ContentMembersX16 | [`src/common/protocol/game/s2c/content_members.cpp`](../../src/common/protocol/game/s2c/content_members.cpp) |
| `0x0185` | ContentMembersX32 | [`src/common/protocol/game/s2c/content_members.cpp`](../../src/common/protocol/game/s2c/content_members.cpp) |
| `0x0186` | ContentMembersX64 | [`src/common/protocol/game/s2c/content_members.cpp`](../../src/common/protocol/game/s2c/content_members.cpp) |
| `0x0187` | SetOccupancyGroup | [`src/common/protocol/game/s2c/0x0187_set_occupancy_group.h`](../../src/common/protocol/game/s2c/0x0187_set_occupancy_group.h) |
| `0x0188` | CreateNamedGroup | [`src/common/protocol/game/s2c/0x0188_create_named_group.h`](../../src/common/protocol/game/s2c/0x0188_create_named_group.h) |
| `0x0189` | CreateNamedGroupMultiple | [`src/common/protocol/game/s2c/0x0189_create_named_group_multiple.h`](../../src/common/protocol/game/s2c/0x0189_create_named_group_multiple.h) |
| `0x018A` | Unknown0x18A | [`src/common/protocol/game/s2c/0x018a_unknown_0x18a.h`](../../src/common/protocol/game/s2c/0x018a_unknown_0x18a.h) |
| `0x018B` | SetGroupLayoutId | [`src/common/protocol/game/s2c/0x018b_set_group_layout_id.h`](../../src/common/protocol/game/s2c/0x018b_set_group_layout_id.h) |
| `0x018C` |  |  |
| `0x018D` | PartyMapMarkerUpdate | [`src/common/protocol/game/s2c/0x018d_party_map_marker_update.h`](../../src/common/protocol/game/s2c/0x018d_party_map_marker_update.h) |
| `0x018E` | SetRetainerStar | [`src/common/protocol/game/s2c/0x018e_set_retainer_star.h`](../../src/common/protocol/game/s2c/0x018e_set_retainer_star.h) |
| `0x018F` | Unknown0x18F |  |
| `0x0190` | Unknown0x190 |  |
| `0x0191` | Unknown0x191 |  |
| `0x0192` | SendAddictionLimitMessage | [`src/common/protocol/game/s2c/0x0192_send_addiction_limit_message.h`](../../src/common/protocol/game/s2c/0x0192_send_addiction_limit_message.h) |
| `0x0193` | SetControlState | [`src/common/protocol/game/s2c/0x0193_set_control_state.h`](../../src/common/protocol/game/s2c/0x0193_set_control_state.h) |
| `0x0194` | SetGrandCompany | [`src/common/protocol/game/s2c/0x0194_set_grand_company.h`](../../src/common/protocol/game/s2c/0x0194_set_grand_company.h) |
| `0x0195` | SetEnmityIndicator | [`src/common/protocol/game/s2c/0x0195_set_enmity_indicator.h`](../../src/common/protocol/game/s2c/0x0195_set_enmity_indicator.h) |
| `0x0196` | SetSpecialEventWork | [`src/common/protocol/game/s2c/0x0196_set_special_event_work.h`](../../src/common/protocol/game/s2c/0x0196_set_special_event_work.h) |
| `0x0197` | ChocoboGrade | [`src/common/protocol/game/s2c/0x0197_chocobo_grade.h`](../../src/common/protocol/game/s2c/0x0197_chocobo_grade.h) |
| `0x0198` | SetChocoboName | [`src/common/protocol/game/s2c/0x0198_set_chocobo_name.h`](../../src/common/protocol/game/s2c/0x0198_set_chocobo_name.h) |
| `0x0199` | SetHasChocobo | [`src/common/protocol/game/s2c/0x0199_set_has_chocobo.h`](../../src/common/protocol/game/s2c/0x0199_set_has_chocobo.h) |
| `0x019A` | SetCompletedAchievements | [`src/common/protocol/game/s2c/0x019a_set_completed_achievements.h`](../../src/common/protocol/game/s2c/0x019a_set_completed_achievements.h) |
| `0x019B` | SetLatestAchievements | [`src/common/protocol/game/s2c/0x019b_set_latest_achievements.h`](../../src/common/protocol/game/s2c/0x019b_set_latest_achievements.h) |
| `0x019C` | SetAchievementPoints | [`src/common/protocol/game/s2c/0x019c_set_achievement_points.h`](../../src/common/protocol/game/s2c/0x019c_set_achievement_points.h) |
| `0x019D` | SetPlayerTitle | [`src/common/protocol/game/s2c/0x019d_set_player_title.h`](../../src/common/protocol/game/s2c/0x019d_set_player_title.h) |
| `0x019E` | AchievementEarned | [`src/common/protocol/game/s2c/0x019e_achievement_earned.h`](../../src/common/protocol/game/s2c/0x019e_achievement_earned.h) |
| `0x019F` | AchievementAchievedCount | [`src/common/protocol/game/s2c/0x019f_achievement_achieved_count.h`](../../src/common/protocol/game/s2c/0x019f_achievement_achieved_count.h) |
| `0x01A0` | SetCurrentMountGoobbue | [`src/common/protocol/game/s2c/0x01a0_set_current_mount_goobbue.h`](../../src/common/protocol/game/s2c/0x01a0_set_current_mount_goobbue.h) |
| `0x01A1` | VehicleGrade | [`src/common/protocol/game/s2c/0x01a1_vehicle_grade.h`](../../src/common/protocol/game/s2c/0x01a1_vehicle_grade.h) |
| `0x01A2` |  |  |
| `0x01A3` | SetCutsceneBook | [`src/common/protocol/game/s2c/0x01a3_set_cutscene_book.h`](../../src/common/protocol/game/s2c/0x01a3_set_cutscene_book.h) |
| `0x01A4` | SetCurrentJob | [`src/common/protocol/game/s2c/0x01a4_set_current_job.h`](../../src/common/protocol/game/s2c/0x01a4_set_current_job.h) |
| `0x01A5` | SetPlayerItemStorage | [`src/common/protocol/game/s2c/0x01a5_set_player_item_storage.h`](../../src/common/protocol/game/s2c/0x01a5_set_player_item_storage.h) |
| `0x01A6` |  |  |
| `0x01A7` | SetPlayerDream | [`src/common/protocol/game/s2c/0x01a7_set_player_dream.h`](../../src/common/protocol/game/s2c/0x01a7_set_player_dream.h) |
| `0x01A8` |  |  |
| `0x01C2` |  |  |
| `0x01C3` | StartRecruitingResponse | [`src/common/protocol/game/s2c/0x01c3_start_recruiting_response.h`](../../src/common/protocol/game/s2c/0x01c3_start_recruiting_response.h) |
| `0x01C4` | EndRecruitment | [`src/common/protocol/game/s2c/0x01c4_end_recruitment.h`](../../src/common/protocol/game/s2c/0x01c4_end_recruitment.h) |
| `0x01C5` | RecruiterState | [`src/common/protocol/game/s2c/0x01c5_recruiter_state.h`](../../src/common/protocol/game/s2c/0x01c5_recruiter_state.h) |
| `0x01C6` | RecruitmentAcceptanceAnswer | [`src/common/protocol/game/s2c/0x01c6_recruitment_acceptance_answer.h`](../../src/common/protocol/game/s2c/0x01c6_recruitment_acceptance_answer.h) |
| `0x01C7` | RecruitmentSearchResults | [`src/common/protocol/game/s2c/0x01c7_recruitment_search_results.h`](../../src/common/protocol/game/s2c/0x01c7_recruitment_search_results.h) |
| `0x01C8` | CurrentRecruitmentDetails | [`src/common/protocol/game/s2c/0x01c8_current_recruitment_details.h`](../../src/common/protocol/game/s2c/0x01c8_current_recruitment_details.h) |
| `0x01C9` | BlacklistAdded | [`src/common/protocol/game/s2c/0x01c9_blacklist_added.h`](../../src/common/protocol/game/s2c/0x01c9_blacklist_added.h) |
| `0x01CA` | BlacklistRemoved | [`src/common/protocol/game/s2c/0x01ca_blacklist_removed.h`](../../src/common/protocol/game/s2c/0x01ca_blacklist_removed.h) |
| `0x01CB` | SendBlacklist | [`src/common/protocol/game/s2c/0x01cb_send_blacklist.h`](../../src/common/protocol/game/s2c/0x01cb_send_blacklist.h) |
| `0x01CC` | FriendlistAdded | [`src/common/protocol/game/s2c/0x01cc_friendlist_added.h`](../../src/common/protocol/game/s2c/0x01cc_friendlist_added.h) |
| `0x01CD` | FriendlistRemoved | [`src/common/protocol/game/s2c/0x01cd_friendlist_removed.h`](../../src/common/protocol/game/s2c/0x01cd_friendlist_removed.h) |
| `0x01CE` | SendFriendlist | [`src/common/protocol/game/s2c/0x01ce_send_friendlist.h`](../../src/common/protocol/game/s2c/0x01ce_send_friendlist.h) |
| `0x01CF` | FriendStatus | [`src/common/protocol/game/s2c/0x01cf_friend_status.h`](../../src/common/protocol/game/s2c/0x01cf_friend_status.h) |
| `0x01D0` | FaqListResponse | [`src/common/protocol/game/s2c/0x01d0_faq_list_response.h`](../../src/common/protocol/game/s2c/0x01d0_faq_list_response.h) |
| `0x01D1` | FaqBodyResponse | [`src/common/protocol/game/s2c/0x01d1_faq_body_response.h`](../../src/common/protocol/game/s2c/0x01d1_faq_body_response.h) |
| `0x01D2` | IssueListResponse | [`src/common/protocol/game/s2c/0x01d2_issue_list_response.h`](../../src/common/protocol/game/s2c/0x01d2_issue_list_response.h) |
| `0x01D3` | StartGMTicket | [`src/common/protocol/game/s2c/0x01d3_start_gm_ticket.h`](../../src/common/protocol/game/s2c/0x01d3_start_gm_ticket.h) |
| `0x01D4` | GMTicket | [`src/common/protocol/game/s2c/0x01d4_gm_ticket.h`](../../src/common/protocol/game/s2c/0x01d4_gm_ticket.h) |
| `0x01D5` | GMTicketSentResponse | [`src/common/protocol/game/s2c/0x01d5_gm_ticket_sent_response.h`](../../src/common/protocol/game/s2c/0x01d5_gm_ticket_sent_response.h) |
| `0x01D6` | EndGMTicket | [`src/common/protocol/game/s2c/0x01d6_end_gm_ticket.h`](../../src/common/protocol/game/s2c/0x01d6_end_gm_ticket.h) |
| `0x01D7` | ItemSearchResultsBegin | [`src/common/protocol/game/s2c/0x01d7_item_search_results_begin.h`](../../src/common/protocol/game/s2c/0x01d7_item_search_results_begin.h) |
| `0x01D8` | ItemSearchResultsBody | [`src/common/protocol/game/s2c/0x01d8_item_search_results_body.h`](../../src/common/protocol/game/s2c/0x01d8_item_search_results_body.h) |
| `0x01D9` | ItemSearchResultsEnd | [`src/common/protocol/game/s2c/0x01d9_item_search_results_end.h`](../../src/common/protocol/game/s2c/0x01d9_item_search_results_end.h) |
| `0x01DA` | RetainerResultEnd | [`src/common/protocol/game/s2c/0x01da_retainer_result_end.h`](../../src/common/protocol/game/s2c/0x01da_retainer_result_end.h) |
| `0x01DB` | RetainerResultBody | [`src/common/protocol/game/s2c/0x01db_retainer_result_body.h`](../../src/common/protocol/game/s2c/0x01db_retainer_result_body.h) |
| `0x01DC` | RetainerResultUpdate | [`src/common/protocol/game/s2c/0x01dc_retainer_result_update.h`](../../src/common/protocol/game/s2c/0x01dc_retainer_result_update.h) |
| `0x01DD` | RetainerSearchHistory | [`src/common/protocol/game/s2c/0x01dd_retainer_search_history.h`](../../src/common/protocol/game/s2c/0x01dd_retainer_search_history.h) |
| `0x01DE` |  |  |
| `0x01DF` | PlayerSearchInfoResult | [`src/common/protocol/game/s2c/0x01df_player_search_info_result.h`](../../src/common/protocol/game/s2c/0x01df_player_search_info_result.h) |
| `0x01E0` | PlayerSearchCommentResult | [`src/common/protocol/game/s2c/0x01e0_player_search_comment_result.h`](../../src/common/protocol/game/s2c/0x01e0_player_search_comment_result.h) |
| `0x01E1` | ItemSearchClose | [`src/common/protocol/game/s2c/0x01e1_item_search_close.h`](../../src/common/protocol/game/s2c/0x01e1_item_search_close.h) |
| `0x01F4` |  |  |
| `0x01F5` |  |  |
| `0x01F6` |  |  |
| `0x01FD` |  |  |

## World-map backend

| Opcode | Name | Packet source |
|---:|---|---|
| `0x1000` |  |  |
| `0x1001` |  |  |
| `0x1002` |  |  |
| `0x1003` |  |  |
| `0x100A` |  |  |
| `0x1010` |  |  |
| `0x1011` |  |  |
| `0x1020` |  |  |
| `0x1021` |  |  |
| `0x1022` |  |  |
| `0x1023` |  |  |
| `0x1025` |  |  |
| `0x1026` |  |  |
| `0x1027` |  |  |
| `0x1028` |  |  |
| `0x1029` |  |  |
| `0x1030` |  |  |
| `0x1031` |  |  |
| `0x1032` |  |  |
| `0x1FFF` |  |  |
