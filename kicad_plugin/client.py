# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2025-2026 Bitcrush QA FlexCo
#
# This file is part of instaprobe.
"""Minimal client for the Instaprobe local API (docs/API.md). Standard library only."""

from __future__ import annotations

import json
import os
import urllib.error
import urllib.request

DEFAULT_URL = "http://127.0.0.1:8765/api/v1"


class ApiError(Exception):
    pass


def base_url() -> str:
    return os.environ.get("INSTAPROBE_URL", DEFAULT_URL).rstrip("/")


def _request(method: str, path: str, payload: dict | None = None, url: str | None = None,
             timeout: float = 10.0) -> dict:
    data = None
    headers = {"Accept": "application/json"}
    token = os.environ.get("INSTAPROBE_API_TOKEN", "")
    if token:
        headers["Authorization"] = f"Bearer {token}"
    if payload is not None:
        data = json.dumps(payload).encode("utf-8")
        headers["Content-Type"] = "application/json"
    req = urllib.request.Request((url or base_url()) + path, data=data, headers=headers, method=method)
    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            return json.loads(resp.read().decode("utf-8"))
    except urllib.error.HTTPError as e:
        try:
            message = json.loads(e.read().decode("utf-8")).get("error", e.reason)
        except (ValueError, AttributeError):
            message = e.reason
        raise ApiError(f"Instaprobe rejected the request ({e.code}): {message}") from None
    except (urllib.error.URLError, ConnectionError, TimeoutError) as e:
        raise ApiError(
            f"Cannot reach Instaprobe at {url or base_url()}.\n"
            "Start the application and check Settings ▸ API (it must be active)."
            f"\n\n({getattr(e, 'reason', e)})"
        ) from None


def status(url: str | None = None) -> dict:
    return _request("GET", "/status", url=url)


def send_test_points(points: list[dict], project: str = "", file: str = "", url: str | None = None) -> dict:
    payload = {"source": "KiCad", "project": project, "file": file, "testPoints": points}
    return _request("POST", "/testpoints", payload, url=url, timeout=30.0)
