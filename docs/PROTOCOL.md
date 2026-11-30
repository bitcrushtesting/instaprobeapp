# Host ↔ controller protocol

The application talks to the ICT controller (`instaprobe_main`) through the
controller's FT230X USB-UART at **921600 baud, 8N1**. Each request is a protobuf
`instaprobe.ControlRequest` (`control.proto`) wrapped in an `ip_frame`
(`common/ip_frame/ip_frame.h`):

```
'I' 'P' len_lo len_hi  payload[len]  crc_lo crc_hi     CRC-16/CCITT-FALSE over len..payload
```

The controller answers every request with exactly one `ControlResponse` frame.
The host keeps one request in flight; there are no request ids.

The controller already implements `ping`, `version`, `echo`, `sys.*`, `power.*`
and `can.*` (see the firmware repository's `instaprobe_main/README.md`, "Host protocol"). This document
specifies the **motion and measurement commands the app needs**. The
controller implements them and drives the gantries over CAN
(`common/can_proto/instaprobe_can.h`); the app never sends gantry CAN frames
itself.

## Conventions

These match the existing firmware commands:

* All parameter and data values are **strings** (proto `map<string,string>`).
* `gantry` is `1`..`4`: 1 = TOP_1, 2 = TOP_2, 3 = BOT_1, 4 = BOT_2. The app's
  heads H1..H4 are gantries 1..4.
* Booleans are `1`/`0`.
* Coordinates are machine millimetres with `.` as the decimal separator, sent
  with 3 decimals (`"123.456"`). Machine X/Y are as seen from above the
  fixture; Y points away from the operator. The controller converts them to
  gantry steps, so the lower gantries use the same frame.
* Firmware limits (firmware repository, `instaprobe_main/Protocol/control.options`): command ≤ 31
  chars, ≤ 8 parameters, key ≤ 15 chars, value ≤ 31 chars, ≤ 8 data entries.
* `success = false` means the command was rejected, with the reason in `message`.

Gantry fault and reject messages the app shows as-is: `head not homed`,
`probe not homed`, `duplicate gantry position`, `gantry not responding`,
`probe driver fault`, `timeout`, `stopped at a home switch`.

## Commands

| Command | Parameters | Reply data | Firmware |
|---------|------------|------------|----------|
| `version` | – | `firmware`, `protocol`, `build`; `serial`, `hw_rev` once the production data block is written | done |
| `gantry.info` | – | `count`, `present` (e.g. `1,2,4`), `warning` (e.g. `duplicate position 2`) | done |
| `gantry.status` | `gantry` | `x`, `y`, `z` (`up`/`down`), `state`, `light` (`0`/`1`), `angle` (degrees, `unknown` until homed), `dout` (0–100) | done |
| `gantry.move` | `gantry`, `x`, `y` | – | done |
| `gantry.home` | `gantry` | – (homes Z, X/Y and the needle rotation; fault `rotation home not found`) | done |
| `gantry.probe` | `gantry`, `action` (`down`/`up`) | – ; `down` is refused with `needle not at home angle` unless the needle rotation is homed and at 0° (turning moves the tip, X/Y is not compensated yet) | done |
| `gantry.light` | `gantry`, `on`, optional `duty` (0–100) | – (the probe head's 12 V light) | done |
| `gantry.rotate` | `gantry`, `angle` (degrees, absolute) | – ; refused with `rotation not homed`, `probe is down`, `no probe head`. The tip sits 28 mm off the rotation axis, so turning moves it; until the controller compensates X/Y, the needle only touches down at 0° | done |
| `gantry.dout` | `gantry`, `duty` (0–100) | – (open-drain output on the probe head) | done |
| `gantry.uart.config` | `gantry`, `baud` (0 = off, 1200–1000000) | – (extension UART on J7, 8N1) | done |
| `gantry.uart.send` | `gantry`, `text` or `hex` (≤ 15 bytes) | – ; the app always sends `hex` and splits longer data | done |
| `gantry.uart.recv` | `gantry` | `hex` (≤ 15 bytes), `more` (`1`: poll again) | done |
| `gantry.stop` | – | – | done |
| `sys.nodes` | – | `count`, `nodes` (e.g. `1,2,5,6,9`); message `ready` / `discovering` | done |
| `sys.node` | `node` (1–15) | `type` (`gantry`/`probe`/`measure`), `uid`, `firmware`, `protocol`, `position`, `alive`, `age_ms` | done |
| `sys.discover` | – | all nodes drop their id and announce again; refused (`busy`) while anything moves | done |
| `sys.selftest` | – | message `pass`/`warn`/`fail`; `clock`, `can`, `power`, `link`, `hub`, `pdb`, `nodes` = `"pass: …"` etc. | done |
| `sys.pdb` | – | `serial`, `product`, `date`, `hw_rev`; error `no production data` | done |
| `meas.read` | `mode`, `a`, `b` | `value`, `unit` | done |
| `meas.connect` | `a` (→ METER HI), `b` (→ LO) | route to the external-meter jacks until `meas.release` / next `meas.read` | done |
| `meas.release` | – | releases the meter jacks on every board | done |
| `meas.info` | – | `boards` = `9:1,2;10:3,4` (node:gantries, answering boards only), `warning` | done |
| `meas.status` | – | `b9`, `b10` = `offline` / `idle` / `busy`, plus ` route=<a>,<b>` while that board's jacks are connected | done |

### Motion: `gantry.move`, `gantry.home`, `gantry.probe`

These commands **start** the motion and reply at once. The app then polls
`gantry.status` every 40 ms until `state` is `idle` (done) or `fault` (failed;
put the reason in `message`). The app's timeouts are 60 s for moves, 150 s for
homing (the probe goes up to its Z sensor first) and 5 s for probe moves. The
app homes every unhomed head before a test run; a new connection counts as
unhomed.

* `state`: `idle`, `moving`, `homing` or `fault`.
* Reject (`success=false`):
  * a move while that gantry's probe is down (`probe is down`),
  * a target outside its travel (`target outside travel`),
  * any command to a gantry that is still moving (`busy`),
  * an unknown or unfitted gantry (`invalid gantry`).

The app also enforces travel limits and collision clearance itself, but the
controller is the last line of defence.

### `meas.read`

* `mode`: `res` (resistance, Ω), `volt` (V), `diode` (forward voltage, V)
* `a`, `b`: the two contacts, a gantry `"1"`…`"4"` or `ref`. A full setup has
  **two reference boards**, selected by DIP switch SW1-1 (BOARD_SEL) on each
  board: OFF = board 1 (CAN node 9) serves gantries 1+2, ON = board 2 (node 10)
  serves gantries 3+4; board = (gantry − 1) / 2. The controller picks the board serving the gantry
  contact(s); `ref` is that board's own REF. The app plans accordingly
  (`MachineConfig::measurementBoards`, adopted from `meas.info`).
* Errors: `contacts on different measurement boards`, `a and b must be two
  different contacts`, `measurement board 1|2 not responding`, `duplicate
  measurement board` (same SW1-1 setting on both; `meas.info` warns
  "two measurement boards with the same BOARD_SEL switch"), `measurement busy` (one
  measurement at a time across both boards), `measurement rejected`.
* `value`: 5 significant digits as mantissa e exponent in SI units
  (`"47000e-1"` = 4.7 kΩ, `"-50000e-4"` = −5 V), or `OL` for over-range/open.
* `unit`: `ohm` or `V`.
* `volt` reads a − b (may be negative), range ±35 V.
* `res`/`diode` first check the voltage across the contacts and fail with
  `circuit is powered` above 0.15 V. The app then aborts the run and asks the
  operator to switch the board off.
* Other errors: `measurement busy`, `measurement board not responding`.

It replies synchronously: 0.1–0.3 s, up to about 3.2 s on capacitive nets. The app's timeout is 5 s.

### `gantry.stop`

Emergency stop: halt all gantries immediately and keep holding position. The
app sends it from the STOP button / Esc.

## Simulator

`src/app/simulatedlink.cpp` implements every command above against a virtual
board. It is the reference behaviour while the firmware side is being written
(*Simulator* button, or `--simulate`). The command names live in
`src/app/protocol.h`.

## Where the app uses the newer commands

| Command | In the app |
|---------|------------|
| `gantry.light` | Light toggle on each camera view (Alt+L for the selected head) |
| `gantry.rotate` | *Manual control ▸ Needle* |
| `gantry.dout` | *Manual control ▸ Output* |
| `gantry.uart.*` | *Manual control ▸ Extension UART…*: terminal, polled every 200 ms while open |
| `sys.selftest`, `sys.pdb`, `sys.nodes`, `sys.node`, `sys.discover` | *? ▸ Machine diagnostics…* |
| `sys.nodes`, `sys.node` | *Settings ▸ Firmware…* lists the boards with their firmware versions; on older controller firmware it falls back to `gantry.info` / `meas.info` |

`sys.pdb.write` is a production tool command; the app does not offer it.
