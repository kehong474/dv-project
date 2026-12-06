#!/usr/bin/env python3
"""Stage root-42 WriteAcToCsv.c as a separate plant-truth reference writer."""

from __future__ import annotations

import argparse
from pathlib import Path


REMOVED_HEADER = '''               fprintf(outfile[Isc],
                  ",Ac_PointErrDeg,Ac_SunErrDeg,Ac_SlewFrac,Ac_SlewElapsed,Ac_SunHold,Ac_PointHold");
'''

REMOVED_ROW = '''               fprintf(outfile[Isc],",%18.12le,%18.12le,%18.12le,%18.12le,%18.12le,%18.12le",
                  AC->FswPointErr/D2R,AC->FswSunErr/D2R,AC->FswSlewFrac,
                  AC->FswSlewElapsed,AC->FswSunHold,AC->FswPointHold);
'''


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", required=True)
    parser.add_argument("--output", required=True)
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    source = Path(args.input).read_text(encoding="utf-8")
    header_count = source.count(REMOVED_HEADER)
    row_count = source.count(REMOVED_ROW)
    if header_count != row_count or header_count > 1:
        raise SystemExit("Unsupported root-42 Ac truth writer layout")

    staged = source.replace(REMOVED_HEADER, "").replace(REMOVED_ROW, "")
    truth_replacements = (
        ('"Ac.csv"', '"AcTruth.csv"'),
        ('"Ac%1ld.csv"', '"AcTruth%1ld.csv"'),
        ('"Ac%02ld.csv"', '"AcTruth%02ld.csv"'),
        ('"Ac_Time,Ac_Mode"', '"Truth_Time,Truth_Mode"'),
        ('",Ac_svb_%ld"', '",Truth_svb_%ld"'),
        ('",Ac_bvb_%ld"', '",Truth_bvb_%ld"'),
        ('",Ac_Hvb_%ld"', '",Truth_Hvb_%ld"'),
    )
    for old, new in truth_replacements:
        staged = staged.replace(old, new)
    forbidden = (
        "FswPointErr",
        "FswSunErr",
        "FswSlewFrac",
        "FswSlewElapsed",
        "FswSunHold",
        "FswPointHold",
    )
    remaining = [token for token in forbidden if token in staged]
    if remaining:
        raise SystemExit(
            "Ac truth writer still uses ADCS diagnostics: " + ", ".join(remaining)
        )

    output = Path(args.output)
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(staged, encoding="utf-8", newline="\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
