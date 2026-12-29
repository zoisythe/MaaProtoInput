# MaaProtoInput

本项目受到 [ProtoInput](https://github.com/Ilyaki/ProtoInput) 的启发并基于其工作进行修改，封装为 Windows x64 下的 **MaaFramework 第三方 Custom Controller**，对特定应用可以实现完全后台的自动化控制。

受支持的应用较为有限：已知所有带 **Ring0 级别反作弊**的游戏均无法使用（例如使用 ACE 的《明日方舟：终末地》，以及使用 EAC 等内核级反作弊的游戏）。目前已在《明日方舟》PC 端上测试并确认可用，其他游戏或应用的支持仍需要进一步实验与适配。

> 本控制器通过 MaaFramework 官方 ProjectInterface V2 `Custom` 插件 ABI（≥ `v6.0.0`）动态加载，独立于 MaaFramework Core 维护，不包含也不修改 MaaFramework 本体。

---

## 架构

仓库按职责拆分为两个长期分支：

| 分支 | 职责 | 是否依赖 MaaFramework |
| --- | --- | --- |
| `proto` | 独立的 Windows 进程内输入隔离引擎（Loader C ABI、Hooks、跨架构注入器、TestSandbox、SDK/Runtime ZIP） | 否 |
| **`main`**（当前） | MaaFramework Custom Controller 插件、统一 JSON 配置、窗口匹配、独立调试 CLI 与最终用户发布包 | 是（SDK 头文件；运行时由宿主提供） |

```mermaid
flowchart LR
    Host["宿主 UI / MaaPiCli / Python<br/>(提供 MaaFramework.dll)"]
    Plugin["MaaProtoController.dll<br/>(Custom 控制器插件)"]
    Loader["ProtoInputLoader64.dll<br/>+ IJ/IJP/Hooks (32/64)"]
    Cap["MaaWin32Controller<br/>(FramePool / PrintWindow)"]
    Game["目标窗口进程"]
    Cli["MaaProtoInputCli.exe<br/>(独立 CLI，动态加载)"]

    Host -->|MaaCustomControllerCallbacks| Plugin
    Plugin -->|输入 / 伪焦点 / 光标保护| Loader
    Plugin -->|原始尺寸后台截图| Cap
    Loader -->|命名管道 + 进程内 Hook| Game
    Cap -->|WGC / PrintWindow| Game
    Cli -.->|动态加载 Loader| Loader
    Cli -.->|可选动态加载 MaaFramework| Cap
```

---

## 能力

- **后台输入与隔离**：在目标窗口被其他程序遮挡的状态下合成鼠标、键盘、滚轮、相对位移与 UTF-8 文本输入，并屏蔽物理键鼠对目标窗口的干扰，同时保持桌面光标可见与正常使用。
- **后台截图复用**：委托 MaaFramework 内置的 `MaaWin32Controller` 采集原始尺寸帧（默认 `FramePool`，支持配置 `PrintWindow` 回退），由外层控制器统一做图像缩放与操作坐标反算。
- **坐标与 DPI 适配**：支持窗口动态调整尺寸，目标进程为 DPI-Unaware 时在进程内经 `AutoDpiScale` 自动换算物理与逻辑客户区坐标。
- **状态恢复（Clean Detach）**：断开连接、空闲释放或控制端异常退出时自动释放按住的虚拟按键，还原 `WndProc` 子类化与原始 `RawInput` 订阅，无需重启目标应用即可恢复手动操作。
- **控制器回调映射**：插件声明 `UseMouseDownAndUpInsteadOfClick | UseKeyboardDownAndUpInsteadOfClick`：

| MaaFramework 回调 | 行为 |
| --- | --- |
| `connect` / `connected` | 先解析窗口并附加输入（让失焦暂停渲染的窗口先收到 `FakeFocus`），再连接截图控制器；截图失败时回滚输入会话 |
| `screencap` | 以 `ScreenshotUseRawSize = true` 采集原始帧交由外层缩放 |
| `touch_down` / `touch_move` / `touch_up` | 映射到鼠标 5 键（`0`=左、`1`=右、`2`=中、`3`=X1、`4`=X2）与虚拟光标移动 |
| `click` / `swipe` | 由外层按 `touch_*` 分解；直接调用时转发引擎 `Click` / `Swipe` |
| `scroll` | 在当前虚拟光标位置合成屏幕坐标 `WM_MOUSEWHEEL` / `WM_MOUSEHWHEEL` 与 Raw Input 滚轮 |
| `relative_move` | 注入相对位移增量（`RAWMOUSE.lLastX/lLastY` + 虚拟偏移） |
| `key_down` / `key_up` / `click_key` | Win32 `VK_*` 虚拟键码（含 `Alt` 的 `WM_SYSKEY*`） |
| `input_text` | UTF-8 转 UTF-16 投递签名 `WM_CHAR` |
| `inactive` | 通知截图控制器进入空闲；若启用 `detach_on_inactive`，释放输入隔离并保留截图会话，下次操作自动恢复 |
| `get_info` | 返回 JSON 状态快照（含 `connected`、`attached`、`flags`、`config_path`、`last_error` 及实时窗口/光标信息） |
| `start_app` / `stop_app` / `shell` | 不负责启停目标应用（空 intent 返回成功）；`shell` 不支持 |

---

## 使用文档

### 1. 发布包目录

`MaaProtoInput-<version>-win-x64.zip` 不包含测试程序、导入库与 MaaFramework 运行时：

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

### 2. ProjectInterface V2 接入

将 `controllers/`（及可选的 `config/`）放到项目入口 `interface.json` 同级目录下，在 `controller` 数组中声明（完整示例见 [examples/interface.json](examples/interface.json)）：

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
                "window_title": "明日方舟",
                "class_name": "UnityWndClass"
            },
            "controller": {
                "detach_on_inactive": true
            }
        }
    }
}
```

宿主需提供 MaaFramework ≥ `v6.0.0`（含 `MaaCustomControlUnit` 与 `MaaWin32ControlUnit`）。插件仅导出标准的 `GetApiVersion`、`CreateCustomController` 和 `ReleaseCustomController`。

### 3. 官方 Python 绑定接入

直接调用 `CustomController.from_library`（完整示例见 [examples/controller.py](examples/controller.py)）：

```python
from pathlib import Path
from maa.controller import CustomController

controller = CustomController.from_library(
    Path("controllers/MaaProtoController.dll").resolve(),
    {
        "config_path": "config/default.json",
        "window_title_contains": "Target",
        "process_name": "Game.exe",
        "detach_on_inactive": True,
    },
)
if not controller.post_connection().wait().succeeded:
    raise RuntimeError(controller.info.get("last_error", "MaaProtoInput connection failed"))
```

### 4. JSON 配置说明

独立 `.json` 配置文件与 `interface.json` 中的 `custom.config` 共用同一套结构（模板见 [config/default.json](config/default.json)），优先级为：

```text
内置默认值 < config_path 指定的 JSON 文件 < 内联 JSON / CLI 覆盖参数
```

- 相对 `config_path` 依次相对插件上级目录（项目根）、插件目录与当前工作目录解析，配置文件内禁止嵌套 `config_path`。
- 同一层内禁止同时指定 `hwnd` 与名称/进程条件；高优先级层一旦给出新的目标选择器（`hwnd` 或任意非空名称/进程条件），会整体替换低优先级层的目标选择器。空字符串 `""` 视为未设置。
- 未知字段和非法类型会导致创建失败。

| 字段（分层写法 / 顶层简写） | 类型 | 默认值 | 说明 |
| --- | --- | --- | --- |
| `config_path` | string | — | 基础 JSON 配置文件路径 |
| `target.hwnd` / `hwnd` | int / hex string | — | 目标窗口句柄（如 `"0x905FC"`）；与名称/进程条件互斥 |
| `target.window_title` / `window_title` | string | `""` | 顶层可见窗口精确标题 |
| `target.window_title_contains` / `window_title_contains` | string | `""` | 标题子串匹配（不区分大小写） |
| `target.class_name` / `class_name` | string | `""` | 窗口类名（不区分大小写） |
| `target.process_name` / `process_name` | string | `""` | 进程名（如 `"Arknights.exe"`，可省略 `.exe`） |
| `capture.method` / `screencap_method` | string | `"FramePool"` | `"FramePool"`（默认）或 `"PrintWindow"` |
| `controller.detach_on_inactive` / `detach_on_inactive` | bool | `false` | Tasker 队列清空时解除输入隔离，下次操作自动恢复 |
| `input.raw_input` | bool | `true` | 合成 `WM_INPUT` + `GetRawInputData/Buffer` |
| `input.window_messages` | bool | `true` | 合成带签名的键鼠窗口消息 |
| `input.pointer_messages` | bool | `false` | 额外将鼠标事件翻译为 `WM_POINTER*` |
| `input.message_sub_windows` | bool | `false` | 将鼠标与字符消息转发到虚拟光标下最深层子窗口 |
| `input.block_external_input` | bool | `true` | 过滤无签名的物理键鼠与字符消息 |
| `input.auto_dpi_scale` | bool | `true` | 目标进程为 DPI-Unaware 时自动换算物理与逻辑坐标 |
| `focus.enabled` | bool | `true` | 维持后台伪焦点（Focus API Hook + `WndProc` 失焦屏蔽 + 防抢前台 `WM_ACTIVATE`） |
| `focus.force_loop` | bool | `false` | 兜底选项：周期性投递激活与焦点消息 |
| `focus.loop_interval_ms` / `focus_loop_interval_ms` | int | `50` | `focus.force_loop` 周期（正整数，毫秒） |
| `cursor.protect_desktop` | bool | `true` | 阻止目标隐藏系统光标，鼠标划过窗口保持 `IDC_ARROW` |
| `cursor.virtual_clip` | bool | `true` | 虚拟化 `ClipCursor`，防止目标锁死桌面光标 |
| `cursor.block_client_mouse_activate` | bool | `false` | 屏蔽物理鼠标点击客户区触发激活（`MA_NOACTIVATEANDEAT`） |
| `flags` | uint32 | `0x03D3` | 高级位掩码；同层先应用 `flags`，再应用具名布尔字段 |

### 5. CLI 调试工具

`MaaProtoInputCli.exe` 不静态依赖 `MaaFramework.dll` 或 `ProtoInputLoader64.dll`：`list` / `check` 无需外部 DLL；`run` 自动从同目录、`controllers/` 或 `../controllers/` 动态加载 `ProtoInputLoader64.dll`（`Ctrl+C` 时自动 `Detach`）；`screencap` 仅在调用时按 `--maa-dir` 或 `PATH` 动态加载 `MaaFramework.dll`。

```powershell
# 枚举可见窗口（显示进程名、x86/x64 与是否需要管理员权限）
tools\MaaProtoInputCli.exe list --filter 明日方舟

# 校验配置并打印生效 JSON 与实时目标匹配结果
tools\MaaProtoInputCli.exe check --config config\default.json --process Arknights.exe

# 进入交互调试（支持 status/config/reload/flag/move/click/swipe/rel/scroll/key/text/screencap/detach/attach）
tools\MaaProtoInputCli.exe run --config config\default.json --title 明日方舟

# 非交互单次命令
tools\MaaProtoInputCli.exe run --title 明日方舟 --cmd "status;flag force_loop on;click 640 360;detach"

# 单独截图保存为 PNG
tools\MaaProtoInputCli.exe screencap --title 明日方舟 --output shot.png --maa-dir build\maa-sdk\bin
```

### 6. 从源码构建与打包

需要 Windows x64、xmake 2.9+、clang-cl、Visual Studio C++ Build Tools、Windows SDK 和 `tar.exe`。已验证版本为 [MaaFramework v6.0.0 Windows x64 SDK](https://github.com/MaaXYZ/MaaFramework/releases/tag/v6.0.0)（其内置 `meojson` 解析器使用 SSE4.1）。

引擎版本与 SHA-256 锁定在 [proto.lock.json](proto.lock.json) 中：

1. 将 MaaFramework SDK 解压至 `build/maa-sdk/`（含 `include/`、`lib/`、`bin/`）。
2. 准备对应版本的 `MaaProtoInput-sdk-2.0.0-windows.zip`、`MaaProtoInput-runtime-2.0.0-windows.zip` 与 `SHA256SUMS`（可在 `proto` 分支运行 `xmake f -P . -m release -y && xmake build -P . dist` 生成）。
3. 在 `main` 根目录执行：

```powershell
xmake f -m release -y --maa_sdk=build/maa-sdk --proto_dist=worktrees/proto/build/dist --proto_strict=true
xmake build
xmake test -v
xmake build dist
```

`xmake build dist` 在 `build/dist/` 生成 `MaaProtoInput-2.0.0-win-x64.zip` 与 `SHA256SUMS`。

---

## 注意事项与限制

- **窗口状态**：目标窗口应保持窗口化并位于屏幕正常可见坐标内，**不要最小化，也不要移到屏幕外**。让其他应用窗口正常盖在上方即可；移到屏幕外容易触发引擎或 DWM 停帧、负坐标回绕或自动回弹主屏，最小化后亦无法稳定后台渲染。
- **管理员权限对齐**：目标应用若以管理员权限运行（如《明日方舟》PC 端），宿主程序（UI / MaaPiCli / Python / CLI）也必须以管理员权限运行，否则会返回 `STATUS_ACCESS_DENIED (0xC0000022)`。可先用 `MaaProtoInputCli.exe list` 检查 `ACCESS` 列。
- **反作弊与进程保护**：所有带 Ring0 级别反作弊（ACE、EAC 等）、受保护进程（`STATUS_PROCESS_IS_PROTECTED`）或 ACG（`STATUS_DYNAMIC_CODE_BLOCKED`）的游戏/程序均无法注入或存在风控风险，请勿用于此类目标，仅在获准测试的本地环境使用。
- **`FramePool` 与 `PrintWindow` 差异**：默认 `FramePool`（WGC）对持续刷帧窗口延迟低（实测约 15–36 ms），但在**画面完全静止不刷帧**的窗口上每次截图最多会等待 2000 ms 新帧；遇到静态界面或 WGC 失败环境可切换 `"screencap_method": "PrintWindow"`。
- **空闲释放与单独截图**：启用 `detach_on_inactive` 后，Tasker 任务结束会自动解除输入隔离；若在 Tasker 之外单独调用 `post_screencap()`，会重新附加输入以唤醒可能停帧的目标窗口，需要调用 `post_inactive()` 或销毁控制器来释放。
- **不支持的能力**：不支持 `start_app` / `stop_app` 启停目标进程、不支持 `shell`、不支持手柄与多指独立触控。
- **安全与许可**：
  - 加载第三方原生动态库等同于以宿主进程权限执行代码，请仅从受信任来源获取发布包并校验 `SHA256SUMS`。
  - 本项目采用 [MIT License](LICENSE)，衍生自 [Ilyaki/ProtoInput](https://github.com/Ilyaki/ProtoInput)。引擎运行时包含 EasyHook（其中两份汇编源码带 LGPL-2.1-or-later 声明）与 udis86，对外分发前请核对发布包内的 `NOTICE.md` 与 `licenses/`。
  - 本项目不包含 MaaFramework 本体；MaaFramework 运行时由宿主提供，按 LGPL-3.0 分发。
