"""Build the SDK consumer through nk_dep with only the library sources available."""

import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def main():
    fixture = Path(__file__).resolve().parent
    root = fixture.parents[1]
    with tempfile.TemporaryDirectory(prefix="nk-parent-") as temp:
        parent = Path(temp) / "parent"
        build = Path(temp) / "build"
        vendor = parent / "subprojects" / "nodalkit"
        vendor.mkdir(parents=True)
        shutil.copyfile(fixture / "meson.build", parent / "meson.build")
        shutil.copyfile(root / "tests/install_smoke/main.cpp", parent / "main.cpp")
        for filename in ("meson.build", "meson.options"):
            shutil.copyfile(root / filename, vendor / filename)
        for directory in ("src", "include"):
            shutil.copytree(root / directory, vendor / directory)

        subprocess.run(["meson", "setup", "--wrap-mode=nodownload", build, parent], check=True)

        def inspect(option):
            return json.loads(subprocess.check_output(["meson", "introspect", build, option]))

        # Linux also needs generated Wayland protocol and optional shader targets.
        targets = [(t["name"], t["type"]) for t in inspect("--targets")
                   if t["subproject"] == "nodalkit" and t["type"] != "custom"]
        library = "static library" if sys.platform == "win32" else "shared library"
        if targets != [("NodalKit", library)]:
            raise SystemExit(f"Unexpected NodalKit targets: {targets}")
        if [test["name"] for test in inspect("--tests")] != ["consumer"]:
            raise SystemExit("The parent should register only its own test")
        if "catch2" in (build / "meson-logs/meson-log.txt").read_text(encoding="utf-8").lower():
            raise SystemExit("The subproject should not look up Catch2")
        subprocess.run(["meson", "test", "-C", build, "--print-errorlogs"], check=True)


if __name__ == "__main__":
    main()
