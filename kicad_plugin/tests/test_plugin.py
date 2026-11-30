# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2025-2026 Bitcrush QA FlexCo
#
# This file is part of instaprobe.
"""Tests for the KiCad plugin.

    python -m unittest discover -s kicad_plugin/tests

The kipy adapter test runs only where kicad-python is installed
(e.g. KiCad's plugin virtual environment).
"""

from __future__ import annotations

import json
import os
import sys
import threading
import unittest
from http.server import BaseHTTPRequestHandler, HTTPServer

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))

import client  # noqa: E402
import collect  # noqa: E402
from collect import PadInfo  # noqa: E402

MM = 1_000_000


def pad(ref, pin="1", net="GND", x=0.0, y=0.0, kind="PT_SMD", layers=("BL_F_Cu",), size=(1.0, 1.0), tp=False):
    return PadInfo(ref, pin, net, int(x * MM), int(y * MM), kind, list(layers),
                   (int(size[0] * MM), int(size[1] * MM)), 0, tp)


class CollectTest(unittest.TestCase):
    def test_coordinates_match_kicad_exports(self):
        # TP33 of examples/golden_board: KiCad internal (158, 152) mm,
        # IPC-D-356 says X+062205 Y-059843 (0.0001 in).
        p = collect.to_test_point(pad("TP33", net="/SIZES", x=158.0, y=152.0, size=(1.5, 1.5)))
        self.assertAlmostEqual(p["x"], 6.2205 * 25.4, places=2)
        self.assertAlmostEqual(p["y"], -5.9843 * 25.4, places=2)
        self.assertEqual(p["side"], "top")
        self.assertEqual(p["padSize"], 1.5)
        self.assertNotIn("throughHole", p)

    def test_sides(self):
        self.assertEqual(collect.side_of(pad("TP1", layers=["BL_B_Cu"])), "bottom")
        self.assertEqual(collect.side_of(pad("J1", kind="PT_PTH", layers=["BL_F_Cu", "BL_B_Cu"])), "both")
        self.assertEqual(collect.side_of(pad("X", layers=[])), "")
        th = collect.to_test_point(PadInfo("J1", "1", "A", 0, 0, "PT_PTH", ["BL_F_Cu", "BL_B_Cu"], (0, 0), 800_000))
        self.assertTrue(th["throughHole"])
        self.assertEqual(th["padSize"], 0.8)  # falls back to the drill

    def test_filter_and_testpoint_property(self):
        pads = [pad("TP10"), pad("TP2"), pad("R1", pin="1"), pad("R1", pin="2", tp=True),
                pad("TP3", net=""), pad("TP4", kind="PT_NPTH"), pad("TP5", layers=[])]
        r = collect.collect(pads)
        self.assertEqual([(p["reference"], p["pin"]) for p in r.points],
                         [("R1", "2"), ("TP2", "1"), ("TP10", "1")])  # natural order
        self.assertEqual((r.skipped_no_net, r.skipped_npth, r.skipped_no_copper), (1, 1, 1))
        self.assertIn("unconnected", r.summary())

    def test_selection_overrides_filter(self):
        pads = [pad("TP1"), pad("U1", pin="1"), pad("U1", pin="2"), pad("C1")]
        r = collect.collect(pads, selected_references={"U1"})
        self.assertEqual([p["pin"] for p in r.points], ["1", "2"])
        self.assertEqual(r.mode, "selection")

    def test_custom_filter(self):
        r = collect.collect([pad("TP1"), pad("J3")], reference_filter=r"^J\d+")
        self.assertEqual([p["reference"] for p in r.points], ["J3"])


class _Stub(BaseHTTPRequestHandler):
    received: list = []
    headers: list = []
    reply = (200, {"ok": True, "testPoints": 2, "tests": 1})

    def do_POST(self):
        body = self.rfile.read(int(self.headers["Content-Length"]))
        _Stub.received.append((self.path, self.headers.get("Content-Type"), json.loads(body)))
        _Stub.headers.append(dict(self.headers))
        code, payload = _Stub.reply
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.end_headers()
        self.wfile.write(json.dumps(payload).encode())

    def log_message(self, *args):
        pass


class ClientTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.server = HTTPServer(("127.0.0.1", 0), _Stub)
        cls.url = f"http://127.0.0.1:{cls.server.server_port}/api/v1"
        threading.Thread(target=cls.server.serve_forever, daemon=True).start()

    @classmethod
    def tearDownClass(cls):
        cls.server.shutdown()
        cls.server.server_close()

    def test_post(self):
        _Stub.reply = (200, {"ok": True, "testPoints": 1, "tests": 0})
        reply = client.send_test_points([{"reference": "TP1", "x": 1, "y": 2}], project="p", url=self.url)
        self.assertEqual(reply["testPoints"], 1)
        path, ctype, body = _Stub.received[-1]
        self.assertEqual(path, "/api/v1/testpoints")
        self.assertEqual(ctype, "application/json")  # the app rejects anything else
        self.assertEqual(body["source"], "KiCad")
        self.assertEqual(body["project"], "p")

    def test_token_header(self):
        _Stub.reply = (200, {"ok": True})
        os.environ["INSTAPROBE_API_TOKEN"] = "s3cret"
        try:
            client.send_test_points([{"reference": "TP1", "x": 1, "y": 2}], url=self.url)
        finally:
            del os.environ["INSTAPROBE_API_TOKEN"]
        self.assertEqual(_Stub.headers[-1].get("Authorization"), "Bearer s3cret")

    def test_rejection_message(self):
        _Stub.reply = (409, {"ok": False, "error": "a test is running"})
        with self.assertRaisesRegex(client.ApiError, "409.*a test is running"):
            client.send_test_points([{"reference": "TP1", "x": 1, "y": 2}], url=self.url)

    def test_not_running(self):
        with self.assertRaisesRegex(client.ApiError, "Cannot reach Instaprobe"):
            client.status(url="http://127.0.0.1:9/api/v1")


try:
    import kipy  # noqa: F401
    HAVE_KIPY = True
except ImportError:
    HAVE_KIPY = False


@unittest.skipUnless(HAVE_KIPY, "kicad-python not installed")
class KipyAdapterTest(unittest.TestCase):
    """Feed real kipy objects (as KiCad's API returns them) through the adapter."""

    def make_footprint(self, ref, pads):
        from kipy.board_types import FootprintInstance, Net, Pad
        from kipy.geometry import Vector2
        from kipy.proto.board.board_types_pb2 import BoardLayer, PadFabricationProperty, PadType

        fp = FootprintInstance()
        fp.reference_field.text.value = ref
        items = []
        for number, net, (x, y), side, kind, fab in pads:
            p = Pad()
            p.number = number
            n = Net()
            n.name = net
            p.net = n
            p.position = Vector2.from_xy_mm(x, y)
            p.pad_type = getattr(PadType, kind)
            p.fab_property = getattr(PadFabricationProperty, fab)
            layer = BoardLayer.BL_B_Cu if side == "bottom" else BoardLayer.BL_F_Cu
            p.padstack.layers = [BoardLayer.BL_F_Cu, BoardLayer.BL_B_Cu] if kind == "PT_PTH" else [layer]
            cl = p.padstack.proto.copper_layers.add()
            cl.layer = layer
            cl.size.x_nm = 1_500_000
            cl.size.y_nm = 1_000_000
            if kind == "PT_PTH":
                p.padstack.drill.diameter = Vector2.from_xy_mm(0.8, 0.8)
            items.append(p)
        fp.definition.items = items
        # Round trip through protobuf, like the API transport.
        return FootprintInstance(fp.proto)

    def test_adapter(self):
        import send_testpoints

        fps = [
            self.make_footprint("TP1", [("1", "GND", (100.0, 50.0), "bottom", "PT_SMD", "PFP_NONE")]),
            self.make_footprint("J1", [("1", "VCC", (110.0, 55.0), "top", "PT_PTH", "PFP_NONE"),
                                       ("2", "SIG", (112.54, 55.0), "top", "PT_PTH", "PFP_TESTPOINT")]),
        ]

        class Board:
            def get_footprints(self):
                return fps

            def get_selection(self, types=None):
                return []

        pads, selected = send_testpoints.pad_infos(Board())
        self.assertEqual(selected, set())
        self.assertEqual(len(pads), 3)
        r = collect.collect(pads, selected)
        got = {(p["reference"], p["pin"]): p for p in r.points}
        self.assertEqual(set(got), {("TP1", "1"), ("J1", "2")})
        tp1 = got[("TP1", "1")]
        self.assertEqual((tp1["x"], tp1["y"], tp1["side"], tp1["net"], tp1["padSize"]), (100.0, -50.0, "bottom", "GND", 1.5))
        j1 = got[("J1", "2")]
        self.assertEqual(j1["side"], "both")
        self.assertTrue(j1["throughHole"])


if __name__ == "__main__":
    unittest.main()
