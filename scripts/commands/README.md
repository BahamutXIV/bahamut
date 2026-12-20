# Command scripts

Command scripts implement the client command actors under `client/` and the
GM chat commands under `gm/`. Battle actions live under `scripts/actions/`.

A GM command script opens with a `func:` usage line and a `desc:` line and
declares `cmdprops.permission` and `cmdprops.parameters`. The
[command reference](../../docs/operations/gm-commands.md#command-reference)
is built from those headers. The
[authoring guide](../../docs/scripting/authoring-guide.md#gm-command) shows the
skeleton.

Follow the [shared script rules](../README.md) for comments.
