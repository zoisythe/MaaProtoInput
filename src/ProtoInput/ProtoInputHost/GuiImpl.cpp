#include "Gui.h"
#include "resource.h"
#include <GL/glew.h>
#include <imgui.h>
#include <backends/imgui_impl_win32.h>
#include <backends/imgui_impl_opengl3.h>
#include <dwmapi.h>
#include <algorithm>
#include <cmath>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace ProtoHost
{
namespace
{
UINT pendingDpi;
bool closing;

LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_DPICHANGED)
    {
        pendingDpi = HIWORD(wp);
        auto &r = *reinterpret_cast<RECT *>(lp);
        SetWindowPos(hwnd, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    if (msg == WM_CLOSE)
    {
        closing = true;
        return 0;
    }
    if (ImGui::GetCurrentContext() && ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp))
        return 1;
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void ScaleUI(float scale)
{
    auto &style = ImGui::GetStyle();
    style = ImGuiStyle{};
    ImGui::StyleColorsDark();
    style.WindowPadding = {14, 12};
    style.FramePadding = {7, 4};
    style.ItemSpacing = {7, 6};
    style.FrameRounding = style.ChildRounding = 5;
    style.Colors[ImGuiCol_WindowBg] = {.05f, .07f, .10f, 1};
    style.Colors[ImGuiCol_ChildBg] = {.08f, .11f, .15f, 1};
    style.Colors[ImGuiCol_Button] = {.10f, .32f, .42f, 1};
    style.Colors[ImGuiCol_CheckMark] = {.31f, .87f, .8f, 1};
    style.ScaleAllSizes(scale);

    auto *atlas = ImGui::GetIO().Fonts;
    ImGui_ImplOpenGL3_DestroyFontsTexture();
    atlas->Clear();
    ImFontConfig cfg;
    cfg.FontNo = 0;
    cfg.OversampleH = cfg.OversampleV = 1;
    cfg.SizePixels = std::round(16 * scale);
    for (auto file : {"C:/Windows/Fonts/msyh.ttc", "C:/Windows/Fonts/msyh.ttf", "C:/Windows/Fonts/simhei.ttf",
                      "C:/Windows/Fonts/segoeui.ttf"})
    {
        if (GetFileAttributesA(file) != INVALID_FILE_ATTRIBUTES &&
            atlas->AddFontFromFileTTF(file, cfg.SizePixels, &cfg, atlas->GetGlyphRangesChineseFull()))
            break;
    }
    if (atlas->Fonts.empty())
        atlas->AddFontDefault(&cfg);
    static bool firstFrame = true;
    if (firstFrame)
    {
        ImGui_ImplOpenGL3_CreateDeviceObjects();
        firstFrame = false;
    }
    else
    {
        ImGui_ImplOpenGL3_CreateFontsTexture();
    }
}

int Loop(HWND hwnd, HDC dc)
{
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    if (!ImGui_ImplWin32_Init(hwnd) || !ImGui_ImplOpenGL3_Init("#version 130"))
        return 1;
    pendingDpi = GetDpiForWindow(hwnd);
    ShowWindow(hwnd, SW_SHOW);
    while (!closing)
    {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            if (msg.message == WM_QUIT)
                closing = true;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (closing)
            break;
        if (IsIconic(hwnd))
        {
            WaitMessage();
            continue;
        }
        if (pendingDpi)
        {
            ScaleUI(pendingDpi / 96.f);
            pendingDpi = 0;
        }
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        Render(hwnd);
        ImGui::Render();
        auto size = ImGui::GetIO().DisplaySize;
        glViewport(0, 0, int(size.x), int(size.y));
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SwapBuffers(dc);
        Sleep(8);
    }
    Disconnect();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    return 0;
}
} // namespace

int Run(HINSTANCE instance)
{
    WNDCLASSW wc{};
    wc.style = CS_OWNDC;
    wc.hInstance = instance;
    wc.lpfnWndProc = WindowProc;
    wc.lpszClassName = L"MaaProtoHost";
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_ICON1));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassW(&wc))
        return 1;
    HWND hwnd = CreateWindowW(wc.lpszClassName, L"MaaProtoInput  /  Controller Test", WS_OVERLAPPEDWINDOW,
                              CW_USEDEFAULT, CW_USEDEFAULT, 800, 600, nullptr, nullptr, instance, nullptr);
    if (!hwnd)
        return 1;
    float scale = GetDpiForWindow(hwnd) / 96.f;
    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor);
    RECT r = monitor.rcWork;
    int width = std::min<int>(1180 * scale, r.right - r.left);
    int height = std::min<int>(760 * scale, r.bottom - r.top);
    SetWindowPos(hwnd, nullptr, (r.left + r.right - width) / 2, (r.top + r.bottom - height) / 2, width, height,
                 SWP_NOZORDER);
    BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark));

    HDC dc = GetDC(hwnd);
    PIXELFORMATDESCRIPTOR format{sizeof(format), 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER,
                                 PFD_TYPE_RGBA, 32};
    int result = 1;
    if (SetPixelFormat(dc, ChoosePixelFormat(dc, &format), &format))
    {
        HGLRC gl = wglCreateContext(dc);
        if (gl && wglMakeCurrent(dc, gl) && glewInit() == GLEW_OK)
            result = Loop(hwnd, dc);
        wglMakeCurrent(nullptr, nullptr);
        if (gl)
            wglDeleteContext(gl);
    }
    ReleaseDC(hwnd, dc);
    DestroyWindow(hwnd);
    if (result)
        MessageBoxW(nullptr, L"Unable to initialize the OpenGL panel.", wc.lpszClassName, MB_ICONERROR);
    return result;
}
} // namespace ProtoHost
