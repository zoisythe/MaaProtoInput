#include "FocusHook.h"

#include <atomic>

#include "MaaProtoInput.h"
#include "SessionState.h"

namespace Proto
{

namespace
{
std::atomic<HWND> g_virtualCaptureHwnd{ nullptr };

HWND GetFakeFocusHwnd() noexcept
{
	return SessionState::GetTargetHwnd();
}

HWND WINAPI Hook_GetForegroundWindow()
{
	if (!SessionState::IsActiveWithFlag(MaaProtoFlag_FakeFocus))
		return GetForegroundWindow();

	HWND target = GetFakeFocusHwnd();
	return target != nullptr ? target : GetForegroundWindow();
}

HWND WINAPI Hook_WindowFromPoint(POINT point)
{
	if (!SessionState::IsActiveWithFlag(MaaProtoFlag_FakeFocus))
		return WindowFromPoint(point);

	HWND target = GetFakeFocusHwnd();
	return target != nullptr ? target : WindowFromPoint(point);
}

HWND WINAPI Hook_GetActiveWindow()
{
	if (!SessionState::IsActiveWithFlag(MaaProtoFlag_FakeFocus))
		return GetActiveWindow();

	HWND target = GetFakeFocusHwnd();
	return target != nullptr ? target : GetActiveWindow();
}

BOOL WINAPI Hook_IsWindowEnabled(HWND hWnd)
{
	if (!SessionState::IsActiveWithFlag(MaaProtoFlag_FakeFocus))
		return IsWindowEnabled(hWnd);

	if (hWnd != nullptr && hWnd == GetFakeFocusHwnd())
		return TRUE;

	return IsWindowEnabled(hWnd);
}

HWND WINAPI Hook_GetFocus()
{
	if (!SessionState::IsActiveWithFlag(MaaProtoFlag_FakeFocus))
		return GetFocus();

	HWND target = GetFakeFocusHwnd();
	return target != nullptr ? target : GetFocus();
}

HWND WINAPI Hook_GetCapture()
{
	if (!SessionState::IsActiveWithFlag(MaaProtoFlag_FakeFocus))
		return GetCapture();

	return g_virtualCaptureHwnd.load(std::memory_order_acquire);
}

HWND WINAPI Hook_SetCapture(HWND hWnd)
{
	if (!SessionState::IsActiveWithFlag(MaaProtoFlag_FakeFocus))
		return SetCapture(hWnd);

	return g_virtualCaptureHwnd.exchange(hWnd, std::memory_order_acq_rel);
}

BOOL WINAPI Hook_ReleaseCapture()
{
	if (!SessionState::IsActiveWithFlag(MaaProtoFlag_FakeFocus))
		return ReleaseCapture();

	g_virtualCaptureHwnd.store(nullptr, std::memory_order_release);
	return TRUE;
}

HWND WINAPI Hook_SetActiveWindow(HWND hWnd)
{
	if (!SessionState::IsActiveWithFlag(MaaProtoFlag_FakeFocus))
		return SetActiveWindow(hWnd);

	return hWnd;
}

HWND WINAPI Hook_SetFocus(HWND hWnd)
{
	if (!SessionState::IsActiveWithFlag(MaaProtoFlag_FakeFocus))
		return SetFocus(hWnd);

	return hWnd;
}

BOOL WINAPI Hook_SetForegroundWindow(HWND hWnd)
{
	if (!SessionState::IsActiveWithFlag(MaaProtoFlag_FakeFocus))
		return SetForegroundWindow(hWnd);

	return TRUE;
}
} // namespace

void FocusHook::ResetCaptureState() noexcept
{
	g_virtualCaptureHwnd.store(nullptr, std::memory_order_release);
}

void FocusHook::InstallImpl()
{
	ResetCaptureState();
	hookInfoGetForegroundWindow = std::get<1>(InstallNamedHook(L"user32.dll", "GetForegroundWindow", Hook_GetForegroundWindow));
	hookInfoWindowFromPoint = std::get<1>(InstallNamedHook(L"user32.dll", "WindowFromPoint", Hook_WindowFromPoint));
	hookInfoGetActiveWindow = std::get<1>(InstallNamedHook(L"user32.dll", "GetActiveWindow", Hook_GetActiveWindow));
	hookInfoIsWindowEnabled = std::get<1>(InstallNamedHook(L"user32.dll", "IsWindowEnabled", Hook_IsWindowEnabled));
	hookInfoGetFocus = std::get<1>(InstallNamedHook(L"user32.dll", "GetFocus", Hook_GetFocus));
	hookInfoGetCapture = std::get<1>(InstallNamedHook(L"user32.dll", "GetCapture", Hook_GetCapture));
	hookInfoSetCapture = std::get<1>(InstallNamedHook(L"user32.dll", "SetCapture", Hook_SetCapture));
	hookInfoReleaseCapture = std::get<1>(InstallNamedHook(L"user32.dll", "ReleaseCapture", Hook_ReleaseCapture));
	hookInfoSetActiveWindow = std::get<1>(InstallNamedHook(L"user32.dll", "SetActiveWindow", Hook_SetActiveWindow));
	hookInfoSetFocus = std::get<1>(InstallNamedHook(L"user32.dll", "SetFocus", Hook_SetFocus));
	hookInfoSetForegroundWindow = std::get<1>(InstallNamedHook(L"user32.dll", "SetForegroundWindow", Hook_SetForegroundWindow));
}

void FocusHook::UninstallImpl()
{
	ResetCaptureState();
	UninstallHook(&hookInfoGetForegroundWindow);
	UninstallHook(&hookInfoWindowFromPoint);
	UninstallHook(&hookInfoGetActiveWindow);
	UninstallHook(&hookInfoIsWindowEnabled);
	UninstallHook(&hookInfoGetFocus);
	UninstallHook(&hookInfoGetCapture);
	UninstallHook(&hookInfoSetCapture);
	UninstallHook(&hookInfoReleaseCapture);
	UninstallHook(&hookInfoSetActiveWindow);
	UninstallHook(&hookInfoSetFocus);
	UninstallHook(&hookInfoSetForegroundWindow);
}

} // namespace Proto
