#include "Config/Config.h"
#include "Config/WindowTarget.h"

#include <MaaFramework/MaaDef.h>
#include <meojson/json.hpp>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

std::filesystem::path exe_directory()
{
    std::vector<wchar_t> buf(1024, L'\0');
    while (true) {
        const DWORD len = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (len == 0)
            return {};
        if (len < buf.size() - 1)
            return std::filesystem::path(std::wstring_view(buf.data(), len)).parent_path();
        if (buf.size() >= 32768)
            return {};
        buf.resize(buf.size() * 2, L'\0');
    }
}

std::string to_lower_ascii(std::string_view text)
{
    std::string out(text);
    for (auto& ch : out)
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return out;
}

bool parse_bool(std::string_view s, bool& out)
{
    auto low = to_lower_ascii(s);
    if (low == "1" || low == "true" || low == "on" || low == "yes") {
        out = true;
        return true;
    }
    if (low == "0" || low == "false" || low == "off" || low == "no") {
        out = false;
        return true;
    }
    return false;
}

template<typename T>
bool parse_int(std::string_view s, T& out)
{
    int base = 10;
    if (s.starts_with("0x") || s.starts_with("0X")) {
        base = 16;
        s.remove_prefix(2);
    }
    if (s.empty())
        return false;
    auto end = s.data() + s.size();
    auto [ptr, ec] = std::from_chars(s.data(), end, out, base);
    return ec == std::errc() && ptr == end;
}

bool parse_button(std::string_view s, int32_t& out)
{
    auto low = to_lower_ascii(s);
    if (low == "left" || low == "0") { out = MaaProtoMouseButton_Left; return true; }
    if (low == "right" || low == "1") { out = MaaProtoMouseButton_Right; return true; }
    if (low == "middle" || low == "2") { out = MaaProtoMouseButton_Middle; return true; }
    if (low == "x1" || low == "3") { out = MaaProtoMouseButton_X1; return true; }
    if (low == "x2" || low == "4") { out = MaaProtoMouseButton_X2; return true; }
    return false;
}

bool parse_vk_code(std::string_view token, int32_t& out)
{
    if (token.empty())
        return false;
    if (token.size() == 1) {
        unsigned char ch = static_cast<unsigned char>(token[0]);
        if (std::isalpha(ch)) {
            out = std::toupper(ch);
            return true;
        }
        if (std::isdigit(ch)) {
            out = ch;
            return true;
        }
    }
    auto low = to_lower_ascii(token);
    if (low.size() >= 2 && low[0] == 'f') {
        int fn = 0;
        if (parse_int(std::string_view(low).substr(1), fn) && fn >= 1 && fn <= 24) {
            out = VK_F1 + (fn - 1);
            return true;
        }
    }
    if (low == "enter" || low == "return") { out = VK_RETURN; return true; }
    if (low == "esc" || low == "escape") { out = VK_ESCAPE; return true; }
    if (low == "space") { out = VK_SPACE; return true; }
    if (low == "tab") { out = VK_TAB; return true; }
    if (low == "back" || low == "backspace") { out = VK_BACK; return true; }
    if (low == "del" || low == "delete") { out = VK_DELETE; return true; }
    if (low == "ins" || low == "insert") { out = VK_INSERT; return true; }
    if (low == "home") { out = VK_HOME; return true; }
    if (low == "end") { out = VK_END; return true; }
    if (low == "pgup" || low == "pageup") { out = VK_PRIOR; return true; }
    if (low == "pgdn" || low == "pagedown") { out = VK_NEXT; return true; }
    if (low == "up") { out = VK_UP; return true; }
    if (low == "down") { out = VK_DOWN; return true; }
    if (low == "left") { out = VK_LEFT; return true; }
    if (low == "right") { out = VK_RIGHT; return true; }
    if (low == "shift") { out = VK_SHIFT; return true; }
    if (low == "lshift") { out = VK_LSHIFT; return true; }
    if (low == "rshift") { out = VK_RSHIFT; return true; }
    if (low == "ctrl" || low == "control") { out = VK_CONTROL; return true; }
    if (low == "lctrl") { out = VK_LCONTROL; return true; }
    if (low == "rctrl") { out = VK_RCONTROL; return true; }
    if (low == "alt" || low == "menu") { out = VK_MENU; return true; }
    if (low == "lalt") { out = VK_LMENU; return true; }
    if (low == "ralt") { out = VK_RMENU; return true; }

    int32_t raw = 0;
    if (parse_int(token, raw) && raw > 0 && raw < 256) {
        out = raw;
        return true;
    }
    return false;
}

struct ProtoApi
{
    HMODULE mod = nullptr;
    std::filesystem::path runtime_dir;

    uint32_t (MAAPROTO_CALL* GetAbiVersion)() = nullptr;
    MaaProtoSessionHandle (MAAPROTO_CALL* AttachWindow)(void*, const wchar_t*, const MaaProtoConfig*) = nullptr;
    uint8_t (MAAPROTO_CALL* Detach)(MaaProtoSessionHandle) = nullptr;
    uint8_t (MAAPROTO_CALL* IsConnected)(MaaProtoSessionHandle) = nullptr;
    uint8_t (MAAPROTO_CALL* UpdateConfig)(MaaProtoSessionHandle, const MaaProtoConfig*) = nullptr;
    uint8_t (MAAPROTO_CALL* GetStatus)(MaaProtoSessionHandle, MaaProtoStatus*) = nullptr;
    uint8_t (MAAPROTO_CALL* MoveCursor)(MaaProtoSessionHandle, int32_t, int32_t) = nullptr;
    uint8_t (MAAPROTO_CALL* Click)(MaaProtoSessionHandle, int32_t, int32_t, int32_t, int32_t) = nullptr;
    uint8_t (MAAPROTO_CALL* Swipe)(MaaProtoSessionHandle, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t) = nullptr;
    uint8_t (MAAPROTO_CALL* Scroll)(MaaProtoSessionHandle, int32_t, int32_t) = nullptr;
    uint8_t (MAAPROTO_CALL* RelativeMove)(MaaProtoSessionHandle, int32_t, int32_t) = nullptr;
    uint8_t (MAAPROTO_CALL* ClickKey)(MaaProtoSessionHandle, int32_t, int32_t) = nullptr;
    uint8_t (MAAPROTO_CALL* InputText)(MaaProtoSessionHandle, const char*) = nullptr;
    const char* (MAAPROTO_CALL* GetLastError)() = nullptr;

    ~ProtoApi()
    {
        if (mod)
            FreeLibrary(mod);
    }

    std::string last_error(const char* fallback = "MaaProtoInput call failed") const
    {
        const char* err = GetLastError ? GetLastError() : nullptr;
        return (err && *err) ? std::string(err) : std::string(fallback);
    }

    bool load(const std::optional<std::string>& explicit_dir, std::string& err_out)
    {
        std::vector<std::filesystem::path> dirs;
        std::error_code ec;
        if (explicit_dir.has_value() && !explicit_dir->empty()) {
            dirs.push_back(std::filesystem::path(maaproto::utf8_to_wide(*explicit_dir)));
        }
        else {
            auto exe_dir = exe_directory();
            if (!exe_dir.empty()) {
                dirs.push_back(exe_dir);
                dirs.push_back(exe_dir / L"controllers");
                if (exe_dir.has_parent_path())
                    dirs.push_back(exe_dir.parent_path() / L"controllers");
            }
            dirs.push_back(std::filesystem::current_path(ec) / L"controllers");
        }

        std::filesystem::path dll_path;
        for (const auto& dir : dirs) {
            auto candidate = dir / L"ProtoInputLoader64.dll";
            if (std::filesystem::is_regular_file(candidate, ec)) {
                dll_path = std::filesystem::weakly_canonical(candidate, ec);
                runtime_dir = dll_path.parent_path();
                break;
            }
        }
        if (dll_path.empty()) {
            err_out = "ProtoInputLoader64.dll not found. Place it beside the CLI, under controllers/, or pass --runtime-dir <dir>.";
            return false;
        }

        mod = LoadLibraryExW(dll_path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (!mod) {
            err_out = std::format("Failed to load {} (Win32 error {})", maaproto::wide_to_utf8(dll_path.wstring()), ::GetLastError());
            return false;
        }

#define RESOLVE(field, sym) \
    field = reinterpret_cast<decltype(field)>(GetProcAddress(mod, sym)); \
    if (!field) { err_out = "Missing export " sym " in ProtoInputLoader64.dll"; return false; }

        RESOLVE(GetAbiVersion, "MaaProtoInput_GetAbiVersion");
        const uint32_t abi = GetAbiVersion();
        if (abi != MAAPROTO_INPUT_ABI_VERSION) {
            err_out = std::format("ProtoInputLoader64 ABI mismatch: expected {}, got {}", MAAPROTO_INPUT_ABI_VERSION, abi);
            return false;
        }
        RESOLVE(AttachWindow, "MaaProtoInput_AttachWindow");
        RESOLVE(Detach, "MaaProtoInput_Detach");
        RESOLVE(IsConnected, "MaaProtoInput_IsConnected");
        RESOLVE(UpdateConfig, "MaaProtoInput_UpdateConfig");
        RESOLVE(GetStatus, "MaaProtoInput_GetStatus");
        RESOLVE(MoveCursor, "MaaProtoInput_MoveCursor");
        RESOLVE(Click, "MaaProtoInput_Click");
        RESOLVE(Swipe, "MaaProtoInput_Swipe");
        RESOLVE(Scroll, "MaaProtoInput_Scroll");
        RESOLVE(RelativeMove, "MaaProtoInput_RelativeMove");
        RESOLVE(ClickKey, "MaaProtoInput_ClickKey");
        RESOLVE(InputText, "MaaProtoInput_InputText");
        RESOLVE(GetLastError, "MaaProtoInput_GetLastError");
#undef RESOLVE
        return true;
    }
};

struct MaaScreencapApi
{
    HMODULE mod = nullptr;
    MaaController* (*Win32ControllerCreate)(void*, MaaWin32ScreencapMethod, MaaWin32InputMethod, MaaWin32InputMethod) = nullptr;
    void (*ControllerDestroy)(MaaController*) = nullptr;
    MaaBool (*ControllerSetOption)(MaaController*, MaaCtrlOption, MaaOptionValue, MaaOptionValueSize) = nullptr;
    MaaCtrlId (*ControllerPostConnection)(MaaController*) = nullptr;
    MaaCtrlId (*ControllerPostScreencap)(MaaController*) = nullptr;
    MaaStatus (*ControllerWait)(const MaaController*, MaaCtrlId) = nullptr;
    MaaBool (*ControllerCachedImage)(const MaaController*, MaaImageBuffer*) = nullptr;
    MaaImageBuffer* (*ImageBufferCreate)() = nullptr;
    void (*ImageBufferDestroy)(MaaImageBuffer*) = nullptr;
    int32_t (*ImageBufferWidth)(const MaaImageBuffer*) = nullptr;
    int32_t (*ImageBufferHeight)(const MaaImageBuffer*) = nullptr;
    uint8_t* (*ImageBufferGetEncoded)(const MaaImageBuffer*) = nullptr;
    MaaSize (*ImageBufferGetEncodedSize)(const MaaImageBuffer*) = nullptr;

    ~MaaScreencapApi()
    {
        if (mod)
            FreeLibrary(mod);
    }

    bool load(const std::optional<std::string>& maa_dir, std::string& err_out)
    {
        if (mod)
            return true;

        std::error_code ec;
        std::vector<std::filesystem::path> candidates;
        if (maa_dir.has_value() && !maa_dir->empty()) {
            auto p = std::filesystem::path(maaproto::utf8_to_wide(*maa_dir));
            candidates.push_back(p / L"MaaFramework.dll");
            candidates.push_back(p / L"bin" / L"MaaFramework.dll");
        }
        else {
            auto exe_dir = exe_directory();
            if (!exe_dir.empty()) {
                candidates.push_back(exe_dir / L"MaaFramework.dll");
                if (exe_dir.has_parent_path())
                    candidates.push_back(exe_dir.parent_path() / L"maa-sdk" / L"bin" / L"MaaFramework.dll");
            }
            candidates.push_back(std::filesystem::current_path(ec) / L"build" / L"maa-sdk" / L"bin" / L"MaaFramework.dll");
        }

        for (const auto& candidate : candidates) {
            if (std::filesystem::is_regular_file(candidate, ec)) {
                auto full = std::filesystem::weakly_canonical(candidate, ec);
                mod = LoadLibraryExW(full.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
                if (mod)
                    break;
            }
        }
        if (!mod && (!maa_dir.has_value() || maa_dir->empty()))
            mod = LoadLibraryW(L"MaaFramework.dll");

        if (!mod) {
            err_out = "MaaFramework.dll not found. Pass --maa-dir <dir> or add MaaFramework bin directory to PATH.";
            return false;
        }

#define RESOLVE(field, sym) \
    field = reinterpret_cast<decltype(field)>(GetProcAddress(mod, sym)); \
    if (!field) { err_out = "Missing export " sym " in MaaFramework.dll"; return false; }

        RESOLVE(Win32ControllerCreate, "MaaWin32ControllerCreate");
        RESOLVE(ControllerDestroy, "MaaControllerDestroy");
        RESOLVE(ControllerSetOption, "MaaControllerSetOption");
        RESOLVE(ControllerPostConnection, "MaaControllerPostConnection");
        RESOLVE(ControllerPostScreencap, "MaaControllerPostScreencap");
        RESOLVE(ControllerWait, "MaaControllerWait");
        RESOLVE(ControllerCachedImage, "MaaControllerCachedImage");
        RESOLVE(ImageBufferCreate, "MaaImageBufferCreate");
        RESOLVE(ImageBufferDestroy, "MaaImageBufferDestroy");
        RESOLVE(ImageBufferWidth, "MaaImageBufferWidth");
        RESOLVE(ImageBufferHeight, "MaaImageBufferHeight");
        RESOLVE(ImageBufferGetEncoded, "MaaImageBufferGetEncoded");
        RESOLVE(ImageBufferGetEncodedSize, "MaaImageBufferGetEncodedSize");
#undef RESOLVE
        return true;
    }

    bool capture_to_png(
        HWND hwnd,
        maaproto::ScreencapMethod method,
        const std::filesystem::path& output_path,
        int32_t& out_w,
        int32_t& out_h,
        std::string& err_out) const
    {
        auto maa_method = method == maaproto::ScreencapMethod::PrintWindow
            ? MaaWin32ScreencapMethod_PrintWindow
            : MaaWin32ScreencapMethod_FramePool;
        auto* ctrl = Win32ControllerCreate(hwnd, maa_method, MaaWin32InputMethod_None, MaaWin32InputMethod_None);
        if (!ctrl) {
            err_out = "MaaWin32ControllerCreate failed";
            return false;
        }
        struct Guard {
            const MaaScreencapApi* api;
            MaaController* ctrl;
            ~Guard() { api->ControllerDestroy(ctrl); }
        } ctrl_guard {this, ctrl};

        bool raw = true;
        if (!ControllerSetOption(ctrl, MaaCtrlOption_ScreenshotUseRawSize, &raw, sizeof(raw))) {
            err_out = "Failed to set ScreenshotUseRawSize option";
            return false;
        }
        auto cid = ControllerPostConnection(ctrl);
        if (cid == MaaInvalidId || ControllerWait(ctrl, cid) != MaaStatus_Succeeded) {
            err_out = std::format("Capture connection failed ({})", maaproto::screencap_method_name(method));
            return false;
        }
        auto sid = ControllerPostScreencap(ctrl);
        if (sid == MaaInvalidId || ControllerWait(ctrl, sid) != MaaStatus_Succeeded) {
            err_out = std::format("Capture screencap failed ({})", maaproto::screencap_method_name(method));
            return false;
        }

        auto* buf = ImageBufferCreate();
        if (!buf) {
            err_out = "MaaImageBufferCreate failed";
            return false;
        }
        struct ImgGuard {
            const MaaScreencapApi* api;
            MaaImageBuffer* buf;
            ~ImgGuard() { api->ImageBufferDestroy(buf); }
        } img_guard {this, buf};

        if (!ControllerCachedImage(ctrl, buf)) {
            err_out = "MaaControllerCachedImage failed";
            return false;
        }
        out_w = ImageBufferWidth(buf);
        out_h = ImageBufferHeight(buf);
        auto* bytes = ImageBufferGetEncoded(buf);
        auto size = ImageBufferGetEncodedSize(buf);
        if (!bytes || size == 0) {
            err_out = "Failed to encode screenshot PNG";
            return false;
        }

        if (output_path.has_parent_path()) {
            std::error_code ec;
            std::filesystem::create_directories(output_path.parent_path(), ec);
        }
        std::ofstream ofs(output_path, std::ios::binary);
        if (!ofs.write(reinterpret_cast<const char*>(bytes), static_cast<std::streamsize>(size))) {
            err_out = "Failed to write output file: " + maaproto::wide_to_utf8(output_path.wstring());
            return false;
        }
        return true;
    }
};

// Global Ctrl+C cleanup so an interrupted CLI run never leaves a target window isolated.
std::mutex g_ctrl_mutex;
ProtoApi* g_active_proto = nullptr;
MaaProtoSessionHandle g_active_session = 0;
std::atomic<bool> g_interrupted {false};

BOOL WINAPI console_ctrl_handler(DWORD ctrl_type)
{
    if (ctrl_type == CTRL_C_EVENT || ctrl_type == CTRL_BREAK_EVENT || ctrl_type == CTRL_CLOSE_EVENT) {
        g_interrupted.store(true, std::memory_order_release);
        std::lock_guard lock(g_ctrl_mutex);
        if (g_active_proto && g_active_session) {
            g_active_proto->Detach(g_active_session);
            g_active_session = 0;
        }
        return FALSE;
    }
    return FALSE;
}

void set_active_session(ProtoApi* api, MaaProtoSessionHandle session)
{
    std::lock_guard lock(g_ctrl_mutex);
    g_active_proto = api;
    g_active_session = session;
}

void print_usage()
{
    std::cout <<
        "Usage: MaaProtoInputCli <command> [options]\n\n"
        "Commands:\n"
        "  list        List visible top-level windows with arch and privilege accessibility\n"
        "  check       Validate JSON config + overrides and print resolved configuration\n"
        "  run         Attach to target window and open interactive debug session\n"
        "  screencap   Capture target window to PNG using dynamically loaded MaaFramework.dll\n"
        "  help        Show this help message\n\n"
        "Common target/config options:\n"
        "  --config <path>              Base JSON configuration file\n"
        "  --hwnd <0x...|dec>           Target window handle (overrides name/process matchers)\n"
        "  --title <text>               Exact window title\n"
        "  --title-contains <text>      Case-insensitive title substring\n"
        "  --class <text>               Window class name\n"
        "  --process <exe>              Process executable name (e.g. Arknights.exe)\n"
        "  --screencap <method>         FramePool (default) or PrintWindow\n"
        "  --detach-on-inactive <bool>  true/false\n"
        "  --flags <u32|0x...>          Raw engine feature flags bitmask\n"
        "  --focus-interval <ms>        Positive FocusMessageLoop interval\n"
        "  --runtime-dir <dir>          Directory containing ProtoInputLoader64.dll and helpers\n"
        "  --maa-dir <dir>              Directory containing MaaFramework.dll (for screencap)\n\n"
        "Subcommand-specific options:\n"
        "  list:      --filter <text>   --json\n"
        "  run:       --cmd <commands>  Run semicolon-separated interactive commands and exit\n"
        "  screencap: --output <png>    --no-attach\n";
}

struct ParsedArgs
{
    maaproto::CliOverrides overrides;
    std::optional<std::string> runtime_dir;
    std::optional<std::string> maa_dir;
    std::optional<std::string> filter;
    std::optional<std::string> output;
    std::optional<std::string> batch_cmd;
    bool as_json = false;
    bool no_attach = false;
};

ParsedArgs parse_options(const std::vector<std::string>& args, size_t start_index)
{
    ParsedArgs parsed;
    auto need_value = [&](size_t& i, std::string_view flag) -> const std::string& {
        if (i + 1 >= args.size())
            throw std::invalid_argument("Missing value for " + std::string(flag));
        return args[++i];
    };

    for (size_t i = start_index; i < args.size(); ++i) {
        const auto& a = args[i];
        if (a == "--config" || a == "-c")
            parsed.overrides.config_path = need_value(i, a);
        else if (a == "--hwnd")
            parsed.overrides.hwnd = need_value(i, a);
        else if (a == "--title")
            parsed.overrides.window_title = need_value(i, a);
        else if (a == "--title-contains")
            parsed.overrides.window_title_contains = need_value(i, a);
        else if (a == "--class")
            parsed.overrides.class_name = need_value(i, a);
        else if (a == "--process")
            parsed.overrides.process_name = need_value(i, a);
        else if (a == "--screencap")
            parsed.overrides.screencap_method = need_value(i, a);
        else if (a == "--detach-on-inactive") {
            bool b = false;
            if (!parse_bool(need_value(i, a), b))
                throw std::invalid_argument("Invalid boolean for --detach-on-inactive");
            parsed.overrides.detach_on_inactive = b;
        }
        else if (a == "--flags") {
            uint32_t v = 0;
            if (!parse_int(need_value(i, a), v))
                throw std::invalid_argument("Invalid integer for --flags");
            parsed.overrides.flags = v;
        }
        else if (a == "--focus-interval") {
            int32_t v = 0;
            if (!parse_int(need_value(i, a), v))
                throw std::invalid_argument("Invalid integer for --focus-interval");
            parsed.overrides.focus_loop_interval_ms = v;
        }
        else if (a == "--runtime-dir")
            parsed.runtime_dir = need_value(i, a);
        else if (a == "--maa-dir")
            parsed.maa_dir = need_value(i, a);
        else if (a == "--filter")
            parsed.filter = need_value(i, a);
        else if (a == "--output" || a == "-o")
            parsed.output = need_value(i, a);
        else if (a == "--cmd")
            parsed.batch_cmd = need_value(i, a);
        else if (a == "--json")
            parsed.as_json = true;
        else if (a == "--no-attach")
            parsed.no_attach = true;
        else
            throw std::invalid_argument("Unknown option: " + a);
    }
    return parsed;
}

int cmd_list(const ParsedArgs& args)
{
    auto windows = maaproto::enumerate_windows(false);
    const std::string filter_low = args.filter ? to_lower_ascii(*args.filter) : std::string {};

    std::vector<maaproto::WindowInfo> filtered;
    for (auto& w : windows) {
        if (!filter_low.empty()) {
            const auto title_l = to_lower_ascii(maaproto::wide_to_utf8(w.title));
            const auto cls_l = to_lower_ascii(maaproto::wide_to_utf8(w.class_name));
            const auto proc_l = to_lower_ascii(maaproto::wide_to_utf8(w.process_name));
            if (title_l.find(filter_low) == std::string::npos && cls_l.find(filter_low) == std::string::npos
                && proc_l.find(filter_low) == std::string::npos) {
                continue;
            }
        }
        filtered.push_back(std::move(w));
    }

    if (args.as_json) {
        json::array arr;
        for (const auto& w : filtered) {
            arr.emplace_back(json::object {
                {"hwnd", std::format("0x{:X}", reinterpret_cast<uintptr_t>(w.hwnd))},
                {"pid", static_cast<uint64_t>(w.pid)},
                {"arch", w.arch},
                {"access", w.accessible ? "ok" : "admin_required"},
                {"client_width", w.client_width},
                {"client_height", w.client_height},
                {"iconic", w.iconic},
                {"process_name", maaproto::wide_to_utf8(w.process_name)},
                {"class_name", maaproto::wide_to_utf8(w.class_name)},
                {"title", maaproto::wide_to_utf8(w.title)},
            });
        }
        json::object root {
            {"current_elevated", maaproto::is_current_process_elevated()},
            {"windows", std::move(arr)},
        };
        std::cout << root.format(2) << '\n';
        return 0;
    }

    std::cout << std::format(
        "Current CLI privilege: {}\n\n{:<12} {:<7} {:<5} {:<14} {:<11} {:<22} {:<24} {}\n",
        maaproto::is_current_process_elevated() ? "Administrator" : "Standard user",
        "HWND", "PID", "ARCH", "ACCESS", "CLIENT", "PROCESS", "CLASS", "TITLE");
    for (const auto& w : filtered) {
        std::cout << std::format(
            "0x{:<10X} {:<7} {:<5} {:<14} {:<11} {:<22} {:<24} {}\n",
            reinterpret_cast<uintptr_t>(w.hwnd),
            w.pid,
            w.arch,
            w.accessible ? "ok" : "admin-required",
            std::format("{}x{}", w.client_width, w.client_height),
            maaproto::wide_to_utf8(w.process_name),
            maaproto::wide_to_utf8(w.class_name),
            maaproto::wide_to_utf8(w.title));
    }
    return 0;
}

int cmd_check(const ParsedArgs& args)
{
    auto config = maaproto::load_config_with_overrides(args.overrides, {}, false);
    std::cout << maaproto::config_to_json(config, true) << '\n';
    if (!config.target.has_any()) {
        std::cerr << "Note: no target window selector is set in this configuration.\n";
        return 0;
    }
    std::string err;
    HWND target = maaproto::resolve_target_window(config.target, err);
    if (target) {
        DWORD pid = 0;
        GetWindowThreadProcessId(target, &pid);
        std::cout << std::format("Resolved live target: HWND=0x{:X} PID={}\n", reinterpret_cast<uintptr_t>(target), pid);
    }
    else {
        std::cerr << "Target lookup: " << err << '\n';
    }
    return 0;
}

void print_status(const ProtoApi& proto, MaaProtoSessionHandle session)
{
    if (!session) {
        std::cout << "Session: detached\n";
        return;
    }
    MaaProtoStatus s {sizeof(s)};
    if (!proto.GetStatus(session, &s)) {
        std::cerr << "GetStatus failed: " << proto.last_error() << '\n';
        return;
    }
    json::object obj {
        {"connected", s.connected != 0},
        {"session_active", s.session_active != 0},
        {"hwnd", std::format("0x{:X}", s.target_hwnd)},
        {"pid", static_cast<uint64_t>(s.target_pid)},
        {"client_width", s.client_width},
        {"client_height", s.client_height},
        {"physical_width", s.physical_width},
        {"physical_height", s.physical_height},
        {"virtual_mouse_x", s.virtual_mouse_x},
        {"virtual_mouse_y", s.virtual_mouse_y},
        {"raw_input_mouse_subscribed", s.raw_input_mouse_subscribed != 0},
        {"raw_input_keyboard_subscribed", s.raw_input_keyboard_subscribed != 0},
        {"pressed_mouse_buttons_mask", maaproto::format_flags_hex(s.pressed_mouse_buttons_mask)},
        {"active_flags", maaproto::format_flags_hex(s.active_flags)},
        {"events", s.synthesized_events_count},
    };
    std::cout << obj.format(2) << '\n';
}

void print_repl_help()
{
    std::cout <<
        "Interactive commands:\n"
        "  status                               Show live session telemetry\n"
        "  config                               Show effective JSON configuration\n"
        "  reload                               Reload --config file and live-update flags/interval\n"
        "  flag <name> <on|off>                 Toggle engine flag live (e.g. force_loop on)\n"
        "  move <x> <y>                         Move virtual cursor\n"
        "  click <x> <y> [btn] [hold_ms]        Click (btn: left|right|middle|x1|x2)\n"
        "  swipe <x1> <y1> <x2> <y2> [ms]       Interpolated left drag\n"
        "  rel <dx> <dy>                        Relative raw mouse delta\n"
        "  scroll <dx> <dy>                     Horizontal/vertical wheel delta\n"
        "  key <name|vk> [hold_ms]              Press key (e.g. A, Enter, Esc, Back, 0x20)\n"
        "  text <utf8 string>                   Send UTF-8 text via WM_CHAR\n"
        "  screencap <out.png>                  Capture target to PNG (needs MaaFramework.dll)\n"
        "  detach / attach                      Detach or re-attach input session\n"
        "  help / exit\n";
}

int cmd_run(const ParsedArgs& args)
{
    auto config = maaproto::load_config_with_overrides(args.overrides, {}, true);
    ProtoApi proto;
    std::string err;
    if (!proto.load(args.runtime_dir, err)) {
        std::cerr << "Error: " << err << '\n';
        return 1;
    }

    HWND target = maaproto::resolve_target_window(config.target, err);
    if (!target) {
        std::cerr << "Error: " << err << '\n';
        return 1;
    }

    SetConsoleCtrlHandler(console_ctrl_handler, TRUE);
    MaaScreencapApi maa_api;

    MaaProtoSessionHandle session = proto.AttachWindow(target, proto.runtime_dir.c_str(), &config.input);
    if (!session) {
        std::cerr << "AttachWindow failed: " << proto.last_error() << '\n';
        return 1;
    }
    set_active_session(&proto, session);

    struct SessionGuard {
        ProtoApi* api;
        MaaProtoSessionHandle* session;
        ~SessionGuard()
        {
            set_active_session(nullptr, 0);
            if (*session) {
                api->Detach(*session);
                *session = 0;
            }
        }
    } guard {&proto, &session};

    std::cout << std::format(
        "Attached to HWND=0x{:X} (flags={}, capture={}). Type 'help' for commands.\n",
        reinterpret_cast<uintptr_t>(target),
        maaproto::format_flags_hex(config.input.flags),
        maaproto::screencap_method_name(config.screencap_method));

    auto run_line = [&](const std::string& raw_line) -> int {
        // Returns: 0 = ok, 1 = command error, -1 = exit requested
        auto first = raw_line.find_first_not_of(" \t\r\n");
        if (first == std::string::npos)
            return 0;
        std::string line = raw_line.substr(first);
        std::istringstream iss(line);
        std::string verb;
        iss >> verb;
        verb = to_lower_ascii(verb);

        if (verb == "exit" || verb == "quit" || verb == "q")
            return -1;
        if (verb == "help" || verb == "?") {
            print_repl_help();
            return 0;
        }
        if (verb == "status") {
            print_status(proto, session);
            return 0;
        }
        if (verb == "config") {
            std::cout << maaproto::config_to_json(config, true) << '\n';
            return 0;
        }
        if (verb == "detach") {
            if (!session) {
                std::cout << "Already detached.\n";
                return 0;
            }
            const bool ok = proto.Detach(session) != 0;
            session = 0;
            set_active_session(&proto, 0);
            if (!ok) {
                std::cerr << "Detach failed: " << proto.last_error() << '\n';
                return 1;
            }
            std::cout << "Detached.\n";
            return 0;
        }
        if (verb == "attach") {
            if (session) {
                std::cout << "Already attached.\n";
                return 0;
            }
            std::string resolve_err;
            target = maaproto::resolve_target_window(config.target, resolve_err);
            if (!target) {
                std::cerr << "Target resolution failed: " << resolve_err << '\n';
                return 1;
            }
            session = proto.AttachWindow(target, proto.runtime_dir.c_str(), &config.input);
            set_active_session(&proto, session);
            if (!session) {
                std::cerr << "AttachWindow failed: " << proto.last_error() << '\n';
                return 1;
            }
            std::cout << std::format("Attached to HWND=0x{:X}.\n", reinterpret_cast<uintptr_t>(target));
            return 0;
        }
        if (verb == "reload") {
            try {
                auto next = maaproto::load_config_with_overrides(args.overrides, {}, true);
                const bool target_changed = next.target.hwnd != config.target.hwnd
                    || next.target.title != config.target.title
                    || next.target.title_contains != config.target.title_contains
                    || next.target.class_name != config.target.class_name
                    || next.target.process_name != config.target.process_name;
                config = std::move(next);
                if (session) {
                    if (!proto.UpdateConfig(session, &config.input)) {
                        std::cerr << "UpdateConfig failed: " << proto.last_error() << '\n';
                        return 1;
                    }
                }
                std::cout << "Reloaded config (flags=" << maaproto::format_flags_hex(config.input.flags) << ").\n";
                if (target_changed)
                    std::cout << "Note: target selector changed; run 'detach' then 'attach' to switch windows.\n";
                return 0;
            }
            catch (const std::exception& ex) {
                std::cerr << "Reload failed: " << ex.what() << '\n';
                return 1;
            }
        }
        if (verb == "flag") {
            std::string name, val;
            if (!(iss >> name >> val)) {
                std::cerr << "Usage: flag <name> <on|off>\n";
                return 1;
            }
            bool enabled = false;
            if (!parse_bool(val, enabled)) {
                std::cerr << "Invalid boolean: " << val << '\n';
                return 1;
            }
            uint32_t next_flags = config.input.flags;
            if (!maaproto::set_flag_by_name(next_flags, name, enabled)) {
                std::cerr << "Unknown flag name: " << name << '\n';
                return 1;
            }
            config.input.flags = next_flags;
            if (session && !proto.UpdateConfig(session, &config.input)) {
                std::cerr << "UpdateConfig failed: " << proto.last_error() << '\n';
                return 1;
            }
            std::cout << "Updated flags=" << maaproto::format_flags_hex(config.input.flags) << '\n';
            return 0;
        }
        if (verb == "screencap") {
            std::string out_file;
            if (!(iss >> out_file)) {
                std::cerr << "Usage: screencap <output.png>\n";
                return 1;
            }
            std::string cap_err;
            if (!maa_api.load(args.maa_dir, cap_err)) {
                std::cerr << "Screencap unavailable: " << cap_err << '\n';
                return 1;
            }
            int32_t w = 0, h = 0;
            if (!maa_api.capture_to_png(target, config.screencap_method, maaproto::utf8_to_wide(out_file), w, h, cap_err)) {
                std::cerr << "Screencap failed: " << cap_err << '\n';
                return 1;
            }
            std::cout << std::format("Saved {} ({}x{}, {})\n", out_file, w, h, maaproto::screencap_method_name(config.screencap_method));
            return 0;
        }

        if (!session) {
            std::cerr << "Session is detached; run 'attach' first.\n";
            return 1;
        }

        if (verb == "move") {
            int32_t x = 0, y = 0;
            if (!(iss >> x >> y)) {
                std::cerr << "Usage: move <x> <y>\n";
                return 1;
            }
            if (!proto.MoveCursor(session, x, y)) {
                std::cerr << "MoveCursor failed: " << proto.last_error() << '\n';
                return 1;
            }
            return 0;
        }
        if (verb == "click") {
            int32_t x = 0, y = 0, btn = MaaProtoMouseButton_Left, hold = 25;
            if (!(iss >> x >> y)) {
                std::cerr << "Usage: click <x> <y> [left|right|middle|x1|x2] [hold_ms]\n";
                return 1;
            }
            std::string btn_str;
            if (iss >> btn_str) {
                if (!parse_button(btn_str, btn)) {
                    std::cerr << "Unknown button: " << btn_str << '\n';
                    return 1;
                }
                iss >> hold;
            }
            if (!proto.Click(session, x, y, btn, hold)) {
                std::cerr << "Click failed: " << proto.last_error() << '\n';
                return 1;
            }
            return 0;
        }
        if (verb == "swipe") {
            int32_t x1 = 0, y1 = 0, x2 = 0, y2 = 0, dur = 200;
            if (!(iss >> x1 >> y1 >> x2 >> y2)) {
                std::cerr << "Usage: swipe <x1> <y1> <x2> <y2> [duration_ms]\n";
                return 1;
            }
            iss >> dur;
            if (!proto.Swipe(session, x1, y1, x2, y2, dur, MaaProtoMouseButton_Left)) {
                std::cerr << "Swipe failed: " << proto.last_error() << '\n';
                return 1;
            }
            return 0;
        }
        if (verb == "rel") {
            int32_t dx = 0, dy = 0;
            if (!(iss >> dx >> dy)) {
                std::cerr << "Usage: rel <dx> <dy>\n";
                return 1;
            }
            if (!proto.RelativeMove(session, dx, dy)) {
                std::cerr << "RelativeMove failed: " << proto.last_error() << '\n';
                return 1;
            }
            return 0;
        }
        if (verb == "scroll") {
            int32_t dx = 0, dy = 0;
            if (!(iss >> dx >> dy)) {
                std::cerr << "Usage: scroll <dx> <dy>\n";
                return 1;
            }
            if (!proto.Scroll(session, dx, dy)) {
                std::cerr << "Scroll failed: " << proto.last_error() << '\n';
                return 1;
            }
            return 0;
        }
        if (verb == "key") {
            std::string key_tok;
            int32_t hold = 25;
            if (!(iss >> key_tok)) {
                std::cerr << "Usage: key <name|vk> [hold_ms]\n";
                return 1;
            }
            iss >> hold;
            int32_t vk = 0;
            if (!parse_vk_code(key_tok, vk)) {
                std::cerr << "Unknown key: " << key_tok << '\n';
                return 1;
            }
            if (!proto.ClickKey(session, vk, hold)) {
                std::cerr << "ClickKey failed: " << proto.last_error() << '\n';
                return 1;
            }
            return 0;
        }
        if (verb == "text") {
            std::string rest;
            std::getline(iss, rest);
            if (!rest.empty() && rest[0] == ' ')
                rest.erase(0, 1);
            if (rest.empty()) {
                std::cerr << "Usage: text <utf8 string>\n";
                return 1;
            }
            if (!proto.InputText(session, rest.c_str())) {
                std::cerr << "InputText failed: " << proto.last_error() << '\n';
                return 1;
            }
            return 0;
        }

        std::cerr << "Unknown command: " << verb << " (type 'help')\n";
        return 1;
    };

    if (args.batch_cmd.has_value()) {
        std::istringstream parts(*args.batch_cmd);
        std::string segment;
        while (std::getline(parts, segment, ';')) {
            int rc = run_line(segment);
            if (rc == -1)
                break;
            if (rc != 0)
                return rc;
        }
        return 0;
    }

    std::string line;
    while (!g_interrupted.load(std::memory_order_acquire)) {
        std::cout << "> " << std::flush;
        if (!std::getline(std::cin, line))
            break;
        int rc = run_line(line);
        if (rc == -1)
            break;
    }
    return 0;
}

int cmd_screencap(const ParsedArgs& args)
{
    if (!args.output.has_value() || args.output->empty()) {
        std::cerr << "Error: --output <file.png> is required for screencap\n";
        return 1;
    }
    auto config = maaproto::load_config_with_overrides(args.overrides, {}, true);
    std::string err;
    HWND target = maaproto::resolve_target_window(config.target, err);
    if (!target) {
        std::cerr << "Error: " << err << '\n';
        return 1;
    }

    ProtoApi proto;
    MaaProtoSessionHandle session = 0;
    struct DetachGuard {
        ProtoApi* api;
        MaaProtoSessionHandle* s;
        ~DetachGuard()
        {
            if (*s)
                api->Detach(*s);
        }
    } guard {&proto, &session};

    if (!args.no_attach) {
        if (!proto.load(args.runtime_dir, err)) {
            std::cerr << "Error: " << err << " (pass --no-attach to capture without ProtoInput FakeFocus)\n";
            return 1;
        }
        session = proto.AttachWindow(target, proto.runtime_dir.c_str(), &config.input);
        if (!session) {
            std::cerr << "AttachWindow failed: " << proto.last_error() << '\n';
            return 1;
        }
    }

    MaaScreencapApi maa_api;
    if (!maa_api.load(args.maa_dir, err)) {
        std::cerr << "Error: " << err << '\n';
        return 1;
    }

    int32_t w = 0, h = 0;
    if (!maa_api.capture_to_png(target, config.screencap_method, maaproto::utf8_to_wide(*args.output), w, h, err)) {
        std::cerr << "Error: " << err << '\n';
        return 1;
    }
    std::cout << std::format(
        "Saved {} ({}x{}, {}, attached={})\n",
        *args.output, w, h, maaproto::screencap_method_name(config.screencap_method), session != 0);
    return 0;
}

} // namespace

int wmain(int argc, wchar_t** argv)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);

    std::vector<std::string> args;
    args.reserve(static_cast<size_t>(argc));
    for (int i = 0; i < argc; ++i)
        args.push_back(maaproto::wide_to_utf8(argv[i]));

    if (args.size() < 2 || args[1] == "help" || args[1] == "--help" || args[1] == "-h") {
        print_usage();
        return 0;
    }

    try {
        const auto cmd = to_lower_ascii(args[1]);
        const auto parsed = parse_options(args, 2);
        if (cmd == "list")
            return cmd_list(parsed);
        if (cmd == "check")
            return cmd_check(parsed);
        if (cmd == "run")
            return cmd_run(parsed);
        if (cmd == "screencap")
            return cmd_screencap(parsed);
        std::cerr << "Unknown command: " << args[1] << "\n\n";
        print_usage();
        return 1;
    }
    catch (const std::exception& ex) {
        std::cerr << "Error: " << ex.what() << '\n';
        return 1;
    }
}
