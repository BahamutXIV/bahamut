# Server

Service boundaries and shared runtime design for the auth, lobby, world, and
map services.

- [Architecture](architecture.md): service ownership, packet boundaries, persistence, and module shape.
- [Session flow](session-flow.md): how login, character selection, routing, and map simulation connect across services.
- [IPC and listeners](ipc-and-listeners.md): how world routes client session traffic to map services over ZeroMQ.
- [Auth](auth.md): the HTTP service that handles account registration and login.
- [Seamless streaming](seamless-streaming.md): zone changes at boundary crossings and actor streaming.
- [Player visibility](player-visibility.md): how each map session tracks and updates the players its client has spawned.

Related pages:

- [Database schema](../database/schema.md)
- [Logging](../logging.md)
