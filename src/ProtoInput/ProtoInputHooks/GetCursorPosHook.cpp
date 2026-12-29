#include "GetCursorPosHook.h"

#include "FakeMouseKeyboard.h"
#include "SessionState.h"

namespace Proto
{

namespace
{
BOOL WINAPI Hook_GetCursorPos(LPPOINT lpPoint)
{
	if (SessionState::IsBypassOrInactive())
		return GetCursorPos(lpPoint);

	if (lpPoint == nullptr)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}

	POINT pt = FakeMouseKeyboard::GetMousePos();
	HWND hwnd = SessionState::GetTargetHwnd();
	if (hwnd != nullptr)
	{
		ScopedInternalBypass bypass;
		ClientToScreen(hwnd, &pt);
	}
	*lpPoint = pt;
	return TRUE;
}
} // namespace

void GetCursorPosHook::InstallImpl()
{
	hookInfo = std::get<1>(InstallNamedHook(L"user32.dll", "GetCursorPos", Hook_GetCursorPos));
}

void GetCursorPosHook::UninstallImpl()
{
	UninstallHook(&hookInfo);
}

} // namespace Proto
