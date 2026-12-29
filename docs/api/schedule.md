# Schedule routes

Part of the [API reference](../API.md), which covers what applies to every request, authentication and the errors common to all routes.

## POST /schedule/create_schedule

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
curl -X POST http://127.0.0.1:8080/schedule/create_schedule \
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
| 409 | `Schedule entry limit reached` | You already have 1000 entries. Delete one first. |
| 500 | `Database error` | Server fault |

Error bodies also contain `"status": "error"`.

Sending the same request twice creates two entries, so guard against double submits.

## POST /schedule/get_schedule

Lists the logged-in user's schedule entries, a page at a time, optionally limited to a time window. **Requires a token.**

| Field | Type | Required | Rules |
| --- | --- | --- | --- |
| `start_epoch` | integer | No | Unix seconds. Start of the window; leave out for no start limit. |
| `end_epoch` | integer | No | Unix seconds. End of the window, not before `start_epoch`; leave out for no end limit. |
| `limit` | integer | No | The most entries in one page, 1 to 500. Default 100. |
| `after_id` | string | No | The `next_after_id` of the previous page. Leave out for the first page. |

A body is required: send `{}` to get the first page of the whole schedule. Leave out a limit rather than sending `null`. Unknown fields are ignored.

An entry is returned if it overlaps the window, limits included, so one already in progress at `start_epoch` is included.

```bash
curl -X POST http://127.0.0.1:8080/schedule/get_schedule \
  -H "Content-Type: application/json" \
  -H "Authorization: Bearer $TOKEN" \
  -d '{"start_epoch":1798000000,"end_epoch":1798086400}'
```

### Requesting every entry

One response holds at most `limit` entries. If more follow, `next_after_id` is a string; send it back as `after_id`, with the same time window, to get the next page. When it is `null`, you have everything.

First page, then the next one, for a response that ended with `"next_after_id": "57"`:

```bash
curl -X POST http://127.0.0.1:8080/schedule/get_schedule \
  -H "Content-Type: application/json" \
  -H "Authorization: Bearer $TOKEN" \
  -d '{"limit":50}'

curl -X POST http://127.0.0.1:8080/schedule/get_schedule \
  -H "Content-Type: application/json" \
  -H "Authorization: Bearer $TOKEN" \
  -d '{"limit":50,"after_id":"57"}'
```

To fetch them all in JavaScript:

```js
async function fetchSchedule(token, window = {}) {
  const entries = [];
  let after_id;
  do {
    const res = await fetch("/schedule/get_schedule", {
      method: "POST",
      headers: { "Content-Type": "application/json", Authorization: `Bearer ${token}` },
      body: JSON.stringify({ ...window, after_id }), // an undefined after_id is left out
    });
    if (!res.ok) throw new Error(`get_schedule failed: ${res.status}`);
    const page = await res.json();
    entries.push(...page.entries);
    after_id = page.next_after_id;
  } while (after_id !== null);
  return entries;
}
```

Each page is read separately, so the schedule can change while you fetch. Deleting entries doesn't cause others to be skipped, but an entry already received may be changed or deleted before you finish. [`/schedule/check_schedule`](#post-schedulecheck_schedule) detects that.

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
  ],
  "next_after_id": null
}
```

Entries are in creation order (by id), **not** by start time. `entries` is `[]` when nothing matches.

| Status | `error` | When |
| --- | --- | --- |
| 401 | `Authentication required` | The token is missing, wrong or expired |
| 400 | `Invalid request body` | The body is missing, not an object, or sent with the wrong `Content-Type` |
| 400 | `start_epoch must be an integer` | |
| 400 | `end_epoch must be an integer` | |
| 400 | `end_epoch must not be before start_epoch` | |
| 400 | `limit must be an integer from 1 to 500` | |
| 400 | `after_id must be a schedule_id string` | Also when `null` or a number |
| 500 | `Database error` | Server fault |

Error bodies also contain `"status": "error"`.

## POST /schedule/check_schedule

Tells the client whether its copy of the schedule is current, without sending the entries. **Requires a token.**

| Field | Type | Required | Rules |
| --- | --- | --- | --- |
| `sha256` | string | Yes | Hash of the client's copy: 64 hex characters, either case |
| `start_epoch` | integer | No | As for [`/schedule/get_schedule`](#post-scheduleget_schedule) |
| `end_epoch` | integer | No | As for [`/schedule/get_schedule`](#post-scheduleget_schedule) |

```bash
curl -X POST http://127.0.0.1:8080/schedule/check_schedule \
  -H "Content-Type: application/json" \
  -H "Authorization: Bearer $TOKEN" \
  -d '{"sha256":"'"$HASH"'","start_epoch":1798000000,"end_epoch":1798086400}'
```

**200**:

```json
{ "status": "ok", "up_to_date": false, "sha256": "<64 lowercase hex characters>" }
```

`sha256` is the server's hash for every entry in the requested window, not for one page. A mismatch is not an error.

To sync:

1. Send the stored hash for a window. With none stored, send 64 zeros.
2. If `up_to_date` is `false`, call `/schedule/get_schedule` with the **same window**, and [fetch every page](#requesting-every-entry).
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

### Computing the hash yourself

This is optional, since the response already carries the server's hash. SHA-256 is taken over these bytes:

- An integer is 8 bytes, big-endian, signed.
- A string is its UTF-8 byte length (as an integer above), then its bytes.
- First the number of entries, as an integer.
- Then each entry, sorted by `schedule_id` **as a string** (`"10"` before `"9"`): `schedule_id` (string), user id (**string**, the `user_id` from [`/health`](../API.md#get-health)), `title`, `description` (strings), `start_epoch`, `end_epoch` (integers), `misc_data` (string), `version` (integer).

## POST /schedule/check_schedule_version

Tells the client whether its copy of one entry is current. **Requires a token.**

| Field | Type | Required | Rules |
| --- | --- | --- | --- |
| `schedule_id` | string | Yes | The entry to check |
| `version` | integer | Yes | The version of the client's copy |

```bash
curl -X POST http://127.0.0.1:8080/schedule/check_schedule_version \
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

## POST /schedule/change_schedule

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
curl -X POST http://127.0.0.1:8080/schedule/change_schedule \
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

Error bodies also contain `"status": "error"`. On 409, fetch the entry again with `/schedule/get_schedule` and reapply the edit.

## POST /schedule/delete_schedule

Permanently deletes one of your schedule entries. **Requires a token.**

| Field | Type | Required | Rules |
| --- | --- | --- | --- |
| `schedule_id` | string | Yes | The entry to delete |
| `version` | integer | Yes | The version you last read |

```bash
curl -X POST http://127.0.0.1:8080/schedule/delete_schedule \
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
