# Actor templates

Actor templates implement shared mob, map object, object, populace, and
retainer class behavior. The startup loader registers their returned tables in
`bahamut.actorTemplate` by client class path. Placement-specific hooks belong
in zone actor files. Keep opaque client choice values labeled at their branches:

```lua
-- Set the home point.
elseif choice == -2 then
```

Keep a short comment about the UI effect beside opaque `callClientFunction` calls.
Document parameter order, return values, and longer contracts in
[`docs/scripting/client-event-functions.md`](../../docs/scripting/client-event-functions.md).
