#include <MaaFramework/MaaAPI.h>
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <memory>

namespace {
constexpr wchar_t windowClass[] = L"MaaProtoInput.Smoke";

LRESULT CALLBACK procedure(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    static int clicks = 0;
    if (msg == WM_LBUTTONUP && LOWORD(lp) == 160 && HIWORD(lp) == 120)
        ++clicks;
    if (msg == WM_CHAR && wp == 'Z')
        SetPropW(hwnd, L"InputRestored", hwnd);
    if (msg == WM_TIMER)
        InvalidateRect(hwnd, nullptr, FALSE);
    if (msg == WM_PAINT) {
        PAINTSTRUCT paint {};
        auto dc = BeginPaint(hwnd, &paint);
        // DWM must receive a new frame even while the target is covered.
        SetDCBrushColor(dc, clicks == 0 ? RGB(255, 0, 0) : clicks == 2 ? RGB(0, 0, 255) : RGB(0, 255, 0));
        FillRect(dc, &paint.rcPaint, (HBRUSH)GetStockObject(DC_BRUSH));
        SetPixel(dc, 0, 0, GetTickCount() & 255);
        EndPaint(hwnd, &paint);
        return 0;
    }
    if (msg == WM_DESTROY)
        PostQuitMessage(0);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int target()
{
    WNDCLASSW wc {};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = windowClass;
    wc.lpfnWndProc = procedure;
    if (!RegisterClassW(&wc))
        return 1;
    auto title = std::to_wstring(GetCurrentProcessId());
    HWND hwnd = CreateWindowW(windowClass, L"", WS_POPUP, 40, 40, 320, 240, nullptr, nullptr, wc.hInstance, nullptr);
    if (!hwnd)
        return 1;
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    SetTimer(hwnd, 1, 33, nullptr);
    SetWindowTextW(hwnd, title.c_str());
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0)
        DispatchMessageW(&msg);
    return 0;
}

struct Child {
    PROCESS_INFORMATION process {};
    HWND hwnd = nullptr;
    ~Child()
    {
        if (hwnd)
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
        if (process.hProcess) {
            if (WaitForSingleObject(process.hProcess, 2000) == WAIT_TIMEOUT)
                TerminateProcess(process.hProcess, 1);
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
        }
    }
};

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "Failed at line %d: %s\n", __LINE__, #expr); return 1; } } while (0)
} // namespace

int main(int argc, char**)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (argc > 1)
        return target();

    wchar_t exe[32768];
    CHECK(GetModuleFileNameW(nullptr, exe, std::size(exe)));
    auto cmd = std::format(L"\"{}\" --target", exe);
    Child child;
    STARTUPINFOW si {sizeof(si)};
    CHECK(CreateProcessW(exe, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &child.process));
    auto title = std::to_wstring(child.process.dwProcessId);
    for (int i = 0; i < 200 && !child.hwnd; ++i) {
        Sleep(10);
        child.hwnd = FindWindowW(windowClass, title.c_str());
    }
    CHECK(child.hwnd && IsWindowVisible(child.hwnd));
    // FramePool includes secondary windows belonging to the target process.
    HWND cover = CreateWindowW(L"STATIC", L"", WS_POPUP | SS_BLACKRECT, 40, 40, 320, 240, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    CHECK(cover && SetWindowPos(cover, HWND_TOP, 40, 40, 320, 240, SWP_NOACTIVATE | SWP_SHOWWINDOW));
    UpdateWindow(cover);
    auto dll = (std::filesystem::path(exe).parent_path() / "controllers/MaaProtoController.dll").u8string();
    auto dll_path = reinterpret_cast<const char*>(dll.c_str());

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

    auto json = std::format(R"({{"hwnd":"0x{:X}","detach_on_inactive":true}})", uintptr_t(child.hwnd));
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
    auto frame = [&](int channel) {
        if (MaaControllerWait(c, MaaControllerPostScreencap(c)) != MaaStatus_Succeeded ||
            !MaaControllerCachedImage(c, image.get()))
            return false;
        if (MaaImageBufferWidth(image.get()) != 160 ||
            MaaImageBufferHeight(image.get()) != 120 || MaaImageBufferChannels(image.get()) != 3)
            return false;
        auto bgr = static_cast<unsigned char*>(MaaImageBufferGetRawData(image.get())) + (60 * 160 + 80) * 3;
        return bgr[channel] > 180 && bgr[(channel + 1) % 3] < 80 && bgr[(channel + 2) % 3] < 80;
    };
    CHECK(frame(2));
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
          strstr(MaaStringBufferGet(info.get()), "\"connected\":true"));
    CHECK(frame(0));
    tasker.reset();
    ctrl.reset();
    // Also verify PrintWindow captures a covered window and handles empty optional class_name.
    {
        auto pw_json = std::format(R"({{"window_title":"{}","class_name":"","screencap_method":"PrintWindow"}})",
                                   child.process.dwProcessId);
        std::unique_ptr<MaaController, decltype(&MaaControllerDestroy)> pw_ctrl(
            MaaCustomControllerCreateFromLibrary(dll_path, pw_json.c_str()), MaaControllerDestroy);
        bool raw = true;
        CHECK(pw_ctrl && MaaControllerSetOption(pw_ctrl.get(), MaaCtrlOption_ScreenshotUseRawSize, &raw, sizeof(raw)));
        CHECK(MaaControllerWait(pw_ctrl.get(), MaaControllerPostConnection(pw_ctrl.get())) == MaaStatus_Succeeded);
        CHECK(MaaControllerWait(pw_ctrl.get(), MaaControllerPostScreencap(pw_ctrl.get())) == MaaStatus_Succeeded &&
              MaaControllerCachedImage(pw_ctrl.get(), image.get()) &&
              MaaImageBufferWidth(image.get()) == 320 && MaaImageBufferHeight(image.get()) == 240);
    }

    CHECK(PostMessageW(child.hwnd, WM_CHAR, 'Z', 1));
    for (int i = 0; i < 50 && !GetPropW(child.hwnd, L"InputRestored"); ++i)
        Sleep(10);
    CHECK(GetPropW(child.hwnd, L"InputRestored"));
    puts("Covered FramePool capture, scaled clicks and two Tasker cycles passed.");
    return 0;
}
