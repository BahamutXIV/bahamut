# Auth server

`bahamut_auth` handles account registration and login over HTTP. It owns
account and login-session data. It does not handle the FFXIV protocol.

The launcher sends credentials to this service before starting the client. A
successful login returns a session id that the launcher passes to the client.
The lobby resolves that id to an account before returning the character list.

## Service boundary

The auth service is built from [`src/auth/`](../../src/auth/). It uses the
vendored cpp-httplib listener and the shared MariaDB connection.

HTTP is outside the game protocol. The server and companion launcher own this
interface.

`--no-db` starts only the health endpoint. Database startup failure is fatal
without that flag. Bind overrides and argument handling are defined in
[`src/auth/main.cpp`](../../src/auth/main.cpp).

## Password storage

Passwords use Argon2id through
[`Argon2Hasher`](../../src/common/crypto/argon2_hasher.h). Stored values use the
PHC string format and include a fresh random salt.

Verification rejects empty or malformed hashes. An unknown username still runs
Argon2id against the sentinel in
[`dummy_hash.h`](../../src/auth/dummy_hash.h). This keeps the unknown-user path
close to the cost of a normal password check.

## Data ownership

Account identity and password hashes live in
[`accounts.sql`](../../sql/accounts.sql). Usernames are unique under the table
collation.

Launcher sessions live in
[`accounts_sessions.sql`](../../sql/accounts_sessions.sql). The lobby accepts
only an unexpired session. This table is separate from the service handoff
sessions used by lobby, world, and map.

Bans live in [`accounts_banned.sql`](../../sql/accounts_banned.sql). Login
audit rows live in [`account_ip_record.sql`](../../sql/account_ip_record.sql).
The SQL files are canonical for columns, keys, and time fields.

## HTTP interface

The service implements these five endpoints and no others.

| Method | Path | Purpose |
|---|---|---|
| GET | `/healthz` | Report service health |
| POST | `/api/v1/accounts` | Register an account |
| POST | `/api/v1/sessions` | Log in and create a session |
| GET | `/api/v1/sessions/current` | Validate a retained session |
| POST | `/api/v1/admin/reset-lockout` | Clear an in-memory lockout |

There is no logout or session revocation endpoint. `DELETE
/api/v1/sessions/<session_id>` is not routed. A session ends when its expiry
passes.

With `--no-db`, only `/healthz` is registered.

The endpoint headers under
[`src/auth/endpoints/`](../../src/auth/endpoints/) own paths and wire constants.
Request parsing and error serialization live in
[`json_io.h`](../../src/auth/json_io.h) and
[`api_error.h`](../../src/auth/api_error.h).

### Request and error format

Request bodies are one flat JSON object. Values must be strings or scalars. A
nested object or array, a malformed body, a body that is not an object, a byte
order mark or an embedded NUL returns `validation_error`. A required field that
is missing or is not a string also returns `validation_error`. Unknown fields
are ignored.

Errors from the account, session and admin endpoints use this envelope:

```json
{"error":{"code":"invalid_credentials","message":"..."}}
```

`message` is human-readable text. Clients branch on `code`. Every error
response is `application/json`.

| Code | HTTP status | Meaning |
|---|---:|---|
| `validation_error` | 400 | The body or a field is invalid. |
| `invalid_credentials` | 401 | The login failed. |
| `forbidden` | 403 | The caller is not allowed. Only the admin endpoint returns it. |
| `username_taken` | 409 | The username is already registered. |
| `rate_limited` | 429 | A rate limit or lockout applies. `Retry-After` carries whole seconds. |
| `server_error` | 500 or 503 | An internal failure, disabled registration or exhausted tracking capacity. |

### GET /healthz

Returns 200 with `{"status":"ok"}`.

### POST /api/v1/accounts

Request:

```json
{"username":"example_user","password":"plaintext-utf8"}
```

| Field | Rule |
|---|---|
| `username` | 3 to 32 bytes of ASCII letters, digits, underscore and hyphen |
| `password` | 8 to 128 bytes, no other restriction |

[`validation.h`](../../src/auth/validation.h) owns these limits.

Success returns 201:

```json
{"username":"example_user","created_at":"2026-01-01T00:00:00Z"}
```

`created_at` is an RFC 3339 UTC timestamp with whole seconds. The response has
no session id. The client logs in separately.

| Status | Code | Cause |
|---:|---|---|
| 400 | `validation_error` | Invalid body, field, username or password |
| 409 | `username_taken` | The username exists, including after an insertion race |
| 429 | `rate_limited` | The per-IP registration limit applies |
| 500 | `server_error` | Account creation is disabled, or an internal failure |
| 503 | `server_error` | Rate-limit tracking capacity is exhausted |

The handler checks the account-creation setting first, then the rate limit,
then the body. It hashes the password before insertion. It rechecks the
username after an insertion conflict so a uniqueness race returns
`username_taken`. Account creation can be disabled in
[`settings/default/auth.lua`](../../settings/default/auth.lua).

### POST /api/v1/sessions

Request:

```json
{"username":"example_user","password":"plaintext-utf8"}
```

The handler does not apply the registration length rules to a login request.

Success returns 200:

```json
{"session_id":"<56 lowercase hex characters>","username":"example_user","expires_at":"2026-01-02T00:00:00Z"}
```

`session_id` is 28 random bytes as lowercase hexadecimal text. `username` is
the stored spelling. `expires_at` is an RFC 3339 UTC timestamp 24 hours after
creation by the handler's clock. The stored expiry is set separately by the
database as `NOW()` plus 24 hours at insert, so the two can differ by a short
interval. The stored expiry controls lobby validation.

| Status | Code | Cause |
|---:|---|---|
| 400 | `validation_error` | Invalid body, or a missing username or password |
| 401 | `invalid_credentials` | Unknown username, wrong password, inactive account or banned account |
| 429 | `rate_limited` | The per-IP login limit applies, or the account is locked |
| 500 | `server_error` | Internal failure |
| 503 | `server_error` | Rate-limit or lockout tracking capacity is exhausted |

The handler checks the per-IP rate limit, parses the body, checks the account
lockout, verifies the password, then checks account status and bans. All
`invalid_credentials` causes return the same response. The service does not
reveal which check failed.

### GET /api/v1/sessions/current

The client sends the session id as a bearer token:

```text
Authorization: Bearer <session_id>
```

The request has no body. The response is not an error envelope.

| Status | Body | Cause |
|---:|---|---|
| 200 | `{"valid":true}` | The session exists and has not expired |
| 401 | `{"valid":false}` | The header is missing or malformed, or the session is unknown or expired |
| 503 | `{"valid":false}` | The session lookup failed in the database |

A 503 marks a transient backend failure. A client must not treat it as an
expired session.

### POST /api/v1/admin/reset-lockout

Request:

```json
{"username":"example_user"}
```

Success returns 200 with `{"status":"ok","username":"example_user"}`. The
response does not say whether the account was locked or exists.

| Status | Code | Cause |
|---:|---|---|
| 400 | `validation_error` | Invalid body or a missing username |
| 403 | `forbidden` | The peer address is not `127.0.0.1` or `::1` |

The endpoint has no token. Its only check is the loopback peer address. A
reverse proxy in front of the auth server must not forward this path. A proxy
on loopback would make every proxied request look local.

## Rate limits and lockouts

Registration and login have per-IP fixed-window limits. Failed logins also feed
a per-username lockout tracker. Both are held in memory and reset when the
service restarts. Their elapsed windows use a steady clock, so wall-clock
adjustments do not shorten or extend them. Session dates remain UTC.

Each limiter and the lockout tracker hold at most 4,096 keys. When full, they
scan at most 64 entries for expired state before admitting a new key. Existing
keys keep their failure counts and active lockouts. A login reserves tracking
capacity before checking the password.

Current attempt thresholds, durations and feature toggles live in
[`settings/default/auth.lua`](../../settings/default/auth.lua).

An exceeded attempt limit or active lockout returns HTTP 429 with `rate_limited`
and `Retry-After`. If tracking capacity is exhausted, login or registration
returns HTTP 503 with `server_error`. Capacity recovers as expired entries are
reclaimed or successful logins and administrative resets release lockout keys.

## Audit records

Login results may be written to `account_ip_record`. IP logging defaults to
off. Set `auth.LOG_USER_IP` to `true` when the operator needs these audit rows.

The address comes from the direct TCP peer reported by cpp-httplib. Proxy
headers are not trusted.

An unknown username uses account id zero in the audit table. Real account ids
start above zero. Duplicate rows within the table timestamp precision do not
block the login response.

## Lockout administration

[`tools/dbtool.py`](../../tools/dbtool.py) exposes the account administration
commands and calls the reset endpoint for lockout resets.

## Configuration

Network and database settings live in
[`settings/default/network.lua`](../../settings/default/network.lua). Login
limits, lockout behavior, account creation, and audit logging live in
[`settings/default/auth.lua`](../../settings/default/auth.lua).

Use the ignored local override files under `settings/` for values specific to a
machine.
