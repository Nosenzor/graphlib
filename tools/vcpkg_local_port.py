#!/usr/bin/env python3
"""Derive an overlay port that builds THIS checkout instead of a published tag.

The CI port job must test the real recipe (ports/graphlib/portfile.cmake) against
the commit under test, not against whatever the last tag contains. Rather than
duplicating the portfile — which would drift from the real one — this rewrites the
`vcpkg_from_github(...)` call into a `set(SOURCE_PATH ...)` pointing at the repo.

Usage: tools/vcpkg_local_port.py --out <dir> [--source <repo root>]
"""

import argparse
import pathlib
import re
import shutil
import sys

parser = argparse.ArgumentParser()
parser.add_argument("--out", required=True, help="overlay directory to create")
parser.add_argument("--source", default=str(pathlib.Path(__file__).resolve().parent.parent))
args = parser.parse_args()

repo = pathlib.Path(args.source).resolve()
port_src = repo / "ports" / "graphlib"
out = pathlib.Path(args.out).resolve() / "graphlib"
out.mkdir(parents=True, exist_ok=True)

portfile = (port_src / "portfile.cmake").read_text()
# vcpkg_from_github(...) spans multiple lines; match up to its closing paren.
pattern = re.compile(r"vcpkg_from_github\(.*?\n\)\n", re.DOTALL)
if not pattern.search(portfile):
    sys.exit("vcpkg_local_port: vcpkg_from_github(...) block not found in portfile.cmake")
cmake_path = repo.as_posix()
portfile = pattern.sub(f'set(SOURCE_PATH "{cmake_path}")\n', portfile, count=1)

(out / "portfile.cmake").write_text(portfile)
shutil.copy(port_src / "vcpkg.json", out / "vcpkg.json")
shutil.copy(port_src / "usage", out / "usage")
print(f"overlay port written to {out} (SOURCE_PATH={cmake_path})")
