# MaaProtoInput

Windows x64 的 MaaFramework Custom Controller。插件使用独立的 ProtoInput 引擎控制后台窗口，截图默认委托给 MaaFramework 的 Win32 `FramePool`（支持配置 `PrintWindow` 作为兼容回退）。目标窗口可以被其他应用遮挡，建议保持窗口化且不最小化。

## 发布包结构

最终用户发布包 `MaaProtoInput-<version>-win-x64.zip` 不包含 GUI、测试程序、导入库和重复的 MaaFramework 运行时，解压后直接部署即可：

```text
MaaProtoInput-<version>-win-x64/
├── controllers/
│   ├── MaaProtoController.dll
│   ├── ProtoInputLoader64.dll
│   ├── ProtoInputHooks{32,64}.dll
│   ├── ProtoInputIJ{32,64}.exe
│   └── ProtoInputIJP{32,64}.dll
├── config/
│   └── default.json
├── tools/
│   └── MaaProtoInputCli.exe
├── examples/
│   ├── interface.json
│   └── controller.py
├── licenses/
│   ├── EasyHook.txt
│   ├── LGPL-2.1.txt
│   └── udis86.txt
├── LICENSE
├── NOTICE.md
└── README.md
```

## 使用

将 `controllers/` 放到项目入口 `interface.json` 旁，按需保留 `config/` 和 `tools/MaaProtoInputCli.exe`。宿主需提供 MaaFramework、MaaCustomControlUnit 和 MaaWin32ControlUnit 及其依赖。插件只导出标准的 `GetApiVersion`、`CreateCustomController` 和 `ReleaseCustomController`。

ProjectInterface V2 的 `controller` 数组可直接写内联配置，也可以引用外部 JSON 配置文件（参见 [examples/interface.json](examples/interface.json)、[config/default.json](config/default.json) 和 [examples/controller.py](examples/controller.py)）。

```json
{
    "name": "MaaProtoInput",
    "type": "Custom",
    "platforms": ["windows"],
    "custom": {
        "library": "controllers/MaaProtoController.dll",
        "config": {
            "config_path": "config/default.json",
            "target": {
                "window_title": "Target Window"
            },
            "controller": {
                "detach_on_inactive": true
            }
        }
    }
}
```

使用官方 Python 绑定时，直接传入插件绝对路径，无需安装额外的 Controller 包。

```python
from pathlib import Path
from maa.controller import CustomController

controller = CustomController.from_library(
    Path("controllers/MaaProtoController.dll").resolve(),
    {"window_title_contains": "Target", "process_name": "Game.exe", "detach_on_inactive": True},
)
if not controller.post_connection().wait().succeeded:
    raise RuntimeError(controller.info.get("last_error", "MaaProtoInput connection failed"))
```

### 统一 JSON 配置

独立 `.json` 配置文件与 MaaFramework 的 `custom.config` 共用同一套结构，优先级为：

```text
内置默认值 < config_path 指定的 JSON 文件 < 内联 JSON 字段 / CLI 覆盖参数
```

- 相对 `config_path` 会依次相对插件上级目录（项目根）、插件目录和当前工作目录解析，文件内不允许嵌套 `config_path`。
- 目标选择器支持 `target.hwnd`、`target.window_title`（精确标题）、`target.window_title_contains`（不区分大小写子串）、`target.class_name`（类名）和 `target.process_name`（进程名，可省略 `.exe`），也支持省略 `target` 外层直接写在顶层。
- 同一层内不能同时指定 `hwnd` 和名称/进程匹配器；高优先级层只要指定了新的目标选择器（`hwnd` 或任意非空名称/进程条件），就会整体替换低优先级层的目标选择器，空字符串视为未设置。
- `input`、`focus`、`cursor` 具名布尔项覆盖全部 11 个引擎特性标志位；同时兼容顶层高级字段 `flags`（位掩码）、`focus_loop_interval_ms`、`screencap_method` 和 `detach_on_inactive`。
- 截图方式默认 `"FramePool"`，静止画面或 WGC 不兼容窗口可切换为 `"PrintWindow"`。未知字段与非法类型会导致创建失败。

### 生命周期与诊断

- 连接时先解析目标窗口并附加输入（让后台失焦暂停渲染的窗口先收到 `FakeFocus`），再连接只截图的 Win32 Controller；截图初始化失败时自动回滚输入会话，不降级到桌面捕获。
- 目标游戏以管理员权限运行时，宿主进程也需以管理员权限运行。
- 空闲时保留截图控制器，再次连接或触发操作时直接恢复输入而不重建截图会话。`controller.info` 在未连接或连接失败后也会返回，包含 `connected`、`attached`、`flags`、`config_path` 和 `last_error`。

## CLI 调试工具

`MaaProtoInputCli.exe` 不静态依赖 `MaaFramework.dll` 或 `ProtoInputLoader64.dll`：

- `list` / `check` 无需任何外部 DLL，可随时枚举窗口并显示位数（x86/x64）与权限可达性（是否需要管理员权限）。
- `run` 自动从同目录、`controllers/` 或 `../controllers/` 动态加载 `ProtoInputLoader64.dll`，支持交互式 `status`、`config`、`reload`、`flag <name> <on|off>`、`move`、`click`、`swipe`、`rel`、`scroll`、`key`、`text`、`screencap`、`detach` / `attach`，以及 `--cmd` 批处理模式；按 `Ctrl+C` 时自动安全 `Detach`。
- `screencap` 仅在调用时按 `--maa-dir` 或 `PATH` 动态加载 `MaaFramework.dll` 输出 PNG。

```powershell
# 枚举可见窗口（含进程名、位数和管理员权限提示）
tools\MaaProtoInputCli.exe list --filter 明日方舟

# 校验配置并打印生效后的完整 JSON 与解析结果
tools\MaaProtoInputCli.exe check --config config\default.json --process Arknights.exe

# 进入交互式调试会话
tools\MaaProtoInputCli.exe run --config config\default.json --title 明日方舟

# 单独截取一张 PNG
tools\MaaProtoInputCli.exe screencap --title 明日方舟 --output shot.png --maa-dir build\maa-sdk\bin
```

## 从源码构建与打包

需要 Windows x64、xmake 2.9+、clang-cl、Visual Studio C++ Build Tools、Windows SDK 和 `tar.exe`。本次验证使用 [MaaFramework v6.1.0-rc.1 Windows x64 SDK](https://github.com/MaaXYZ/MaaFramework/releases/tag/v6.1.0-rc.1)，其 `meojson` 解析器使用 SSE4.1。

引擎版本和预期 SHA-256 锁定在 [proto.lock.json](proto.lock.json) 中。

1. 将 MaaFramework SDK 解压至 `build/maa-sdk/`，该目录下应有 `include/`、`lib/`、`bin/`。
2. 准备对应版本的 `MaaProtoInput-sdk-2.0.0-windows.zip`、`MaaProtoInput-runtime-2.0.0-windows.zip` 和 `SHA256SUMS`。本地开发可在 `worktrees/proto` 的 `proto` 分支运行 `xmake f -P . -m release -y` 和 `xmake build -P . dist`。
3. 在 `main` 工作树根目录执行以下命令。

```powershell
xmake f -m release -y --maa_sdk=build/maa-sdk --proto_dist=worktrees/proto/build/dist --proto_strict=true
xmake build
xmake test -v
xmake build dist
```

- 构建测试：`xmake test -v` 在交互式桌面上验证完全遮挡的 `FramePool` / `PrintWindow` 截图、窗口动态缩放（`320x240 -> 480x360`）、DPI-Unaware 窗口下的 `AutoDpiScale` 坐标对齐、目标退出与按名称重连、JSON `config_path` 分层覆盖、CLI 子命令及两次连续 Tasker 任务。
- 发布打包：`xmake build dist` 校验 `proto.lock.json` 锁定摘要，并在 `build/dist/` 生成 `MaaProtoInput-2.0.0-win-x64.zip` 与 `SHA256SUMS`。对外分发前请查阅包内 `NOTICE.md`。
