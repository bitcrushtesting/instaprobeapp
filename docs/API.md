# Instaprobe local API

Instaprobe serves a small HTTP/JSON API, used by the KiCad plugin
(`kicad_plugin/`) and available to other tools such as MES or scripts.

* Base URL: `http://127.0.0.1:8765/api/v1`. Enable/disable it and set the
  port in *Settings ▸ API*.
* It listens on the loopback interface only.
* Requests with an `Origin` header (i.e. from web browsers) are refused with
  `403`, and `POST` requires `Content-Type: application/json`. Web pages
  therefore can't reach the tester through the operator's browser.
* Every response is a JSON object with `"ok": true|false`; errors carry
  `"error"`.
* **Access token (recommended, required for automation):** set one in
  *Settings ▸ API*, with `--api-token`, or with `INSTAPROBE_API_TOKEN`. Then
  every `POST` needs `Authorization: Bearer <token>`, or it gets `401`. `GET`
  requests stay open. The API can move the machine, so set a token whenever
  other software runs on the test PC.

## Headless operation

```sh
instaprobe --headless [--simulate | --port <port> | --controller IPC00002] \
           [--api-port 8765] [--api-token <token>] [project.ipp]
```

There is no window. The log goes to stdout/stderr, the API is always on, and
the controller is found automatically (docs/FT230X.md). Ctrl+C / SIGTERM
finish the current step, lift the probes and exit. A learn run saves the
learned limits back into the project file.

One-shot runs for scripts and CI:

```sh
instaprobe --headless --run --serial SN-0001 board.ipp ; echo $?
instaprobe --headless --run --learn golden.ipp     # learn limits, saved to the project
```

| Exit code | Meaning |
|-----------|---------|
| 0 | PASS (or LEARNED) |
| 1 | FAIL |
| 2 | aborted (stop requested, machine disconnected, homing failed) |
| 3 | setup error: no controller within 30 s, project not loadable, no tests |

A typical automated session over the API:

```sh
A=http://127.0.0.1:8765/api/v1; H=(-H "Content-Type: application/json" -H "Authorization: Bearer $TOKEN")
curl "${H[@]}" -d '{"path":"/data/board.ipp"}' $A/project
curl "${H[@]}" -d '{"mode":"test","serialNumber":"SN-0001"}' $A/run      # 202
until curl -s $A/run | grep -q '"running":false'; do sleep 1; done
curl -s $A/run       # verdict, counts
curl -s $A/results   # per-step values
```

## `GET /status`

```json
{"ok": true, "app": "instaprobe", "version": "0.2.0", "apiVersion": 1,
 "project": "instaprobe_golden", "testPoints": 33, "tests": 40,
 "headCount": 2, "connected": true, "running": false}
```

## `POST /testpoints`

Replaces the project's test points and regenerates the tests, exactly like
importing a file. Refused with `409` while a test is running.

```json
{
  "source": "KiCad",
  "project": "instaprobe_golden",
  "file": "instaprobe_golden.kicad_pcb",
  "testPoints": [
    {"reference": "TP33", "pin": "1", "net": "/SIZES", "x": 158.0, "y": -152.0,
     "side": "top", "padSize": 1.5},
    {"reference": "J1", "pin": "3", "net": "GND", "x": 120.0, "y": -80.0,
     "side": "both", "padSize": 1.7, "throughHole": true}
  ]
}
```

| Field | Required | Meaning |
|-------|----------|---------|
| `reference` | yes | footprint reference |
| `x`, `y` | yes | pad centre, mm, KiCad absolute coordinates with **Y up** (as in KiCad's IPC-D-356 / position exports) |
| `pin` | | pad number |
| `net` | | net name; points without a net are not tested |
| `side` | | `top`, `bottom` or `both` (default `top`) |
| `padSize` | | largest pad dimension in mm (default 1.0), used by the camera |
| `throughHole` | | plated through-hole pad |
| `enabled` | | `false` to exclude from testing |

Reply: `{"ok": true, "testPoints": 2, "tests": 1, "project": "instaprobe_golden"}`

Errors: `400` invalid payload, `401` missing/wrong token, `403` browser
request, `409` test running, `413` more than 50 000 points, `415` wrong content
type.

## Test runs

### `POST /run`

`{"mode": "test" | "learn", "serialNumber": "SN-0001"}` starts a run. Unhomed
heads are homed first. Reply `202` with the run status, `409` if a run is
already active, the machine is not connected, or there are no tests.

### `GET /run`

```json
{"ok": true, "running": true, "paused": false, "mode": "test", "serialNumber": "SN-0001",
 "progress": 0.42, "currentStep": "CONT TP8–TP9", "total": 26, "pass": 11, "fail": 0,
 "error": 0, "elapsed": 37.2, "verdict": ""}
```

`verdict` once finished: `PASS`, `FAIL`, `LEARNED` or `ABORTED`.

### `POST /run/pause`, `/run/resume`, `/run/stop`

Pause or stop **after the current step**, so the probes are lifted. The body
may be empty.

### `POST /stop`

**Emergency stop**: halt all gantries immediately, and end the run.

## Project and machine

### `POST /project`

`{"path": "/abs/board.ipp"}` opens a project. Any other file is imported like
*Import* (`.d356`, `.csv`, `.json`); an optional `"referenceFilter"` defaults to `^TP\d+`.

### `POST /project/save`

`{"path": "/abs/board.ipp"}` saves the project; without a path the current
project file is overwritten.

### `POST /connect`

`{"target": "auto"}` finds the controller (`202`; poll `/status`);
`"simulator"`; a controller serial such as `"IPC00002"`; or a port name.
`GET /status` reports `connected`, `port` and `controllerSerial`.

## `GET /testpoints`

The current test points in the same format.

## `GET /results`

Verdict and per-step results of the last run:

```json
{"ok": true, "verdict": "PASS", "serialNumber": "SN-0001", "pass": 26, "fail": 0, "error": 0,
 "steps": [{"name": "CONT TP8–TP9", "kind": "continuity", "pointA": "TP8", "pointB": "TP9",
            "headA": 0, "headB": 1, "max": 10, "measured": 0.12, "status": "pass"}]}
```
