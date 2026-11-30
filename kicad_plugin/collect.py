# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2025-2026 Bitcrush QA FlexCo
#
# This file is part of instaprobe.
"""Turn KiCad pads into Instaprobe test points.

Pure Python, no KiCad dependency: send_testpoints.py adapts kipy objects to
PadInfo, so the selection and conversion rules can be unit tested.

Coordinates follow KiCad's IPC-D-356 and position-file exports: millimetres,
absolute board coordinates with the Y axis pointing up (KiCad's internal Y
points down). A transfer through the API and an import of an exported file
therefore give identical test points.
"""

from __future__ import annotations

import re
from dataclasses import dataclass, field

NM_PER_MM = 1_000_000
DEFAULT_REFERENCE_FILTER = r"^TP\d+"


@dataclass
class PadInfo:
    reference: str
    pin: str
    net: str
    x_nm: int
    y_nm: int
    pad_type: str  # "PT_PTH", "PT_SMD", "PT_NPTH", "PT_EDGE_CONNECTOR"
    layers: list[str]  # copper layers, e.g. ["BL_F_Cu"]
    size_nm: tuple[int, int] = (0, 0)
    drill_nm: int = 0
    testpoint_property: bool = False  # pad fabrication property "test point"


@dataclass
class Collection:
    points: list[dict] = field(default_factory=list)
    skipped_no_net: int = 0
    skipped_no_copper: int = 0
    skipped_npth: int = 0
    mode: str = ""  # "selection" or "filter"

    def summary(self) -> str:
        parts = [f"{len(self.points)} test points ({self.mode})"]
        if self.skipped_no_net:
            parts.append(f"{self.skipped_no_net} unconnected pads skipped")
        if self.skipped_npth:
            parts.append(f"{self.skipped_npth} non-plated holes skipped")
        if self.skipped_no_copper:
            parts.append(f"{self.skipped_no_copper} pads without outer copper skipped")
        return ", ".join(parts)


def side_of(pad: PadInfo) -> str:
    if pad.pad_type == "PT_PTH":
        return "both"
    if "BL_F_Cu" in pad.layers:
        return "top"
    if "BL_B_Cu" in pad.layers:
        return "bottom"
    return ""


def to_test_point(pad: PadInfo) -> dict:
    w, h = pad.size_nm
    size_mm = max(w, h) / NM_PER_MM
    if size_mm <= 0:
        size_mm = pad.drill_nm / NM_PER_MM if pad.drill_nm > 0 else 1.0
    tp = {
        "reference": pad.reference,
        "pin": pad.pin,
        "net": pad.net,
        "x": round(pad.x_nm / NM_PER_MM, 6),
        "y": round(-pad.y_nm / NM_PER_MM, 6),
        "side": side_of(pad),
        "padSize": round(size_mm, 4),
    }
    if pad.pad_type == "PT_PTH":
        tp["throughHole"] = True
    return tp


def is_test_point(pad: PadInfo, reference_filter: str) -> bool:
    if pad.testpoint_property:
        return True
    return bool(reference_filter) and re.search(reference_filter, pad.reference, re.IGNORECASE) is not None


def collect(pads: list[PadInfo], selected_references: set[str] | None = None,
            reference_filter: str = DEFAULT_REFERENCE_FILTER) -> Collection:
    """Select and convert pads.

    If footprints are selected in the editor, all their pads are taken.
    Otherwise pads of footprints matching `reference_filter` and pads whose
    fabrication property is "test point" are taken.
    """
    result = Collection(mode="selection" if selected_references else "test points")
    for pad in pads:
        if selected_references:
            if pad.reference not in selected_references:
                continue
        elif not is_test_point(pad, reference_filter):
            continue
        if pad.pad_type == "PT_NPTH":
            result.skipped_npth += 1
            continue
        if not pad.net:
            result.skipped_no_net += 1
            continue
        if not side_of(pad):
            result.skipped_no_copper += 1
            continue
        result.points.append(to_test_point(pad))
    result.points.sort(key=lambda p: (natural_key(p["reference"]), natural_key(p["pin"])))
    return result


def natural_key(s: str):
    """TP2 before TP10."""
    return [int(t) if t.isdigit() else t.lower() for t in re.split(r"(\d+)", s)]
