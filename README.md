# MaaProtoInput

Windows x64 的 MaaFramework Custom Controller。插件使用独立的 ProtoInput 引擎控制后台窗口，截图默认委托给 MaaFramework 的 Win32 `FramePool`（支持配置 `PrintWindow` 作为兼容回退）。目标窗口可以被其他应用遮挡，建议保持窗口化且不最小化。

## 使用

将构建输出中的 `controllers/` 放到项目入口 `interface.json` 旁。宿主需提供 MaaFramework、MaaCustomControlUnit 和 MaaWin32ControlUnit 及其依赖。插件只导出标准的 `GetApiVersion`、`CreateCustomController` 和 `ReleaseCustomController`。

ProjectInterface V2 的 `controller` 数组可加入以下条目，使用前替换窗口标题。

```json
{
    "name": "MaaProtoInput",
    "type": "Custom",
    "platforms": ["windows"],
    "custom": {
        "library": "controllers/MaaProtoController.dll",
        "config": {
            "window_title": "Target Window",
            "detach_on_inactive": true
        }
    }
}
```

使用官方 Python 绑定时，直接传入插件的绝对路径，无需安装额外的 Controller 包。

```python
from pathlib import Path
from maa.controller import CustomController

controller = CustomController.from_library(
    Path("controllers/MaaProtoController.dll").resolve(),
    {"hwnd": target_hwnd, "detach_on_inactive": True},
)
if not controller.post_connection().wait().succeeded:
    raise RuntimeError("MaaProtoInput connection failed")
```

### 配置和生命周期

| JSON 字段 | 含义 |
| --- | --- |
| `hwnd` | 非零整数或带 `0x` 前缀的十六进制字符串 |
| `window_title`、`class_name` | 不传 `hwnd` 时至少提供一项非空值，空字符串视为未设置，使用 `FindWindowW` 精确匹配顶层窗口 |
| `screencap_method` | 可选，默认 `"FramePool"`；静止画面或 WGC 不兼容窗口可切换为 `"PrintWindow"` |
| `detach_on_inactive` | 默认 `false`。设为 `true` 后，任务队列清空时解除输入隔离，下一次截图或输入自动恢复 |
| `flags` | 可选的引擎输入标志位，默认使用 SDK 的 `MaaProtoFlag_Default` |
| `focus_loop_interval_ms` | 正整数，默认 50，仅在启用周期焦点通知时生效 |

目标选择方式互斥。其他截图方式、未知字段和无效类型会导致插件创建失败。旧版的 `runtime_dir`、`features`、`click_hold_ms`、`input_width` 和 `input_height` 已移除。运行文件与插件同目录，截图和操作坐标由外层控制器统一缩放。

- 连接时先验证窗口并附加输入（让后台失焦暂停渲染的目标窗口先收到 `FakeFocus`），再连接只截图的 Win32 Controller；截图初始化失败时自动回滚输入会话，不降级到桌面捕获。
- 空闲时保留截图控制器，再次连接或触发操作时直接恢复输入而不重建截图会话。可通过 `controller.info` 查看 `connected`、`attached` 和最近失败原因 `last_error`（未连接状态下也会返回）。仅查询状态不会恢复输入。
- 窗口退出后需要重新连接。按名称连接时会重新查找窗口。销毁控制器时释放输入会话和截图控制器。

## 从源码构建

需要 Windows x64、xmake 2.9+、clang-cl、Visual Studio C++ Build Tools、Windows SDK 和 `tar.exe`。本次验证使用 [MaaFramework v6.1.0-rc.1 Windows x64 SDK](https://github.com/MaaXYZ/MaaFramework/releases/tag/v6.1.0-rc.1)，其 meojson 解析器使用 SSE4.1。

1. 将 MaaFramework SDK 解压至 `build/maa-sdk/`，该目录下应有 `include/`、`lib/`、`bin/`。
2. 准备同一次构建的 `MaaProtoInput-sdk-2.0.0-windows.zip`、`MaaProtoInput-runtime-2.0.0-windows.zip` 和 `SHA256SUMS`。本地开发可在 `worktrees/proto` 的 `proto` 分支运行 `xmake f -P . -m release -y` 和 `xmake build -P . dist`。
3. 在 `main` 工作树根目录执行以下命令。

```powershell
xmake f -m release -y --maa_sdk=build/maa-sdk --proto_dist=worktrees/proto/build/dist
xmake build
xmake test -v
```

两个目录均可指定为外部路径。构建脚本按 [固定版本](scripts/proto.lua) 选择 ZIP，核对随包清单中的 SHA-256，并按摘要缓存解压结果。`main` 不编译引擎源码。测试使用交互式桌面，在独立测试窗口上验证遮挡截图、缩放点击、连续两次 Tasker 任务及销毁后的输入恢复。

输出目录为 `build/release/controllers/`。部署时保留插件、两种架构的引擎运行文件和许可说明。`.lib` 和 `.exp` 仅供构建使用。对外分发前请查阅引擎包的 `NOTICE.md`。
