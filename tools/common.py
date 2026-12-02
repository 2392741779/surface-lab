"""Shared paths and small, dependency-free helpers for repository tools."""
from pathlib import Path
import hashlib
import json
import re

ROOT = Path(__file__).resolve().parents[1]
ARTIFACTS = ROOT / "dist" / "arm64-v8a"
BUILD = ROOT / "build"
LAUNCHER = "surface-lab"
LIBRARY = "libsurface_lab.so"


def sha256(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def manifest():
    return {p.relative_to(ROOT).as_posix(): sha256(p)
            for base in (ROOT / "jni", ROOT / "assets")
            for p in sorted(base.rglob("*")) if p.is_file()}


def version():
    header = (ROOT / "jni/include/surface_lab/project.h").read_text(encoding="utf-8")
    return re.search(r'Version\[\] = "([^"]+)"', header).group(1)


def write_json(path, data):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
