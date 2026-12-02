# SurfaceLab

**A native Android ARM64 overlay playground.** SurfaceLab hosts a floating panel in SurfaceFlinger and renders it with Dear ImGui and OpenGL ES, demonstrating touch input, dragging, a compact tile and runtime metrics.

[中文](README.md) · [Download v0.1.0](https://github.com/NangongXueya/surface-lab/releases/tag/v0.1.0) · [Build notes](docs/building.md) · [Architecture](docs/architecture.md) · [Compatibility](docs/compatibility.md)

[![Build and test](https://github.com/NangongXueya/surface-lab/actions/workflows/build.yml/badge.svg)](https://github.com/NangongXueya/surface-lab/actions/workflows/build.yml)

UI state and layout are separate from Android integration; a single executable embeds the shared library; standalone tools handle the NDK build, static verification, host regressions and packaging.

**This is an experimental prerelease.** NDK builds and host tests have passed locally. This version has not been tested on a real phone. Root and private Android graphics interfaces are required, so Android 9+ compatibility is not guaranteed.

## Preview

| Overview | Playground | Appearance |
| --- | --- | --- |
| ![Runtime overview](docs/images/overview.png) | ![Interactive controls](docs/images/playground.png) | ![Appearance settings](docs/images/appearance.png) |
| Frame rate, frame time, display dimensions, input status and history | Tap counter, slider and touch canvas | Mint / Sky / Peach accents, opacity and animation |

Images are rendered from the actual ImGui draw data on the host. The displayed `60 fps` and `Connected` values use a fixed timestep and simulated input; they are not device measurements.

## Features

- Drag the header, minimize into a draggable tile, tap to restore and close the panel.
- Three demonstration pages with independent UI state and layout.
- Existing evdev and Root input relay paths, primary-finger handling, coordinates and render-thread event delivery.
- Single-file deployment: `surface-lab` embeds `libsurface_lab.so`.
- Cooperative replacement: relaunching stops recognized previous demo workers and waits for cleanup.
- Portable NDK tooling, ELF/payload checks, isolated host tests, UI previews and packaging.

## Download and run

Download from the [v0.1.0 release page](https://github.com/NangongXueya/surface-lab/releases/tag/v0.1.0):

| Asset | Contents |
| --- | --- |
| `SurfaceLab-0.1.0-android-arm64.zip` | Executable, instructions, checksum and licenses |
| `SurfaceLab-0.1.0-source.zip` | Source, tools, tests, documentation, font and licenses |
| `SHA256SUMS` | SHA256 checksums for both release archives |

Extract the runtime archive and copy `surface-lab` to an executable directory on the device. Run in a **Root terminal**:

```sh
chmod 755 ./surface-lab
./surface-lab
```

The default build accepts arbitrary text at a **demo-only card prompt**. It does not contact a license server, perform real authorization or store the input. Build with `--no-demo-prompt` to omit it.

| Command | Purpose |
| --- | --- |
| `./surface-lab --help` | Show command-line options |
| `./surface-lab --version` | Print the version |
| `./surface-lab --check` | Check Root, the visible SF process and payload format |
| `./surface-lab --status` | Query the current build's overlay status |
| `./surface-lab --stop` | Request a stop of the current build's overlay |

`--check` does not load the payload or prove graphics/touch support. Status/stop do not start an overlay. A stopped library may remain mapped for the host process lifetime.

## Compatibility

| Requirement | Scope |
| --- | --- |
| Architecture | Android ARM64 / `arm64-v8a` |
| Build target | API 28+, without a guarantee for every Android 9+ ROM |
| Privileges | Root and policies compatible with the existing loading, file and input paths |
| Graphics | SurfaceFlinger hosting, private display interfaces and OpenGL ES |
| Device validation | No real-device validation of this version or verified-device list yet |

ROM differences, SELinux, linker namespaces, input protocols and vendor graphics implementations can affect behavior. The ELF verifier checks 16 KiB LOAD alignment; this does not establish real-device support for 16 KiB pages.

Collect logs from the same launch when reporting a display or touch issue:

```sh
logcat -d -s SurfaceLab.SF:V '*:S'
```

See the [compatibility guide](docs/compatibility.md) and [issue template](https://github.com/NangongXueya/surface-lab/issues/new?template=bug_report.yml).

## Build from source

Git, Python 3.9+ and Android NDK are required. The Python tools use only the standard library. NDK r28 (`28.0.13004108`) is the tested toolchain.

```sh
git clone https://github.com/NangongXueya/surface-lab.git
cd surface-lab
python tools/build.py --ndk /path/to/android-ndk-r28
python tools/verify.py
```

On Windows PowerShell:

```powershell
python tools/build.py --ndk 'C:\Android\android-ndk-r28' --jobs 6
python tools/verify.py
```

Alternatively set `ANDROID_NDK_HOME`. Builds use a temporary directory and support non-ASCII source paths. Outputs in `dist/arm64-v8a/` include the executable, independent `libsurface_lab.so`, and `SHA256SUMS`. Only the executable is needed on the device.

## Tests, previews and packaging

Linux host tests require g++, Python and standard Linux headers. Socket credential fixtures in the full suite require Linux root; UI tests and previews can run unprivileged. Windows uses WSL. Build Android artifacts before lifecycle tests.

```sh
sudo python3 tools/test.py
python3 tools/preview.py
python tools/package.py --kind all
```

Windows may select a WSL distribution explicitly:

```powershell
python tools/test.py --distribution Ubuntu-22.04 --wsl-user root
python tools/preview.py --distribution Ubuntu-22.04
```

Local validation completed for this version:

| Check | Coverage |
| --- | --- |
| Android build and static verification | AArch64 ELF, LOAD bounds/alignment, NX stack, RELRO, lifecycle exports, embedded payload and source manifest |
| 1,274 input checks | Decoding, primary-finger transitions, coordinates, protocol and render-thread delivery |
| 15 lifecycle groups | Startup/stop, cleanup, input relay, locks, 18 startup scenarios and 12 replacement scenarios |
| 46 UI checks | Tabs, controls, appearance, dragging, tile restore, bounds and close |
| ASan / UBSan | Host regression memory and undefined-behavior checks |
| Clean source archive rebuild | Build and verification from an extracted source package |

Host tests use synthetic displays, input events and local sockets; they do not operate on a real phone's SurfaceFlinger or input devices. GitHub Actions builds, verifies, tests and packages the project; use the workflow link above for online results.

See [build notes](docs/building.md) and [architecture](docs/architecture.md) for tooling, the file map, state values and retained compatibility names. Start UI changes in `jni/src/ui/overlay_ui.cpp`, Android glue in `jni/src/overlay_runtime.cpp`, and version changes in `jni/include/surface_lab/project.h`.

## Contributing and license

Issues and pull requests are welcome; see [CONTRIBUTING.md](CONTRIBUTING.md). Report host and real-device checks separately.

Original SurfaceLab contributions are [MIT licensed](LICENSE). Third-party components retain their own licenses and provenance; see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Release history is in [CHANGELOG.md](CHANGELOG.md) and the [v0.1.0 notes](docs/releases/v0.1.0.md).
