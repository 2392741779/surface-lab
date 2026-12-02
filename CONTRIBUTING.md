# Contributing

Keep UI changes in `jni/src/ui/` and platform glue in `overlay_runtime`. Avoid coupling demonstration controls to system operations or authorization behavior.

Before submitting a change that affects native code:

```sh
python tools/build.py --ndk /path/to/android-ndk-r28
python tools/verify.py
python tools/test.py
```

For UI changes, regenerate previews with `python tools/preview.py` and inspect the results. Describe any real-device checks separately from host simulations, including device, Android/ROM and orientation.

Do not commit generated binaries, build reports, device logs, personal paths or credentials. Keep third-party notices and licenses with dependencies. The project version lives in `jni/include/surface_lab/project.h`.
