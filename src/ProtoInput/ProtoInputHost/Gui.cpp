#include "Gui.h"
#include <MaaProtoInput.h>
#include <imgui.h>
#include <algorithm>
#include <deque>
#include <format>
#include <string>
#include <vector>

namespace ProtoHost
{
namespace
{
using namespace ImGui;
struct Window
{
    HWND hwnd;
    std::string title, details;
};
std::vector<Window> windows;
HWND selected;
MaaProtoSessionHandle session;
MaaProtoConfig config;
MaaProtoStatus status;
std::deque<std::string> history;
std::string error;
double nextPoll, nextPan;
int pan;
bool scrollLog;

void Record(std::string what, bool ok = true)
{
    const char *detail = ok ? nullptr : MaaProtoInput_GetLastError();
    error = ok ? "" : (detail && *detail ? detail : "Operation failed");
    SYSTEMTIME t;
    GetLocalTime(&t);
    history.push_back(
        std::format("{:02}:{:02}:{:02}  {}{}", t.wHour, t.wMinute, t.wSecond, what, ok ? "" : " failed: " + error));
    if (history.size() > 250)
        history.pop_front();
    scrollLog = true;
}

std::string Utf8(const wchar_t *str)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, str, -1, nullptr, 0, nullptr, nullptr);
    std::string result(n, '\0');
    if (n)
    {
        WideCharToMultiByte(CP_UTF8, 0, str, -1, result.data(), n, nullptr, nullptr);
        result.pop_back();
    }
    return result;
}

void Refresh(HWND host)
{
    windows.clear();
    EnumWindows(
        [](HWND h, LPARAM skip) -> BOOL {
            if (!IsWindowVisible(h) || h == reinterpret_cast<HWND>(skip))
                return TRUE;
            wchar_t name[512]{}, cls[256]{};
            DWORD pid{};
            RECT r{};
            GetWindowTextW(h, name, 512);
            GetClassNameW(h, cls, 256);
            GetWindowThreadProcessId(h, &pid);
            GetClientRect(h, &r);
            windows.push_back(
                {h, *name ? Utf8(name) : "(untitled)",
                 std::format("{}  /  PID {}\n0x{:X}  /  {} x {}", Utf8(cls), pid, uintptr_t(h), r.right, r.bottom)});
            return TRUE;
        },
        reinterpret_cast<LPARAM>(host));
    if (std::none_of(windows.begin(), windows.end(), [](auto &w) { return selected == w.hwnd; }))
        selected = nullptr;
}

void Heading(const char *text)
{
    TextColored({.36f, .86f, .81f, 1}, "%s", text);
    Separator();
}

void Selector(HWND host)
{
    static ImGuiTextFilter filter;
    static double pickAt;
    static bool held;
    bool f8 = (GetAsyncKeyState(VK_F8) & 0x8000) != 0;
    bool picked = false;
    Heading("01   Target window");
    if (session)
    {
        bool live = status.connected && status.session_active;
        TextColored(live ? ImVec4(.4f, .9f, .6f, 1) : ImVec4(1, .7f, .3f, 1), live ? "Connected" : "No live status");
        SameLine();
        if (Button("Detach"))
            Disconnect();
    }
    else
    {
        TextDisabled("Detached");
        SameLine();
        if (Button("Attach"))
        {
            if (selected && IsWindow(selected))
            {
                session = MaaProtoInput_AttachWindow(selected, nullptr, &config);
                Record(std::format("Attach 0x{:X}", uintptr_t(selected)), session != 0);
                nextPoll = 0;
            }
            else
                error = "Select a valid window first.";
        }
    }
    if (!error.empty())
        TextWrapped("%s", error.c_str());
    if (Button("Refresh"))
        Refresh(host);
    SameLine();
    filter.Draw("##Search", -1);
    if (IsItemHovered())
        SetTooltip("Filter by title, class, PID or HWND");
    if (Button("Pick under cursor  /  F8 or 2s delay"))
        pickAt = GetTime() + 2;
    if (pickAt)
        Text("Picking in %.1f s", pickAt - GetTime());
    if ((f8 && !held) || (pickAt && GetTime() >= pickAt))
    {
        pickAt = 0;
        POINT pt{};
        GetCursorPos(&pt);
        selected = GetAncestor(WindowFromPoint(pt), GA_ROOT);
        Refresh(host);
        filter.Clear();
        picked = true;
    }
    held = f8;
    TextDisabled("Selected  0x%llX", (unsigned long long)selected);
    BeginChild("Windows");
    for (auto &w : windows)
    {
        if (!filter.PassFilter((w.title + " " + w.details).c_str()))
            continue;
        PushID(w.hwnd);
        auto pos = GetCursorPos();
        float height = GetTextLineHeightWithSpacing() * 3;
        if (Selectable("##row", selected == w.hwnd, 0, {0, height}))
            selected = w.hwnd;
        if (picked && selected == w.hwnd)
            SetScrollHereY();
        if (IsItemHovered())
            SetTooltip("%s\n%s", w.title.c_str(), w.details.c_str());
        SetCursorPos(pos);
        TextUnformatted(w.title.c_str());
        TextDisabled("%s", w.details.c_str());
        Separator();
        PopID();
    }
    EndChild();
}

void Telemetry()
{
    Heading("02   Live telemetry");
    if (session && GetTime() >= nextPoll)
    {
        nextPoll = GetTime() + .1;
        MaaProtoStatus current{sizeof(MaaProtoStatus)};
        if (MaaProtoInput_GetStatus(session, &current))
            status = current;
        else
        {
            if (status.connected)
                Record("GetStatus", false);
            status = {};
        }
    }
    auto &s = status;
    Text("PID %u   HWND 0x%llX", s.target_pid, s.target_hwnd);
    Text("Logical    %d x %d", s.client_width, s.client_height);
    Text("Physical   %d x %d", s.physical_width, s.physical_height);
    Text("Cursor  (%d, %d)   Buttons 0x%X", s.virtual_mouse_x, s.virtual_mouse_y, s.pressed_mouse_buttons_mask);
    Text("Raw mouse: %s   Keyboard: %s", s.raw_input_mouse_subscribed ? "yes" : "no",
         s.raw_input_keyboard_subscribed ? "yes" : "no");
    Text("Synthesized events   %llu", s.synthesized_events_count);
    Spacing();
    Heading("Session configuration");
    const struct
    {
        const char *name;
        unsigned bit;
    } flags[] = {{"SendRawInput", MaaProtoFlag_SendRawInput},
                 {"SendWindowMessages", MaaProtoFlag_SendWindowMessages},
                 {"SendPointerMessages", MaaProtoFlag_SendPointerMessages},
                 {"MessageSubWindows", MaaProtoFlag_MessageSubWindows},
                 {"FakeFocus", MaaProtoFlag_FakeFocus},
                 {"FocusMessageLoop", MaaProtoFlag_FocusMessageLoop},
                 {"ProtectDesktopCursor", MaaProtoFlag_ProtectDesktopCursor},
                 {"BlockExternalInput", MaaProtoFlag_BlockExternalInput},
                 {"FakeClipCursor", MaaProtoFlag_FakeClipCursor},
                 {"AutoDpiScale", MaaProtoFlag_AutoDpiScale},
                 {"BlockClientMouseActivate", MaaProtoFlag_BlockClientMouseActivate}};
    for (auto &flag : flags)
        CheckboxFlags(flag.name, &config.flags, flag.bit);
    InputInt("Interval ms", &config.focus_loop_interval_ms, 0);
    config.focus_loop_interval_ms = std::max(1, config.focus_loop_interval_ms);
    InputInt("Input width", &config.input_width, 0);
    InputInt("Input height", &config.input_height, 0);
    TextDisabled("0 x 0 uses physical client size");
    if (Button("Apply Config"))
    {
        if (session)
            Record("Apply Config", MaaProtoInput_UpdateConfig(session, &config));
        else
            error = "Attach first. Attach uses the current settings.";
    }
    SameLine();
    if (Button("Reset Defaults"))
        MaaProtoInput_GetDefaultConfig(&config);
}

void Actions()
{
    static int xy[]{320, 240}, end[]{500, 360}, wheel[]{0, 120}, delta[]{15, 0};
    static int hold = 25, duration = 250, contact, key, custom = 'A';
    static char text[1024] = "Hello 中文测试 123!";
    auto action = [](const char *label, auto fn) {
        if (Button(label))
        {
            if (session)
                Record(label, fn() != 0);
            else
                error = "Attach a window to send actions.";
        }
    };
    Heading("03   Controller actions");
    BeginChild("Controls", {0, -GetFrameHeightWithSpacing() * 5}, false);
    PushItemWidth(GetContentRegionAvail().x * .62f);
    InputInt2("Target X/Y", xy);
    Combo("Contact", &contact,
          "0: Left\0"
          "1: Right\0"
          "2: Middle\0"
          "3: X1\0"
          "4: X2\0");
    InputInt("Hold ms", &hold, 0);
    hold = std::clamp(hold, 0, 2000);
    action("Click", [] { return MaaProtoInput_Click(session, xy[0], xy[1], contact, hold); });
    SameLine();
    action("MoveCursor", [] { return MaaProtoInput_MoveCursor(session, xy[0], xy[1]); });
    action("TouchDown", [] { return MaaProtoInput_TouchDown(session, contact, xy[0], xy[1], 1); });
    SameLine();
    action("TouchMove", [] { return MaaProtoInput_TouchMove(session, contact, xy[0], xy[1], 1); });
    SameLine();
    action("TouchUp", [] { return MaaProtoInput_TouchUp(session, contact); });
    Heading("Swipe from target");
    InputInt2("End X/Y", end);
    InputInt("Duration ms", &duration, 0);
    duration = std::clamp(duration, 1, 5000);
    action("Swipe", [] { return MaaProtoInput_Swipe(session, xy[0], xy[1], end[0], end[1], duration, contact); });
    Heading("Scroll");
    InputInt2("Wheel dx/dy", wheel);
    action("Scroll", [] { return MaaProtoInput_Scroll(session, wheel[0], wheel[1]); });
    action("Wheel Up +120", [] { return MaaProtoInput_Scroll(session, 0, 120); });
    SameLine();
    action("Wheel Down -120", [] { return MaaProtoInput_Scroll(session, 0, -120); });
    action("HWheel Left -120", [] { return MaaProtoInput_Scroll(session, -120, 0); });
    SameLine();
    action("HWheel Right +120", [] { return MaaProtoInput_Scroll(session, 120, 0); });
    Heading("3D relative move");
    InputInt2("Pan dx/dy", delta);
    action("RelativeMove", [] { return MaaProtoInput_RelativeMove(session, delta[0], delta[1]); });
    SameLine();
    if (Button("Pan 10 x (15, 0)") && session)
        pan = 10;
    if (pan && GetTime() >= nextPan)
    {
        nextPan = GetTime() + .025;
        if (!MaaProtoInput_RelativeMove(session, 15, 0))
        {
            Record("Pan", false);
            pan = 0;
        }
        else if (!--pan)
            Record("Pan 10 x (15, 0)");
    }
    Heading("Keyboard and text");
    static const int keys[]{'W',     'A',      'S',        'D',   VK_SPACE, VK_RETURN, VK_ESCAPE, VK_TAB,
                            VK_MENU, VK_SHIFT, VK_CONTROL, VK_F1, VK_F2,    VK_F3,     VK_F4,     VK_F5,
                            VK_F6,   VK_F7,    VK_F8,      VK_F9, VK_F10,   VK_F11,    VK_F12,    0};
    Combo("Virtual key", &key,
          "W\0A\0S\0D\0Space\0Return\0Escape\0Tab\0Menu "
          "(Alt)\0Shift\0Control\0F1\0F2\0F3\0F4\0F5\0F6\0F7\0F8\0F9\0F10\0F11\0F12\0Custom\0");
    if (!keys[key])
        InputInt("VK hex", &custom, 0, 0, ImGuiInputTextFlags_CharsHexadecimal);
    int vk = keys[key] ? keys[key] : custom;
    action("ClickKey", [vk] { return MaaProtoInput_ClickKey(session, vk, hold); });
    SameLine();
    action("KeyDown", [vk] { return MaaProtoInput_KeyDown(session, vk); });
    SameLine();
    action("KeyUp", [vk] { return MaaProtoInput_KeyUp(session, vk); });
    InputText("##UTF8", text, sizeof(text));
    SameLine();
    action("InputText", [] { return MaaProtoInput_InputText(session, text); });
    PopItemWidth();
    EndChild();
    Separator();
    if (Button("Clear Log"))
        history.clear();
    SameLine();
    TextDisabled("Action log");
    BeginChild("Log");
    for (auto &line : history)
        TextWrapped("%s", line.c_str());
    if (scrollLog)
        SetScrollHereY(1);
    scrollLog = false;
    EndChild();
}
} // namespace

void Disconnect()
{
    if (session)
    {
        bool ok = MaaProtoInput_Detach(session);
        Record("Detach", ok);
        pan = 0;
        if (ok)
        {
            session = 0;
            status = {};
        }
    }
}

void Render(HWND host)
{
    static bool initialized;
    if (!initialized)
    {
        MaaProtoInput_GetDefaultConfig(&config);
        Refresh(host);
        initialized = true;
    }
    SetNextWindowPos({0, 0});
    SetNextWindowSize(GetIO().DisplaySize);
    Begin("MaaProtoInput", nullptr,
          ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
              ImGuiWindowFlags_HorizontalScrollbar);
    float unit = GetFontSize();
    float width = std::max(64 * unit, GetContentRegionAvail().x - 2 * GetStyle().ItemSpacing.x);
    float height = std::max(19 * unit, GetContentRegionAvail().y);
    BeginChild("Target", {width * .31f, height}, true);
    Selector(host);
    EndChild();
    SameLine();
    BeginChild("Session", {width * .31f, height}, true);
    Telemetry();
    EndChild();
    SameLine();
    BeginChild("Actions", {width * .38f, height}, true);
    Actions();
    EndChild();
    End();
}
} // namespace ProtoHost
