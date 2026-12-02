# 架构与修改入口

## 分层

```text
surface-lab（启动器）
  ├─ 已有卡密演示输入、启动前检查、部署与生命周期流程
  ├─ 已有 Root 输入辅助服务
  └─ 内嵌 libsurface_lab.so
       ├─ SF 工作线程与 OpenGL ES 渲染循环
       ├─ overlay_runtime：显示信息与平台 UI 适配
       ├─ ui/overlay_ui：布局、控件、主题、窗口位置
       └─ 既有输入解码与事件队列 → 渲染线程 → ImGui
```

| 文件 / 目录 | 责任 |
| --- | --- |
| `jni/include/surface_lab/project.h` | 唯一版本定义 |
| `jni/src/ui/overlay_ui.h` | 演示状态和平台无关的 UI 接口 |
| `jni/src/ui/overlay_ui.cpp` | 三个页面、主题、拖动、收起恢复 |
| `jni/src/overlay_runtime.cpp` | Android 显示尺寸、UI 初始化、每帧调用 |
| `jni/src/main.cpp` | 既有 SF 工作线程、渲染循环和停止清理 |
| `jni/src/sf_loader.cpp` | 既有 ARM64 加载与生命周期实现 |
| `jni/src/sf_input_*.{h,cpp}` | 既有输入协议、辅助服务与客户端 |
| `jni/src/Android_touch/SfTouch.cpp` | 多输入源与渲染线程事件投递 |
| `jni/src/Android_Graphics/` | 原有图形适配；演示使用 OpenGL 路径 |
| `tests/ui_smoke.cpp` | 不依赖 Android 的 UI 交互检查和预览渲染 |

## UI 约定

`OverlayUi` 持有本次会话的界面状态，`Draw(RuntimeInfo)` 返回是否继续运行。它只依赖 ImGui 和显示/输入状态，不操作授权、进程内存、录屏或系统命令。

窗口按可见显示尺寸布局，位置在显示边界内约束；旋转后会重新约束。底层可使用正方形缓冲区，UI 仍使用可见矩形。标题区域负责拖动，紧凑方块通过移动阈值区分拖动和轻点恢复。

样式和字体尺寸在初始化时按屏幕短边缩放。Roboto 字体通过构建时生成的头文件嵌入，手机无需额外字体文件。预览使用相同字体和布局。

## 生命周期与迁移

运行状态沿用原协议：`0` 空闲、`1` 启动中、`2` 绘制中、`3` 已停止，负值为错误。

新版可执行文件改名为 `surface-lab`，共享库改名为 `libsurface_lab.so`。为兼容先前部署，内部保留以下名称：

- `AYCPU_SF_Start` / `Stop` / `Status` / `ConfigureInput` C ABI。
- 输入协议前缀 `aycpu.sf.input.`。
- 设备运行目录 `/data/system/aycpu/` 和共同的 `start.lock`。

这些名称不出现在新 UI 品牌中。保留共同锁和 ABI，可使新版识别并请求退出旧 AYCPU 演示窗口；识别范围同时包含新旧的准确文件命名规则。

原有自动替换策略继续生效：先确认旧工作线程停止并清理，再创建本次输入辅助服务。旧版缺少接口、停止超时或状态查询失败时，取消本次启动，避免重复窗口。停止不会卸载已固定映射的共享库。

本次重构保持既有承载与输入方式，没有增加新的进程访问或注入方式。
