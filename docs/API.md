# Schedule Sync Server API

What each endpoint in `src/http/paths` does, for frontend developers. This describes current behavior, including its quirks.

The `curl` examples use `http://127.0.0.1:8080`, the server's default address. In production the server sits behind an Nginx proxy.

| Method | Path | Token needed | Purpose |
| --- | --- | --- | --- |
| `GET` | [`/health`](#get-health) | No (optional) | Check the server is up and whether a token is valid |
| `POST` | [`/account/register`](api/account.md#post-accountregister) | No | Create an account |
| `POST` | [`/account/login`](api/account.md#post-accountlogin) | No | Get a token |
| `POST` | [`/account/logout`](api/account.md#post-accountlogout) | Yes | End the token's session |
| `POST` | [`/account/logout_all`](api/account.md#post-accountlogout_all) | Yes | End all of your sessions |
| `POST` | [`/account/get_sessions`](api/account.md#post-accountget_sessions) | Yes | List your active sessions |
| `POST` | [`/account/revoke_session`](api/account.md#post-accountrevoke_session) | Yes | End one of your sessions |
| `POST` | [`/schedule/create_schedule`](api/schedule.md#post-schedulecreate_schedule) | Yes | Create a schedule entry |
| `POST` | [`/schedule/get_schedule`](api/schedule.md#post-scheduleget_schedule) | Yes | List your schedule entries, a page at a time |
| `POST` | [`/schedule/check_schedule`](api/schedule.md#post-schedulecheck_schedule) | Yes | Check whether your copy of the schedule is current |
| `POST` | [`/schedule/check_schedule_version`](api/schedule.md#post-schedulecheck_schedule_version) | Yes | Check whether your copy of one entry is current |
| `POST` | [`/schedule/change_schedule`](api/schedule.md#post-schedulechange_schedule) | Yes | Replace a schedule entry |
| `POST` | [`/schedule/delete_schedule`](api/schedule.md#post-scheduledelete_schedule) | Yes | Delete a schedule entry |
| `POST` | [`/settings/get_settings`](api/settings.md#post-settingsget_settings) | Yes | Read the settings shared between devices |
| `POST` | [`/settings/set_settings`](api/settings.md#post-settingsset_settings) | Yes | Replace the settings shared between devices |

Each group of routes has its own page: [account](api/account.md), [schedule](api/schedule.md) and [settings](api/settings.md). `/health` is described below.

## Basics for every request

- Request and response bodies are JSON.
- Send `Content-Type: application/json` **exactly**. With anything else, including `application/json; charset=utf-8`, the body is not parsed and the request is rejected with 400.
- The header names `Content-Type` and `Content-Length` are **case-sensitive**. `Authorization` may also be written `authorization`, but no other casing. Check that your dev proxy or HTTP client does not lowercase header names.
- The whole request, headers and body together, is limited to **65536 bytes** (64 KiB). Browser headers and cookies count toward it.
- Paths must match exactly. A query string or a trailing slash gives 404.
- Every response has `Connection: close`; there is no keep-alive.
- Check the numeric status code only. Some responses have no reason phrase (`200` rather than `200 OK`).

## Authentication

1. Create an account with `POST /account/register`.
2. Get a token with `POST /account/login`.
3. Send it on protected requests as `Authorization: Bearer <token>`.

A token lasts 7 days. There is no refresh route, so log in again after it expires. To log out, call [`POST /account/logout`](api/account.md#post-accountlogout), then discard the token. To log out every client, call [`POST /account/logout_all`](api/account.md#post-accountlogout_all). Each login creates a new token and leaves earlier ones valid.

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

## Errors common to all routes

| Result | Body | When |
| --- | --- | --- |
| 404 | `{"error":"not found","path":"/..."}` | Unknown path or wrong method |
| 400 | `{"status":"error","error":"Malformed HTTP request"}` | The request could not be read: `Content-Length` is not a number or too large to hold, the path is not valid UTF-8, the sender paused for 5 seconds, or the whole request took over 10 seconds |
| 400 | `{"status":"error","error":"Invalid JSON body"}` | The body is sent as `application/json` but is not valid JSON or valid UTF-8 |
| 413 | `{"status":"error","error":"Payload too large"}` | The request is over 65536 bytes |
| 503 | `{"status":"error","error":"Server is busy"}` | Too many connections are open; retry later |
| **No response** | none | The server hit an unexpected internal error, or could not start a thread for the connection |

When there is no response, `fetch` rejects with a network error (behind the proxy, expect a 502). Handle that case as well as error statuses.

## Calling the API from a browser

The server sends no CORS headers and does not handle `OPTIONS` preflight requests (they get 404). Unless the proxy adds CORS support, serve the frontend from the **same origin** as the API, through Nginx in production and a dev server proxy locally.

