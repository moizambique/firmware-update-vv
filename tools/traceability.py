#!/usr/bin/env python3
"""Generate the requirements traceability matrix and fail on gaps.

Inputs:  docs/requirements.json, a pytest results file (default build/verification_results.json)
Output:  a markdown report (default build/traceability.md, also printed to stdout)

Use --results/--out/--title to report on another run, e.g. the Renode-emulated firmware.
Checks (exit code 1 on any failure):
  * every requirement is covered by at least one test
  * every test linked to a requirement passed
  * tests only reference requirement IDs that exist
  * docs/RISK.md only references requirement IDs that exist
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--results", default="build/verification_results.json")
    parser.add_argument("--out", default="build/traceability.md")
    parser.add_argument("--title", default="Requirements traceability matrix")
    args = parser.parse_args()

    requirements = json.loads((ROOT / "docs" / "requirements.json").read_text(encoding="utf-8"))
    results_path = ROOT / args.results
    if not results_path.exists():
        print(f"{args.results} missing: run pytest first", file=sys.stderr)
        return 1
    results = json.loads(results_path.read_text(encoding="utf-8"))

    known = {r["id"] for r in requirements}
    by_req: dict[str, list[dict]] = defaultdict(list)
    errors: list[str] = []

    for result in results:
        for req_id in result["requirements"]:
            if req_id not in known:
                errors.append(f"{result['test']} references unknown requirement {req_id}")
            by_req[req_id].append(result)

    risk_text = (ROOT / "docs" / "RISK.md").read_text(encoding="utf-8")
    for req_id in sorted(set(re.findall(r"REQ-\d{3}", risk_text)) - known):
        errors.append(f"docs/RISK.md references unknown requirement {req_id}")

    lines = [
        f"# {args.title}",
        "",
        "| Requirement | Title | Hazards | Tests | Passed | Status |",
        "| --- | --- | --- | ---: | ---: | --- |",
    ]
    for req in requirements:
        tests = by_req.get(req["id"], [])
        passed = sum(1 for t in tests if t["outcome"] == "passed")
        if not tests:
            status = "NOT VERIFIED (no tests)"
            errors.append(f"{req['id']} has no tests")
        elif passed != len(tests):
            status = "FAILED"
            errors.append(f"{req['id']}: {len(tests) - passed} linked test(s) did not pass")
        else:
            status = "Verified"
        lines.append(
            f"| {req['id']} | {req['title']} | {', '.join(req['hazards'])} | {len(tests)} | {passed} | {status} |"
        )

    total = len(results)
    passed_total = sum(1 for r in results if r["outcome"] == "passed")
    lines += ["", f"**{len(requirements)} requirements, {total} test cases, {passed_total} passed.**"]
    if errors:
        lines += ["", "## Problems", ""] + [f"- {e}" for e in errors]

    report = "\n".join(lines) + "\n"
    out_path = ROOT / args.out
    out_path.parent.mkdir(exist_ok=True)
    out_path.write_text(report, encoding="utf-8")
    print(report)
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
