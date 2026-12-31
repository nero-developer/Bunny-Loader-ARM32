"""Check a tools/abi --no-hints report against the ARM64 to ARMv7 layout exceptions."""
from pathlib import Path
import re
import sys


def check(report):
    expected = set(Path(__file__).with_name("arm64-layout.txt").read_text().splitlines())
    lines = report.splitlines()
    if "OK: nothing missing" in lines:
        return
    summary = re.search(r"^FAIL: (\d+) missing$", report, re.M)
    if not summary:
        raise SystemExit("Incomplete ABI report")
    entries = [line.strip() for line in lines if line.startswith("  ")]
    if len(entries) != int(summary[1]):
        raise SystemExit("Unexpected ABI report format")
    unknown = sorted(set(entries) - expected)
    if unknown:
        raise SystemExit("Unexpected API differences:\n" + "\n".join(unknown))
    print(f"{len(entries)} known layout differences, no other missing signatures")


if __name__ == "__main__":
    check(Path(sys.argv[1]).read_text(encoding="utf-8-sig"))
