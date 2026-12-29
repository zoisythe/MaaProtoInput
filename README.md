# MaaProtoInput · `proto`

本项目受到 [ProtoInput](https://github.com/Ilyaki/ProtoInput) 的启发并基于其工作进行修改，`proto` 分支维护独立的 Windows 进程内输入隔离引擎（Loader C ABI、Hooks、跨架构注入器、可选 Python `ctypes` 绑定与测试靶场 `TestSandbox`），不依赖 MaaFramework，对特定应用可以实现完全后台的自动化控制。

受支持的应用较为有限：已知所有带 **Ring0 级别反作弊**的游戏均无法使用（例如使用 ACE 的《明日方舟：终末地》，以及使用 EAC 等内核级反作弊的游戏）。目前已在《明日方舟》PC 端上测试并确认可用，其他游戏或应用的支持仍需要进一步实验与适配。

> MaaFramework Custom Controller 插件、后台截图适配、统一 JSON 配置、调试 CLI 与最终用户发布包位于 `main` 分支。

---

## 架构

`proto` 面向无物理第二套键鼠的自动化调用场景，移除了原版 ProtoInput 的分屏手柄、`RIDEV_INPUTSINK` 物理外设旁听、`InputLocker` 全局锁屏及游戏内 OpenGL UI，收敛为单一 C ABI 与双向命名管道架构：

```mermaid
flowchart LR
    Caller["调用方 (C / C++ / Python)"]
    Loader["ProtoInputLoader{32,64}.dll<br/>(C ABI + 会话管理)"]
    IJ["ProtoInputIJ{32,64}.exe<br/>+ ProtoInputIJP{32,64}.dll"]
    Pipe["双向命名管道<br/>MaaProtoInput_v1_<pid>"]
    Hooks["ProtoInputHooks{32,64}.dll<br/>(目标进程内)"]

    Caller -->|MaaProtoInput_*| Loader
    Loader -.->|首次按目标位数注入| IJ
    IJ -.->|加载 Hook DLL| Hooks
    Loader <-->|请求 / 状态回执| Pipe
    Pipe <--> Hooks
```

---

## 能力

- **跨架构输入会话**：64 位调用方链接 `ProtoInputLoader64.dll` 即可按目标进程位数自动调度 `ProtoInputIJ{32,64}.exe`，同时控制 64 位与 32 位（WOW64）目标进程。
- **全路径输入合成与过滤**：
  - 接管目标进程的鼠标/键盘 `RAWINPUTDEVICE` 注册而不旁听物理外设，通过 1024 槽位无锁 Seqlock 环形队列合成 `WM_INPUT` + `GetRawInputData` / `GetRawInputBuffer`；
  - 同步更新虚拟键鼠状态表（`GetCursorPos` / `GetCursorInfo` / `GetKeyState` / `GetAsyncKeyState` / `GetKeyboardState`）并投递带高位签名的 Win32 窗口消息；
  - 在 `GetMessage` / `PeekMessage` 层过滤无签名的外部物理键鼠与字符消息。
- **输入原语**：支持 `MoveCursor`、`TouchDown` / `TouchMove` / `TouchUp`（鼠标 5 键）、`Click`、`Swipe`、屏幕坐标 `Scroll(dx, dy)`、相对位移 `RelativeMove(dx, dy)`、`KeyDown` / `KeyUp` / `ClickKey`（含 `Alt` 的 `WM_SYSKEY*`）、UTF-8 分片 `InputText`（`WM_CHAR`），以及可选的 `WM_POINTER*` 与子窗口转发。
- **后台伪焦点与防抢前台**：通过 Focus API Hook 与 `WndProc` 子类化（含 `SetWindowLong*` 链保护）吞掉失焦通知；初始附加及可选 `FocusMessageLoop` 派发 `WM_ACTIVATE(WA_ACTIVE)` 时，通过 `DefWindowProcW/A` Hook 阻止后台目标窗口抢占真实前台焦点。
- **桌面光标与 DPI 处理**：保护真实系统光标计数并在 `WM_SETCURSOR(HTCLIENT)` 下维持 `IDC_ARROW`，虚拟化 `ClipCursor` / `GetClipCursor`；默认启用 `MaaProtoFlag_AutoDpiScale`，自动将物理像素坐标换算到 DPI-Unaware 目标窗口的逻辑客户区。
- **可逆清理与快速重连（Clean Detach）**：主动 `Detach` 或控制端异常断开时，自动释放按住的虚拟按键、卸载全部 Hook、还原 `WndProc`、光标状态与游戏原始 `RawInput` 订阅；管道常驻目标进程，后续可免重注快速重连。
- **运行时配置与遥测**：支持 `UpdateConfig` 热更新特性标志位、`GetStatus` 查询实时状态与事件计数，失败时通过线程局部 `GetLastError` 返回 UTF-8 错误信息。

---

## 使用文档

### 1. 编译与测试

在 `proto` 工作树根目录执行。需要 Windows x64、xmake 2.9+、clang-cl、Visual Studio C++ Build Tools（含 x86/x64 工具、MASM 与库）、Windows SDK 和 `tar.exe`。

```powershell
xmake f -P . -m release -y
xmake build -P .
xmake test -P . -v
xmake build -P . dist
```

- 构建输出位于 `build/bin/release/`，包含 x86/x64 两套运行文件与 x64 靶场 `TestSandbox.exe`。
- 直接启动 `TestSandbox.exe` 可手动观察焦点、光标、键鼠、Raw Input 与 `WM_CHAR` 状态（按 `F2` 切换模拟隐藏光标）。
- `TestSandbox.exe --self-test`（`xmake test -P . -v`）会在独立子进程启动后台窗口，执行 14 项核心回归自检（ABI、伪焦点与 `WM_ACTIVATE` 不抢前台、光标保护、点击/RawInput/虚拟光标、滚轮屏幕坐标、相对位移、键盘、UTF-8 文本、外部输入屏蔽、`UpdateConfig` 周期焦点、Clean Detach、原始 RawInput 恢复与重连输入）。

### 2. SDK 与运行时打包

`xmake build -P . dist` 仅接受 Release 配置，在 `build/dist/` 生成：

| 文件 | 用途 |
| --- | --- |
| `MaaProtoInput-sdk-<version>-windows.zip` | 编译时使用的 `include/MaaProtoInput.h`、`lib/ProtoInputLoader{32,64}.lib`、许可证与 `NOTICE.md` |
| `MaaProtoInput-runtime-<version>-windows.zip` | 部署时使用的 `bin/`（32/64 位 Loader、Hooks、IJ、IJP）、许可证与 `NOTICE.md` |
| `SHA256SUMS` | 两个 ZIP 的 SHA-256 校验值 |

引擎发布标签约定为 `proto-v<version>`，上层按版本和 SHA-256 固定消费。

### 3. C ABI 接口

完整定义见 [include/MaaProtoInput.h](include/MaaProtoInput.h)。调用前先检查 `MaaProtoInput_GetAbiVersion() == MAAPROTO_INPUT_ABI_VERSION`（当前为 `1`，公开 ABI 不兼容变更时递增；内部管道协议独立编号）：

```c
#include <MaaProtoInput.h>
#include <stdio.h>

int attach_example(void* hwnd)
{
    if (MaaProtoInput_GetAbiVersion() != MAAPROTO_INPUT_ABI_VERSION)
        return 0;

    MaaProtoConfig cfg;
    MaaProtoInput_GetDefaultConfig(&cfg);

    MaaProtoSessionHandle session = MaaProtoInput_AttachWindow(hwnd, NULL, &cfg);
    if (!session) {
        fprintf(stderr, "Attach failed: %s\n", MaaProtoInput_GetLastError());
        return 0;
    }

    MaaProtoInput_Click(session, 640, 360, MaaProtoMouseButton_Left, 25);
    MaaProtoInput_InputText(session, "Hello中文123!");
    MaaProtoInput_Detach(session);
    return 1;
}
```

### 4. Python `ctypes` 绑定

[bindings/python](bindings/python) 提供仅依赖标准库 `ctypes` 的 x64 Loader 绑定（源码包不含 DLL，传入运行时 `bin/` 目录并自动校验 ABI）：

```python
from maa_proto_input import MaaProtoSession

with MaaProtoSession.attach(target_hwnd, runtime_dir=r"path\to\runtime\bin") as session:
    session.click(640, 360)
    session.input_text("Hello中文")
    print(session.get_status().synthesized_events_count)
```

---

## 注意事项与限制

- **窗口状态**：目标窗口应保持窗口化并位于屏幕正常可见坐标内，**不要最小化，也不要移到屏幕外**，否则部分应用会停止渲染或出现负坐标点位异常。
- **管理员权限对齐**：控制管理员权限进程时，调用方进程同样需要以管理员权限运行，否则注入阶段会返回 `STATUS_ACCESS_DENIED (0xC0000022)`。
- **反作弊与进程保护**：底层使用 EasyHook 远程线程注入（失败时自动尝试 Stealth 回退）。已知所有带 Ring0 级别反作弊（如 ACE、EAC 等）、受保护进程（`STATUS_PROCESS_IS_PROTECTED`）或 ACG（`STATUS_DYNAMIC_CODE_BLOCKED`）的目标均无法使用或存在风控风险，请仅在获准测试的本地环境使用。
- **单进程单会话**：每个目标 PID 对应一条服务端命名管道，同一时间仅支持一个活跃会话附加（并发附加会返回 pipe busy）。
- **测试靶场注意**：`TestSandbox.exe --self-test` 需要交互式 Windows 桌面，运行期间（约 0.8s）请勿手动点击测试窗口。
- **能力边界**：引擎仅负责输入隔离与合成，不内置截图能力，不包含手柄、多开互斥体改名或外部 GUI。
- **许可与来源**：衍生自 [Ilyaki/ProtoInput](https://github.com/Ilyaki/ProtoInput)（MIT License），根许可为 [MIT License](LICENSE)。第三方组件与许可清单见 [NOTICE.md](NOTICE.md)：其中 EasyHook 的两份汇编源码（`lib/EasyHook/DriverShared/ASM/HookSpecific_{x86,x64}.asm`）带有独立的 LGPL-2.1-or-later 声明（见 [licenses/LGPL-2.1.txt](licenses/LGPL-2.1.txt)），`lib/compat/netfx` 下的兼容头文件仅作构建输入、不进入分发包。对外公开分发二进制前请按 `NOTICE.md` 核实合规义务。
