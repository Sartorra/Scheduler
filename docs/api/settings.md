# Settings routes

Part of the [API reference](../API.md), which covers what applies to every request, authentication and the errors common to all routes.

## POST /settings/get_settings

Returns the settings the user's devices share. **Requires a token.** Send `{}`.

```bash
curl -X POST http://127.0.0.1:8080/settings/get_settings \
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

## POST /settings/set_settings

Replaces the user's shared settings; the last write wins. **Requires a token.**

| Field | Type | Required | Rules |
| --- | --- | --- | --- |
| `settings` | object | Yes | Stored as sent; the server does not look inside |

```bash
curl -X POST http://127.0.0.1:8080/settings/set_settings \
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
