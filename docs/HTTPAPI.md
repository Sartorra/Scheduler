# Schedule Sync Server API

What each endpoint in `src/http/paths` does, for frontend developers. This describes current behavior, including its quirks.

The `curl` examples use `http://127.0.0.1:8080`, the server's default address. In production the server sits behind an Nginx proxy.

| Method | Path | Token needed | Purpose |
| --- | --- | --- | --- |
| `GET` | [`/health`](#get-health) | No (optional) | Check the server is up and whether a token is valid |
| `POST` | [`/register`](#post-register) | No | Create an account |
| `POST` | [`/login`](#post-login) | No | Get a token |
| `POST` | [`/create_schedule`](#post-create_schedule) | Yes | Create a schedule entry |
| `POST` | [`/get_schedule`](#post-get_schedule) | Yes | List your schedule entries |
| `POST` | [`/check_schedule`](#post-check_schedule) | Yes | Check whether your copy of the schedule is current |
| `POST` | [`/check_schedule_version`](#post-check_schedule_version) | Yes | Check whether your copy of one entry is current |
| `POST` | [`/change_schedule`](#post-change_schedule) | Yes | Replace a schedule entry |
| `POST` | [`/delete_schedule`](#post-delete_schedule) | Yes | Delete a schedule entry |
| `POST` | [`/get_settings`](#post-get_settings) | Yes | Read the settings shared between devices |
| `POST` | [`/set_settings`](#post-set_settings) | Yes | Replace the settings shared between devices |

## Basics for every request

- Request and response bodies are JSON.
- Send `Content-Type: application/json` **exactly**. With anything else, including `application/json; charset=utf-8`, the body is not parsed and the request is rejected with 400.
- The header names `Content-Type` and `Content-Length` are **case-sensitive**. `Authorization` may also be written `authorization`, but no other casing. Check that your dev proxy or HTTP client does not lowercase header names.
- The whole request, headers and body together, is limited to **8192 bytes**. Browser headers and cookies count toward it.
- Paths must match exactly. A query string or a trailing slash gives 404.
- Every response has `Connection: close`; there is no keep-alive.
- Check the numeric status code only. Some responses have no reason phrase (`200` rather than `200 OK`).

## Authentication

1. Create an account with `POST /register`.
2. Get a token with `POST /login`.
3. Send it on protected requests as `Authorization: Bearer <token>`.

A token lasts 7 days. There is no refresh or logout route, so log in again after it expires, and log out by discarding the token. Each login creates a new token and leaves earlier ones valid.

## Endpoints

### GET /health

Reports that the server is up and, if a token is sent, whether it is valid. It can be used to check a stored token when the app starts.

```bash
curl http://127.0.0.1:8080/health
curl http://127.0.0.1:8080/health -H "Authorization: Bearer $TOKEN"
```

**200**, without a valid token:

```json
{ "status": "ok", "authenticated": false }
```

**200**, with a valid token:

```json
{ "status": "ok", "authenticated": true, "user_id": 1 }
```

A missing, wrong or expired token is **not** an error here: the status is still 200, so read `authenticated`.

### POST /register

Creates an account. It does not log the user in; call `/login` next.

| Field | Type | Required | Rules |
| --- | --- | --- | --- |
| `username` | string | Yes | Not empty. Letter case is ignored for ASCII letters, so `Alice` and `alice` are the same account. |
| `password` | string | Yes | Not empty. Limit it to 72 bytes in the frontend (see below). |

```bash
curl -X POST http://127.0.0.1:8080/register \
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
| 409 | `username already exists` | The name is taken |
| 500 | `database error` | The username lookup failed |
| 500 | `failed to create user` | The insert failed. This can also happen if two requests register the same name at once. |

Error bodies from this route contain only `error`, with no `status`.

**Password length:** this route accepts passwords over 72 bytes, but `/login` rejects them. Such a user cannot log in with the password they typed. Count bytes, not characters: non-ASCII characters take more than one.

### POST /login

Checks a username and password and returns a token.

| Field | Type | Required | Rules |
| --- | --- | --- | --- |
| `username` | string | Yes | ASCII letter case is ignored |
| `password` | string | Yes | At most 72 bytes |

```bash
curl -X POST http://127.0.0.1:8080/login \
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

### POST /create_schedule

Creates one schedule entry for the logged-in user. **Requires a token.**

| Field | Type | Required | Rules |
| --- | --- | --- | --- |
| `title` | string | Yes | Not empty |
| `start_epoch` | integer | Yes | Unix seconds |
| `end_epoch` | integer | Yes | Unix seconds, not before `start_epoch`. May equal it. |
| `description` | string | No | Defaults to `""` |
| `misc_data` | string | No | Defaults to `""`. Free-form; to store an object, send it as a string (`JSON.stringify`). |

The times must be JSON integers: `"1000"` and `1000.5` are rejected. In JavaScript, use `Math.floor(date.getTime() / 1000)`. Leave out an optional field rather than sending `null`. Unknown fields are ignored.

```bash
curl -X POST http://127.0.0.1:8080/create_schedule \
  -H "Content-Type: application/json" \
  -H "Authorization: Bearer $TOKEN" \
  -d '{"title":"Standup","start_epoch":1798000000,"end_epoch":1798000900}'
```

**201**:

```json
{ "status": "ok", "schedule_id": "1", "version": 1 }
```

`schedule_id` is a **string**, while `version` is a number.

| Status | `error` | When |
| --- | --- | --- |
| 401 | `Authentication required` | The token is missing, wrong or expired |
| 400 | `Invalid request body` | The body is missing, not an object, or sent with the wrong `Content-Type` |
| 400 | `title must be a non-empty string` | |
| 400 | `start_epoch must be an integer` | |
| 400 | `end_epoch must be an integer` | |
| 400 | `description must be a string` | |
| 400 | `misc_data must be a string` | |
| 400 | `end_epoch must not be before start_epoch` | |
| 500 | `Database error` | Server fault |

Error bodies also contain `"status": "error"`.

Sending the same request twice creates two entries, so guard against double submits.

### POST /get_schedule

Lists the logged-in user's schedule entries, optionally limited to a time window. **Requires a token.**

| Field | Type | Required | Rules |
| --- | --- | --- | --- |
| `start_epoch` | integer | No | Unix seconds. Start of the window; leave out for no start limit. |
| `end_epoch` | integer | No | Unix seconds. End of the window, not before `start_epoch`; leave out for no end limit. |

A body is required: send `{}` to get the whole schedule. Leave out a limit rather than sending `null`. Unknown fields are ignored.

An entry is returned if it overlaps the window, limits included, so one already in progress at `start_epoch` is included.

```bash
curl -X POST http://127.0.0.1:8080/get_schedule \
  -H "Content-Type: application/json" \
  -H "Authorization: Bearer $TOKEN" \
  -d '{"start_epoch":1798000000,"end_epoch":1798086400}'
```

**200**:

```json
{
  "status": "ok",
  "entries": [
    {
      "schedule_id": "1",
      "title": "Standup",
      "description": "",
      "start_epoch": 1798000000,
      "end_epoch": 1798000900,
      "misc_data": "",
      "version": 1
    }
  ]
}
```

Entries are in creation order (by id), **not** by start time. `entries` is `[]` when nothing matches. There is no pagination.

| Status | `error` | When |
| --- | --- | --- |
| 401 | `Authentication required` | The token is missing, wrong or expired |
| 400 | `Invalid request body` | The body is missing, not an object, or sent with the wrong `Content-Type` |
| 400 | `start_epoch must be an integer` | |
| 400 | `end_epoch must be an integer` | |
| 400 | `end_epoch must not be before start_epoch` | |
| 500 | `Database error` | Server fault |

Error bodies also contain `"status": "error"`.

### POST /check_schedule

Tells the client whether its copy of the schedule is current, without sending the entries. **Requires a token.**

| Field | Type | Required | Rules |
| --- | --- | --- | --- |
| `sha256` | string | Yes | Hash of the client's copy: 64 hex characters, either case |
| `start_epoch` | integer | No | As for [`/get_schedule`](#post-get_schedule) |
| `end_epoch` | integer | No | As for [`/get_schedule`](#post-get_schedule) |

```bash
curl -X POST http://127.0.0.1:8080/check_schedule \
  -H "Content-Type: application/json" \
  -H "Authorization: Bearer $TOKEN" \
  -d '{"sha256":"'"$HASH"'","start_epoch":1798000000,"end_epoch":1798086400}'
```

**200**:

```json
{ "status": "ok", "up_to_date": false, "sha256": "<64 lowercase hex characters>" }
```

`sha256` is the server's hash for the requested window. A mismatch is not an error.

To sync:

1. Send the stored hash for a window. With none stored, send 64 zeros.
2. If `up_to_date` is `false`, call `/get_schedule` with the **same window**.
3. Store the entries together with the `sha256` from step 1's response.

A hash belongs to one window, so store it with that window. If the schedule changes between steps 1 and 2, the next check reports a mismatch and the client syncs again.

| Status | `error` | When |
| --- | --- | --- |
| 401 | `Authentication required` | The token is missing, wrong or expired |
| 400 | `Invalid request body` | The body is missing, not an object, or sent with the wrong `Content-Type` |
| 400 | `sha256 must be a string of 64 hex characters` | |
| 400 | `start_epoch must be an integer` | |
| 400 | `end_epoch must be an integer` | |
| 400 | `end_epoch must not be before start_epoch` | |
| 500 | `Database error` | Server fault |

Error bodies also contain `"status": "error"`.

#### Computing the hash yourself

This is optional, since the response already carries the server's hash. SHA-256 is taken over these bytes:

- An integer is 8 bytes, big-endian, signed.
- A string is its UTF-8 byte length (as an integer above), then its bytes.
- First the number of entries, as an integer.
- Then each entry, sorted by `schedule_id` **as a string** (`"10"` before `"9"`): `schedule_id` (string), user id (**string**, the `user_id` from [`/health`](#get-health)), `title`, `description` (strings), `start_epoch`, `end_epoch` (integers), `misc_data` (string), `version` (integer).

### POST /check_schedule_version

Tells the client whether its copy of one entry is current. **Requires a token.**

| Field | Type | Required | Rules |
| --- | --- | --- | --- |
| `schedule_id` | string | Yes | The entry to check |
| `version` | integer | Yes | The version of the client's copy |

```bash
curl -X POST http://127.0.0.1:8080/check_schedule_version \
  -H "Content-Type: application/json" \
  -H "Authorization: Bearer $TOKEN" \
  -d '{"schedule_id":"12","version":3}'
```

**200**:

```json
{ "status": "ok", "up_to_date": false }
```

A different version is not an error. The response does not include the server's version.

| Status | `error` | When |
| --- | --- | --- |
| 401 | `Authentication required` | The token is missing, wrong or expired |
| 400 | `Invalid request body` | The body is missing, not an object, or sent with the wrong `Content-Type` |
| 400 | `schedule_id must be a string` | |
| 400 | `version must be an integer` | |
| 404 | `Schedule entry not found` | No such entry, or it belongs to another user |
| 500 | `Database error` | Server fault |

Error bodies also contain `"status": "error"`.

### POST /change_schedule

Replaces one of your schedule entries. **Requires a token.**

| Field | Type | Required | Rules |
| --- | --- | --- | --- |
| `schedule_id` | string | Yes | The entry to change |
| `version` | integer | Yes | The version you last read |
| `title` | string | Yes | Not empty |
| `start_epoch` | integer | Yes | Unix seconds |
| `end_epoch` | integer | Yes | Unix seconds, not before `start_epoch` |
| `description` | string | Yes | May be `""` |
| `misc_data` | string | Yes | May be `""` |

Every field is required: send the whole entry, including the parts you did not edit.

```bash
curl -X POST http://127.0.0.1:8080/change_schedule \
  -H "Content-Type: application/json" \
  -H "Authorization: Bearer $TOKEN" \
  -d '{"schedule_id":"1","version":1,"title":"Standup","start_epoch":1798000000,"end_epoch":1798000900,"description":"","misc_data":""}'
```

**200**, with the new version:

```json
{ "status": "ok", "version": 2 }
```

| Status | `error` | When |
| --- | --- | --- |
| 401 | `Authentication required` | The token is missing, wrong or expired |
| 400 | `Invalid request body` | The body is missing, not an object, or sent with the wrong `Content-Type` |
| 400 | `schedule_id must be a string` | |
| 400 | `version must be an integer` | |
| 400 | `title must be a non-empty string` | |
| 400 | `start_epoch must be an integer` | |
| 400 | `end_epoch must be an integer` | |
| 400 | `description must be a string` | Also when absent |
| 400 | `misc_data must be a string` | Also when absent |
| 400 | `end_epoch must not be before start_epoch` | |
| 404 | `Schedule entry not found` | No such entry, or it belongs to another user |
| 409 | `Version is out of date` | The entry changed since you read it |
| 500 | `Database error` | Server fault |

Error bodies also contain `"status": "error"`. On 409, fetch the entry again with `/get_schedule` and reapply the edit.

### POST /delete_schedule

Permanently deletes one of your schedule entries. **Requires a token.**

| Field | Type | Required | Rules |
| --- | --- | --- | --- |
| `schedule_id` | string | Yes | The entry to delete |
| `version` | integer | Yes | The version you last read |

```bash
curl -X POST http://127.0.0.1:8080/delete_schedule \
  -H "Content-Type: application/json" \
  -H "Authorization: Bearer $TOKEN" \
  -d '{"schedule_id":"1","version":2}'
```

**200**:

```json
{ "status": "ok" }
```

| Status | `error` | When |
| --- | --- | --- |
| 401 | `Authentication required` | The token is missing, wrong or expired |
| 400 | `Invalid request body` | The body is missing, not an object, or sent with the wrong `Content-Type` |
| 400 | `schedule_id must be a string` | |
| 400 | `version must be an integer` | |
| 404 | `Schedule entry not found` | No such entry, or it belongs to another user |
| 409 | `Version is out of date` | The entry changed since you read it |
| 500 | `Database error` | Server fault |

Error bodies also contain `"status": "error"`. Deleting an entry twice gives 404 the second time. Ids are not reused.

### POST /get_settings

Returns the settings the user's devices share. **Requires a token.** Send `{}`.

```bash
curl -X POST http://127.0.0.1:8080/get_settings \
  -H "Content-Type: application/json" \
  -H "Authorization: Bearer $TOKEN" \
  -d '{}'
```

**200**:

```json
{ "status": "ok", "settings": { "auto_sync": true } }
```

`settings` is `null` until something has been stored.

| Status | `error` | When |
| --- | --- | --- |
| 401 | `Authentication required` | The token is missing, wrong or expired |
| 500 | `Database error` | Server fault |

Error bodies also contain `"status": "error"`.

### POST /set_settings

Replaces the user's shared settings; the last write wins. **Requires a token.**

| Field | Type | Required | Rules |
| --- | --- | --- | --- |
| `settings` | object | Yes | Stored as sent; the server does not look inside |

```bash
curl -X POST http://127.0.0.1:8080/set_settings \
  -H "Content-Type: application/json" \
  -H "Authorization: Bearer $TOKEN" \
  -d '{"settings":{"auto_sync":false}}'
```

**200**:

```json
{ "status": "ok" }
```

| Status | `error` | When |
| --- | --- | --- |
| 401 | `Authentication required` | The token is missing, wrong or expired |
| 400 | `Invalid request body` | The body is missing, not an object, or sent with the wrong `Content-Type` |
| 400 | `settings must be an object` | |
| 500 | `Database error` | Server fault |

Error bodies also contain `"status": "error"`.

## Errors common to all routes

| Result | Body | When |
| --- | --- | --- |
| 404 | `{"error":"not found","path":"/..."}` | Unknown path or wrong method |
| 400 | `{"status":"error","error":"Malformed HTTP request"}` | The request could not be read, for example the body is shorter than `Content-Length` and the read timed out |
| 413 | `{"status":"error","error":"Payload too large"}` | The request is over 8192 bytes |
| **No response** | none | The server hit an unexpected error, such as a body that is not valid JSON or a non-numeric `Content-Length` |

When there is no response, `fetch` rejects with a network error (behind the proxy, expect a 502). Handle that case as well as error statuses.

## Calling the API from a browser

The server sends no CORS headers and does not handle `OPTIONS` preflight requests (they get 404). Unless the proxy adds CORS support, serve the frontend from the **same origin** as the API, through Nginx in production and a dev server proxy locally.

