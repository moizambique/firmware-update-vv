"""Fixtures and requirement-result recording for the system tests.

The device under test is the bootloader simulator (build/bootsim). Override with FWU_BOOTSIM.
"""
from __future__ import annotations

import json
import os
import pathlib
import sys

import pytest

sys.path.insert(0, str(pathlib.Path(__file__).parent))

from device import Sim  # noqa: E402

ROOT = pathlib.Path(__file__).resolve().parent.parent
_results: list[dict] = []


def _find_exe() -> pathlib.Path:
    override = os.environ.get("FWU_BOOTSIM")
    if override:
        return pathlib.Path(override).resolve()
    for name in ("bootsim.exe", "bootsim"):
        candidate = ROOT / "build" / name
        if candidate.exists():
            return candidate.resolve()
    pytest.exit("bootsim not found: build it first (see README) or set FWU_BOOTSIM", returncode=2)


@pytest.fixture
def sim():
    device = Sim(_find_exe())
    yield device
    device.close()


@pytest.fixture
def provisioned(sim):
    """Device with a confirmed v1 factory image that has booted once."""
    sim.provision(1, 3000)
    booted = sim.boot()
    assert booted["ok"] and booted["version"] == 1 and not booted["tentative"]
    return sim


def pytest_configure(config):
    config.addinivalue_line("markers", "req(*ids): requirement IDs this test verifies")


@pytest.hookimpl(hookwrapper=True)
def pytest_runtest_makereport(item, call):
    outcome = yield
    report = outcome.get_result()
    if report.when == "call" or (report.when == "setup" and report.outcome != "passed"):
        reqs = [arg for mark in item.iter_markers(name="req") for arg in mark.args]
        _results.append({"test": item.nodeid, "outcome": report.outcome, "requirements": reqs})


def pytest_sessionfinish(session, exitstatus):
    out = ROOT / "build" / "verification_results.json"
    out.parent.mkdir(exist_ok=True)
    out.write_text(json.dumps(_results, indent=2), encoding="utf-8")
