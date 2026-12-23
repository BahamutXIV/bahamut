# Log-message layouts

The `0x0157` through `0x016A` packets name a text row and carry its parameters.
Three layouts depend on fixed spans the client reads:

- CustomSender (`0x015C` through `0x0160`): the sender field spans `0x08` to
  `0x28` and parameters start at `0x28`. The server cuts a sender name to 31
  bytes, zero-fills the rest of the field and refuses a parameter list over
  `0x40` bytes.
- DisplayIdSender5 (`0x0165`): parameters start at `0x0C` and the client copies
  `0x40` bytes, so the payload is `0x50` bytes. The server refuses a longer
  parameter list.
- WithActor5 (`0x015B`): parameters start at `0x0C` and the client copies
  `0x40` bytes of a `0x50` byte payload. The server refuses a longer parameter
  list.

See `xivl-decomp:docs/script/sendlog-sink-chain.md`, SL-06 Parameters and SL-07
Family arms.
