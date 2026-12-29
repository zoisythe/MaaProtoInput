# MaaProtoInput

面向 Windows 桌面窗口后台自动化控制的独立进程内输入隔离引擎，专为 **MaaFramework (>= 6.1.0)** 第三方 `CustomController` 及自定义分支控制器后端设计。

## 核心特性

- **纯输入职责、桌面零干扰**：窗口无需移出屏幕（只需正常置于其他窗口底层且不最小化），彻底切断物理键鼠与被控窗口之间的互相干扰。
- **桌面光标保护与 `WndProc` 伪焦点**：拦截 `ShowCursor` / `SetCursor` / `WM_SETCURSOR` 保证真实鼠标划过被控窗口时始终显示标准系统箭头；通过 `WndProc` 子类化直接吞掉系统失焦消息，无需高频消息轰炸。
- **全通道原子输入合成**：单条指令同步更新 API 轮询状态表（`GetCursorPos` / `GetAsyncKeyState` / `GetKeyboardState`）、无锁环形队列合成 `RawInput`（`WM_INPUT` + `GetRawInputData` / `GetRawInputBuffer`）与高位签名窗口消息（含 `WM_MOUSEWHEEL` / `WM_MOUSEHWHEEL`、UTF-8 转 UTF-16 `WM_CHAR` 文本输入与 3D 视角 `RelativeMove`）。
- **可逆生命周期（Attach / Clean Detach / Re-Attach）**：断开或进程意外退出时自动释放虚拟按键、卸载 Hook、还原 `WndProc` 与应用程序原始 `RAWINPUTDEVICE` 订阅，玩家无需重启游戏即可立即用实体键鼠接管，并支持对同一进程免重注秒连。

## 构建与自检

环境要求：`xmake >= 2.9.0`、`LLVM / clang-cl`、Visual Studio Windows SDK（含 x86 与 x64 库）。

```powershell
xmake f -m release -y
xmake
.\build\bin\release\TestSandbox.exe --self-test
```

构建产物位于 `build/bin/release/`：

| 产物 | 说明 |
| :--- | :--- |
| `ProtoInputLoader64.dll` / `ProtoInputLoader32.dll` | 核心纯 C ABI 控制库（`include/MaaProtoInput.h`） |
| `ProtoInputHooks64.dll` / `ProtoInputHooks32.dll` | 进程内输入虚拟化与隔离载荷（x64 / x86） |
| `ProtoInputIJ64.exe` / `ProtoInputIJ32.exe` / `ProtoInputIJP*.dll` | 跨位数附加辅助进程与代理库 |
| `MaaProtoController.dll` | MaaFramework 6.1+ 标准 `CustomController` 插件与 C 组合封装（`include/MaaProtoController.h`） |
| `ProtoInputHost.exe` | 支持 Per-Monitor V2 HiDPI 的轻量可视化测试面板 |
| `TestSandbox.exe` | GDI 交互式状态靶场窗口 / `--self-test` 端到端回归测试器 |

## 使用方式

### 1. Python 组合已有截图器（推荐第三方接入方式）

`MaaProtoInput` 仅负责输入，在调用侧可直接组合 `Win32Controller`（如 `FramePool` / `PrintWindow`）或任意返回 BGR `numpy.ndarray` 的截图函数：

```python
from maa.controller import Win32Controller
from maa.define import MaaWin32ScreencapMethodEnum, MaaWin32InputMethodEnum
from maa_proto_input import MaaProtoCustomController

# 1. 使用现有成熟的后台截图控制器（输入置空）
screencap_ctrl = Win32Controller(
    hWnd=target_hwnd,
    screencap_method=MaaWin32ScreencapMethodEnum.FramePool,
    mouse_method=MaaWin32InputMethodEnum.None_,
    keyboard_method=MaaWin32InputMethodEnum.None_,
)
screencap_ctrl.post_connection().wait()

# 2. 组合 MaaProtoInput 输入控制器并交由 Tasker 绑定使用
controller = MaaProtoCustomController(
    hwnd=target_hwnd,
    screencap=screencap_ctrl,
    runtime_dir="path/to/build/bin/release",
    detach_on_inactive=True,
)
controller.post_connection().wait()
```

### 2. MaaFramework 6.1+ 原生插件加载（`CustomController.from_library` / `interface.json`）

`MaaProtoController.dll` 导出了标准 `GetApiVersion` / `CreateCustomController` / `ReleaseCustomController` 接口。当配置 `screencap_method` 且宿主已加载 `MaaFramework.dll` 时，插件会自动通过宿主动态解析并委托内置 Win32 截图单元完成截图：

```python
from maa.controller import CustomController

controller = CustomController.from_library(
    "path/to/MaaProtoController.dll",
    {
        "hwnd": "0x123456",            # 或使用 "window_title" / "class_name"
        "screencap_method": "FramePool",
        "detach_on_inactive": True,
    },
)
```

### 3. 纯 C ABI 接入（供自维护版 MaaFramework 集成）

直接包含 `include/MaaProtoInput.h` 并链接 `ProtoInputLoader64.lib`（或运行时动态加载 `ProtoInputLoader64.dll`），即可调用 `MaaProtoInput_AttachWindow`、`MaaProtoInput_TouchDown/Move/Up`、`MaaProtoInput_Scroll`、`MaaProtoInput_RelativeMove`、`MaaProtoInput_KeyDown/Up`、`MaaProtoInput_InputText` 与 `MaaProtoInput_Detach`。
