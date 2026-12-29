#include <MaaFramework/MaaAPI.h>
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <string>

namespace {
constexpr wchar_t windowClass[] = L"MaaProtoInput.Smoke";
constexpr UINT kMsgResize = WM_APP + 1;

LRESULT CALLBACK procedure(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    static int clicks = 0;
    if (msg == kMsgResize) {
        SetWindowPos(hwnd, nullptr, 0, 0, static_cast<int>(wp), static_cast<int>(lp),
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    if (msg == WM_LBUTTONUP) {
        RECT rc {};
        GetClientRect(hwnd, &rc);
        const int x = static_cast<short>(LOWORD(lp));
        const int y = static_cast<short>(HIWORD(lp));
        if (std::abs(x - rc.right / 2) <= 2 && std::abs(y - rc.bottom / 2) <= 2)
            ++clicks;
    }
    if (msg == WM_CHAR && wp == 'Z')
        SetPropW(hwnd, L"InputRestored", hwnd);
    if (msg == WM_TIMER)
        InvalidateRect(hwnd, nullptr, FALSE);
    if (msg == WM_PAINT) {
        PAINTSTRUCT paint {};
        auto dc = BeginPaint(hwnd, &paint);
        // DWM must receive a new frame even while the target is covered.
        COLORREF color = RGB(255, 0, 0);
        if (clicks == 1) color = RGB(0, 255, 0);
        else if (clicks == 2) color = RGB(0, 0, 255);
        else if (clicks >= 3) color = RGB(255, 255, 0);
        SetDCBrushColor(dc, color);
        FillRect(dc, &paint.rcPaint, (HBRUSH)GetStockObject(DC_BRUSH));
        SetPixel(dc, 0, 0, GetTickCount() & 255);
        EndPaint(hwnd, &paint);
        return 0;
    }
    if (msg == WM_DESTROY)
        PostQuitMessage(0);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int target(const wchar_t* title, bool dpi_unaware)
{
    SetProcessDpiAwarenessContext(dpi_unaware ? DPI_AWARENESS_CONTEXT_UNAWARE : DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW wc {};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = windowClass;
    wc.lpfnWndProc = procedure;
    if (!RegisterClassW(&wc))
        return 1;
    HWND hwnd = CreateWindowW(windowClass, L"", WS_POPUP, 40, 40, 320, 240, nullptr, nullptr, wc.hInstance, nullptr);
    if (!hwnd)
        return 1;
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    SetTimer(hwnd, 1, 33, nullptr);
    SetWindowTextW(hwnd, title);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0)
        DispatchMessageW(&msg);
    return 0;
}

struct Child {
    PROCESS_INFORMATION process {};
    HWND hwnd = nullptr;

    void close()
    {
        if (hwnd) {
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
            hwnd = nullptr;
        }
        if (process.hProcess) {
            if (WaitForSingleObject(process.hProcess, 2000) == WAIT_TIMEOUT)
                TerminateProcess(process.hProcess, 1);
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
            process = {};
        }
    }

    ~Child() { close(); }
};

bool spawn_target(const wchar_t* exe, const std::wstring& title, bool dpi_unaware, Child& out)
{
    auto cmd = std::format(L"\"{}\" --target \"{}\" {}", exe, title, dpi_unaware ? L"unaware" : L"aware");
    STARTUPINFOW si {sizeof(si)};
    if (!CreateProcessW(exe, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &out.process))
        return false;
    for (int i = 0; i < 200 && !out.hwnd; ++i) {
        Sleep(10);
        out.hwnd = FindWindowW(windowClass, title.c_str());
    }
    return out.hwnd != nullptr && IsWindowVisible(out.hwnd);
}

int run_cli(const std::filesystem::path& cli_exe, const std::wstring& args)
{
    auto cmd = std::format(L"\"{}\" {}", cli_exe.wstring(), args);
    STARTUPINFOW si {sizeof(si)};
    PROCESS_INFORMATION pi {};
    if (!CreateProcessW(cli_exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
        return -1;
    DWORD wait = WaitForSingleObject(pi.hProcess, 15000);
    DWORD code = 99;
    if (wait == WAIT_OBJECT_0)
        GetExitCodeProcess(pi.hProcess, &code);
    else
        TerminateProcess(pi.hProcess, 99);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return static_cast<int>(code);
}

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "Failed at line %d: %s\n", __LINE__, #expr); return 1; } } while (0)
} // namespace

int wmain(int argc, wchar_t** argv)
{
    if (argc >= 4 && wcscmp(argv[1], L"--target") == 0)
        return target(argv[2], wcscmp(argv[3], L"unaware") == 0);

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    wchar_t exe[32768];
    CHECK(GetModuleFileNameW(nullptr, exe, std::size(exe)));
    const auto bin_dir = std::filesystem::path(exe).parent_path();
    const auto title = std::format(L"MaaProtoSmoke-{}-v1", GetCurrentProcessId());
    const auto title_u8 = std::format("MaaProtoSmoke-{}-v1", GetCurrentProcessId());

    Child child;
    CHECK(spawn_target(exe, title, false, child));

    // FramePool includes secondary windows belonging to the target process.
    HWND cover = CreateWindowW(L"STATIC", L"", WS_POPUP | SS_BLACKRECT, 40, 40, 480, 360, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    CHECK(cover && SetWindowPos(cover, HWND_TOP, 40, 40, 480, 360, SWP_NOACTIVATE | SWP_SHOWWINDOW));
    UpdateWindow(cover);

    auto dll = (bin_dir / "controllers/MaaProtoController.dll").u8string();
    auto dll_path = reinterpret_cast<const char*>(dll.c_str());
    const auto cli_exe = bin_dir / "tools/MaaProtoInputCli.exe";
    const auto temp_cfg = bin_dir / "smoke_config.json";
    const auto temp_png = bin_dir / "smoke_cli_cap.png";
    struct TempCleanup {
        std::filesystem::path cfg, png;
        ~TempCleanup()
        {
            std::error_code ec;
            std::filesystem::remove(cfg, ec);
            std::filesystem::remove(png, ec);
        }
    } cleanup {temp_cfg, temp_png};

    {
        std::ofstream ofs(temp_cfg, std::ios::binary);
        ofs << R"({
            "target": { "window_title": "PlaceholderTitle", "class_name": "" },
            "input": { "raw_input": true, "window_messages": true },
            "focus": { "enabled": true, "force_loop": false, "loop_interval_ms": 40 },
            "cursor": { "protect_desktop": true, "virtual_clip": true },
            "capture": { "method": "FramePool" },
            "controller": { "detach_on_inactive": true }
        })";
    }

    // Verify empty optional class_name, PrintWindow fallback, and failure diagnostics in get_info().
    {
        std::unique_ptr<MaaController, decltype(&MaaControllerDestroy)> missing(
            MaaCustomControllerCreateFromLibrary(
                dll_path, R"({"window_title":"MaaProtoInput.NoSuchWindow","class_name":"","screencap_method":"PrintWindow"})"),
            MaaControllerDestroy);
        std::unique_ptr<MaaStringBuffer, decltype(&MaaStringBufferDestroy)> err_info(MaaStringBufferCreate(), MaaStringBufferDestroy);
        CHECK(missing != nullptr);
        CHECK(MaaControllerWait(missing.get(), MaaControllerPostConnection(missing.get())) == MaaStatus_Failed);
        CHECK(MaaControllerGetInfo(missing.get(), err_info.get()) &&
              strstr(MaaStringBufferGet(err_info.get()), "\"connected\":false") &&
              strstr(MaaStringBufferGet(err_info.get()), "\"last_error\":") &&
              strstr(MaaStringBufferGet(err_info.get()), "\"PrintWindow\""));
    }

    // Verify config_path loading + inline hwnd superseding config_path's window_title + named boolean override.
    auto cfg_u8 = temp_cfg.u8string();
    std::string cfg_escaped;
    for (char ch : std::string(reinterpret_cast<const char*>(cfg_u8.c_str()))) {
        if (ch == '\\') cfg_escaped += "\\\\";
        else cfg_escaped += ch;
    }
    auto json = std::format(
        R"({{"config_path":"{}","hwnd":"0x{:X}","focus":{{"force_loop":true}}}})",
        cfg_escaped,
        uintptr_t(child.hwnd));
    std::unique_ptr<MaaController, decltype(&MaaControllerDestroy)> ctrl(
        MaaCustomControllerCreateFromLibrary(dll_path, json.c_str()), MaaControllerDestroy);
    auto c = ctrl.get();
    int width = 160;
    CHECK(c && MaaControllerSetOption(c, MaaCtrlOption_ScreenshotTargetLongSide, &width, sizeof(width)));
    CHECK(MaaControllerWait(c, MaaControllerPostConnection(c)) == MaaStatus_Succeeded);

    std::unique_ptr<MaaImageBuffer, decltype(&MaaImageBufferDestroy)> image(MaaImageBufferCreate(), MaaImageBufferDestroy);
    std::unique_ptr<MaaStringBuffer, decltype(&MaaStringBufferDestroy)> info(MaaStringBufferCreate(), MaaStringBufferDestroy);
    std::unique_ptr<MaaResource, decltype(&MaaResourceDestroy)> res(MaaResourceCreate(), MaaResourceDestroy);
    std::unique_ptr<MaaTasker, decltype(&MaaTaskerDestroy)> tasker(MaaTaskerCreate(), MaaTaskerDestroy);
    CHECK(MaaTaskerBindResource(tasker.get(), res.get()) && MaaTaskerBindController(tasker.get(), c));
    auto check_center_bgr = [&](MaaController* target_ctrl, bool want_b, bool want_g, bool want_r) {
        if (MaaControllerWait(target_ctrl, MaaControllerPostScreencap(target_ctrl)) != MaaStatus_Succeeded ||
            !MaaControllerCachedImage(target_ctrl, image.get()))
            return false;
        if (MaaImageBufferWidth(image.get()) != 160 ||
            MaaImageBufferHeight(image.get()) != 120 || MaaImageBufferChannels(image.get()) != 3)
            return false;
        auto bgr = static_cast<unsigned char*>(MaaImageBufferGetRawData(image.get())) + (60 * 160 + 80) * 3;
        auto match = [](unsigned char v, bool hi) { return hi ? v > 180 : v < 80; };
        return match(bgr[0], want_b) && match(bgr[1], want_g) && match(bgr[2], want_r);
    };
    CHECK(check_center_bgr(c, false, false, true)); // red (0 clicks)
    for (int i = 0; i < 2; ++i) {
        CHECK(MaaTaskerInited(tasker.get()));
        auto task = MaaTaskerPostTask(tasker.get(), "Tap", R"({"Tap":{"action":"Click","target":[80,60,1,1]}})");
        CHECK(MaaTaskerWait(tasker.get(), task) == MaaStatus_Succeeded);
        CHECK(MaaControllerGetInfo(c, info.get()) && strstr(MaaStringBufferGet(info.get()), "\"attached\":false"));
        CHECK(GetForegroundWindow() != child.hwnd);
    }
    // Re-calling post_connection() while inactive should re-attach input without tearing down capture.
    CHECK(MaaControllerWait(c, MaaControllerPostConnection(c)) == MaaStatus_Succeeded);
    CHECK(MaaControllerGetInfo(c, info.get()) && strstr(MaaStringBufferGet(info.get()), "\"attached\":true") &&
          strstr(MaaStringBufferGet(info.get()), "\"connected\":true") &&
          strstr(MaaStringBufferGet(info.get()), "\"config_path\":"));
    CHECK(check_center_bgr(c, true, false, false)); // blue (2 clicks)

    // Verify dynamic window resize (320x240 -> 480x360): FramePool adapts and scaled click hits new center (240,180).
    SendMessageW(child.hwnd, kMsgResize, 480, 360);
    Sleep(80);
    CHECK(check_center_bgr(c, true, false, false));
    int32_t raw_w = 0, raw_h = 0;
    CHECK(MaaControllerGetResolution(c, &raw_w, &raw_h) && raw_w == 480 && raw_h == 360);
    CHECK(MaaControllerWait(c, MaaControllerPostClick(c, 80, 60)) == MaaStatus_Succeeded);
    Sleep(80);
    CHECK(check_center_bgr(c, false, true, true)); // yellow (3 clicks)
    tasker.reset();
    ctrl.reset();

    // Verify target exit detection + reconnect by name to a DPI-unaware window (exercises AutoDpiScale on >100% DPI).
    {
        auto named_json = std::format(R"({{"window_title":"{}","class_name":""}})", title_u8);
        std::unique_ptr<MaaController, decltype(&MaaControllerDestroy)> named(
            MaaCustomControllerCreateFromLibrary(dll_path, named_json.c_str()), MaaControllerDestroy);
        CHECK(named && MaaControllerSetOption(named.get(), MaaCtrlOption_ScreenshotTargetLongSide, &width, sizeof(width)));
        CHECK(MaaControllerWait(named.get(), MaaControllerPostConnection(named.get())) == MaaStatus_Succeeded);
        CHECK(MaaControllerConnected(named.get()));

        // Close first target while controller is connected -> must detect disconnect cleanly without hanging.
        child.close();
        CHECK(!MaaControllerConnected(named.get()));
        CHECK(MaaControllerWait(named.get(), MaaControllerPostScreencap(named.get())) == MaaStatus_Failed);

        // Respawn target with the same title as a DPI-unaware process and reconnect on the same controller.
        CHECK(spawn_target(exe, title, true, child));
        CHECK(MaaControllerWait(named.get(), MaaControllerPostConnection(named.get())) == MaaStatus_Succeeded);
        CHECK(check_center_bgr(named.get(), false, false, true)); // red (0 clicks on fresh process)
        CHECK(MaaControllerWait(named.get(), MaaControllerPostClick(named.get(), 80, 60)) == MaaStatus_Succeeded);
        Sleep(80);
        CHECK(check_center_bgr(named.get(), false, true, false)); // green (1 click at logical center via AutoDpiScale)
    }

    // Verify substring title + process_name matching and PrintWindow capture on covered window.
    {
        auto pw_json = std::format(
            R"({{"window_title_contains":"maaprotosmoke-{}","process_name":"ControllerSmoke.exe","class_name":"","screencap_method":"PrintWindow"}})",
            GetCurrentProcessId());
        std::unique_ptr<MaaController, decltype(&MaaControllerDestroy)> pw_ctrl(
            MaaCustomControllerCreateFromLibrary(dll_path, pw_json.c_str()), MaaControllerDestroy);
        bool raw = true;
        CHECK(pw_ctrl && MaaControllerSetOption(pw_ctrl.get(), MaaCtrlOption_ScreenshotUseRawSize, &raw, sizeof(raw)));
        CHECK(MaaControllerWait(pw_ctrl.get(), MaaControllerPostConnection(pw_ctrl.get())) == MaaStatus_Succeeded);
        CHECK(MaaControllerWait(pw_ctrl.get(), MaaControllerPostScreencap(pw_ctrl.get())) == MaaStatus_Succeeded &&
              MaaControllerCachedImage(pw_ctrl.get(), image.get()) &&
              MaaImageBufferWidth(image.get()) >= 320 && MaaImageBufferHeight(image.get()) >= 240);
    }

    // Verify MaaProtoInputCli (list, check, run --cmd with live flag toggle + reload + screencap).
    CHECK(run_cli(cli_exe, L"list --json --filter MaaProtoSmoke") == 0);
    CHECK(run_cli(cli_exe, std::format(L"check --config \"{}\" --hwnd 0x{:X}", temp_cfg.wstring(), uintptr_t(child.hwnd))) == 0);
    CHECK(run_cli(cli_exe, std::format(
        L"run --config \"{}\" --title-contains \"MaaProtoSmoke-{}\" --process ControllerSmoke --cmd \"status;flag force_loop on;reload;move 160 120;detach\"",
        temp_cfg.wstring(), GetCurrentProcessId())) == 0);
    CHECK(run_cli(cli_exe, std::format(
        L"screencap --hwnd 0x{:X} --output \"{}\"", uintptr_t(child.hwnd), temp_png.wstring())) == 0);
    CHECK(std::filesystem::is_regular_file(temp_png) && std::filesystem::file_size(temp_png) > 100);

    CHECK(PostMessageW(child.hwnd, WM_CHAR, 'Z', 1));
    for (int i = 0; i < 50 && !GetPropW(child.hwnd, L"InputRestored"); ++i)
        Sleep(10);
    CHECK(GetPropW(child.hwnd, L"InputRestored"));
    puts("Covered FramePool/PrintWindow, resize, DPI-unaware AutoDpiScale, reconnect, JSON config, CLI and Tasker cycles passed.");
    return 0;
}
