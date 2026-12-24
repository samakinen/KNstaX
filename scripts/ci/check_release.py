#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2025-2026 Sami Mäkinen
"""Check that the version is stated the same everywhere and has a changelog entry.

    check_release.py                      the tree is consistent
    check_release.py --tag v1.2.3         ... and is what the tag says
    check_release.py --tag v1.2.3 --notes notes.md
                                          ... and write that version's changelog
"""

import argparse
import pathlib
import re
import sys

VERSION = re.compile(r"\d+\.\d+\.\d+(?:-[0-9A-Za-z.-]+)?")


def component_version(root):
    text = (root / "idf_component.yml").read_text(encoding="utf-8")
    match = re.search(r"^version:\s*\"?([^\s\"]+)", text, re.MULTILINE)
    return match.group(1) if match else None


def header_versions(root):
    """The version as knx.hpp states it: from its numbers, and as its string."""
    text = (root / "include/knx/knx.hpp").read_text(encoding="utf-8")

    def define(name):
        match = re.search(rf"^#define KNX_STACK_VERSION{name} \"?([^\s\"]*)\"?\s*$", text, re.MULTILINE)
        return match.group(1) if match else ""

    numbers = ".".join(define(part) for part in ("_MAJOR", "_MINOR", "_PATCH"))
    suffix = define("_SUFFIX")
    return numbers + (f"-{suffix}" if suffix else ""), define("")


def changelog_entry(root, version):
    """The text below the version's dated heading, or None without one."""
    text = (root / "CHANGELOG.md").read_text(encoding="utf-8")
    match = re.search(
        rf"^## \[{re.escape(version)}\] - \d{{4}}-\d{{2}}-\d{{2}}\s*?\n(.*?)(?=^## \[|^\[[^\]]+\]: |\Z)",
        text, re.MULTILINE | re.DOTALL)
    return match.group(1).strip() if match else None


def check(root, tag=None):
    """Returns (problems, version, changelog entry)."""
    version = component_version(root)
    if not version or not VERSION.fullmatch(version):
        return [f"idf_component.yml: no usable version ({version})"], version, None
    problems = []
    for what, stated in zip(("numbers", "string"), header_versions(root)):
        if stated != version:
            problems.append(f"include/knx/knx.hpp: version {what} say {stated}, idf_component.yml says {version}")
    entry = changelog_entry(root, version)
    if not entry:
        problems.append(f"CHANGELOG.md: no entry '## [{version}] - <date>', or an empty one")
    if tag is not None and tag != f"v{version}":
        problems.append(f"tag {tag} does not match version {version} (expected v{version})")
    return problems, version, entry


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--tag")
    parser.add_argument("--notes", type=pathlib.Path)
    parser.add_argument("--root", type=pathlib.Path, default=pathlib.Path(__file__).resolve().parents[2])
    args = parser.parse_args()

    problems, version, entry = check(args.root, args.tag)
    for problem in problems:
        print(f"error: {problem}", file=sys.stderr)
    if problems:
        return 1
    if args.notes:
        args.notes.write_text(entry + "\n", encoding="utf-8")
    print(f"version {version}: consistent, with a changelog entry")
    return 0


if __name__ == "__main__":
    sys.exit(main())
