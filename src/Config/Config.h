#pragma once

#include <MaaProtoInput.h>
#include <windows.h>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace maaproto {

enum class ScreencapMethod
{
    FramePool,
    PrintWindow,
};

struct TargetConfig
{
    HWND hwnd = nullptr;
    std::wstring title;
    std::wstring title_contains;
    std::wstring class_name;
    std::wstring process_name;

    bool has_matcher() const noexcept
    {
        return !title.empty() || !title_contains.empty() || !class_name.empty() || !process_name.empty();
    }

    bool has_any() const noexcept { return hwnd != nullptr || has_matcher(); }

    void clear_matchers() noexcept
    {
        title.clear();
        title_contains.clear();
        class_name.clear();
        process_name.clear();
    }
};

struct ControllerConfig
{
    TargetConfig target;
    MaaProtoConfig input {};
    ScreencapMethod screencap_method = ScreencapMethod::FramePool;
    bool detach_on_inactive = false;
    std::string config_path;

    ControllerConfig() noexcept;
};

struct CliOverrides
{
    std::optional<std::string> config_path;
    std::optional<std::string> hwnd;
    std::optional<std::string> window_title;
    std::optional<std::string> window_title_contains;
    std::optional<std::string> class_name;
    std::optional<std::string> process_name;
    std::optional<std::string> screencap_method;
    std::optional<bool> detach_on_inactive;
    std::optional<uint32_t> flags;
    std::optional<int32_t> focus_loop_interval_ms;
};

std::wstring utf8_to_wide(std::string_view text);
std::string wide_to_utf8(std::wstring_view text);
HWND parse_hwnd_string(std::string_view text);
ScreencapMethod parse_screencap_method(std::string_view name);
const char* screencap_method_name(ScreencapMethod method) noexcept;
bool set_flag_by_name(uint32_t& flags, std::string_view name, bool enabled) noexcept;
std::string format_flags_hex(uint32_t flags);

// Parse controller JSON (with optional config_path base file). anchor_dir is typically the DLL directory.
ControllerConfig parse_config_json(
    const char* json_text,
    const std::filesystem::path& anchor_dir = {},
    bool require_target = true);

// Load a standalone JSON config file and optionally apply CLI overrides.
ControllerConfig load_config_with_overrides(
    const CliOverrides& overrides,
    const std::filesystem::path& anchor_dir = {},
    bool require_target = true);

void validate_config(const ControllerConfig& config, bool require_target = true);

// Serialize the effective resolved configuration to canonical JSON.
std::string config_to_json(const ControllerConfig& config, bool pretty = true);

} // namespace maaproto
