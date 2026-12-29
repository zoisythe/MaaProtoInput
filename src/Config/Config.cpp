#include "Config.h"

#include <meojson/json.hpp>

#include <charconv>
#include <format>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace maaproto {
namespace {

[[noreturn]] void invalid(std::string message)
{
    throw std::invalid_argument(std::move(message));
}

void set_bit(uint32_t& flags, uint32_t bit, bool enabled) noexcept
{
    if (enabled)
        flags |= bit;
    else
        flags &= ~bit;
}

bool has_bit(uint32_t flags, uint32_t bit) noexcept
{
    return (flags & bit) != 0u;
}

HWND parse_hwnd_value(const json::value& value)
{
    uintptr_t handle = 0;
    if (value.is_string()) {
        return parse_hwnd_string(value.as_string_view());
    }
    if (value.is_number()) {
        handle = value.as_unsigned_long_long();
        if (!handle)
            invalid("hwnd must be non-zero");
        return reinterpret_cast<HWND>(handle);
    }
    invalid("hwnd must be a non-zero integer or 0x-prefixed hexadecimal string");
}

std::filesystem::path resolve_config_file(std::string_view raw_path, const std::filesystem::path& anchor_dir)
{
    if (raw_path.empty())
        invalid("config_path must not be empty");
    std::filesystem::path rel(utf8_to_wide(raw_path));
    std::error_code ec;
    if (rel.is_absolute()) {
        if (!std::filesystem::is_regular_file(rel, ec))
            invalid("Configuration file not found: " + std::string(raw_path));
        return std::filesystem::weakly_canonical(rel, ec);
    }

    std::vector<std::filesystem::path> candidates;
    if (!anchor_dir.empty()) {
        if (anchor_dir.has_parent_path())
            candidates.push_back(anchor_dir.parent_path() / rel);
        candidates.push_back(anchor_dir / rel);
    }
    candidates.push_back(std::filesystem::current_path(ec) / rel);

    for (const auto& candidate : candidates) {
        if (std::filesystem::is_regular_file(candidate, ec))
            return std::filesystem::weakly_canonical(candidate, ec);
    }
    invalid("Configuration file not found: " + std::string(raw_path));
}

std::string read_utf8_file(const std::filesystem::path& path)
{
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs)
        invalid("Failed to open configuration file: " + wide_to_utf8(path.wstring()));
    std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    if (content.size() >= 3 && static_cast<unsigned char>(content[0]) == 0xEF
        && static_cast<unsigned char>(content[1]) == 0xBB && static_cast<unsigned char>(content[2]) == 0xBF) {
        content.erase(0, 3);
    }
    return content;
}

const json::object& expect_object(const json::value& value, std::string_view section)
{
    if (!value.is_object())
        invalid("Field '" + std::string(section) + "' must be a JSON object");
    return value.as_object();
}

void apply_target_fields(
    TargetConfig& target,
    const json::object& obj,
    bool& layer_set_hwnd,
    bool& layer_set_matcher,
    HWND& pending_hwnd,
    std::optional<std::wstring>& pending_title,
    std::optional<std::wstring>& pending_title_contains,
    std::optional<std::wstring>& pending_class_name,
    std::optional<std::wstring>& pending_process_name,
    bool strict_keys)
{
    for (const auto& [key, value] : obj) {
        if (key == "hwnd") {
            if (layer_set_hwnd)
                invalid("Duplicate 'hwnd' field in the same configuration layer");
            if (value.is_null() || (value.is_string() && value.as_string_view().empty())) {
                // Explicit clear of hwnd.
                target.hwnd = nullptr;
                continue;
            }
            pending_hwnd = parse_hwnd_value(value);
            layer_set_hwnd = true;
        }
        else if (key == "window_title") {
            if (pending_title.has_value())
                invalid("Duplicate 'window_title' field in the same configuration layer");
            auto w = utf8_to_wide(value.as_string_view());
            if (!w.empty())
                layer_set_matcher = true;
            pending_title = std::move(w);
        }
        else if (key == "window_title_contains") {
            if (pending_title_contains.has_value())
                invalid("Duplicate 'window_title_contains' field in the same configuration layer");
            auto w = utf8_to_wide(value.as_string_view());
            if (!w.empty())
                layer_set_matcher = true;
            pending_title_contains = std::move(w);
        }
        else if (key == "class_name") {
            if (pending_class_name.has_value())
                invalid("Duplicate 'class_name' field in the same configuration layer");
            auto w = utf8_to_wide(value.as_string_view());
            if (!w.empty())
                layer_set_matcher = true;
            pending_class_name = std::move(w);
        }
        else if (key == "process_name") {
            if (pending_process_name.has_value())
                invalid("Duplicate 'process_name' field in the same configuration layer");
            auto w = utf8_to_wide(value.as_string_view());
            if (!w.empty())
                layer_set_matcher = true;
            pending_process_name = std::move(w);
        }
        else if (strict_keys) {
            invalid("Unknown field in 'target': " + key);
        }
    }
}

void apply_layer(
    ControllerConfig& c,
    const json::object& obj,
    const std::filesystem::path& anchor_dir,
    bool from_file)
{
    if (auto val = obj.find("config_path"); val.has_value()) {
        if (from_file)
            invalid("Nested 'config_path' inside a configuration file is not allowed");
        auto raw_path = val->as_string_view();
        if (!raw_path.empty()) {
            auto resolved = resolve_config_file(raw_path, anchor_dir);
            auto text = read_utf8_file(resolved);
            auto base_doc = json::parse(text);
            if (!base_doc || !base_doc->is_object())
                invalid("Configuration file must contain a JSON object: " + wide_to_utf8(resolved.wstring()));
            c.config_path = wide_to_utf8(resolved.wstring());
            apply_layer(c, base_doc->as_object(), resolved.parent_path(), true);
        }
    }

    // Apply raw flags bitmask first so named boolean fields in the same layer refine it cleanly.
    if (auto val = obj.find("flags"); val.has_value()) {
        c.input.flags = val->as_unsigned();
    }

    bool layer_set_hwnd = false;
    bool layer_set_matcher = false;
    HWND pending_hwnd = nullptr;
    std::optional<std::wstring> pending_title;
    std::optional<std::wstring> pending_title_contains;
    std::optional<std::wstring> pending_class_name;
    std::optional<std::wstring> pending_process_name;

    bool set_interval = false;
    bool set_screencap = false;
    bool set_detach = false;

    for (const auto& [key, value] : obj) {
        if (key == "config_path" || key == "flags") {
            continue;
        }
        if (key == "hwnd" || key == "window_title" || key == "window_title_contains" || key == "class_name"
            || key == "process_name") {
            json::object single {{key, value}};
            apply_target_fields(
                c.target,
                single,
                layer_set_hwnd,
                layer_set_matcher,
                pending_hwnd,
                pending_title,
                pending_title_contains,
                pending_class_name,
                pending_process_name,
                true);
        }
        else if (key == "target") {
            apply_target_fields(
                c.target,
                expect_object(value, "target"),
                layer_set_hwnd,
                layer_set_matcher,
                pending_hwnd,
                pending_title,
                pending_title_contains,
                pending_class_name,
                pending_process_name,
                true);
        }
        else if (key == "input") {
            for (const auto& [k, v] : expect_object(value, "input")) {
                if (k == "raw_input")
                    set_bit(c.input.flags, MaaProtoFlag_SendRawInput, v.as_boolean());
                else if (k == "window_messages")
                    set_bit(c.input.flags, MaaProtoFlag_SendWindowMessages, v.as_boolean());
                else if (k == "pointer_messages")
                    set_bit(c.input.flags, MaaProtoFlag_SendPointerMessages, v.as_boolean());
                else if (k == "message_sub_windows")
                    set_bit(c.input.flags, MaaProtoFlag_MessageSubWindows, v.as_boolean());
                else if (k == "block_external_input")
                    set_bit(c.input.flags, MaaProtoFlag_BlockExternalInput, v.as_boolean());
                else if (k == "auto_dpi_scale")
                    set_bit(c.input.flags, MaaProtoFlag_AutoDpiScale, v.as_boolean());
                else
                    invalid("Unknown field in 'input': " + k);
            }
        }
        else if (key == "focus") {
            for (const auto& [k, v] : expect_object(value, "focus")) {
                if (k == "enabled")
                    set_bit(c.input.flags, MaaProtoFlag_FakeFocus, v.as_boolean());
                else if (k == "force_loop")
                    set_bit(c.input.flags, MaaProtoFlag_FocusMessageLoop, v.as_boolean());
                else if (k == "loop_interval_ms") {
                    if (set_interval)
                        invalid("Duplicate focus loop interval field in the same configuration layer");
                    c.input.focus_loop_interval_ms = v.as_integer();
                    set_interval = true;
                }
                else
                    invalid("Unknown field in 'focus': " + k);
            }
        }
        else if (key == "cursor") {
            for (const auto& [k, v] : expect_object(value, "cursor")) {
                if (k == "protect_desktop")
                    set_bit(c.input.flags, MaaProtoFlag_ProtectDesktopCursor, v.as_boolean());
                else if (k == "virtual_clip")
                    set_bit(c.input.flags, MaaProtoFlag_FakeClipCursor, v.as_boolean());
                else if (k == "block_client_mouse_activate")
                    set_bit(c.input.flags, MaaProtoFlag_BlockClientMouseActivate, v.as_boolean());
                else
                    invalid("Unknown field in 'cursor': " + k);
            }
        }
        else if (key == "capture") {
            for (const auto& [k, v] : expect_object(value, "capture")) {
                if (k == "method") {
                    if (set_screencap)
                        invalid("Duplicate capture method field in the same configuration layer");
                    c.screencap_method = parse_screencap_method(v.as_string_view());
                    set_screencap = true;
                }
                else
                    invalid("Unknown field in 'capture': " + k);
            }
        }
        else if (key == "controller") {
            for (const auto& [k, v] : expect_object(value, "controller")) {
                if (k == "detach_on_inactive") {
                    if (set_detach)
                        invalid("Duplicate detach_on_inactive field in the same configuration layer");
                    c.detach_on_inactive = v.as_boolean();
                    set_detach = true;
                }
                else
                    invalid("Unknown field in 'controller': " + k);
            }
        }
        else if (key == "focus_loop_interval_ms") {
            if (set_interval)
                invalid("Duplicate focus loop interval field in the same configuration layer");
            c.input.focus_loop_interval_ms = value.as_integer();
            set_interval = true;
        }
        else if (key == "screencap_method") {
            if (set_screencap)
                invalid("Duplicate capture method field in the same configuration layer");
            c.screencap_method = parse_screencap_method(value.as_string_view());
            set_screencap = true;
        }
        else if (key == "detach_on_inactive") {
            if (set_detach)
                invalid("Duplicate detach_on_inactive field in the same configuration layer");
            c.detach_on_inactive = value.as_boolean();
            set_detach = true;
        }
        else {
            invalid("Unknown configuration field: " + key);
        }
    }

    if (layer_set_hwnd && layer_set_matcher)
        invalid("Cannot specify both hwnd and window/process matchers in the same configuration layer");

    if (layer_set_hwnd) {
        c.target.hwnd = pending_hwnd;
        c.target.clear_matchers();
    }
    else if (layer_set_matcher) {
        // A higher layer supplying any target matcher replaces the lower layer's target selector cleanly.
        c.target.hwnd = nullptr;
        c.target.clear_matchers();
        if (pending_title.has_value())
            c.target.title = std::move(*pending_title);
        if (pending_title_contains.has_value())
            c.target.title_contains = std::move(*pending_title_contains);
        if (pending_class_name.has_value())
            c.target.class_name = std::move(*pending_class_name);
        if (pending_process_name.has_value())
            c.target.process_name = std::move(*pending_process_name);
    }
    else {
        // Empty strings in an override layer can still clear individual matchers if no new selector was given.
        if (pending_title.has_value())
            c.target.title.clear();
        if (pending_title_contains.has_value())
            c.target.title_contains.clear();
        if (pending_class_name.has_value())
            c.target.class_name.clear();
        if (pending_process_name.has_value())
            c.target.process_name.clear();
    }
}

} // namespace

ControllerConfig::ControllerConfig() noexcept
{
    input.struct_size = static_cast<uint32_t>(sizeof(MaaProtoConfig));
    input.flags = MaaProtoFlag_Default;
    input.focus_loop_interval_ms = 50;
    input.input_width = 0;
    input.input_height = 0;
}

std::wstring utf8_to_wide(std::string_view text)
{
    if (text.empty())
        return {};
    if (text.size() > INT_MAX || text.find('\0') != text.npos)
        invalid("Invalid UTF-8 string");
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), int(text.size()), nullptr, 0);
    if (n <= 0)
        invalid("Invalid UTF-8 string");
    std::wstring result(static_cast<size_t>(n), L'\0');
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), int(text.size()), result.data(), n))
        invalid("Invalid UTF-8 string");
    return result;
}

std::string wide_to_utf8(std::wstring_view text)
{
    if (text.empty())
        return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0)
        return {};
    std::string result(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), result.data(), n, nullptr, nullptr);
    return result;
}

HWND parse_hwnd_string(std::string_view text)
{
    uintptr_t handle = 0;
    int base = 10;
    if (text.starts_with("0x") || text.starts_with("0X")) {
        base = 16;
        text.remove_prefix(2);
    }
    if (text.empty())
        invalid("Invalid hwnd value");
    auto end = text.data() + text.size();
    auto [ptr, ec] = std::from_chars(text.data(), end, handle, base);
    if (ec != std::errc() || ptr != end || !handle)
        invalid("Invalid hwnd value");
    return reinterpret_cast<HWND>(handle);
}

ScreencapMethod parse_screencap_method(std::string_view name)
{
    if (name == "FramePool")
        return ScreencapMethod::FramePool;
    if (name == "PrintWindow")
        return ScreencapMethod::PrintWindow;
    invalid("screencap_method must be 'FramePool' or 'PrintWindow'");
}

const char* screencap_method_name(ScreencapMethod method) noexcept
{
    return method == ScreencapMethod::PrintWindow ? "PrintWindow" : "FramePool";
}

bool set_flag_by_name(uint32_t& flags, std::string_view name, bool enabled) noexcept
{
    if (name == "raw_input" || name == "input.raw_input") {
        set_bit(flags, MaaProtoFlag_SendRawInput, enabled);
        return true;
    }
    if (name == "window_messages" || name == "input.window_messages") {
        set_bit(flags, MaaProtoFlag_SendWindowMessages, enabled);
        return true;
    }
    if (name == "pointer_messages" || name == "input.pointer_messages") {
        set_bit(flags, MaaProtoFlag_SendPointerMessages, enabled);
        return true;
    }
    if (name == "message_sub_windows" || name == "input.message_sub_windows") {
        set_bit(flags, MaaProtoFlag_MessageSubWindows, enabled);
        return true;
    }
    if (name == "block_external_input" || name == "input.block_external_input") {
        set_bit(flags, MaaProtoFlag_BlockExternalInput, enabled);
        return true;
    }
    if (name == "auto_dpi_scale" || name == "input.auto_dpi_scale") {
        set_bit(flags, MaaProtoFlag_AutoDpiScale, enabled);
        return true;
    }
    if (name == "focus" || name == "fake_focus" || name == "focus.enabled") {
        set_bit(flags, MaaProtoFlag_FakeFocus, enabled);
        return true;
    }
    if (name == "force_loop" || name == "focus_loop" || name == "focus.force_loop") {
        set_bit(flags, MaaProtoFlag_FocusMessageLoop, enabled);
        return true;
    }
    if (name == "protect_desktop" || name == "cursor.protect_desktop") {
        set_bit(flags, MaaProtoFlag_ProtectDesktopCursor, enabled);
        return true;
    }
    if (name == "virtual_clip" || name == "cursor.virtual_clip") {
        set_bit(flags, MaaProtoFlag_FakeClipCursor, enabled);
        return true;
    }
    if (name == "block_client_mouse_activate" || name == "cursor.block_client_mouse_activate") {
        set_bit(flags, MaaProtoFlag_BlockClientMouseActivate, enabled);
        return true;
    }
    return false;
}

std::string format_flags_hex(uint32_t flags)
{
    return std::format("0x{:04X}", flags);
}

void validate_config(const ControllerConfig& config, bool require_target)
{
    if (config.input.focus_loop_interval_ms <= 0)
        invalid("focus.loop_interval_ms must be positive");
    const bool has_hwnd = config.target.hwnd != nullptr;
    const bool has_matcher = config.target.has_matcher();
    if (has_hwnd && has_matcher)
        invalid("hwnd and window/process matchers are mutually exclusive");
    if (require_target && !has_hwnd && !has_matcher)
        invalid("Specify either hwnd or at least one of window_title, window_title_contains, class_name, process_name");
}

ControllerConfig parse_config_json(
    const char* json_text,
    const std::filesystem::path& anchor_dir,
    bool require_target)
{
    if (!json_text)
        invalid("Configuration JSON is null");
    auto doc = json::parse(json_text);
    if (!doc || !doc->is_object())
        invalid("Configuration must be a valid JSON object");

    ControllerConfig config;
    apply_layer(config, doc->as_object(), anchor_dir, false);
    validate_config(config, require_target);
    return config;
}

ControllerConfig load_config_with_overrides(
    const CliOverrides& overrides,
    const std::filesystem::path& anchor_dir,
    bool require_target)
{
    json::object doc;
    if (overrides.config_path.has_value())
        doc["config_path"] = *overrides.config_path;
    if (overrides.hwnd.has_value())
        doc["hwnd"] = *overrides.hwnd;
    if (overrides.window_title.has_value())
        doc["window_title"] = *overrides.window_title;
    if (overrides.window_title_contains.has_value())
        doc["window_title_contains"] = *overrides.window_title_contains;
    if (overrides.class_name.has_value())
        doc["class_name"] = *overrides.class_name;
    if (overrides.process_name.has_value())
        doc["process_name"] = *overrides.process_name;
    if (overrides.screencap_method.has_value())
        doc["screencap_method"] = *overrides.screencap_method;
    if (overrides.detach_on_inactive.has_value())
        doc["detach_on_inactive"] = *overrides.detach_on_inactive;
    if (overrides.flags.has_value())
        doc["flags"] = *overrides.flags;
    if (overrides.focus_loop_interval_ms.has_value())
        doc["focus_loop_interval_ms"] = *overrides.focus_loop_interval_ms;

    ControllerConfig config;
    apply_layer(config, doc, anchor_dir, false);
    validate_config(config, require_target);
    return config;
}

std::string config_to_json(const ControllerConfig& config, bool pretty)
{
    json::object root;
    if (!config.config_path.empty())
        root["config_path"] = config.config_path;

    json::object target;
    if (config.target.hwnd)
        target["hwnd"] = std::format("0x{:X}", reinterpret_cast<uintptr_t>(config.target.hwnd));
    target["window_title"] = wide_to_utf8(config.target.title);
    target["window_title_contains"] = wide_to_utf8(config.target.title_contains);
    target["class_name"] = wide_to_utf8(config.target.class_name);
    target["process_name"] = wide_to_utf8(config.target.process_name);
    root["target"] = std::move(target);

    const uint32_t f = config.input.flags;
    root["input"] = json::object {
        {"raw_input", has_bit(f, MaaProtoFlag_SendRawInput)},
        {"window_messages", has_bit(f, MaaProtoFlag_SendWindowMessages)},
        {"pointer_messages", has_bit(f, MaaProtoFlag_SendPointerMessages)},
        {"message_sub_windows", has_bit(f, MaaProtoFlag_MessageSubWindows)},
        {"block_external_input", has_bit(f, MaaProtoFlag_BlockExternalInput)},
        {"auto_dpi_scale", has_bit(f, MaaProtoFlag_AutoDpiScale)},
    };
    root["focus"] = json::object {
        {"enabled", has_bit(f, MaaProtoFlag_FakeFocus)},
        {"force_loop", has_bit(f, MaaProtoFlag_FocusMessageLoop)},
        {"loop_interval_ms", config.input.focus_loop_interval_ms},
    };
    root["cursor"] = json::object {
        {"protect_desktop", has_bit(f, MaaProtoFlag_ProtectDesktopCursor)},
        {"virtual_clip", has_bit(f, MaaProtoFlag_FakeClipCursor)},
        {"block_client_mouse_activate", has_bit(f, MaaProtoFlag_BlockClientMouseActivate)},
    };
    root["capture"] = json::object {
        {"method", screencap_method_name(config.screencap_method)},
    };
    root["controller"] = json::object {
        {"detach_on_inactive", config.detach_on_inactive},
    };
    root["resolved_flags"] = format_flags_hex(f);

    return pretty ? root.format(2) : root.to_string();
}

} // namespace maaproto
