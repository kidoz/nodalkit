"""Repeat the configured localized redraw test, keeping every timing sample."""

import argparse
import json
import math
from pathlib import Path
import statistics
import subprocess
import tempfile


def busy(frames):
    return sum(f[k] for f in frames for k in ("layout_ms", "snapshot_ms", "render_ms"))


def read_frames(path):
    return json.loads(path.read_bytes())["frames"]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build_dir", type=Path)
    parser.add_argument("--backend", choices=("software", "metal"), default="software")
    parser.add_argument("--samples", type=int, default=30)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    if args.samples < 1:
        parser.error("--samples must be positive")

    prefix = "metal_" if args.backend == "metal" else ""
    name = f"trace_capture_harness_{prefix}localized_redraw"
    tests = json.loads(subprocess.check_output(
        ["meson", "introspect", args.build_dir, "--tests"]
    ))
    cmd = next((t["cmd"] for t in tests if t["name"] == name), None)
    if not cmd:
        parser.error(f"{name} is unavailable in this build")
    baseline = next((arg.split("=", 1)[1] for arg in cmd
                     if arg.startswith("--baseline-artifact=")), None)
    if not baseline:
        parser.error("Use a build with enabled baseline comparisons")
    reference = busy(read_frames(Path(baseline)))
    report = {"backend": args.backend, "baseline": Path(baseline).name, "samples": []}
    peaks = []
    failures = 0
    for _ in range(args.samples):
        with tempfile.TemporaryDirectory(prefix="nk-redraw-") as temp:
            artifact = Path(temp) / "frames.json"
            trace = Path(temp) / "trace.json"
            result = subprocess.run([*cmd[:2], artifact, trace, *cmd[4:]], capture_output=True,
                                    text=True, cwd=args.build_dir)
            sample = {"exit_code": result.returncode}
            report["samples"].append(sample)
            frames = read_frames(artifact) if artifact.exists() else []
            startup = Path(str(artifact) + ".startup.json")
            if startup.exists():
                sample["startup"] = read_frames(startup)
            if result.returncode or not frames or (
                    "--capture-startup" in cmd and not sample.get("startup")):
                failures += 1
                sample["diagnostics"] = result.stdout + result.stderr
            if frames:
                # Match the harness's wall-clock normalization for reporting.
                # The harness alone determines whether each comparison passes.
                scale = max(1.0, min(8.0, busy(frames) / reference)) if reference else 1.0
                peak = max(f["total_ms"] for f in frames) / scale
                peaks.append(peak)
                sample["normalized_peak_ms"] = peak
                sample["frames"] = [{k: v for k, v in frame.items()
                                     if k.endswith("_ms") or k == "frame_id"} for frame in frames]

    if peaks:
        peaks.sort()
        report["normalized_peak_ms"] = {
            "median": statistics.median(peaks),
            "p95": peaks[math.ceil(0.95 * len(peaks)) - 1],
            "max": peaks[-1],
        }
    report["failures"] = failures
    args.output.write_text(json.dumps(report, indent=2) + "\n")
    print(f"{name} {failures}/{args.samples} failed", report.get("normalized_peak_ms", {}))
    return int(failures != 0)


if __name__ == "__main__":
    raise SystemExit(main())
