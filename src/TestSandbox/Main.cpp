#include <windows.h>
#include <windowsx.h>
#include <shellscalingapi.h>
#include <MaaProtoInput.h>
#include <algorithm>
#include <cstdio>
#include <format>
#include <string>
#include <thread>
#include <vector>

namespace
{
constexpr wchar_t ClassName[] = L"MaaProtoSandboxWnd";
constexpr UINT Snapshot = WM_APP + 10;
constexpr UINT ProbeCursor = WM_APP + 11;

struct Sample
{
    HWND window;
    bool active, focus, foreground, focused, left, a, registrations;
    unsigned appActivations, windowActivations;
    POINT cursor;
    struct MouseEvent
    {
        POINT pos;
        int delta;
        unsigned count;
    } mouse[9];
    unsigned intermediate;
    long long dx, dy;
    USHORT rawFlags, rawKey;
    UINT keys[4];
    wchar_t text[512];
};
Sample state{};
Sample *shared;
HANDLE ready;
bool game, hidden;

bool Registered(HWND hwnd)
{
    UINT count = 0;
    constexpr UINT size = sizeof(RAWINPUTDEVICE);
    if (GetRegisteredRawInputDevices(nullptr, &count, size) != 0 || !count)
        return false;
    std::vector<RAWINPUTDEVICE> devices(count);
    if (GetRegisteredRawInputDevices(devices.data(), &count, size) != count)
        return false;
    bool mouse = false, keyboard = false;
    for (auto &device : devices)
    {
        if (device.hwndTarget != hwnd || device.usUsagePage != 1 || device.dwFlags)
            continue;
        mouse |= device.usUsage == 2;
        keyboard |= device.usUsage == 6;
    }
    return mouse && keyboard;
}

void Poll(HWND hwnd)
{
    state.window = hwnd;
    state.foreground = GetForegroundWindow() == hwnd;
    state.focused = GetFocus() == hwnd;
    state.left = GetAsyncKeyState(VK_LBUTTON) < 0;
    state.a = GetKeyState('A') < 0;
    if (!GetCursorPos(&state.cursor) || !ScreenToClient(hwnd, &state.cursor))
        state.cursor = {-1, -1};
}

void Hide(bool hide)
{
    if (hidden != hide)
        ShowCursor(!hide);
    hidden = hide;
    SetCursor(hide ? nullptr : LoadCursorW(nullptr, IDC_ARROW));
}

void Paint(HWND hwnd)
{
    Poll(hwnd);
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rect;
    GetClientRect(hwnd, &rect);
    HDC buffer = CreateCompatibleDC(dc);
    auto bitmap = CreateCompatibleBitmap(dc, rect.right, rect.bottom);
    auto oldBitmap = SelectObject(buffer, bitmap);
    SetDCBrushColor(buffer, RGB(18, 26, 37));
    FillRect(buffer, &rect, (HBRUSH)GetStockObject(DC_BRUSH));
    SetBkMode(buffer, TRANSPARENT);
    int step = std::clamp<int>(rect.bottom / 21, 15, 36);
    auto font = CreateFontW(-step * 3 / 4, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0,
                            CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
    auto oldFont = SelectObject(buffer, font);
    int y = step / 2;
    auto line = [&](std::wstring text, bool heading = false) {
        SetTextColor(buffer, heading ? RGB(93, 228, 206) : RGB(226, 235, 245));
        TextOutW(buffer, 16, y, text.data(), int(text.size()));
        y += step;
    };
    auto &s = state;
    line(std::format(L"MaaProtoInput    /    F2   Hide game cursor: {}", game ? L"ON" : L"OFF"), true);
    line(std::format(L"WM_ACTIVATE {}    WM_SETFOCUS {}    Foreground {}    Focus {}", s.active, s.focus, s.foreground,
                     s.focused));
    line(std::format(L"Client cursor ({}, {})    Async Left {}    Key A {}", s.cursor.x, s.cursor.y, s.left, s.a));
    line(L"Mouse    /    Wheel positions are in screen coordinates", true);
    const wchar_t *names[]{L"MOUSEMOVE",   L"LBUTTONDOWN", L"LBUTTONUP",  L"RBUTTONDOWN", L"RBUTTONUP",
                           L"MBUTTONDOWN", L"MBUTTONUP",   L"MOUSEWHEEL", L"MOUSEHWHEEL"};
    for (int i = 0; i < 9; ++i)
    {
        auto &m = s.mouse[i];
        line(std::format(L"WM_{:<18}  ({}, {})    count {}  {}", names[i], m.pos.x, m.pos.y, m.count,
                         i >= 7 ? std::format(L"delta {}", m.delta) : L""));
    }
    line(L"Raw Input    /    Keyboard", true);
    line(std::format(L"Relative ({}, {})    Button flags 0x{:04X}    Raw VK 0x{:02X}", s.dx, s.dy, s.rawFlags,
                     s.rawKey));
    line(std::format(L"WM_KEYDOWN 0x{:02X}    WM_KEYUP 0x{:02X}", s.keys[0], s.keys[1]));
    line(std::format(L"WM_SYSKEYDOWN 0x{:02X}    WM_SYSKEYUP 0x{:02X}", s.keys[2], s.keys[3]));
    line(std::format(L"WM_CHAR   {}", s.text), true);
    BitBlt(dc, 0, 0, rect.right, rect.bottom, buffer, 0, 0, SRCCOPY);
    SelectObject(buffer, oldFont);
    SelectObject(buffer, oldBitmap);
    DeleteObject(font);
    DeleteObject(bitmap);
    DeleteDC(buffer);
    EndPaint(hwnd, &ps);
}

LRESULT CALLBACK Procedure(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case Snapshot:
        if (shared)
        {
            Poll(h);
            state.registrations = Registered(h);
            *shared = state;
            if (wp)
            {
                auto active = state.active, focus = state.focus;
                state = {};
                state.active = active;
                state.focus = focus;
            }
            SetEvent(ready);
        }
        return 0;
    case ProbeCursor:
        if (shared)
        {
            ShowCursor(FALSE);
            SetCursor(nullptr);
            return SendMessageW(h, WM_SETCURSOR, (WPARAM)h, MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
        }
        return 0;
    case WM_ACTIVATEAPP:
        if (wp)
            ++state.appActivations;
        break;
    case WM_ACTIVATE:
        state.active = LOWORD(wp) != WA_INACTIVE;
        if (state.active)
            ++state.windowActivations;
        if (game)
            Hide(state.active);
        break;
    case WM_SETCURSOR:
        if (game && LOWORD(lp) == HTCLIENT)
        {
            Hide(true);
            return TRUE;
        }
        if (hidden)
            Hide(false);
        break;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        state.focus = msg == WM_SETFOCUS;
        break;
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL: {
        int i = msg == WM_MOUSEHWHEEL  ? 8
                : msg == WM_MOUSEWHEEL ? 7
                : msg == WM_MOUSEMOVE  ? 0
                                       : 1 + (msg - WM_LBUTTONDOWN) / 3 * 2 + (msg - WM_LBUTTONDOWN) % 3;
        auto &m = state.mouse[i];
        m.pos = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        m.delta = i >= 7 ? GET_WHEEL_DELTA_WPARAM(wp) : 0;
        ++m.count;
        if (!i && state.mouse[1].count && !state.mouse[2].count && m.pos.x > 100 && m.pos.x < 300 && m.pos.y > 100 &&
            m.pos.y < 250)
            ++state.intermediate;
        return 0;
    }
    case WM_INPUT: {
        RAWINPUT input{};
        UINT size = sizeof(input);
        if (GetRawInputData((HRAWINPUT)lp, RID_INPUT, &input, &size, sizeof(RAWINPUTHEADER)) != UINT(-1))
        {
            if (input.header.dwType == RIM_TYPEMOUSE)
            {
                auto &m = input.data.mouse;
                if (!(m.usFlags & MOUSE_MOVE_ABSOLUTE))
                {
                    state.dx += m.lLastX;
                    state.dy += m.lLastY;
                }
                state.rawFlags |= m.usButtonFlags;
            }
            else if (input.header.dwType == RIM_TYPEKEYBOARD)
                state.rawKey = input.data.keyboard.VKey;
        }
        break;
    }
    case WM_KEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYDOWN:
    case WM_SYSKEYUP:
        state.keys[(msg >= WM_SYSKEYDOWN ? 2 : 0) + (msg & 1)] = UINT(wp);
        if (msg == WM_KEYDOWN && wp == VK_F2 && !(lp & (1LL << 30)))
        {
            game = !game;
            Hide(game);
        }
        if (wp == VK_MENU)
            return 0;
        break;
    case WM_CHAR: {
        size_t n = wcslen(state.text);
        if (n + 1 < std::size(state.text))
            state.text[n] = wchar_t(wp);
        return 0;
    }
    case WM_TIMER:
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    case WM_PAINT:
        Paint(h);
        return 0;
    case WM_DESTROY:
        if (hidden)
            Hide(false);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

int Sandbox()
{
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.hInstance = instance;
    wc.lpfnWndProc = Procedure;
    wc.lpszClassName = ClassName;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassW(&wc))
        return 1;
    RECT r{0, 0, 800, 600};
    AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, GetDpiForSystem());
    HWND h = CreateWindowW(ClassName, L"MaaProtoInput TestSandbox", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                           r.right - r.left, r.bottom - r.top, nullptr, nullptr, instance, nullptr);
    if (!h)
        return 1;
    RECT client;
    GetClientRect(h, &client);
    SetWindowPos(h, nullptr, 0, 0, r.right - r.left + 800 - client.right, r.bottom - r.top + 600 - client.bottom,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    RAWINPUTDEVICE devices[]{{1, 2, 0, h}, {1, 6, 0, h}};
    if (!RegisterRawInputDevices(devices, 2, sizeof(RAWINPUTDEVICE)))
        return 1;
    game = shared != nullptr;
    SetTimer(h, 1, 50, nullptr);
    ShowWindow(h, shared ? SW_SHOWNOACTIVATE : SW_SHOW);
    if (shared)
    {
        shared->window = h;
        SetEvent(ready);
    }
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0)
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}

struct Test
{
    HWND target{}, dummy{};
    PROCESS_INFORMATION child{};
    HANDLE mapping{};
    MaaProtoSessionHandle session{};
    bool passed = true;

    ~Test()
    {
        if (session)
            MaaProtoInput_Detach(session);
        if (target)
            PostMessageW(target, WM_CLOSE, 0, 0);
        if (child.hProcess)
        {
            if (WaitForSingleObject(child.hProcess, 500) == WAIT_TIMEOUT)
                TerminateProcess(child.hProcess, 1);
            CloseHandle(child.hProcess);
            CloseHandle(child.hThread);
        }
        if (dummy)
            DestroyWindow(dummy);
        if (shared)
            UnmapViewOfFile(shared);
        if (mapping)
            CloseHandle(mapping);
        if (ready)
            CloseHandle(ready);
    }

    bool Check(bool ok, const char *label)
    {
        printf("[%s] %s\n", ok ? "PASS" : "FAIL", label);
        passed &= ok;
        return ok;
    }

    bool Start()
    {
        // Keep the controller outside the hooked process so its OS queries remain independent.
        dummy = CreateWindowW(L"STATIC", L"MaaProtoInput self-test / controller", WS_OVERLAPPEDWINDOW, 30,
                              30, 360, 110, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!dummy)
            return false;
        ShowWindow(dummy, SW_SHOWNOACTIVATE);
        SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
        mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, &sa, PAGE_READWRITE, 0, sizeof(Sample), nullptr);
        ready = CreateEventW(&sa, FALSE, FALSE, nullptr);
        if (!mapping || !ready)
            return false;
        shared = (Sample *)MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Sample));
        if (!shared)
            return false;
        wchar_t path[32768];
        if (!GetModuleFileNameW(nullptr, path, std::size(path)))
            return false;
        auto cmd = std::format(L"\"{}\" --target {} {}", path, uintptr_t(mapping), uintptr_t(ready));
        STARTUPINFOW si{sizeof(si)};
        if (!CreateProcessW(path, cmd.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &child))
            return false;
        if (WaitForSingleObject(ready, 2000) != WAIT_OBJECT_0)
            return false;
        target = shared->window;
        if (GetForegroundWindow() == target)
            SetForegroundWindow(dummy);
        return target && IsWindow(target) && GetForegroundWindow() != target;
    }

    // A posted barrier runs after earlier queued messages, including unsigned probes.
    void Read(bool reset = false)
    {
        if (!PostMessageW(target, Snapshot, reset, 0) || WaitForSingleObject(ready, 500) != WAIT_OBJECT_0)
            throw "sandbox message barrier";
    }

    template <class Predicate> bool Await(Predicate predicate)
    {
        auto until = GetTickCount64() + 300;
        do
        {
            Read();
            if (predicate(*shared))
                return true;
            Sleep(5);
        } while (GetTickCount64() < until);
        return false;
    }

    bool Attach()
    {
        session = MaaProtoInput_AttachWindow(target, nullptr, nullptr);
        if (!session)
            printf("Attach: %s\n", MaaProtoInput_GetLastError());
        return Check(session != 0, "AttachWindow");
    }

    bool Detach()
    {
        if (!Check(MaaProtoInput_Detach(session), "Detach"))
            return false;
        session = 0;
        return true;
    }

    static bool At(const Sample::MouseEvent &e, int x, int y)
    {
        return e.count && e.pos.x == x && e.pos.y == y;
    }

    bool Run()
    {
        if (!Check(MaaProtoInput_GetAbiVersion() == MAAPROTO_INPUT_ABI_VERSION, "loader ABI version"))
            return false;
        if (!Check(Start(), "background sandbox ready"))
            return false;
        Read(true); // Exclude window creation events from the activation counts.
        if (!Attach())
            return false;
        MaaProtoStatus status{sizeof(status)};
        Check(MaaProtoInput_GetStatus(session, &status) && status.connected == 1 && status.session_active == 1 &&
                  status.raw_input_mouse_subscribed == 1 && status.raw_input_keyboard_subscribed == 1,
              "active session and both Raw Input subscriptions");
        Read();
        Check(shared->appActivations && !shared->windowActivations,
              "initial app notification without activating the window");
        const bool realForeground = GetForegroundWindow() == target;
        const bool controllerFocus = GetFocus() == target;
        if (!Check(shared->foreground && shared->focused && !realForeground && !controllerFocus,
                   "virtual foreground and focus while target remains in background"))
            printf("target foreground=%d focus=%d, external foreground=%d controller thread focus=%d\n",
                   shared->foreground, shared->focused, realForeground, controllerFocus);
        CURSORINFO cursorBefore{sizeof(cursorBefore)};
        bool hadCursorInfo = GetCursorInfo(&cursorBefore) != FALSE;
        bool wasShowing = hadCursorInfo && ((cursorBefore.flags & CURSOR_SHOWING) != 0);
        LRESULT result = SendMessageW(target, ProbeCursor, 0, 0);
        CURSORINFO cursorAfter{sizeof(cursorAfter)};
        bool afterOk = GetCursorInfo(&cursorAfter) != FALSE;
        bool stillShowing = !wasShowing || ((cursorAfter.flags & CURSOR_SHOWING) != 0 && cursorAfter.hCursor != nullptr);
        Check(result == TRUE && afterOk && stillShowing,
              "ShowCursor / SetCursor protection and WM_SETCURSOR");
        Read(true);
        Check(MaaProtoInput_Click(session, 320, 240, MaaProtoMouseButton_Left, 20) && Await([](auto &s) {
                  constexpr int both = RI_MOUSE_LEFT_BUTTON_DOWN | RI_MOUSE_LEFT_BUTTON_UP;
                  return At(s.mouse[1], 320, 240) && At(s.mouse[2], 320, 240) && (s.rawFlags & both) == both &&
                         s.cursor.x == 320 && s.cursor.y == 240;
              }),
              "left click (320,240), raw down/up and virtual cursor");
        Read(true);
        Check(MaaProtoInput_Swipe(session, 100, 100, 300, 250, 80, MaaProtoMouseButton_Left) && Await([](auto &s) {
                  return At(s.mouse[1], 100, 100) && s.intermediate >= 2 && At(s.mouse[2], 300, 250);
              }),
              "swipe endpoints and intermediate moves");
        Read(true);
        POINT screen = shared->cursor;
        Check(ClientToScreen(target, &screen) && MaaProtoInput_Scroll(session, 120, -240) && Await([screen](auto &s) {
                  return At(s.mouse[7], screen.x, screen.y) && s.mouse[7].delta == -240 &&
                         At(s.mouse[8], screen.x, screen.y) && s.mouse[8].delta == 120;
              }),
              "wheel deltas and screen coordinates");
        Read(true);
        Check(MaaProtoInput_RelativeMove(session, 45, -30) && Await([](auto &s) { return s.dx == 45 && s.dy == -30; }),
              "raw relative motion (+45,-30)");
        Read(true);
        Check(MaaProtoInput_KeyDown(session, 'A') && Await([](auto &s) { return s.keys[0] == 'A' && s.a; }),
              "A down and held");
        Check(MaaProtoInput_KeyUp(session, 'A') && Await([](auto &s) { return s.keys[1] == 'A' && !s.a; }),
              "A up and released");
        Check(MaaProtoInput_KeyDown(session, VK_MENU) && Await([](auto &s) { return s.keys[2] == VK_MENU; }),
              "Alt system key down");
        Check(MaaProtoInput_KeyUp(session, VK_MENU) && Await([](auto &s) { return s.keys[3] == VK_MENU; }),
              "Alt system key up");
        Read(true);
        Check(MaaProtoInput_InputText(session, "Hello中文123!") &&
                  Await([](auto &s) { return wcscmp(s.text, L"Hello中文123!") == 0; }),
              "UTF-8 to WM_CHAR");
        Read(true);
        bool posted = PostMessageW(target, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(10, 10)) &&
                      PostMessageW(target, WM_CHAR, L'Z', 1);
        Read(true);
        Check(posted && !shared->mouse[1].count && !shared->text[0], "unsigned mouse and character messages blocked");
        if (!Detach())
            return false;
        Check(PostMessageW(target, WM_CHAR, L'Z', 1) && Await([](auto &s) { return wcscmp(s.text, L"Z") == 0; }),
              "unsigned WM_CHAR delivered after detach");
        Check(shared->registrations, "original foreground Raw Input registrations restored");
        if (!Attach())
            return false;
        Read(true);
        Check(MaaProtoInput_Click(session, 400, 300, MaaProtoMouseButton_Right, 20) &&
                  Await([](auto &s) { return At(s.mouse[3], 400, 300) && At(s.mouse[4], 400, 300); }),
              "right click (400,300) after re-attach");
        Check(GetForegroundWindow() != target, "re-attach leaves target in background");
        Read(true);
        MaaProtoConfig config{};
        MaaProtoInput_GetDefaultConfig(&config);
        config.flags |= MaaProtoFlag_FocusMessageLoop;
        Check(MaaProtoInput_UpdateConfig(session, &config) &&
                  Await([](const auto &s) { return s.appActivations >= 2; }) &&
                  !shared->windowActivations && shared->foreground && shared->focused && GetForegroundWindow() != target,
              "periodic focus notifications leave target in background");
        return Detach() && passed;
    }
};
} // namespace

int wmain(int argc, wchar_t **argv)
{
    if (!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2))
        SetProcessDpiAwareness(PROCESS_PER_MONITOR_DPI_AWARE);
    if (argc == 1)
        return Sandbox();
    if (argc == 4 && !wcscmp(argv[1], L"--target"))
    {
        auto mapping = (HANDLE)wcstoull(argv[2], nullptr, 10);
        ready = (HANDLE)wcstoull(argv[3], nullptr, 10);
        shared = (Sample *)MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Sample));
        if (!shared || !ready)
            return 1;
        std::thread([] {
            Sleep(10000);
            TerminateProcess(GetCurrentProcess(), 1);
        }).detach();
        return Sandbox();
    }
    if (argc != 2 || wcscmp(argv[1], L"--self-test"))
        return 1;
    setvbuf(stdout, nullptr, _IONBF, 0);
    std::thread([] {
        Sleep(8000);
        puts("[FAIL] self-test watchdog");
        TerminateProcess(GetCurrentProcess(), 1);
    }).detach();
    try
    {
        Test test;
        return test.Run() ? 0 : 1;
    }
    catch (const char *reason)
    {
        printf("[FAIL] %s\n", reason);
        return 1;
    }
}
