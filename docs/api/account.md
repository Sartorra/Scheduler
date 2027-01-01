# Account routes

Part of the [API reference](../API.md), which covers what applies to every request, authentication and the errors common to all routes.

## POST /account/register

Creates an account. It does not log the user in; call `/account/login` next.

| Field | Type | Required | Rules |
| --- | --- | --- | --- |
| `username` | string | Yes | Not empty. Letter case is ignored for ASCII letters, so `Alice` and `alice` are the same account. |
| `password` | string | Yes | Not empty, at most 72 bytes (see below). There is no minimum length. |

```bash
curl -X POST http://127.0.0.1:8080/account/register \
  -H "Content-Type: application/json" \
  -d '{"username":"alice","password":"correct-horse"}'
```

**201**:

```json
{ "id": 1, "username": "alice" }
```

| Status | `error` | When |
| --- | --- | --- |
| 400 | `MISSING_USERNAME` | `username` is absent or not a string. Also returned when the body is missing, not an object, or sent with the wrong `Content-Type`. |
| 400 | `MISSING_PASSWORD` | `password` is absent or not a string |
| 400 | `username and password must not be empty` | Either is `""` |
| 400 | `password must be at most 72 bytes` | The password is too long |
| 409 | `username already exists` | The name is taken |
| 500 | `database error` | The username lookup failed |
| 500 | `failed to create user` | The insert failed. This can also happen if two requests register the same name at once. |

Error bodies from this route contain only `error`, with no `status`, except `password must be at most 72 bytes`, which has both.

**Password length:** the limit is in bytes, not characters: non-ASCII characters take more than one.

## POST /account/login

Checks a username and password and returns a token.

| Field | Type | Required | Rules |
| --- | --- | --- | --- |
| `username` | string | Yes | ASCII letter case is ignored |
| `password` | string | Yes | At most 72 bytes |

```bash
curl -X POST http://127.0.0.1:8080/account/login \
  -H "Content-Type: application/json" \
  -d '{"username":"alice","password":"correct-horse"}'
```

**200**:

```json
{ "status": "ok", "token": "<64 hex characters>", "expires_at": 1798579293 }
```

`expires_at` is in Unix **seconds**. In JavaScript, use `new Date(expires_at * 1000)`.

| Status | `error` | When |
| --- | --- | --- |
| 400 | `Invalid request body` | The body is missing, not an object, or sent with the wrong `Content-Type` |
| 400 | `MISSING_USERNAME` | `username` is absent or not a string |
| 400 | `MISSING_PASSWORD` | `password` is absent or not a string |
| 401 | `Invalid username or password` | Wrong or unknown credentials, an empty value, a password over 72 bytes, or an inactive account |
| 500 | `Database unavailable`, `Database error` or `Failed to create session` | Server fault |

Error bodies also contain `"status": "error"`.

## POST /account/logout

Deletes the session of the token sent, so that token stops working. **Requires a token.** No body is needed.

```bash
curl -X POST http://127.0.0.1:8080/account/logout -H "Authorization: Bearer $TOKEN"
```

**200**:

```json
{ "status": "ok" }
```

| Status | `error` | When |
| --- | --- | --- |
| 401 | `Authentication required` | The token is missing, wrong, expired or already logged out |
| 500 | `Database error` | Server fault |

Error bodies also contain `"status": "error"`. The user's other tokens stay valid; end them one at a time with [`/account/revoke_session`](#post-accountrevoke_session), or all sessions at once with [`/account/logout_all`](#post-accountlogout_all). Unlike most routes, this one also works for an inactive account.

## POST /account/logout_all

Deletes every session of the token's user, so all of their tokens stop working, including the one sent. Every client must log in again. **Requires a token.** No body is needed.

```bash
curl -X POST http://127.0.0.1:8080/account/logout_all -H "Authorization: Bearer $TOKEN"
```

**200**:

```json
{ "status": "ok" }
```

| Status | `error` | When |
| --- | --- | --- |
| 401 | `Authentication required` | The token is missing, wrong, expired or already logged out |
| 500 | `Database error` | Server fault |

Error bodies also contain `"status": "error"`. Like `/account/logout`, this route also works for an inactive account.

## POST /account/get_sessions

Lists your unexpired sessions, newest first, for a session manager. **Requires a token.** No body is needed.

```bash
curl -X POST http://127.0.0.1:8080/account/get_sessions -H "Authorization: Bearer $TOKEN"
```

**200**:

```json
{
  "status": "ok",
  "sessions": [
    { "session_id": 3, "created_at": 1797974493, "expires_at": 1798579293, "is_current": true, "user_agent": "Mozilla/5.0 ..." }
  ]
}
```

| Field | Meaning |
| --- | --- |
| `session_id` | Pass it to `/account/revoke_session`. It is not a token and cannot be used to log in. |
| `created_at`, `expires_at` | Unix **seconds** |
| `is_current` | `true` for the session of the token you sent |
| `user_agent` | The `User-Agent` header sent at login, with only printable ASCII kept, cut to 256 bytes. It is `""` if there was none, or the session is older than this field. The client chooses it, so escape it when showing it. |

Every login adds a session, and all of them are returned; there are no pages.

| Status | `error` | When |
| --- | --- | --- |
| 401 | `Authentication required` | The token is missing or not valid |
| 500 | `Database error` | Server fault |

## POST /account/revoke_session

Ends one of your sessions, so its token stops working. **Requires a token.**

| Field | Type | Required | Rules |
| --- | --- | --- | --- |
| `session_id` | integer | Yes | From `/account/get_sessions` |

```bash
curl -X POST http://127.0.0.1:8080/account/revoke_session \
  -H "Authorization: Bearer $TOKEN" \
  -H "Content-Type: application/json" \
  -d '{"session_id":3}'
```

**200**:

```json
{ "status": "ok" }
```

Revoking the current session works like logging out.

| Status | `error` | When |
| --- | --- | --- |
| 400 | `Invalid request body` | The body is missing, not an object, or sent with the wrong `Content-Type` |
| 400 | `session_id must be an integer` | `session_id` is absent or not an integer |
| 401 | `Authentication required` | The token is missing or not valid |
| 404 | `Session not found` | You have no unexpired session with that id |
| 500 | `Database error` | Server fault |

Error bodies from both routes also contain `"status": "error"`.
