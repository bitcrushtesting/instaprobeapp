#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2025-2026 Bitcrush QA FlexCo
#
# This file is part of instaprobe.
"""Install the Instaprobe plugin into KiCad's user plugin directory.

    python3 install.py             # copy into every KiCad >= 9 found
    python3 install.py --link      # symlink instead (for development)
    python3 install.py --version 10.0
    python3 install.py --uninstall
"""

from __future__ import annotations

import argparse
import os
import platform
import shutil
import sys
from pathlib import Path

PLUGIN_DIR_NAME = "com.bitcrushtesting.instaprobe"
SOURCE = Path(__file__).resolve().parent
FILES = ["plugin.json", "requirements.txt", "send_testpoints.py", "collect.py", "client.py", "icons"]


def kicad_roots() -> Path:
    system = platform.system()
    if system == "Darwin":
        return Path.home() / "Documents" / "KiCad"
    if system == "Windows":
        return Path(os.environ.get("USERPROFILE", Path.home())) / "Documents" / "KiCad"
    return Path(os.environ.get("XDG_DATA_HOME", Path.home() / ".local" / "share")) / "kicad"


def versions(root: Path) -> list[str]:
    found = []
    if root.is_dir():
        for d in root.iterdir():
            try:
                if d.is_dir() and float(d.name) >= 9.0:
                    found.append(d.name)
            except ValueError:
                pass
    return sorted(found)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--version", action="append", help="KiCad version directory, e.g. 10.0 (repeatable)")
    ap.add_argument("--link", action="store_true", help="symlink the source directory instead of copying")
    ap.add_argument("--uninstall", action="store_true")
    args = ap.parse_args()

    root = kicad_roots()
    targets = args.version or versions(root)
    if not targets:
        print(f"No KiCad 9 or newer user directory found in {root}; pass --version.", file=sys.stderr)
        return 1

    for v in targets:
        dest = root / v / "plugins" / PLUGIN_DIR_NAME
        if dest.is_symlink() or dest.is_file():
            dest.unlink()
        elif dest.exists():
            shutil.rmtree(dest)
        if args.uninstall:
            print(f"Removed {dest}")
            continue
        dest.parent.mkdir(parents=True, exist_ok=True)
        if args.link:
            dest.symlink_to(SOURCE, target_is_directory=True)
        else:
            dest.mkdir()
            for name in FILES:
                src = SOURCE / name
                (shutil.copytree if src.is_dir() else shutil.copy2)(src, dest / name)
        print(f"Installed into {dest}")

    if not args.uninstall:
        print("\nIn KiCad: Preferences ▸ Plugins ▸ enable the KiCad API, then restart the PCB editor.\n"
              "KiCad installs kicad-python into the plugin's environment on first load.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
