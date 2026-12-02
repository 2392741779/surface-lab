#!/usr/bin/env python3
"""Verify ELF format, linkage, page alignment, embedded bytes and build provenance."""
import json
from pathlib import Path
import re
import struct
import subprocess

from common import ARTIFACTS, BUILD, LAUNCHER, LIBRARY, manifest, sha256, write_json


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def main():
    logs = BUILD / "android"
    build = json.loads((logs / "build.json").read_text(encoding="utf-8"))
    names = ["llvm-readelf.exe", "llvm-readelf"]
    tools = [p for name in names for p in (Path(build["ndk"]) / "toolchains/llvm/prebuilt").glob(f"*/bin/{name}")]
    require(bool(tools), "llvm-readelf not found in the NDK recorded by the build")
    artifacts = []
    for name in (LAUNCHER, LIBRARY):
        path = ARTIFACTS / name
        data = path.read_bytes()
        require(len(data) >= 64 and data[:6] == b"\x7fELF\x02\x01", f"Invalid ELF header: {name}")
        header = struct.unpack_from("<16sHHIQQQIHHHHHH", data)
        segments = [struct.unpack_from("<IIQQQQQQ", data, header[5] + i * header[9]) for i in range(header[10])]
        loads = [segment for segment in segments if segment[0] == 1]
        text = subprocess.check_output([str(tools[0]), "-h", "-l", "-d", "--dyn-syms", str(path)], text=True, encoding="utf-8")
        (logs / (name + ".readelf.txt")).write_text(text, encoding="utf-8")
        item = {
            "name": name, "bytes": len(data), "sha256": sha256(path), "aarch64": header[2] == 183,
            "page_alignment_16k": bool(loads) and all(s[7] >= 16384 and (s[3] - s[2]) % 16384 == 0 for s in loads),
            "valid_file_bounds": all(s[2] + s[5] <= len(data) and s[5] <= s[6] for s in loads),
            "no_writable_executable_load": all(s[1] & 3 != 3 for s in loads),
            "nx_stack": any(s[0] == 0x6474e551 and not s[1] & 1 for s in segments),
            "relro": any(s[0] == 0x6474e552 for s in segments),
            "needed": re.findall(r"\(NEEDED\).*\[(.*?)\]", text), "nodelete": "NODELETE" in text,
            "lifecycle_exports": sorted(set(re.findall(r"\bAYCPU_SF_(?:Start|Stop|Status|ConfigureInput)\b", text))),
        }
        for key in ("aarch64", "page_alignment_16k", "valid_file_bounds", "no_writable_executable_load", "nx_stack", "relro"):
            require(item[key], f"{name}: failed {key}")
        if name == LIBRARY:
            require(item["nodelete"] and len(item["lifecycle_exports"]) == 4, "Payload lifecycle/linker attributes differ")
        else:
            require(LIBRARY not in item["needed"], "Launcher unexpectedly depends on a sibling payload")
        require(any(a["name"] == name and a["sha256"] == item["sha256"] for a in build["artifacts"]), "Artifact differs from the last build")
        artifacts.append(item)
    launcher = (ARTIFACTS / LAUNCHER).read_bytes()
    payload = (ARTIFACTS / LIBRARY).read_bytes()
    require(launcher.count(payload) == 1, "Embedded payload mismatch")
    require(manifest() == build["source_files"], "Current JNI sources differ from the build")
    result = {"artifacts": artifacts, "embedded_payload_exact_matches": 1,
              "current_source_matches_build": True, "real_device_tested": False}
    write_json(logs / "verify.json", result)
    print("PASS ELF format, 16 KiB alignment, linkage, embedding and source manifest")
    for item in artifacts:
        print(f"  {item['name']}: {item['bytes']:,} bytes, SHA256 {item['sha256']}")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (OSError, RuntimeError, ValueError, subprocess.SubprocessError) as error:
        raise SystemExit(str(error))
