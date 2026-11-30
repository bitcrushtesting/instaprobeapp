#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2025-2026 Bitcrush QA FlexCo
#
# This file is part of instaprobe.
"""Build a KiCad Plugin and Content Manager (PCM) package of the plugin.

    python3 package_pcm.py --version 0.2.0 --output dist/

In KiCad: Plugin and Content Manager ▸ Install from File… ▸ the zip.
"""

from __future__ import annotations

import argparse
import json
import sys
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPOSITORY_URL = "https://github.com/bitcrushtesting/instaprobeapp"
PLUGIN_FILES = ["plugin.json", "requirements.txt", "send_testpoints.py", "collect.py", "client.py"]
ICONS = ["icons/instaprobe-24.png", "icons/instaprobe-48.png"]


def metadata(version: str) -> dict:
    return {
        "$schema": "https://go.kicad.org/pcm/schemas/v2",
        "name": "Instaprobe",
        "description": "Send test points to the Instaprobe flying-probe tester",
        "description_full": (
            "Adds 'Send test points to Instaprobe' to the PCB editor. It transfers the selected "
            "footprints' pads, or all TP* footprints and pads marked as test points, to the running "
            "Instaprobe application through its local API."
        ),
        "identifier": "com.bitcrushtesting.instaprobe",
        "type": "plugin",
        "author": {"name": "Bitcrush QA FlexCo", "contact": {"web": REPOSITORY_URL}},
        "license": "GPL-3.0",
        "resources": {"Source": REPOSITORY_URL},
        "versions": [
            {
                "version": version,
                "status": "stable",
                "kicad_version": "9.0",
                "runtime": "ipc",
            }
        ],
    }


def build(version: str, output: Path) -> Path:
    output.mkdir(parents=True, exist_ok=True)
    target = output / f"instaprobe-kicad-plugin-{version}.zip"
    with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("metadata.json", json.dumps(metadata(version), indent=2) + "\n")
        for name in PLUGIN_FILES + ICONS:
            z.write(HERE / name, f"plugins/{name}")
        z.write(HERE / "icons/instaprobe-64.png", "resources/icon.png")
    return target


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--version", required=True)
    ap.add_argument("--output", type=Path, default=HERE / "dist")
    args = ap.parse_args()
    print(build(args.version, args.output))
    return 0


if __name__ == "__main__":
    sys.exit(main())
