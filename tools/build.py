#!/usr/bin/env python3
"""Build SurfaceLab using a local Android NDK (Python 3.9+, no pip packages)."""
import argparse
import datetime
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import tempfile
import time

from embed_assets import generate
from common import ARTIFACTS, BUILD, LAUNCHER, LIBRARY, ROOT, manifest, sha256, version, write_json


def find_ndk(explicit):
    binary = "ndk-build.cmd" if os.name == "nt" else "ndk-build"
    if explicit:
        path = Path(explicit).expanduser().resolve()
        if not (path / binary).is_file():
            raise RuntimeError(f"No {binary} in --ndk directory: {path}")
        return path
    candidates = [Path(os.environ[key]) for key in ("ANDROID_NDK_HOME", "ANDROID_NDK_ROOT", "NDK_HOME")
                  if os.environ.get(key)]
    sdks = [Path(os.environ[key]) for key in ("ANDROID_HOME", "ANDROID_SDK_ROOT") if os.environ.get(key)]
    if os.name == "nt" and os.environ.get("LOCALAPPDATA"):
        sdks.append(Path(os.environ["LOCALAPPDATA"]) / "Android/Sdk")
    elif platform.system() == "Darwin":
        sdks.append(Path.home() / "Library/Android/sdk")
    else:
        sdks.append(Path.home() / "Android/Sdk")
    for sdk in sdks:
        versions = list((sdk / "ndk").glob("*"))
        versions.sort(key=lambda p: tuple(int(x) for x in p.name.split(".") if x.isdigit()), reverse=True)
        candidates.extend(versions)
    for candidate in candidates:
        if (candidate / binary).is_file():
            return candidate.resolve()
    found = shutil.which(binary)
    if found:
        return Path(found).resolve().parent
    raise RuntimeError("Android NDK not found. Pass --ndk <directory> or set ANDROID_NDK_HOME.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ndk", help="NDK root; r28 is the tested toolchain")
    parser.add_argument("--jobs", type=int, default=min(os.cpu_count() or 2, 8))
    parser.add_argument("--work-dir", type=Path, help="parent for a temporary ASCII build directory")
    parser.add_argument("--keep-work-dir", action="store_true")
    parser.add_argument("--no-demo-prompt", action="store_true", help="omit the arbitrary-input demo prompt")
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error("--jobs must be positive")
    ndk = find_ndk(args.ndk)
    work_parent = (args.work_dir or Path(tempfile.gettempdir())).resolve()
    work_parent.mkdir(parents=True, exist_ok=True)
    if os.name == "nt" and (not str(work_parent).isascii() or " " in str(work_parent)):
        raise RuntimeError("On Windows pass an ASCII --work-dir without spaces, for example C:\\Temp.")
    stage = Path(tempfile.mkdtemp(prefix="surfacelab-", dir=work_parent)).resolve()
    logs = BUILD / "android"
    logs.mkdir(parents=True, exist_ok=True)
    before = manifest()
    shutil.copytree(ROOT / "jni", stage / "jni")
    generate(stage / "jni/include/surface_lab/demo_font.h")
    command = [str(ndk / ("ndk-build.cmd" if os.name == "nt" else "ndk-build")),
               f"-j{args.jobs}", "NDK_PROJECT_PATH=.", "APP_BUILD_SCRIPT=jni/Android.mk",
               "NDK_APPLICATION_MK=jni/Application.mk", "NDK_OUT=obj",
               f"SURFACELAB_DEMO_AUTH={int(not args.no_demo_prompt)}"]
    steps = []
    print(f"Building SurfaceLab {version()} with {ndk.name}", flush=True)
    for name, flags in (
        ("payload", ["SURFACELAB_EMBED=0", "APP_MODULES=surface_lab", "NDK_LIBS_OUT=dist"]),
        ("launcher", ["SURFACELAB_EMBED=1", "APP_MODULES=surface-lab", "NDK_LIBS_OUT=launcher-dist"]),
    ):
        started = time.monotonic()
        log = logs / f"{name}.log"
        print(f"Building {name} ...", flush=True)
        with log.open("w", encoding="utf-8") as output:
            result = subprocess.run(command + flags, cwd=stage, stdout=output, stderr=subprocess.STDOUT)
        steps.append({"name": name, "returncode": result.returncode,
                      "seconds": round(time.monotonic() - started, 2)})
        if result.returncode:
            print(log.read_text(encoding="utf-8", errors="replace")[-18000:], file=sys.stderr)
            write_json(logs / "failure.json", {"stage": str(stage), "steps": steps})
            return result.returncode
        print(f"{name}: OK ({steps[-1]['seconds']} s)", flush=True)
    if manifest() != before:
        raise RuntimeError("JNI sources changed during build. Run the build again before delivering artifacts.")
    produced = {LAUNCHER: stage / "launcher-dist/arm64-v8a" / LAUNCHER,
                LIBRARY: stage / "dist/arm64-v8a" / LIBRARY}
    for name, path in produced.items():
        data = path.read_bytes()
        if data[:6] != b"\x7fELF\x02\x01" or int.from_bytes(data[18:20], "little") != 183:
            raise RuntimeError(f"Not an AArch64 ELF: {name}")
    if produced[LAUNCHER].read_bytes().count(produced[LIBRARY].read_bytes()) != 1:
        raise RuntimeError("Launcher does not contain exactly one copy of the payload")
    ARTIFACTS.mkdir(parents=True, exist_ok=True)
    for name, path in produced.items():
        temporary = ARTIFACTS / (name + ".tmp")
        shutil.copy2(path, temporary)
        temporary.replace(ARTIFACTS / name)
    artifacts = [{"name": name, "bytes": (ARTIFACTS / name).stat().st_size,
                  "sha256": sha256(ARTIFACTS / name)} for name in produced]
    write_json(logs / "build.json", {
        "version": version(), "date": datetime.datetime.now(datetime.timezone.utc).isoformat(),
        "ndk": str(ndk), "host": platform.system(), "abi": "arm64-v8a", "min_sdk": 28,
        "demo_prompt": not args.no_demo_prompt, "steps": steps,
        "source_files": before, "artifacts": artifacts, "real_device_tested": False,
    })
    (ARTIFACTS / "SHA256SUMS").write_text(
        "".join(f"{item['sha256']}  {item['name']}\n" for item in artifacts), encoding="ascii")
    print(f"Built: {ARTIFACTS / LAUNCHER}\nNext: python tools/verify.py", flush=True)
    if not args.keep_work_dir:
        # Only remove the temporary directory created by this invocation.
        assert stage.parent == work_parent and stage.name.startswith("surfacelab-")
        shutil.rmtree(stage)
    else:
        print(f"Build workspace retained: {stage}")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (OSError, RuntimeError, subprocess.SubprocessError) as error:
        raise SystemExit(str(error))
