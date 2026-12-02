# 构建与本地发布

## 依赖与平台

- Python 3.9+，仅标准库。
- Android NDK；本次使用 r28 / `28.0.13004108`。
- Linux 主机回归测试使用 g++、Python 3 和标准 Linux 头文件。完整测试中的 socket 身份校验用例需要 Linux root；UI 测试与预览无需 root。Windows 通过 WSL 运行。macOS 可编译 Android 产物，但 Linux 输入测试需要 Linux 环境。

NDK 搜索顺序：`--ndk`、`ANDROID_NDK_HOME` / `ANDROID_NDK_ROOT` / `NDK_HOME`、Android SDK 的 `ndk/` 目录、PATH 中的 `ndk-build`。为了复现，推荐显式指定工具链。

```sh
python tools/build.py --ndk /path/to/android-ndk-r28 --jobs 6
python tools/verify.py
```

Windows 在不含空格的 ASCII 临时目录构建；默认使用系统临时目录，如该路径不符合要求可指定 `--work-dir C:\Temp`。源码目录本身可以包含中文。

## 两阶段构建

1. 将源码复制到临时目录，从 `assets/fonts/Roboto-Medium.ttf` 生成字体头文件。
2. 编译 `libsurface_lab.so`。
3. 使用 `.incbin` 将这个共享库的完整字节嵌入 `surface-lab`。
4. 使用不同的库输出目录构建启动器，避免 NDK 清理上一阶段的共享库。
5. 比较源码清单与内嵌数据，成功后更新 `dist/arm64-v8a/` 和校验和。

普通构建完成后会删除本次创建的临时目录。使用 `--keep-work-dir` 可保留；失败时保留临时目录供排查。原有源码不会在临时目录清理过程中被删除。

```sh
python tools/build.py --ndk /path/to/android-ndk-r28 --no-demo-prompt
```

上述命令只省略演示输入提示，不提供真实授权功能。

## 校验与测试

```sh
python tools/verify.py
sudo python3 tools/test.py --suite input
sudo python3 tools/test.py --suite lifecycle
python tools/test.py --suite ui
python tools/preview.py
```

`verify.py` 检查 AArch64 ELF、LOAD 文件边界、16 KiB 对齐、NX 栈、RELRO、导出接口、内嵌数据和源码清单。它不检查 ROM 的实际加载权限。

主机测试开启 AddressSanitizer / UndefinedBehaviorSanitizer，输出位于 `build/tests/`。UI 测试操作真实 ImGui 控件并用绘制数据生成预览；全部模拟依赖已放入 `tests/fixtures/`，不依赖历史 `build/` 备份。

Windows 可用 `python tools/test.py --distribution Ubuntu-22.04 --wsl-user root` 选择测试用的 WSL 用户。Root 用于本机模拟进程和 socket 身份校验，不访问手机。

## 打包

```sh
python tools/package.py --kind source
python tools/package.py --kind release
python tools/package.py --kind all
```

- `SurfaceLab-<版本>-source.zip`：显式选择源码、脚本、文档、字体和许可。不包含 `build/`、Android 产物、历史日志、备份、卡密文件、本机路径配置、ADB 或 Python 缓存。
- `SurfaceLab-<版本>-android-arm64.zip`：启动器、简短运行说明、校验和与许可。不需要单独部署共享库。

源码包能在未构建的环境生成。运行包会先校验最近构建，源码发生变化时要求重新编译。

GitHub Actions 配置会执行构建、校验、主机测试并上传工作流产物；它不会自动创建 Release。v0.1.0 以实验性预发布提供，尚未完成手机实测。正式声明某个设备或 ROM 可用前，应在目标设备确认加载、拖动、旋转和重复执行效果。
