#!/usr/bin/env python3
"""Create local source/runtime ZIPs from an explicit file allowlist. Never publishes."""
import argparse
import stat
import zipfile
from common import ARTIFACTS, LAUNCHER, ROOT, sha256, version

SOURCE_FILES = (
    ".editorconfig", ".gitattributes", ".gitignore", "README.md", "README.en.md",
    "LICENSE", "THIRD_PARTY_NOTICES.md", "CONTRIBUTING.md", "CHANGELOG.md",
)
SOURCE_DIRECTORIES = (".github", "assets", "docs", "jni", "LICENSES", "tests", "tools")


def source_files():
    paths = [ROOT / name for name in SOURCE_FILES]
    for directory in SOURCE_DIRECTORIES:
        paths.extend(p for p in (ROOT / directory).rglob("*") if p.is_file()
                     and "__pycache__" not in p.parts and p.suffix not in (".pyc", ".pyo", ".log"))
    for path in paths:
        if path.is_symlink() or not path.resolve().is_relative_to(ROOT.resolve()):
            raise RuntimeError(f"Source package requires ordinary in-repository files: {path.name}")
    return sorted(paths)


def add(archive, name, data, executable=False):
    # Fixed timestamps and POSIX mode make archives independent of the host OS.
    info = zipfile.ZipInfo(name, date_time=(2026, 1, 1, 0, 0, 0))
    info.create_system = 3
    info.external_attr = (stat.S_IFREG | (0o755 if executable else 0o644)) << 16
    info.compress_type = zipfile.ZIP_DEFLATED
    archive.writestr(info, data)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kind", choices=("source", "release", "all"), default="source")
    args = parser.parse_args()
    destination = ROOT / "dist"
    destination.mkdir(exist_ok=True)
    label = f"SurfaceLab-{version()}"
    if args.kind in ("release", "all"):
        from verify import main as verify
        verify()
    if args.kind in ("source", "all"):
        output = destination / f"{label}-source.zip"
        paths = source_files()
        with zipfile.ZipFile(output, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
            for path in paths:
                relative = path.relative_to(ROOT).as_posix()
                add(archive, f"{label}/{relative}", path.read_bytes(), path.suffix == ".sh")
        print(f"Source: {output.name} ({len(paths)} files, {output.stat().st_size:,} bytes)")
    if args.kind in ("release", "all"):
        output = destination / f"{label}-android-arm64.zip"
        instructions = f"""SurfaceLab {version()} / Android ARM64

Only surface-lab is needed on the device; its shared library is embedded.
Run from an executable directory in a Root terminal:

    chmod 755 ./surface-lab
    ./surface-lab

The default build accepts arbitrary demo card input. No real licensing or
server validation is performed. Use --help, --version, --check, --status or --stop.
Drag the header, use - to minimize, tap the tile to restore, use x to close.
Compatibility depends on Android/ROM and the existing SF/input policies.
No real-device test of this refactor is claimed.

SHA256 is recorded in SHA256SUMS. See the included license and third-party notices.
"""
        with zipfile.ZipFile(output, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
            add(archive, LAUNCHER, (ARTIFACTS / LAUNCHER).read_bytes(), True)
            add(archive, "README.txt", instructions.encode("utf-8"))
            add(archive, "SHA256SUMS", f"{sha256(ARTIFACTS / LAUNCHER)}  {LAUNCHER}\n".encode("ascii"))
            for path in [ROOT / "LICENSE", ROOT / "THIRD_PARTY_NOTICES.md", *(ROOT / "LICENSES").glob("*")]:
                if path.is_file():
                    add(archive, path.relative_to(ROOT).as_posix(), path.read_bytes())
        print(f"Runtime: {output.name} ({output.stat().st_size:,} bytes)")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (OSError, RuntimeError, ValueError) as error:
        raise SystemExit(str(error))
