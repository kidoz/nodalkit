"""Build and smoke-test a relocatable SDK from a clean Meson installation."""

import argparse
import hashlib
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile


ROOT = Path(__file__).resolve().parents[1]


def stage(prefix, dest, version):
    shutil.copytree(prefix / "include", dest / "include")
    shutil.copyfile(ROOT / "LICENSE", dest / "LICENSE")
    lib = dest / "lib"
    (lib / "pkgconfig").mkdir(parents=True)
    metadata = Path("lib/pkgconfig/nodalkit.pc")
    text = (prefix / metadata).read_text(encoding="utf-8")
    text, count = re.subn(r"^prefix=.*$", "prefix=${pcfiledir}/../..", text, flags=re.M)
    if count != 1:
        raise SystemExit("Expected one pkg-config prefix")
    (dest / metadata).write_text(text, encoding="utf-8")

    if sys.platform == "win32":
        shutil.copy2(prefix / "lib/libNodalKit.a", lib)
        return

    major, minor, _ = version.split("-", 1)[0].split(".")
    abi = f"{major}.{minor}" if major == "0" else major
    if sys.platform == "darwin":
        linker, runtime = "libNodalKit.dylib", f"libNodalKit.{abi}.dylib"
    else:
        linker, runtime = "libNodalKit.so", f"libNodalKit.so.{abi}"
    source = prefix / "lib" / runtime
    if not source.samefile(prefix / "lib" / linker):
        raise SystemExit("SDK linker and runtime libraries disagree")

    library = lib / runtime
    shutil.copy2(source, library)
    if sys.platform == "darwin":
        metadata = subprocess.check_output(["otool", "-L", library], text=True).splitlines()[1]
        compatibility = abi + (".0" if "." in abi else ".0.0")
        current = version.split("-", 1)[0]
        if f"/{runtime} (compatibility version {compatibility}, current version {current})" not in metadata:
            raise SystemExit(f"Unexpected library versions: {metadata}")
        subprocess.run(["install_name_tool", "-id", f"@rpath/{runtime}", library], check=True)
        subprocess.run(["codesign", "--force", "--sign", "-", library], check=True)
        subprocess.run(["codesign", "--verify", library], check=True)
    else:
        dynamic = subprocess.check_output(["readelf", "-d", library], text=True)
        if not any("(SONAME)" in line and f"[{runtime}]" in line for line in dynamic.splitlines()):
            raise SystemExit(f"Expected SONAME {runtime}")

    # Common ZIP extractors do not preserve symlinks. Supply both the file
    # used by -lNodalKit and the name recorded by the runtime loader.
    shutil.copy2(library, lib / linker)


def check_consumer(prefix, build, version):
    env = dict(os.environ, PKG_CONFIG_PATH=str(prefix / "lib/pkgconfig"))
    if sys.platform == "win32":
        env.update(CC="clang", CXX="clang++", CXX_LD="lld")

    def query(option):
        return subprocess.check_output(["pkg-config", option, "nodalkit"], env=env, text=True).strip()

    if query("--modversion") != version or not Path(query("--variable=libdir")).samefile(prefix / "lib"):
        raise SystemExit("pkg-config did not resolve the unpacked SDK")
    subprocess.run(["meson", "setup", build, ROOT / "tests/install_smoke", "--buildtype=release"],
                   env=env, check=True)
    subprocess.run(["meson", "test", "-C", build, "--print-errorlogs"], env=env, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("prefix", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    header = (args.prefix / "include/nk_version.h").read_text(encoding="utf-8")
    version = re.search(r'^#define NK_VERSION "([0-9]+[.][0-9]+[.][0-9]+(?:-rc[.][1-9][0-9]*)?)"$',
                        header, re.M)
    if not version:
        raise SystemExit("Missing or invalid SDK version")
    version = version.group(1)
    arch = platform.machine().lower().replace("amd64", "x86_64")
    system = platform.system().lower().replace("darwin", "macos")
    filename = f"nodalkit-{version}-{system}-{arch}.zip"
    with tempfile.TemporaryDirectory(prefix="nk-sdk-") as tmp:
        base = Path(tmp)
        stage(args.prefix, base / "stage", version)
        archive = Path(shutil.make_archive(str(base / filename[:-4]), "zip", base / "stage"))
        with zipfile.ZipFile(archive) as sdk:
            sdk.extractall(base / "unpacked")
        check_consumer(base / "unpacked", base / "consumer", version)
        digest = hashlib.sha256(archive.read_bytes()).hexdigest()
        args.output.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(archive, args.output / filename)
        (args.output / (filename + ".sha256")).write_bytes(f"{digest}  {filename}\n".encode("ascii"))
        print(f"Verified {filename}")


if __name__ == "__main__":
    main()
