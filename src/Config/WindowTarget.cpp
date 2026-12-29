#include "WindowTarget.h"

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <format>

namespace maaproto {
namespace {

std::wstring to_lower_copy(std::wstring_view text)
{
    std::wstring out(text);
    for (auto& ch : out)
        ch = static_cast<wchar_t>(std::towlower(ch));
    return out;
}

bool iequals(std::wstring_view a, std::wstring_view b) noexcept
{
    return a.size() == b.size() && _wcsnicmp(a.data(), b.data(), a.size()) == 0;
}

bool icontains(std::wstring_view haystack, std::wstring_view needle)
{
    if (needle.empty())
        return true;
    auto h = to_lower_copy(haystack);
    auto n = to_lower_copy(needle);
    return h.find(n) != std::wstring::npos;
}

bool matches_process_name(std::wstring_view actual, std::wstring_view expected) noexcept
{
    if (expected.empty())
        return true;
    if (iequals(actual, expected))
        return true;
    // Also allow omitting ".exe" (e.g. "Arknights" matches "Arknights.exe").
    if (actual.size() == expected.size() + 4 && iequals(actual.substr(actual.size() - 4), L".exe")
        && iequals(actual.substr(0, expected.size()), expected)) {
        return true;
    }
    return false;
}

void query_process_metadata(DWORD pid, std::wstring& process_name, std::string& arch, bool& accessible)
{
    SYSTEM_INFO sys_info {};
    GetNativeSystemInfo(&sys_info);

    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc) {
        accessible = false;
        return;
    }

    wchar_t path_buf[32768];
    DWORD path_len = static_cast<DWORD>(std::size(path_buf));
    if (QueryFullProcessImageNameW(proc, 0, path_buf, &path_len) && path_len > 0) {
        process_name = std::filesystem::path(std::wstring_view(path_buf, path_len)).filename().wstring();
    }

    BOOL is_wow64 = FALSE;
    if (IsWow64Process(proc, &is_wow64)) {
        const bool is32 = (is_wow64 != FALSE) || (sys_info.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_INTEL);
        arch = is32 ? "x86" : "x64";
    }

    // Non-intrusive check: if OpenProcessToken(TOKEN_QUERY) fails with ACCESS_DENIED,
    // the target process runs at a higher integrity level or is protected.
    HANDLE token = nullptr;
    if (OpenProcessToken(proc, TOKEN_QUERY, &token)) {
        accessible = true;
        CloseHandle(token);
    }
    else {
        accessible = (GetLastError() != ERROR_ACCESS_DENIED);
    }

    CloseHandle(proc);
}

struct EnumContext
{
    bool include_untitled = false;
    std::vector<WindowInfo> windows;
};

BOOL CALLBACK enum_proc(HWND hwnd, LPARAM lparam)
{
    auto* ctx = reinterpret_cast<EnumContext*>(lparam);
    if (!IsWindowVisible(hwnd))
        return TRUE;

    // Use InternalGetWindowText instead of GetWindowTextW/GetWindowTextLengthW:
    // GetWindowText sends a synchronous WM_GETTEXT to windows owned by the current process,
    // which deadlocks if the host UI thread is blocked in MaaControllerWait().
    wchar_t title_buf[4096] {};
    const int title_len = InternalGetWindowText(hwnd, title_buf, static_cast<int>(std::size(title_buf)));
    if (!ctx->include_untitled && title_len <= 0)
        return TRUE;

    WindowInfo info;
    info.hwnd = hwnd;
    if (title_len > 0)
        info.title.assign(title_buf, static_cast<size_t>(title_len));

    wchar_t class_buf[256] {};
    const int class_len = GetClassNameW(hwnd, class_buf, static_cast<int>(std::size(class_buf)));
    if (class_len > 0)
        info.class_name.assign(class_buf, static_cast<size_t>(class_len));

    GetWindowThreadProcessId(hwnd, &info.pid);
    RECT rc {};
    if (GetClientRect(hwnd, &rc)) {
        info.client_width = rc.right - rc.left;
        info.client_height = rc.bottom - rc.top;
    }
    info.iconic = IsIconic(hwnd) != FALSE;

    if (info.pid != 0)
        query_process_metadata(info.pid, info.process_name, info.arch, info.accessible);

    ctx->windows.push_back(std::move(info));
    return TRUE;
}

} // namespace

bool is_current_process_elevated() noexcept
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return false;
    TOKEN_ELEVATION elevation {};
    DWORD size = 0;
    const BOOL ok = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size);
    CloseHandle(token);
    return ok != FALSE && elevation.TokenIsElevated != 0;
}

std::vector<WindowInfo> enumerate_windows(bool include_untitled)
{
    EnumContext ctx;
    ctx.include_untitled = include_untitled;
    EnumWindows(enum_proc, reinterpret_cast<LPARAM>(&ctx));
    return ctx.windows;
}

HWND resolve_target_window(const TargetConfig& target, std::string& error_out)
{
    error_out.clear();
    if (target.hwnd) {
        if (!IsWindow(target.hwnd)) {
            error_out = std::format("Configured hwnd 0x{:X} is not a valid window", reinterpret_cast<uintptr_t>(target.hwnd));
            return nullptr;
        }
        return target.hwnd;
    }

    if (!target.has_matcher()) {
        error_out = "No target hwnd or window/process matcher configured";
        return nullptr;
    }

    // Include untitled windows only when no title filter was requested (e.g. matching purely by class_name/process_name).
    const bool need_title = !target.title.empty() || !target.title_contains.empty();
    auto windows = enumerate_windows(!need_title);

    std::vector<WindowInfo> matches;
    for (auto& w : windows) {
        if (!w.iconic && w.client_width <= 0 && w.client_height <= 0)
            continue;
        if (!target.class_name.empty() && !iequals(w.class_name, target.class_name))
            continue;
        if (!target.title.empty() && w.title != target.title)
            continue;
        if (!target.title_contains.empty() && !icontains(w.title, target.title_contains))
            continue;
        if (!target.process_name.empty() && !matches_process_name(w.process_name, target.process_name))
            continue;
        matches.push_back(std::move(w));
    }

    if (matches.empty()) {
        error_out = "No visible window matched target selector";
        return nullptr;
    }
    if (matches.size() > 1) {
        error_out = std::format(
            "Multiple windows ({}) matched target selector (first two: 0x{:X} \"{}\", 0x{:X} \"{}\"); refine target or specify hwnd",
            matches.size(),
            reinterpret_cast<uintptr_t>(matches[0].hwnd),
            wide_to_utf8(matches[0].title),
            reinterpret_cast<uintptr_t>(matches[1].hwnd),
            wide_to_utf8(matches[1].title));
        return nullptr;
    }
    return matches.front().hwnd;
}

} // namespace maaproto
