# MaaProtoInput · proto

`proto` 分支维护 Windows 输入引擎、Loader C ABI、可选的 x64 Python 绑定和 TestSandbox。它可以独立构建和测试，不依赖 MaaFramework。Custom Controller、截图、配置文件和最终用户发布包由 `main` 维护。

## 编译与测试

在本工作树根目录执行。需要 xmake 2.9+、clang-cl、Visual Studio C++ Build Tools（含 x86/x64 工具、MASM 和库）、Windows SDK。打包使用 Windows 自带的 `tar.exe`。

```powershell
xmake f -P . -m release -y
xmake build -P .
xmake test -P . -v
xmake build -P . dist
```

构建输出位于 `build/bin/release/`。完整构建包含 x86 和 x64 两套运行文件，测试程序为 x64。只构建 `dist` 也会先构建所需的两套运行文件。

自检需要交互式 Windows 桌面。运行 `TestSandbox.exe --self-test` 时，测试进程创建自己的窗口和独立的目标子进程，检查运行库版本、焦点、光标、鼠标、键盘、文本、Raw Input、断开与重新连接。测试期间请勿点击测试窗口。直接启动 `TestSandbox.exe` 可以查看窗口收到的输入事件。

## SDK 和运行时

`xmake build -P . dist` 只接受 Release 配置，在 `build/dist/` 生成以下文件。两个 ZIP 应取自同一次构建。

| 文件 | 用途 |
| --- | --- |
| `MaaProtoInput-sdk-<version>-windows.zip` | 编译时使用的 `include/MaaProtoInput.h` 和 `lib/ProtoInputLoader{32,64}.lib` |
| `MaaProtoInput-runtime-<version>-windows.zip` | 部署时使用的 `bin/`，含两种架构的 Loader、Hooks、IJ、IJP |
| `SHA256SUMS` | 两个 ZIP 的 SHA-256 校验值 |

本地可以直接使用 `build/dist/sdk` 和 `build/dist/runtime`。发布时只取清单中的 ZIP，避免带入旧产物。两个包均附带许可证和 [来源说明](NOTICE.md)。对外发布前请核对 EasyHook 汇编文件的独立许可声明和构建头文件的来源。

### C 接口

调用方按自身位数链接 Loader 的导入库，并确保进程能够加载对应 DLL。推荐将同一版本 `bin/` 下的运行文件放在一起。完整接口和结构体说明见 [MaaProtoInput.h](include/MaaProtoInput.h)。

```c
#include <MaaProtoInput.h>

int check_runtime(void)
{
    if (MaaProtoInput_GetAbiVersion() != MAAPROTO_INPUT_ABI_VERSION)
        return 0;

    MaaProtoConfig config;
    MaaProtoInput_GetDefaultConfig(&config);
    return config.struct_size == sizeof(config);
}
```

- 引擎版本沿用 `xmake.lua` 中的项目版本。引擎发布标签约定为 `proto-v<version>`，上层按版本和 SHA-256 固定依赖。
- 公开 C ABI 从 1 开始编号。签名、结构体布局或调用约定发生不兼容变化时递增。内部通信协议独立编号。动态加载时，缺少版本导出或版本不匹配都应在创建会话前报错。
- 通过 `MaaProtoInput_AttachWindow` 获取进程内会话句柄，使用 `UpdateConfig` 和 `GetStatus` 更新配置、读取状态。调用失败时在同一线程读取 `MaaProtoInput_GetLastError`，完成操作后使用 `MaaProtoInput_Detach` 释放会话。
- 默认焦点通知及可选周期通知均不合成 `WM_ACTIVATE(WA_ACTIVE)`，避免目标窗口的默认消息处理触发真实前台切换。依赖该特定消息的应用需要单独验证。

### Python

[bindings/python](bindings/python) 提供使用标准库 ctypes 的 x64 Loader 绑定，源码包不包含 DLL。传入运行时的 `bin/` 目录即可使用 `MaaProtoSession`。绑定在读取结构体前检查 Loader 的 ABI 版本。
