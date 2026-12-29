#pragma once

#include <MaaFramework/MaaDef.h>
#include <MaaProtoInput.h>
#include <windows.h>
#include <string>

struct ControllerConfig
{
    HWND hwnd = nullptr;
    std::wstring title, class_name;
    MaaProtoConfig input {};
    MaaWin32ScreencapMethod screencap_method = MaaWin32ScreencapMethod_FramePool;
    bool detach_on_inactive = false;
};

const char* screencap_method_name(MaaWin32ScreencapMethod method) noexcept;
ControllerConfig parse_config(const char* json);
