#pragma once

#include <MaaProtoInput.h>
#include <windows.h>
#include <string>

struct ControllerConfig
{
    HWND hwnd = nullptr;
    std::wstring title, class_name;
    MaaProtoConfig input {};
    bool detach_on_inactive = false;
};

ControllerConfig parse_config(const char* json);
