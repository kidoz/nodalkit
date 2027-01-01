"""Check an installed shared library against a release checkout on the same host."""

import argparse
import difflib
import os
from pathlib import Path
import shlex
import subprocess
import tempfile


def pkg_config(option):
    return subprocess.check_output(["pkg-config", option, "nodalkit"], text=True).strip()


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

        # The consumer sees only the release headers and links the current library.
        consumer = build("consumer", old, baseline / "tests/install_smoke/main.cpp")
        subprocess.run([consumer], check=True)
        fields = sum(".fields " in line for line in layouts[0])
        print(f"Checked {len(headers)} headers, {len(layouts[0]) - fields} layouts, "
              f"{fields} field groups and release consumer")


if __name__ == "__main__":
    main()
