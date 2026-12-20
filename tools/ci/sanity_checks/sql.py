#!/usr/bin/env python3
"""Check MariaDB double-dash syntax in SQL comments.

MariaDB only treats `--` as a comment introducer when followed by whitespace
(or end of line); `--foo` at the start of a line is NOT a comment to the
server and will error or be misparsed. This checker flags two hazards:

  (a) a line that starts with `--` where the third character exists and is
      neither a space nor another `-` (i.e. `--bad`, not `-- good` or bare `--`).
  (b) a line that starts with `---` (three or more dashes): ambiguous between
      a comment and a stray extra dash, and easy to misread either way.

This is a line-start check only: it does not attempt to parse comments that
begin mid-line. Mid-line `--` detection would have to track whether we are
inside a string literal first, and seed-data INSERT statements are full of
`--` sequences inside quoted strings (item flavor text, place names, etc.);
a naive mid-line scan would false-positive constantly on those, so this
checker deliberately looks only at the leading (whitespace-stripped) token.

Comment-only lines may delimit generated sections after executable DDL or seed
rows. The only syntax rule enforced here is MariaDB's required whitespace after
the two comment dashes.

Exit code 0 when clean, 1 when any offender is found.
"""

import argparse
import os
import sys


def iter_sql_files(root):
    for dirpath, dirnames, filenames in os.walk(root):
        rel = os.path.relpath(dirpath, root).replace("\\", "/")
        if (
            rel == "backups"
            or rel.startswith("backups/")
            or rel.startswith("backups\\")
        ):
            dirnames[:] = []
            continue
        for name in sorted(filenames):
            if name.endswith(".sql"):
                yield os.path.join(dirpath, name)


def check_line(stripped):
    """Return a reason string if `stripped` is an offending comment line, else None."""
    if not stripped.startswith("--"):
        return None
    if stripped.startswith("---"):
        return "ambiguous '---' comment/rule marker"
    if len(stripped) >= 3 and stripped[2] not in (" ", "-"):
        return "bare '--' not followed by a space (MariaDB requires '-- ')"
    return None


def check_file(path):
    findings = []
    with open(path, "r", encoding="utf-8", errors="replace") as fh:
        for lineno, line in enumerate(fh, start=1):
            stripped = line.strip()
            reason = check_line(stripped)
            if reason is not None:
                findings.append((lineno, reason))
    return findings


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument(
        "root", nargs="?", default="sql", help="directory to scan (default: sql)"
    )
    args = ap.parse_args(argv)

    all_findings = []
    for path in iter_sql_files(args.root):
        rel = os.path.relpath(path, ".").replace("\\", "/")
        for lineno, reason in check_file(path):
            all_findings.append((rel, lineno, reason))

    all_findings.sort()
    for rel, lineno, reason in all_findings:
        print(f"{rel}:{lineno}: {reason}")

    if all_findings:
        print(f"--- {len(all_findings)} SQL comment findings ---", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
