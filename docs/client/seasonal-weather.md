# Seasonal weather resources

Bahamut uses stock Halloween weather for All Saints' Wake and an authored
weather resource for Christmas and Starlight.

| Weather ID | Meaning |
| ---: | --- |
| 8027 | Stock Halloween and All Saints' Wake weather |
| 8032 | Stock Dalamud thunder weather |
| 8033 | Authored Christmas and Starlight weather |

Weather 8027 and 8032 keep their existing stock IDs and condition entries.
Weather 8033 is a Bahamut allocation for the Christmas and Starlight
atmosphere. It is not part of the weather rotation pool or random schedule.

## Client and server selection

The server selects seasonal weather only by the SetWeather ID. It does not
negotiate or detect installed DAT packages. The official overlay package of the
[Bahamut Launcher](https://github.com/BahamutXIV/bahamut-launcher) supplies the
client resources for 8033 and the restored Gridania 8027 atmosphere.
`bahamut-launcher:docs/dat-overlays.md`, Official overlay package, owns
delivery and priority. A client without these files keeps its stock 8027
resources and cannot resolve the intended 8033 binding.

All Saints' Wake always sends stock 8027 to its city zones while the event is
active. The event has no weather ID override setting. The GM weather command
accepts `ALL_SAINTS_WAKE` or `8027`, `STARLIGHT` or `8033`, and
`DALAMUD_THUNDER` or `8032`. These are personal weather previews. No calendar
event selects 8033. The binding adds no Christmas event calendar, NPC
population or reward lifecycle.

## Client resources

The 8033 resources supply the Christmas and Starlight atmosphere through
separate bindings. The resource keys, the original 8027 resource and the changed
dependencies are recorded in these `xivl-decomp` pages:

- `xivl-decomp:docs/resource/native-seasonal-resource-selection.md`, Original
  registry and seasonal paths.
- `xivl-decomp:docs/resource/limsa-seasonal-weather-extension.md`, Additional
  IDs and resource-key aliases.
- `xivl-decomp:docs/resource/timeline-weather-condition.md`, Queue ID and first
  matching entry.
- `xivl-decomp:docs/resource/gridania-halloween-weather-restoration.md`,
  Restoration and remaining discriminator.
- `xivl-decomp:docs/resource/historical-starlight-weather-inputs.md`,
  Referenced inputs that changed.

## Client acceptance

Client acceptance verifies the 8033 atmosphere and intended decoration in all
three cities, including public and interior arrival, resident activation,
crossing, and reconnect. It also verifies that All Saints' Wake uses stock
8027, including the restored Gridania atmosphere, that Dalamud thunder remains
8032, that event-off restores the weather rotation, and that a client without the
overlay files keeps the stock IDs, condition entries, and resource bytes.
Structural and packet tests cannot establish rendered appearance or every
native resource consumer's compatibility.
