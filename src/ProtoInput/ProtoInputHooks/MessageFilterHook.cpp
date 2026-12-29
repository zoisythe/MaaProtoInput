#include "MessageFilterHook.h"

#include <cstring>

#include "FakeMouseKeyboard.h"
#include "MaaProtoInput.h"
#include "RawInput.h"
#include "SessionState.h"

namespace Proto
{

namespace
{
void ZeroMessageToNull(LPMSG lpMsg) noexcept
{
	std::memset(lpMsg, 0, sizeof(MSG));
}

void FilterMessage(LPMSG lpMsg) noexcept
{
	const bool blockExternal = SessionState::HasFlag(MaaProtoFlag_BlockExternalInput);

	if (blockExternal)
	{
		POINT pt = FakeMouseKeyboard::GetMousePos();
		HWND target = SessionState::GetTargetHwnd();
		if (target != nullptr)
		{
			ScopedInternalBypass bypass;
			ClientToScreen(target, &pt);
		}
		lpMsg->pt = pt;
	}

	switch (lpMsg->message)
	{
	case WM_MOUSEMOVE:
	{
		if ((lpMsg->wParam & MessageFilterHook::kMouseMessageSig) != 0u)
		{
			lpMsg->wParam &= ~MessageFilterHook::kMouseMessageSig;
		}
		else if (blockExternal)
		{
			ZeroMessageToNull(lpMsg);
		}
		break;
	}

	case WM_NCMOUSEMOVE:
	case WM_MOUSELEAVE:
	case WM_NCMOUSELEAVE:
	{
		if (blockExternal)
		{
			ZeroMessageToNull(lpMsg);
		}
		break;
	}

	case WM_LBUTTONDOWN:
	case WM_LBUTTONUP:
	case WM_LBUTTONDBLCLK:
	case WM_RBUTTONDOWN:
	case WM_RBUTTONUP:
	case WM_RBUTTONDBLCLK:
	case WM_MBUTTONDOWN:
	case WM_MBUTTONUP:
	case WM_MBUTTONDBLCLK:
	case WM_XBUTTONDOWN:
	case WM_XBUTTONUP:
	case WM_XBUTTONDBLCLK:
	{
		if ((lpMsg->wParam & MessageFilterHook::kMouseMessageSig) != 0u)
		{
			lpMsg->wParam &= ~MessageFilterHook::kMouseMessageSig;
		}
		else if (blockExternal)
		{
			ZeroMessageToNull(lpMsg);
		}
		break;
	}

	case WM_MOUSEWHEEL:
	case WM_MOUSEHWHEEL:
	{
		if ((lpMsg->wParam & MessageFilterHook::kWheelMessageSig) != 0u)
		{
			lpMsg->wParam &= ~MessageFilterHook::kWheelMessageSig;
		}
		else if (blockExternal)
		{
			ZeroMessageToNull(lpMsg);
		}
		break;
	}

	case WM_KEYDOWN:
	case WM_KEYUP:
	case WM_SYSKEYDOWN:
	case WM_SYSKEYUP:
	case WM_CHAR:
	case WM_UNICHAR:
	{
		if ((lpMsg->lParam & MessageFilterHook::kKeyMessageSig) != 0)
		{
			lpMsg->lParam &= ~MessageFilterHook::kKeyMessageSig;
		}
		else if (blockExternal)
		{
			ZeroMessageToNull(lpMsg);
		}
		break;
	}

	case WM_IME_CHAR:
	case WM_SYSCHAR:
	case WM_DEADCHAR:
	case WM_SYSDEADCHAR:
	{
		if (blockExternal)
		{
			ZeroMessageToNull(lpMsg);
		}
		break;
	}

	case WM_INPUT:
	{
		uint32_t slot = 0u;
		if (RawInput::IsSyntheticRawInputHandle(reinterpret_cast<HRAWINPUT>(lpMsg->lParam), slot))
		{
			lpMsg->wParam = RIM_INPUT;
		}
		else if (blockExternal)
		{
			ZeroMessageToNull(lpMsg);
		}
		break;
	}

	case WM_KILLFOCUS:
	case WM_CAPTURECHANGED:
	{
		if (SessionState::HasFlag(MaaProtoFlag_FakeFocus))
		{
			ZeroMessageToNull(lpMsg);
		}
		break;
	}

	case WM_ACTIVATE:
	{
		if (SessionState::HasFlag(MaaProtoFlag_FakeFocus) && LOWORD(lpMsg->wParam) == WA_INACTIVE)
		{
			ZeroMessageToNull(lpMsg);
		}
		break;
	}

	case WM_ACTIVATEAPP:
	{
		if (SessionState::HasFlag(MaaProtoFlag_FakeFocus) && lpMsg->wParam == FALSE)
		{
			ZeroMessageToNull(lpMsg);
		}
		break;
	}

	case WM_NCACTIVATE:
	{
		if (SessionState::HasFlag(MaaProtoFlag_FakeFocus) && lpMsg->wParam == FALSE)
		{
			ZeroMessageToNull(lpMsg);
		}
		break;
	}

	default:
		break;
	}
}

BOOL WINAPI Hook_GetMessageA(LPMSG lpMsg, HWND hWnd, UINT wMsgFilterMin, UINT wMsgFilterMax)
{
	const BOOL ret = GetMessageA(lpMsg, hWnd, wMsgFilterMin, wMsgFilterMax);
	if (ret <= 0 || lpMsg == nullptr || SessionState::IsBypassOrInactive())
		return ret;

	FilterMessage(lpMsg);
	return ret;
}

BOOL WINAPI Hook_GetMessageW(LPMSG lpMsg, HWND hWnd, UINT wMsgFilterMin, UINT wMsgFilterMax)
{
	const BOOL ret = GetMessageW(lpMsg, hWnd, wMsgFilterMin, wMsgFilterMax);
	if (ret <= 0 || lpMsg == nullptr || SessionState::IsBypassOrInactive())
		return ret;

	FilterMessage(lpMsg);
	return ret;
}

BOOL WINAPI Hook_PeekMessageA(LPMSG lpMsg, HWND hWnd, UINT wMsgFilterMin, UINT wMsgFilterMax, UINT wRemoveMsg)
{
	const BOOL ret = PeekMessageA(lpMsg, hWnd, wMsgFilterMin, wMsgFilterMax, wRemoveMsg);
	if (!ret || lpMsg == nullptr || SessionState::IsBypassOrInactive())
		return ret;

	FilterMessage(lpMsg);
	return ret;
}

BOOL WINAPI Hook_PeekMessageW(LPMSG lpMsg, HWND hWnd, UINT wMsgFilterMin, UINT wMsgFilterMax, UINT wRemoveMsg)
{
	const BOOL ret = PeekMessageW(lpMsg, hWnd, wMsgFilterMin, wMsgFilterMax, wRemoveMsg);
	if (!ret || lpMsg == nullptr || SessionState::IsBypassOrInactive())
		return ret;

	FilterMessage(lpMsg);
	return ret;
}
} // namespace

void MessageFilterHook::InstallImpl()
{
	hookInfoGetMessageW = std::get<1>(InstallNamedHook(L"user32.dll", "GetMessageW", Hook_GetMessageW));
	hookInfoGetMessageA = std::get<1>(InstallNamedHook(L"user32.dll", "GetMessageA", Hook_GetMessageA));
	hookInfoPeekMessageW = std::get<1>(InstallNamedHook(L"user32.dll", "PeekMessageW", Hook_PeekMessageW));
	hookInfoPeekMessageA = std::get<1>(InstallNamedHook(L"user32.dll", "PeekMessageA", Hook_PeekMessageA));
}

void MessageFilterHook::UninstallImpl()
{
	UninstallHook(&hookInfoGetMessageW);
	UninstallHook(&hookInfoGetMessageA);
	UninstallHook(&hookInfoPeekMessageW);
	UninstallHook(&hookInfoPeekMessageA);
}

} // namespace Proto
