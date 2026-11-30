#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2025-2026 Bitcrush QA FlexCo
#
# This file is part of instaprobe.
"""Generate LICENSES/THIRD_PARTY_NOTICES.txt from Qt's SBOM and documentation.

Qt (6.8+) installs SPDX SBOMs listing the third-party code inside each Qt
repository; the Qt documentation has one page per component with its full
license text. This script collects them for the Qt parts Instaprobe ships,
adds the components that are not part of Qt's SBOM, and writes one notices
file. Re-run it whenever the Qt version changes:

    python3 packaging/third_party/generate_notices.py \\
        --qt-prefix ~/Qt/6.10.2/macos --qt-docs ~/Qt/Docs/Qt-6.10.2
"""

from __future__ import annotations

import argparse
import glob
import html
import json
import os
import re
import sys
import textwrap
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

# Qt repositories whose libraries, plugins or QML modules end up in the packages.
SHIPPED_REPOS = ["qtbase", "qtdeclarative", "qtsvg", "qtmultimedia", "qtserialport", "qtgrpc",
                 "qthttpserver", "qtwebsockets", "qtimageformats"]
# Qt modules linked by the application (license taken from the SBOM).
SHIPPED_MODULES = {
    "qtbase": ["Core", "Gui", "Network"],
    "qtsvg": ["Svg"],
    "qtdeclarative": ["Qml", "Quick", "QuickControls2"],
    "qtmultimedia": ["Multimedia"],
    "qtserialport": ["SerialPort"],
    "qtgrpc": ["Protobuf"],
    "qthttpserver": ["HttpServer"],
    "qtwebsockets": ["WebSockets"],
}
# Attributions that belong to build tools, not to anything we ship.
EXCLUDE = re.compile(r"(Bootstrap|qtgrpcgen|qtprotobufgen|qmltyperegistrar|Tools?_"
                     r"|sources-Test-|TestInternals|QSQLiteDriverPlugin|cmake-runcmake)", re.I)

IONICONS_MIT = """The MIT License (MIT)

Copyright (c) 2015-present Ionic (http://ionic.io/)

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
"""

RULE = "=" * 78


def doc_pages(docs: Path) -> dict[str, str]:
    return {os.path.basename(p)[:-5]: p for p in glob.glob(str(docs / "*" / "*-attribution-*.html"))}


def license_text(page: str) -> str:
    """Full license text from a Qt attribution page (its <pre> blocks)."""
    s = Path(page).read_text(encoding="utf-8")
    blocks = re.findall(r"<pre[^>]*>(.*?)</pre>", s, flags=re.S)
    text = "\n\n".join(html.unescape(re.sub(r"<[^>]+>", "", b)).strip("\n") for b in blocks)
    return text.strip()


def collect(prefix: Path, docs: Path, version: str):
    pages = doc_pages(docs)
    modules = []
    components = {}
    missing = []
    for repo in SHIPPED_REPOS:
        sbom = prefix / "sbom" / f"{repo}-{version}.spdx.json"
        if not sbom.exists():
            sys.exit(f"SBOM not found: {sbom}")
        data = json.loads(sbom.read_text(encoding="utf-8"))
        for p in data["packages"]:
            sid = p["SPDXID"]
            for mod in SHIPPED_MODULES.get(repo, []):
                if sid.endswith(f"-qt-module-{mod}"):
                    modules.append((f"Qt {mod}", p.get("licenseDeclared", "")))
            if "-Attribution-" not in sid or EXCLUDE.search(sid):
                continue
            aid = sid.split("-Attribution-", 1)[1]
            # Doc pages are named after the Qt module (qtcore-attribution-md5),
            # the SBOM after the repository; match on the attribution id.
            norm = lambda x: x.lower().replace("_", "-")
            hits = [v for k, v in pages.items() if norm(k).endswith("-attribution-" + norm(aid))]
            page = next((v for v in hits if os.path.basename(v).startswith(repo)), hits[0] if hits else None)
            name = re.sub(r"^.*_Attribution_", "", p["name"])
            key = (name, p.get("versionInfo", ""))
            if key in components:
                continue
            text = license_text(page) if page else ""
            if not text:
                missing.append(sid)
            components[key] = {
                "name": name,
                "title": Path(page).read_text(encoding="utf-8").split("<title>")[1].split("|")[0].strip() if page else name,
                "version": p.get("versionInfo", ""),
                "license": p.get("licenseConcluded") or p.get("licenseDeclared", ""),
                "copyright": (p.get("copyrightText") or "").strip(),
                "repo": repo,
                "text": text,
            }
    return modules, sorted(components.values(), key=lambda c: c["title"].lower()), missing


def render(qt_version: str, modules, components) -> str:
    out = []
    w = out.append
    w("Instaprobe - third-party software notices")
    w(RULE)
    w("")
    w(textwrap.fill(
        "Instaprobe is Copyright (C) 2025-2026 Bitcrush QA FlexCo and licensed under the GNU General Public "
        "License, version 3 or (at your option) any later version (LICENSE). The binary packages include the "
        "third-party software listed below. Each component remains under its own license; the full texts "
        "follow. Because Qt HttpServer is licensed GPL-3.0-only, the distributed binaries as a whole are "
        "provided under GPL-3.0.", 78))
    w("")
    w(f"1. Qt {qt_version}")
    w("-" * 78)
    w("Copyright (C) The Qt Company Ltd. and other contributors. https://www.qt.io")
    w("The Qt libraries are dynamically linked and can be replaced by the user. Source code:")
    w(f"https://download.qt.io/official_releases/qt/{'.'.join(qt_version.split('.')[:2])}/{qt_version}/single/")
    w("")
    for name, lic in modules:
        w(f"  {name:<22} {lic}")
    w("")
    w("License texts: LGPL-3.0 in LGPL-3.0.txt, GPL-3.0 in LICENSE (top level).")
    w("")
    w("2. FFmpeg 7.1.2 (used by Qt Multimedia)")
    w("-" * 78)
    w("Copyright (C) the FFmpeg developers. https://ffmpeg.org")
    w("License: LGPL-2.1-or-later (built without GPL or non-free components).")
    w("Dynamically linked (libavcodec, libavformat, libavutil, libswresample, libswscale).")
    w("Source code: https://ffmpeg.org/releases/ffmpeg-7.1.2.tar.xz")
    w("License text: LGPL-2.1.txt")
    w("")
    w("3. Ionicons (user interface icons)")
    w("-" * 78)
    w("https://ionic.io/ionicons")
    w("")
    w(IONICONS_MIT)
    w(f"4. Third-party code contained in Qt {qt_version}")
    w("-" * 78)
    w("Generated from Qt's SBOM and documentation for the Qt parts shipped with Instaprobe.")
    w("")
    for c in components:
        w(RULE)
        w(f"{c['title']}")
        w(f"License: {c['license']}")
        if c["copyright"] and c["copyright"] != "NOASSERTION":
            w("")
            w(c["copyright"])
        if c["text"]:
            w("")
            w(c["text"])
        w("")
    return "\n".join(out).rstrip() + "\n"


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--qt-prefix", type=Path, required=True, help="Qt installation, e.g. ~/Qt/6.10.2/macos")
    ap.add_argument("--qt-docs", type=Path, required=True, help="Qt documentation, e.g. ~/Qt/Docs/Qt-6.10.2")
    ap.add_argument("--output", type=Path, default=ROOT / "LICENSES" / "THIRD_PARTY_NOTICES.txt")
    args = ap.parse_args()

    prefix = args.qt_prefix.expanduser()
    qt_version = prefix.parent.name if re.match(r"\d+\.\d+\.\d+", prefix.parent.name) else None
    if not qt_version:
        hits = glob.glob(str(prefix / "sbom" / "qtbase-*.spdx.json"))
        m = re.search(r"qtbase-(.+)\.spdx\.json", hits[0]) if hits else None
        if not m:
            sys.exit("no qtbase SBOM found")
        qt_version = m.group(1)

    modules, components, missing = collect(prefix, args.qt_docs.expanduser(), qt_version)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(render(qt_version, modules, components), encoding="utf-8")
    print(f"{args.output}: Qt {qt_version}, {len(modules)} modules, {len(components)} components")
    for sid in missing:
        print(f"warning: no license text found for {sid}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
