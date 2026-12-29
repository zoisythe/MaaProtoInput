#include "Config.h"
#include <meojson/json.hpp>
#include <charconv>
#include <stdexcept>

namespace {
[[noreturn]] void invalid() { throw std::invalid_argument("Invalid MaaProtoInput configuration"); }

std::wstring wide(std::string_view text)
{
    if (text.empty() || text.size() > INT_MAX || text.find('\0') != text.npos)
        invalid();
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), int(text.size()), nullptr, 0);
    std::wstring result(n, 0);
    if (!n || !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), int(text.size()), result.data(), n))
        invalid();
    return result;
}

HWND window_handle(const json::value& value)
{
    uintptr_t handle = 0;
    if (value.is_string()) {
        auto s = value.as_string_view();
        if (!s.starts_with("0x") && !s.starts_with("0X"))
            invalid();
        auto end = s.data() + s.size();
        auto [ptr, ec] = std::from_chars(s.data() + 2, end, handle, 16);
        if (ec != std::errc() || ptr != end)
            invalid();
    }
    else
        handle = value.as_unsigned_long_long();
    if (!handle)
        invalid();
    return reinterpret_cast<HWND>(handle);
}
} // namespace

ControllerConfig parse_config(const char* text)
{
    auto doc = json::parse(text);
    if (!doc || !doc->is_object())
        invalid();
    ControllerConfig c;
    MaaProtoInput_GetDefaultConfig(&c.input);
    for (const auto& [key, value] : doc->as_object()) {
        if (key == "hwnd")
            c.hwnd = window_handle(value);
        else if (key == "window_title")
            c.title = wide(value.as_string_view());
        else if (key == "class_name")
            c.class_name = wide(value.as_string_view());
        else if (key == "flags")
            c.input.flags = value.as_unsigned();
        else if (key == "focus_loop_interval_ms")
            c.input.focus_loop_interval_ms = value.as_integer();
        else if (key == "detach_on_inactive")
            c.detach_on_inactive = value.as_boolean();
        else if (key != "screencap_method" || value.as_string_view() != "FramePool")
            invalid();
    }
    const bool by_name = !c.title.empty() || !c.class_name.empty();
    if ((c.hwnd != nullptr) == by_name || c.input.focus_loop_interval_ms <= 0)
        invalid();
    return c;
}
