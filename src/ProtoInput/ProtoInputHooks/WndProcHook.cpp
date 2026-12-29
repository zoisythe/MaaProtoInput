#include "WndProcHook.h"

#include <atomic>

#include "CursorVisibilityHook.h"
#include "MaaProtoInput.h"
#include "SessionState.h"

namespace Proto
{

namespace
{
enum InternalCmd : WPARAM
{
	InternalCmd_Activate = 1,
	InternalCmd_Deactivate = 2,
	InternalCmd_UpdateConfig = 3,
};

std::atomic<UINT> g_internalMsg{ 0u };
std::atomic<HWND> g_subclassedHwnd{ nullptr };
std::atomic<WNDPROC> g_origWndProc{ nullptr };
std::atomic<bool> g_isUnicodeWindow{ true };
std::atomic<int> g_cursorAdjustDelta{ 0 };
thread_local bool g_suppressDefActivate = false;

class ScopedSuppressDefActivate
{
private:
	bool prev_;

public:
	ScopedSuppressDefActivate() noexcept
		: prev_(g_suppressDefActivate)
	{
		g_suppressDefActivate = true;
	}

	~ScopedSuppressDefActivate() noexcept
	{
		g_suppressDefActivate = prev_;
	}

	ScopedSuppressDefActivate(const ScopedSuppressDefActivate&) = delete;
	ScopedSuppressDefActivate& operator=(const ScopedSuppressDefActivate&) = delete;
};

bool ShouldSuppressDefActivate(HWND hWnd, UINT msg, WPARAM wParam) noexcept
{
	if (msg != WM_ACTIVATE || LOWORD(wParam) == WA_INACTIVE)
		return false;
	if (!SessionState::IsActiveWithFlag(MaaProtoFlag_FakeFocus))
		return false;
	if (hWnd == nullptr || hWnd != SessionState::GetTargetHwnd())
		return false;
	if (g_suppressDefActivate)
		return true;

	ScopedInternalBypass bypass;
	return GetForegroundWindow() != hWnd;
}

UINT GetInternalMessage() noexcept
{
	UINT msg = g_internalMsg.load(std::memory_order_acquire);
	if (msg == 0u)
	{
		msg = RegisterWindowMessageW(L"MaaProtoInput_InternalCmd");
		g_internalMsg.store(msg, std::memory_order_release);
	}
	return msg;
}

LRESULT CallOrigWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) noexcept
{
	WNDPROC orig = g_origWndProc.load(std::memory_order_acquire);
	if (orig == nullptr)
	{
		return g_isUnicodeWindow.load(std::memory_order_acquire)
			? DefWindowProcW(hwnd, msg, wParam, lParam)
			: DefWindowProcA(hwnd, msg, wParam, lParam);
	}
	return g_isUnicodeWindow.load(std::memory_order_acquire)
		? CallWindowProcW(orig, hwnd, msg, wParam, lParam)
		: CallWindowProcA(orig, hwnd, msg, wParam, lParam);
}

void EnsureDesktopCursorVisibleOnGuiThread() noexcept
{
	ScopedInternalBypass bypass;
	int delta = g_cursorAdjustDelta.load(std::memory_order_relaxed);

	int count = ShowCursor(TRUE);
	if (count > 0)
	{
		// Real counter was already >= 0 before our probe
		ShowCursor(FALSE);
	}
	else
	{
		++delta;
		int guard = 0;
		while (count < 0 && guard++ < 64)
		{
			count = ShowCursor(TRUE);
			++delta;
		}
	}

	g_cursorAdjustDelta.store(delta, std::memory_order_release);
	SetCursor(LoadCursorW(nullptr, IDC_ARROW));
}

void RestoreDesktopCursorOnGuiThread() noexcept
{
	ScopedInternalBypass bypass;
	int delta = g_cursorAdjustDelta.exchange(0, std::memory_order_acq_rel);
	while (delta > 0)
	{
		ShowCursor(FALSE);
		--delta;
	}
}

void DispatchInitialFocusOnGuiThread(HWND hwnd) noexcept
{
	CallOrigWndProc(hwnd, WM_ACTIVATEAPP, TRUE, 0);
	CallOrigWndProc(hwnd, WM_NCACTIVATE, TRUE, 0);
	{
		// Deliver WM_ACTIVATE to the target WndProc while preventing DefWindowProc from calling NtUserSetFocus.
		ScopedSuppressDefActivate suppress;
		CallOrigWndProc(hwnd, WM_ACTIVATE, MAKEWPARAM(WA_ACTIVE, 0), 0);
	}
	CallOrigWndProc(hwnd, WM_SETFOCUS, 0, 0);
}

LRESULT CALLBACK SubclassWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	const UINT internalMsg = g_internalMsg.load(std::memory_order_acquire);
	if (internalMsg != 0u && msg == internalMsg)
	{
		switch (wParam)
		{
		case InternalCmd_Activate:
		{
			if (SessionState::HasFlag(MaaProtoFlag_ProtectDesktopCursor))
			{
				EnsureDesktopCursorVisibleOnGuiThread();
				const int delta = g_cursorAdjustDelta.load(std::memory_order_acquire);
				CursorVisibilityHook::ResetVirtualState(delta > 0 ? -delta : 0);
			}
			if (SessionState::HasFlag(MaaProtoFlag_FakeFocus))
			{
				DispatchInitialFocusOnGuiThread(hwnd);
			}
			return 1;
		}
		case InternalCmd_Deactivate:
		{
			RestoreDesktopCursorOnGuiThread();

			WNDPROC orig = g_origWndProc.load(std::memory_order_acquire);
			if (orig != nullptr)
			{
				ScopedInternalBypass bypass;
				const bool unicode = g_isUnicodeWindow.load(std::memory_order_acquire);
				const LONG_PTR currentProc = unicode
					? GetWindowLongPtrW(hwnd, GWLP_WNDPROC)
					: GetWindowLongPtrA(hwnd, GWLP_WNDPROC);
				if (currentProc == reinterpret_cast<LONG_PTR>(SubclassWndProc))
				{
					if (unicode)
						SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(orig));
					else
						SetWindowLongPtrA(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(orig));
				}
			}
			g_subclassedHwnd.store(nullptr, std::memory_order_release);
			g_origWndProc.store(nullptr, std::memory_order_release);
			return 1;
		}
		case InternalCmd_UpdateConfig:
		{
			if (SessionState::HasFlag(MaaProtoFlag_ProtectDesktopCursor))
				EnsureDesktopCursorVisibleOnGuiThread();
			else
				RestoreDesktopCursorOnGuiThread();

			if (lParam != 0 && SessionState::HasFlag(MaaProtoFlag_FakeFocus))
			{
				DispatchInitialFocusOnGuiThread(hwnd);
			}
			return 1;
		}
		default:
			return 0;
		}
	}

	if (msg == WM_NCDESTROY)
	{
		RestoreDesktopCursorOnGuiThread();
		WNDPROC orig = g_origWndProc.exchange(nullptr, std::memory_order_acq_rel);
		const bool unicode = g_isUnicodeWindow.load(std::memory_order_acquire);
		g_subclassedHwnd.store(nullptr, std::memory_order_release);

		if (orig != nullptr)
		{
			ScopedInternalBypass bypass;
			const LONG_PTR currentProc = unicode
				? GetWindowLongPtrW(hwnd, GWLP_WNDPROC)
				: GetWindowLongPtrA(hwnd, GWLP_WNDPROC);
			if (currentProc == reinterpret_cast<LONG_PTR>(SubclassWndProc))
			{
				if (unicode)
					SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(orig));
				else
					SetWindowLongPtrA(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(orig));
			}
			return unicode
				? CallWindowProcW(orig, hwnd, msg, wParam, lParam)
				: CallWindowProcA(orig, hwnd, msg, wParam, lParam);
		}
		return unicode
			? DefWindowProcW(hwnd, msg, wParam, lParam)
			: DefWindowProcA(hwnd, msg, wParam, lParam);
	}

	if (SessionState::IsActive())
	{
		if (msg == WM_SETCURSOR &&
			SessionState::HasFlag(MaaProtoFlag_ProtectDesktopCursor) &&
			LOWORD(lParam) == HTCLIENT)
		{
			ScopedInternalBypass bypass;
			SetCursor(LoadCursorW(nullptr, IDC_ARROW));
			return TRUE;
		}

		if (SessionState::HasFlag(MaaProtoFlag_FakeFocus))
		{
			switch (msg)
			{
			case WM_KILLFOCUS:
				return 0;
			case WM_ACTIVATE:
				if (LOWORD(wParam) == WA_INACTIVE)
					return 0;
				break;
			case WM_ACTIVATEAPP:
				if (wParam == FALSE)
					return 0;
				break;
			case WM_NCACTIVATE:
				if (wParam == FALSE)
					return TRUE;
				break;
			case WM_CAPTURECHANGED:
				return 0;
			default:
				break;
			}
		}

		if (msg == WM_MOUSEACTIVATE &&
			SessionState::HasFlag(MaaProtoFlag_BlockClientMouseActivate) &&
			LOWORD(lParam) == HTCLIENT)
		{
			return MA_NOACTIVATEANDEAT;
		}
	}

	return CallOrigWndProc(hwnd, msg, wParam, lParam);
}

#ifdef _WIN64
LONG_PTR WINAPI Hook_SetWindowLongPtrW(HWND hWnd, int nIndex, LONG_PTR dwNewLong)
{
	if (SessionState::IsBypassOrInactive())
		return SetWindowLongPtrW(hWnd, nIndex, dwNewLong);

	if (hWnd != nullptr && hWnd == g_subclassedHwnd.load(std::memory_order_acquire) && nIndex == GWLP_WNDPROC)
	{
		WNDPROC newProc = reinterpret_cast<WNDPROC>(dwNewLong);
		if (newProc != nullptr && newProc != SubclassWndProc)
		{
			WNDPROC oldOrig = g_origWndProc.exchange(newProc, std::memory_order_acq_rel);
			return reinterpret_cast<LONG_PTR>(oldOrig);
		}
		return reinterpret_cast<LONG_PTR>(g_origWndProc.load(std::memory_order_acquire));
	}

	return SetWindowLongPtrW(hWnd, nIndex, dwNewLong);
}

LONG_PTR WINAPI Hook_SetWindowLongPtrA(HWND hWnd, int nIndex, LONG_PTR dwNewLong)
{
	if (SessionState::IsBypassOrInactive())
		return SetWindowLongPtrA(hWnd, nIndex, dwNewLong);

	if (hWnd != nullptr && hWnd == g_subclassedHwnd.load(std::memory_order_acquire) && nIndex == GWLP_WNDPROC)
	{
		WNDPROC newProc = reinterpret_cast<WNDPROC>(dwNewLong);
		if (newProc != nullptr && newProc != SubclassWndProc)
		{
			WNDPROC oldOrig = g_origWndProc.exchange(newProc, std::memory_order_acq_rel);
			return reinterpret_cast<LONG_PTR>(oldOrig);
		}
		return reinterpret_cast<LONG_PTR>(g_origWndProc.load(std::memory_order_acquire));
	}

	return SetWindowLongPtrA(hWnd, nIndex, dwNewLong);
}
#endif

LONG WINAPI Hook_SetWindowLongW(HWND hWnd, int nIndex, LONG dwNewLong)
{
	if (SessionState::IsBypassOrInactive())
		return SetWindowLongW(hWnd, nIndex, dwNewLong);

	if (hWnd != nullptr && hWnd == g_subclassedHwnd.load(std::memory_order_acquire) && nIndex == GWLP_WNDPROC)
	{
#ifndef _WIN64
		WNDPROC newProc = reinterpret_cast<WNDPROC>(static_cast<LONG_PTR>(dwNewLong));
		if (newProc != nullptr && newProc != SubclassWndProc)
		{
			WNDPROC oldOrig = g_origWndProc.exchange(newProc, std::memory_order_acq_rel);
			return static_cast<LONG>(reinterpret_cast<LONG_PTR>(oldOrig));
		}
#endif
		return static_cast<LONG>(reinterpret_cast<LONG_PTR>(g_origWndProc.load(std::memory_order_acquire)));
	}

	return SetWindowLongW(hWnd, nIndex, dwNewLong);
}

LONG WINAPI Hook_SetWindowLongA(HWND hWnd, int nIndex, LONG dwNewLong)
{
	if (SessionState::IsBypassOrInactive())
		return SetWindowLongA(hWnd, nIndex, dwNewLong);

	if (hWnd != nullptr && hWnd == g_subclassedHwnd.load(std::memory_order_acquire) && nIndex == GWLP_WNDPROC)
	{
#ifndef _WIN64
		WNDPROC newProc = reinterpret_cast<WNDPROC>(static_cast<LONG_PTR>(dwNewLong));
		if (newProc != nullptr && newProc != SubclassWndProc)
		{
			WNDPROC oldOrig = g_origWndProc.exchange(newProc, std::memory_order_acq_rel);
			return static_cast<LONG>(reinterpret_cast<LONG_PTR>(oldOrig));
		}
#endif
		return static_cast<LONG>(reinterpret_cast<LONG_PTR>(g_origWndProc.load(std::memory_order_acquire)));
	}

	return SetWindowLongA(hWnd, nIndex, dwNewLong);
}

LRESULT WINAPI Hook_DefWindowProcW(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	if (ShouldSuppressDefActivate(hWnd, msg, wParam))
		return 0;
	return DefWindowProcW(hWnd, msg, wParam, lParam);
}

LRESULT WINAPI Hook_DefWindowProcA(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	if (ShouldSuppressDefActivate(hWnd, msg, wParam))
		return 0;
	return DefWindowProcA(hWnd, msg, wParam, lParam);
}
} // namespace

void WndProcHook::InstallImpl()
{
	GetInternalMessage();
	hookInfoSetWindowLongW = std::get<1>(InstallNamedHook(L"user32.dll", "SetWindowLongW", Hook_SetWindowLongW));
	hookInfoSetWindowLongA = std::get<1>(InstallNamedHook(L"user32.dll", "SetWindowLongA", Hook_SetWindowLongA));
	hookInfoDefWindowProcW = std::get<1>(InstallNamedHook(L"user32.dll", "DefWindowProcW", Hook_DefWindowProcW));
	hookInfoDefWindowProcA = std::get<1>(InstallNamedHook(L"user32.dll", "DefWindowProcA", Hook_DefWindowProcA));
#ifdef _WIN64
	hookInfoSetWindowLongPtrW = std::get<1>(InstallNamedHook(L"user32.dll", "SetWindowLongPtrW", Hook_SetWindowLongPtrW));
	hookInfoSetWindowLongPtrA = std::get<1>(InstallNamedHook(L"user32.dll", "SetWindowLongPtrA", Hook_SetWindowLongPtrA));
#endif
}

void WndProcHook::UninstallImpl()
{
	UninstallHook(&hookInfoSetWindowLongW);
	UninstallHook(&hookInfoSetWindowLongA);
	UninstallHook(&hookInfoDefWindowProcW);
	UninstallHook(&hookInfoDefWindowProcA);
#ifdef _WIN64
	UninstallHook(&hookInfoSetWindowLongPtrW);
	UninstallHook(&hookInfoSetWindowLongPtrA);
#endif
}

bool WndProcHook::AttachSubclass(HWND hwnd) noexcept
{
	if (hwnd == nullptr || !IsWindow(hwnd))
		return false;

	const UINT internalMsg = GetInternalMessage();
	if (internalMsg == 0u)
		return false;

	const bool unicode = (IsWindowUnicode(hwnd) != FALSE);
	g_isUnicodeWindow.store(unicode, std::memory_order_release);
	g_cursorAdjustDelta.store(0, std::memory_order_release);

	{
		ScopedInternalBypass bypass;
		const LONG_PTR existing = unicode
			? GetWindowLongPtrW(hwnd, GWLP_WNDPROC)
			: GetWindowLongPtrA(hwnd, GWLP_WNDPROC);
		if (existing == 0)
			return false;

		if (existing != reinterpret_cast<LONG_PTR>(SubclassWndProc))
		{
			g_origWndProc.store(reinterpret_cast<WNDPROC>(existing), std::memory_order_release);
			g_subclassedHwnd.store(hwnd, std::memory_order_release);

			SetLastError(0);
			const LONG_PTR prev = unicode
				? SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(SubclassWndProc))
				: SetWindowLongPtrA(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(SubclassWndProc));
			if (prev == 0 && GetLastError() != 0)
			{
				g_subclassedHwnd.store(nullptr, std::memory_order_release);
				g_origWndProc.store(nullptr, std::memory_order_release);
				return false;
			}
			if (prev != 0 && prev != reinterpret_cast<LONG_PTR>(SubclassWndProc))
			{
				g_origWndProc.store(reinterpret_cast<WNDPROC>(prev), std::memory_order_release);
			}
		}
		else
		{
			g_subclassedHwnd.store(hwnd, std::memory_order_release);
		}
	}

	DWORD_PTR res = 0;
	SendMessageTimeoutW(hwnd, internalMsg, InternalCmd_Activate, 0, SMTO_NORMAL, 1000, &res);
	return true;
}

void WndProcHook::DetachSubclass(HWND hwnd) noexcept
{
	HWND target = hwnd != nullptr ? hwnd : g_subclassedHwnd.load(std::memory_order_acquire);
	if (target == nullptr)
		return;

	const UINT internalMsg = GetInternalMessage();
	DWORD_PTR res = 0;
	BOOL delivered = FALSE;

	if (IsWindow(target) && internalMsg != 0u)
	{
		delivered = SendMessageTimeoutW(target, internalMsg, InternalCmd_Deactivate, 0, SMTO_NORMAL, 1000, &res);
	}

	// Fallback if GUI thread timed out or window couldn't process SendMessageTimeoutW
	if (!delivered || g_subclassedHwnd.load(std::memory_order_acquire) != nullptr)
	{
		WNDPROC orig = g_origWndProc.exchange(nullptr, std::memory_order_acq_rel);
		const bool unicode = g_isUnicodeWindow.load(std::memory_order_acquire);
		g_subclassedHwnd.store(nullptr, std::memory_order_release);
		g_cursorAdjustDelta.store(0, std::memory_order_release);

		if (orig != nullptr && IsWindow(target))
		{
			ScopedInternalBypass bypass;
			const LONG_PTR currentProc = unicode
				? GetWindowLongPtrW(target, GWLP_WNDPROC)
				: GetWindowLongPtrA(target, GWLP_WNDPROC);
			if (currentProc == reinterpret_cast<LONG_PTR>(SubclassWndProc))
			{
				if (unicode)
					SetWindowLongPtrW(target, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(orig));
				else
					SetWindowLongPtrA(target, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(orig));
			}
		}
	}
}

void WndProcHook::NotifyConfigUpdated(HWND hwnd, bool fakeFocusNewlyEnabled) noexcept
{
	HWND target = hwnd != nullptr ? hwnd : g_subclassedHwnd.load(std::memory_order_acquire);
	if (target == nullptr || !IsWindow(target))
		return;

	const UINT internalMsg = GetInternalMessage();
	if (internalMsg == 0u)
		return;

	DWORD_PTR res = 0;
	SendMessageTimeoutW(
		target,
		internalMsg,
		InternalCmd_UpdateConfig,
		fakeFocusNewlyEnabled ? 1 : 0,
		SMTO_NORMAL,
		1000,
		&res);
}

HWND WndProcHook::GetSubclassedHwnd() noexcept
{
	return g_subclassedHwnd.load(std::memory_order_acquire);
}

} // namespace Proto
