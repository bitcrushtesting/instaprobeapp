# Privacy

Instaprobe works fully offline. It uses the network for three things, each
only if you allow it. On the first start the app asks; every choice starts
switched off, and nothing is sent before you answer. Change your answer at any
time in *Settings ▸ Privacy*. Headless runs (`--headless`) never ask and
never send anything themselves; if usage statistics were allowed in the app,
their runs are counted and go out with the app's next daily message.

The local HTTP API, the KiCad plugin and the machine connection never leave
the computer and are not covered here.

## Update check

*Check for updates once a day.* The app asks GitHub
(`api.github.com/repos/bitcrushtesting/instaprobeapp/releases/latest`) for the
newest release. The request carries the application version as
`User-Agent: Instaprobe/<version>` and nothing else. GitHub sees your IP
address; see GitHub's privacy statement. *Settings ▸ About ▸ Check now* checks
once, on request.

## Anonymous usage statistics

*Send anonymous usage statistics.* Sent at most once a day to the Bitcrush
report server (`<server>/usage`). One message contains:

| Field | Content |
|-------|---------|
| `installId` | A random ID created when you turn this on. It is not derived from the computer, the user or the tester, and is deleted when you turn this off. |
| `periodStart`, `periodEnd` | The time span the counts cover. |
| `environment` | App version, Qt version, operating system and version, CPU architecture, UI language. |
| `setup` | Number of test heads, their gantry positions, number of reference boards, board side facing up, whether a fixed reference contact and camera correction are used. |
| `counters` | How often something happened since the last message, from this fixed list only: sessions and minutes used; connections to hardware or the simulator; imports (IPC-D-356, position file, KiCad plugin); projects opened; board alignments; learn and test runs; verdicts (pass, fail, aborted); test steps run; headless runs; emergency stops; firmware updates; abnormal exits. |

**Never sent:** board or project data, test point names, nets, measured
values, file names or paths, serial numbers of boards or controllers, the
log, or anything you type.

*Settings ▸ Privacy ▸ Show collected data* shows the next message exactly as
it would be sent; *Delete collected data* discards it and starts a new ID.

## Problem reports

Problem reports are only sent when you press **Send** in the report form
(*? ▸ Report a problem…*). The form shows the complete report first. It
contains:

- your description, and your contact address if you enter one;
- the app and OS versions (as above);
- if ticked, the machine setup (as above);
- if ticked, the last 300 lines of the application log. The log can contain
  test point labels, net names and file names of your board. Your home folder
  is replaced by `~`.

*Save to file…* writes the same report as JSON instead, for example to
attach it to an e-mail.

*Offer to send a problem report after a crash.* If the app did not exit
properly (crash, power loss, killed), the next start opens the report form
with the log of that session. Nothing is sent unless you press **Send**.

## Stored on your computer

- Your choices, the usage counters and the installation ID: in the app's
  settings.
- The log of the current and the previous session: `instaprobe.log` and
  `instaprobe.previous.log` in the app's data folder (the path is shown in
  *Settings ▸ Privacy*). They never leave the computer except as part of a
  problem report you send.

## Who receives the data

Bitcrush QA FlexCo, <https://bitcrushtesting.com>. Builds made by others can
point to a different server or none (`INSTAPROBE_TELEMETRY_URL`, see
[TELEMETRY.md](TELEMETRY.md)); *Settings ▸ Privacy* hides usage statistics
when a build has no server.
