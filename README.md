# SurfaceLab

**面向 Android ARM64 的原生悬浮窗实验项目。** 通过 SurfaceFlinger 承载窗口，使用 Dear ImGui 与 OpenGL ES 绘制界面，演示触控输入、窗口拖动、收起恢复和运行状态展示。

[English](README.en.md) · [下载 v0.1.0](https://github.com/NangongXueya/surface-lab/releases/tag/v0.1.0) · [构建说明](docs/building.md) · [架构](docs/architecture.md) · [兼容性与排错](docs/compatibility.md)

[![Build and test](https://github.com/NangongXueya/surface-lab/actions/workflows/build.yml/badge.svg)](https://github.com/NangongXueya/surface-lab/actions/workflows/build.yml)

SurfaceLab 将一个原生悬浮窗示例整理成便于阅读、构建和修改的开源工程：UI 与 Android 平台适配分离，启动器内嵌共享库，构建、静态校验、主机回归与打包均由独立脚本完成。适合研究原生 UI、触控事件流和 Android 图形适配。

**当前版本为实验性预发布。** 已完成 NDK 构建和主机测试，尚未完成该版本的手机实测。项目依赖 Root 和 Android 私有图形接口，不承诺所有 Android 9 及以上设备均可运行。

## 界面预览

| Overview | Playground | Appearance |
| --- | --- | --- |
| ![运行概览](docs/images/overview.png) | ![交互实验](docs/images/playground.png) | ![外观设置](docs/images/appearance.png) |
| 帧率、帧时间、显示尺寸、触控状态与帧率历史 | 点击计数、滑条与触控反馈画布 | Mint / Sky / Peach 配色、透明度与动画 |

预览由本项目实际 ImGui 绘制数据在主机端生成。图中的 `60 fps` 与 `Connected` 来自固定时间步长和模拟输入，不是手机实测性能或连接证明。

## 功能

- **浮动交互**：拖动标题移动窗口；点击 `-` 收起；拖动紧凑方块移动，轻点恢复；点击 `x` 关闭。
- **三页演示界面**：运行概览、控件实验与外观设置，共用独立的 UI 状态和布局代码。
- **输入适配**：沿用 evdev 直读与 Root 输入中继，处理多指主触点、坐标转换及渲染线程事件投递。
- **单文件部署**：只需把 `surface-lab` 传入设备，启动器已内嵌 `libsurface_lab.so`。
- **旧实例替换**：重新执行时先请求识别到的旧演示实例退出，等待清理完成后再启动。
- **工程工具**：可移植 NDK 构建、ELF 与内嵌载荷校验、主机回归、界面预览、源码和运行包打包。

## 下载与快速开始

在 [v0.1.0 发布页](https://github.com/NangongXueya/surface-lab/releases/tag/v0.1.0) 下载：

| 文件 | 用途 |
| --- | --- |
| `SurfaceLab-0.1.0-android-arm64.zip` | 设备运行包，包含单文件启动器、运行说明、校验和与许可证 |
| `SurfaceLab-0.1.0-source.zip` | 源码、构建工具、测试、文档、字体及许可 |
| `SHA256SUMS` | 两个发布压缩包的 SHA256 |

解压运行包，将 `surface-lab` 传入设备上允许执行的目录，然后在 **Root 终端**运行：

```sh
chmod 755 ./surface-lab
./surface-lab
```

默认构建保留一次**卡密演示输入**：输入任意文本并回车即可继续。此输入不连接授权服务器、不执行真实卡密验证，也不保存输入。开发时可用 `--no-demo-prompt` 构建省略提示的版本。

| 命令 | 作用 |
| --- | --- |
| `./surface-lab --help` | 查看参数说明 |
| `./surface-lab --version` | 查看程序版本 |
| `./surface-lab --check` | 检查 Root、可见的 SF 进程及载荷格式 |
| `./surface-lab --status` | 查询当前构建对应的悬浮窗状态 |
| `./surface-lab --stop` | 请求当前构建对应的悬浮窗退出 |

`--check` 不执行实际加载，不能证明显示和触控可用。`--status`、`--stop` 不会启动窗口。停止后共享库仍可能保留在宿主进程映射中，属于当前生命周期设计。

## 运行条件与兼容性

| 项目 | 条件与范围 |
| --- | --- |
| CPU | Android ARM64 / `arm64-v8a` |
| 最低构建 API | `android-28`，不等于所有 Android 9+ ROM 均兼容 |
| 权限 | Root，以及允许现有加载、文件访问与输入路径的系统策略 |
| 图形 | SurfaceFlinger 承载、Android 私有显示接口、OpenGL ES |
| 设备验证 | 本版本尚未完成手机实测，没有已验证机型清单 |

Android/ROM、SELinux、linker namespace、输入设备协议和厂商图形实现都可能影响结果。ELF 已检查 16 KiB LOAD 对齐，该静态检查不代表已经通过 16 KiB 页设备实测。

出现不显示或无法拖动时，请先查看同一次启动的日志：

```sh
logcat -d -s SurfaceLab.SF:V '*:S'
```

详细判断见[兼容性与排错](docs/compatibility.md)。反馈问题请使用 [Bug 模板](https://github.com/NangongXueya/surface-lab/issues/new?template=bug_report.yml)，附机型、Android/ROM、版本及对应启动日志。

## 从源码构建

需要 Git、Python 3.9+ 和 Android NDK；Python 工具仅使用标准库。已验证工具链为 NDK r28（`28.0.13004108`）。

```sh
git clone https://github.com/NangongXueya/surface-lab.git
cd surface-lab
python tools/build.py --ndk /path/to/android-ndk-r28
python tools/verify.py
```

Windows PowerShell 示例：

```powershell
python tools/build.py --ndk 'C:\Android\android-ndk-r28' --jobs 6
python tools/verify.py
```

也可以设置 `ANDROID_NDK_HOME` 后运行 `python tools/build.py`。构建在临时目录完成，支持源码路径包含中文；产物位于 `dist/arm64-v8a/`。

| 构建产物 | 说明 |
| --- | --- |
| `surface-lab` | 内嵌共享库的可执行启动器，部署到设备只需此文件 |
| `libsurface_lab.so` | 独立共享库，供检查或开发使用 |
| `SHA256SUMS` | 上述两个文件的校验和 |

更多选项见[构建说明](docs/building.md)。

## 测试、预览与打包

主机测试在 Linux 下运行，需要 g++、Python 和标准 Linux 头文件；Windows 通过 WSL 运行。完整测试中的 socket 身份校验用例需要 Linux root，UI 测试和预览可由普通用户运行。生命周期测试需要先完成 Android 构建。

```sh
sudo python3 tools/test.py
python3 tools/preview.py
python tools/package.py --kind all
```

Windows 可显式选择 WSL 发行版：

```powershell
python tools/test.py --distribution Ubuntu-22.04 --wsl-user root
python tools/preview.py --distribution Ubuntu-22.04
```

| 已完成的本地验证 | 覆盖范围 |
| --- | --- |
| Android NDK 构建与静态校验 | AArch64 ELF、LOAD 边界与对齐、NX 栈、RELRO、导出接口、内嵌共享库和源码清单 |
| 1,274 项输入检查 | 输入解码、多指切换、坐标转换、协议与渲染线程投递 |
| 15 组生命周期检查 | 初始化/退出、资源清理、输入中继、锁、18 种启动场景与 12 种旧实例替换场景 |
| 46 项 UI 检查 | 页面切换、控件、主题、拖动、收起恢复、边界限制与关闭 |
| ASan / UBSan | 主机回归的内存和未定义行为检查 |
| 干净源码包重建 | 从解压后的源码包重新编译并校验 |

主机测试使用模拟显示、输入事件和本地 socket，不操作真实手机的 SurfaceFlinger 或触摸设备。GitHub Actions 执行构建、校验、主机回归和打包，结果见页面顶部的工作流链接。

## 工程结构与修改入口

```text
.github/             CI、问题与 PR 模板
assets/fonts/        UI 字体及来源说明
jni/include/         项目版本、平台适配头文件和 ImGui 头文件
jni/src/ui/          窗口布局、样式和交互状态
jni/src/             Android 运行适配、SF 生命周期与输入实现
LICENSES/            第三方许可文本
docs/                构建、架构、排错、发布说明和界面预览
tests/               自包含的主机回归与模拟接口
tools/               构建、校验、测试、预览和打包脚本
```

修改界面从 `jni/src/ui/overlay_ui.cpp` 开始；修改 Android 适配查看 `jni/src/overlay_runtime.cpp`；版本统一定义在 `jni/include/surface_lab/project.h`。架构、状态值和历史名称兼容说明见[架构文档](docs/architecture.md)。

## 贡献与许可

欢迎通过 Issue 反馈兼容性和交互问题，或按 [CONTRIBUTING.md](CONTRIBUTING.md) 提交修改。提交时请分别记录主机测试和手机实测结果。

SurfaceLab 原创贡献采用 [MIT License](LICENSE)。Dear ImGui、Roboto、stb_image 及保留的 Android 适配代码遵循各自许可和来源说明，见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。发布记录见 [CHANGELOG.md](CHANGELOG.md) 和 [v0.1.0 说明](docs/releases/v0.1.0.md)。
