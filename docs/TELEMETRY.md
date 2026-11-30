# Telemetry endpoint

What the app sends to the report server, for whoever implements it. What the
user is told, and when anything is sent, is in [PRIVACY.md](PRIVACY.md); the
client is `src/app/telemetry.cpp`.

## Configuration

The base URL is set at build time and can be overridden at run time:

```sh
cmake -DINSTAPROBE_TELEMETRY_URL=https://bitcrushtesting.com/api/telemetry/v1 ...   # default
cmake -DINSTAPROBE_TELEMETRY_URL= ...                                               # no server
INSTAPROBE_TELEMETRY_URL=http://127.0.0.1:8080/v1 instaprobe                         # testing
```

With an empty URL the app offers no usage statistics, and problem reports
can only be saved to a file.

## Requests

Both are `POST` with `Content-Type: application/json` and
`User-Agent: Instaprobe/<version>`, no cookies and no authentication. Any
`2xx` reply counts as success; the body is ignored. Requests time out after
15 s.

| Path | When | On failure |
|------|------|------------|
| `<base>/usage` | At start-up, at most once a day, with consent | Kept and retried at the next start |
| `<base>/reports` | When the user presses *Send* | Error shown; the user can save the report to a file |

The server should not log client IP addresses with the payloads; the privacy
notice promises anonymous statistics.

## `POST <base>/usage`

```json
{
  "schema": 1,
  "installId": "6b1f0c1e-3a5d-4c4e-9d0b-2b7a1f9e8c11",
  "periodStart": "2026-11-29T08:12:03Z",
  "periodEnd": "2026-11-30T08:15:40Z",
  "environment": {
    "appVersion": "0.2.0", "qtVersion": "6.10.2",
    "os": "macos", "osVersion": "15.2", "arch": "arm64", "language": "de_AT"
  },
  "setup": {
    "headCount": 4, "gantries": [1, 2, 3, 4], "referenceBoards": 2,
    "boardSideUp": "top", "referenceContact": true, "visionCorrection": true
  },
  "counters": { "sessions": 3, "sessionMinutes": 412, "runsTest": 57, "verdictPass": 55, "verdictFail": 2, "stepsRun": 2280 }
}
```

`counters` contains only non-zero entries from this fixed list (an unknown
counter is a client bug):
`sessions`, `sessionMinutes`, `hardwareConnections`, `simulatorConnections`,
`importsIpcD356`, `importsPositionFile`, `importsKicadPlugin`,
`projectsOpened`, `alignments`, `runsTest`, `runsLearn`, `verdictPass`,
`verdictFail`, `verdictAborted`, `stepsRun`, `headlessRuns`,
`emergencyStops`, `firmwareUpdates`, `abnormalExits`.

Counts are increments since the previous successful message of the same
`installId`; add them up on the server. A new `installId` appears when the
user deletes the collected data or turns statistics off and on again.

## `POST <base>/reports`

```json
{
  "schema": 1,
  "kind": "problem",
  "created": "2026-11-30T17:23:09Z",
  "description": "Probe 2 does not home after a firmware update",
  "contact": "someone@example.com",
  "environment": { "appVersion": "0.2.0", "qtVersion": "6.10.2", "os": "windows", "osVersion": "11", "arch": "x86_64", "language": "en_US" },
  "setup": { "headCount": 2, "gantries": [1, 2], "referenceBoards": 1, "boardSideUp": "bottom", "referenceContact": true, "visionCorrection": true },
  "log": [
    "2026-11-30T18:20:01.512 INFO Instaprobe 0.2.0 ready",
    "2026-11-30T18:21:44.090 ERROR H2: home failed: rotation home not found"
  ]
}
```

- `kind`: `problem` (sent from the form) or `crash` (offered after an
  abnormal exit; `log` is then the crashed session's log and `description`
  may be empty).
- `contact`, `setup` and `log` are optional; the user decides.
- `log`: at most 300 lines, oldest first, home folder replaced by `~`. It can
  contain customer board details (test point labels, net names, file names):
  treat reports as confidential.

## Changing the payload

Add fields rather than changing them, and bump `schema` for incompatible
changes. A new kind of data that users have not agreed to (a new counter
category, a new attachment) also needs `Telemetry::kConsentVersion` raised,
so that every user is asked again, and an update of PRIVACY.md.
