#pragma once
#include "MaaProtoController.h"
#include <optional>
#include <string>

struct ControllerConfig
{
    void* hwnd = nullptr;
    std::wstring runtime, title, class_name;
    MaaProtoConfig input {};
    int32_t hold_ms = 25;
    bool detach_on_inactive = false;
    std::optional<MaaWin32ScreencapMethod> method;
    MaaControllerFeature features = MaaControllerFeature_UseMouseDownAndUpInsteadOfClick
                                  | MaaControllerFeature_UseKeyboardDownAndUpInsteadOfClick;

    ControllerConfig() { MaaProtoInput_GetDefaultConfig(&input); }
};

ControllerConfig parse_config(const char* json);
