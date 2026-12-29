#pragma once

#include "Config.h"

#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>

namespace maaproto {

struct WindowInfo
{
    HWND hwnd = nullptr;
    DWORD pid = 0;
    std::wstring title;
    std::wstring class_name;
    std::wstring process_name;
    int32_t client_width = 0;
    int32_t client_height = 0;
    bool iconic = false;
    std::string arch = "unknown";
    bool accessible = false;
};

bool is_current_process_elevated() noexcept;
std::vector<WindowInfo> enumerate_windows(bool include_untitled = false);
HWND resolve_target_window(const TargetConfig& target, std::string& error_out);

} // namespace maaproto
