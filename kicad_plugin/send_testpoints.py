# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2025-2026 Bitcrush QA FlexCo
#
# This file is part of instaprobe.
"""KiCad PCB editor action: send test points to the running Instaprobe app.

KiCad starts this script in the plugin's virtual environment with
KICAD_API_SOCKET / KICAD_API_TOKEN set (Preferences ▸ Plugins ▸ "Enable KiCad
API" must be on).

Options (environment variables):
  INSTAPROBE_URL     API base URL, default http://127.0.0.1:8765/api/v1
  INSTAPROBE_FILTER  reference regular expression, default ^TP\\d+
"""

from __future__ import annotations

import os
import sys
import traceback

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import client  # noqa: E402
from collect import DEFAULT_REFERENCE_FILTER, PadInfo, collect  # noqa: E402

TITLE = "Instaprobe"


def show(message: str, error: bool = False) -> None:
    """Report to the user: a dialog if Tk is available, stderr otherwise."""
    print(message, file=sys.stderr if error else sys.stdout)
    try:
        import tkinter
        from tkinter import messagebox

        root = tkinter.Tk()
        root.withdraw()
        root.attributes("-topmost", True)
        (messagebox.showerror if error else messagebox.showinfo)(TITLE, message, parent=root)
        root.destroy()
    except Exception:  # no display / no Tk: the console output has to do
        pass


def pad_infos(board) -> tuple[list[PadInfo], set[str]]:
    """Read every footprint pad of the board, plus the selected footprints' references."""
    from kipy.proto.board.board_types_pb2 import BoardLayer, PadFabricationProperty, PadType
    from kipy.proto.common.types.enums_pb2 import KiCadObjectType

    outer = {BoardLayer.BL_F_Cu, BoardLayer.BL_B_Cu}
    pads: list[PadInfo] = []
    for fp in board.get_footprints():
        ref = fp.reference_field.text.value
        # Footprint children carry absolute board positions.
        for pad in fp.definition.pads:
            stack = pad.padstack
            layers = [BoardLayer.Name(l) for l in stack.layers if l in outer]
            # Normal padstacks have one copper entry, custom ones one per layer:
            # the largest outline is what the camera will see.
            sizes = [(cl.size.x, cl.size.y) for cl in stack.copper_layers if cl.size.x > 0 or cl.size.y > 0]
            size = max(sizes, key=max) if sizes else (0, 0)
            drill = stack.drill.diameter.x if pad.pad_type in (PadType.PT_PTH, PadType.PT_NPTH) else 0
            pads.append(PadInfo(
                reference=ref,
                pin=pad.number,
                net=pad.net.name,
                x_nm=pad.position.x,
                y_nm=pad.position.y,
                pad_type=PadType.Name(pad.pad_type),
                layers=layers,
                size_nm=size,
                drill_nm=drill,
                testpoint_property=pad.fab_property == PadFabricationProperty.PFP_TESTPOINT,
            ))

    selected = {fp.reference_field.text.value
                for fp in board.get_selection(types=[KiCadObjectType.KOT_PCB_FOOTPRINT])}
    return pads, selected


def main() -> int:
    try:
        from kipy import KiCad
    except ImportError:
        show("The kicad-python package is missing. KiCad installs it from requirements.txt "
             "when the plugin is loaded; restart KiCad or reinstall the plugin.", error=True)
        return 1

    try:
        board = KiCad().get_board()
        pads, selected = pad_infos(board)
        project = ""
        try:
            project = board.get_project().name
        except Exception:
            pass
        file_name = board.name

        result = collect(pads, selected, os.environ.get("INSTAPROBE_FILTER", DEFAULT_REFERENCE_FILTER))
        if not result.points:
            show("No test points found.\n\nSelect the footprints to transfer, or use TP* footprints / "
                 "pads with the fabrication property \"Test point pad\".\n\n" + result.summary(), error=True)
            return 1

        reply = client.send_test_points(result.points, project=project or file_name, file=file_name)
        show(f"Sent {reply.get('testPoints', len(result.points))} test points of {file_name} to Instaprobe; "
             f"{reply.get('tests', 0)} tests generated.\n\n{result.summary()}")
        return 0
    except client.ApiError as e:
        show(str(e), error=True)
    except Exception as e:  # KiCad API errors, unexpected board data
        traceback.print_exc()
        show(f"Transfer failed: {e}", error=True)
    return 1


if __name__ == "__main__":
    sys.exit(main())
