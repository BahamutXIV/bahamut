# Project scope

Bahamut is an asset-free preservation server for the global Final Fantasy XIV
client version `2012.09.19.0001`, corresponding to game version 1.23b. Retail
behavior for that version is the target.

## Client and launcher

The server pairs with that client version only. Connect with the companion
[Bahamut Launcher](https://github.com/BahamutXIV/bahamut-launcher), which you
can download from its
[releases page](https://github.com/BahamutXIV/bahamut-launcher/releases). The
launcher owns client installation and server profiles. The repository does not
provide client files.

## Asset boundary

The repository does not distribute client executables, game data archives,
captures, packet dumps, credentials, or other material that contributors do not
have the right to redistribute. Derived facts and tables may be included when
their provenance is recorded and their contents do not reproduce protected
client assets.

## Optional modules

[Content modules](../modules/README.md) are optional and off by default. A
module may add custom content that is not retail behavior. Such content stays
inside its module, follows the asset boundary above, and is never presented
as retail behavior.

## Evidence standard

Behavior and data claims must be supported by the best available evidence.
[evidence.md](evidence.md) defines priority and conflict rules for the repository.
Uncertainty stays explicit. An unsupported assumption is not promoted as
retail behavior.

## Contributions

Contributions may cover server code, SQL, Lua content, tests, documentation,
portable tooling, and corrections supported by evidence within the target version and
asset boundary. Contributors are responsible for everything they submit,
regardless of the tools used.
