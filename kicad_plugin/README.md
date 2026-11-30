# Instaprobe KiCad plugin

Adds the toolbar button **Send test points to Instaprobe** to KiCad's PCB editor.
It transfers the board's test points to the running Instaprobe application
through its local API, so you don't need to export and import a file.

Requires KiCad 9 or newer: it is an IPC API plugin using
[kicad-python](https://pypi.org/project/kicad-python/).

## Install

```sh
python3 install.py          # copies the plugin into every KiCad ≥ 9 user directory
```

Then in KiCad:

1. *Preferences ▸ Plugins*: tick **Enable KiCad API**.
2. Restart the PCB editor. On first load KiCad creates the plugin's Python
   environment and installs `requirements.txt`.
3. If the button doesn't appear, enable it under *Preferences ▸ PCB Editor ▸
   Action Plugins*.

Manual install: copy this directory to `<KiCad documents>/<version>/plugins/com.bitcrushtesting.instaprobe/`
(macOS/Windows: `Documents/KiCad/10.0/plugins`, Linux: `~/.local/share/kicad/10.0/plugins`).

## What is sent

* **Footprints selected** in the editor: all their pads.
* **Nothing selected**: pads of footprints whose reference matches `^TP\d+`,
  plus every pad whose fabrication property is *Test point pad*.

The plugin skips non-plated holes, unconnected pads, and pads without outer
copper, and reports how many it skipped. Coordinates use KiCad's export
convention: absolute mm with Y up. So a transfer gives exactly the same test
points as importing an IPC-D-356 export of the same board.

In Instaprobe the transfer replaces the current test points and regenerates
the tests (it is refused while a test is running), and the window comes to
the front.

## Options

Environment variables (set them before starting KiCad):

| Variable | Default |
|----------|---------|
| `INSTAPROBE_URL` | `http://127.0.0.1:8765/api/v1` (port: Instaprobe *Settings ▸ API*) |
| `INSTAPROBE_FILTER` | `^TP\d+` |
| `INSTAPROBE_API_TOKEN` | the token from Instaprobe *Settings ▸ API*, if one is set |

## Tests

```sh
python3 -m unittest discover -s tests
```

The kipy adapter test runs only where `kicad-python` is installed.
