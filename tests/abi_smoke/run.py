"""Check an installed shared library against a release checkout on the same host."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import difflib
import os
from pathlib import Path
import re
import shlex
import subprocess
import tempfile


def pkg_config(option):
    return subprocess.check_output(["pkg-config", option, "nodalkit"], text=True).strip()


def vtables(include, audit, output):
    # The release audit takes virtual member addresses. This makes Clang emit
    # the complete tables, including inherited and protected slots. Compare
    # both header sets with the same compiler, ignoring unordered override maps.
    dump = subprocess.check_output([
        os.environ.get("CLANGXX", "clang++"), "-std=c++20", "-I", include,
        "-Xclang", "-fdump-vtable-layouts", "-c", audit, "-o", output,
    ], text=True)
    tables = {}
    for match in re.finditer(r"^Vtable for '(nk::[^']+)' \((\d+) entries\)\.\n(.*?)(?:\n\n|\Z)",
                             dump, re.M | re.S):
        name, count, body = match.groups()
        if len(re.findall(r"^\s*\d+ \|", body, re.M)) != int(count) or name in tables:
            raise SystemExit(f"Unexpected Clang vtable record for {name}")
        tables[name] = body.splitlines(keepends=True)
    required = {"nk::Widget", "nk::LayoutManager", "nk::AbstractListModel", "nk::Renderer",
                "nk::TextField", "nk::PlatformBackend"}
    missing = required - tables.keys()
    if missing:
        raise SystemExit("Missing Clang vtable records: " + ", ".join(sorted(missing)))
    return tables


def compare_vtables(old, current, audit, temp):
    before = vtables(old, audit, temp / "release.o")
    after = vtables(current, audit, temp / "installed.o")
    for name in sorted(before.keys() | after.keys()):
        if before.get(name) != after.get(name):
            raise SystemExit("".join(difflib.unified_diff(
                before.get(name, []), after.get(name, []), f"release {name}", f"installed {name}")))
    return len(before)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline", type=Path, help="NodalKit release source tree")
    baseline = parser.parse_args().baseline.resolve()
    old = baseline / "include"
    current = Path(pkg_config("--variable=includedir"))
    libdir = pkg_config("--variable=libdir")
    headers = [path.relative_to(old) for path in (old / "nk").rglob("*.h")]
    if not headers:
        raise SystemExit(f"No release headers under {old}")
    missing = sorted(str(path) for path in headers if not (current / path).is_file())
    if missing:
        raise SystemExit("Missing installed headers\n" + "\n".join(missing))

    compiler = shlex.split(os.environ.get("CXX", "c++"))
    # Compile one translation unit per header so transitive includes from
    # another SDK header cannot mask a missing prerequisite.
    installed = sorted(path.relative_to(current) for path in (current / "nk").rglob("*.h"))
    audit_source = Path(__file__).parents[1] / "public_api_audit/main.cpp"
    includes = set(audit_source.read_text(encoding="utf-8").splitlines())
    omitted = [str(h) for h in installed if f"#include <{h}>" not in includes]
    if omitted:
        raise SystemExit("Headers missing from the public API audit: " + ", ".join(omitted))
    installed.append(Path("nk_version.h"))

    def check_header(header):
        subprocess.run([*compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror", "-pedantic",
                        "-I", current, "-x", "c++", "-fsyntax-only", "-"],
                       input=f"#include <{header}>\n", text=True, check=True)

    with ThreadPoolExecutor(max_workers=min(4, os.cpu_count() or 1)) as workers:
        list(workers.map(check_header, installed))

    flags = shlex.split(pkg_config("--libs"))
    with tempfile.TemporaryDirectory(prefix="nk-abi-") as temp:
        def build(name, include, source):
            binary = Path(temp) / name
            subprocess.run([
                *compiler, "-std=c++20", "-I", include, source, *flags,
                f"-Wl,-rpath,{libdir}", "-o", binary,
            ], check=True)
            return binary

        probe = Path(__file__).with_name("layout.cpp")
        layouts = [
            subprocess.check_output(build(name, include, probe), text=True).splitlines(True)
            for name, include in (("release", old), ("installed", current))
        ]
        if layouts[0] != layouts[1]:
            raise SystemExit("".join(difflib.unified_diff(*layouts, "release", "installed")))

        audit_source = baseline / "tests/public_api_audit/main.cpp"
        table_count = compare_vtables(old, current, audit_source, Path(temp))
        dispatch_source = Path(__file__).parents[1] / "install_smoke/dispatch.cpp"
        subprocess.run([build("dispatch", old, dispatch_source)], check=True)

        # The consumer sees only the release headers and links the current library.
        consumer = build("consumer", old, baseline / "tests/install_smoke/main.cpp")
        subprocess.run([consumer], check=True)
        # Compiling the previous audit against its own declarations catches
        # lost exports even if a matching entry disappears from today's audit.
        audit = build("audit", old, audit_source)
        subprocess.run([audit], check=True)
        fields = sum(".fields " in line for line in layouts[0])
        print(f"Checked {len(installed)} standalone headers, {len(layouts[0]) - fields} layouts, "
              f"{fields} field groups, {table_count} vtables, dispatch, audit and consumer")


if __name__ == "__main__":
    main()
