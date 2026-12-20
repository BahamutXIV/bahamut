# Command identity evidence

`crafting_identities.csv` preserves the `id` and `name_en` fields for all 52
synthesis abilities and the separate gathering identity 29733 from the decoded
client command catalog, `xivl-client-data:derived/command_battle_params.csv`.
The source has 1,611 data rows.
Select rows by `id`. Names here are source text, not derived from server enums.
This fixture establishes identities, not effects or crafting probabilities.
[`catalog_enum_tests.py`](../../../python/catalog_enum_tests.py) reads it. Test
selection rules are in [testing](../../../../../docs/testing.md).

The source contains no IDs 29902-29918. The client names 29733
Llymlaen's Ward. Tests assert that the command generator
(`catalog_enum_tests.py`) and the craft command script
(`craft_command_widget_state.lua`) reject 29902, 29910, 29917 and 29918 as
absent identities. They are never runtime aliases or translations.

Negative tests retain these IDs deliberately. Production-source scans
exclude this fixture directory and test code, while checking active catalogs,
generated projections and executable consumers.
