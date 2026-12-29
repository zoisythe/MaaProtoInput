#include "SetCursorPosHook.h"

#include "FakeMouseKeyboard.h"
#include "SessionState.h"

namespace Proto
{

namespace
{
BOOL WINAPI Hook_SetCursorPos(int X, int Y)
{
	if (SessionState::IsBypassOrInactive())
		return SetCursorPos(X, Y);

	POINT pt{ X, Y };
	HWND hwnd = SessionState::GetTargetHwnd();
	if (hwnd != nullptr)
	{
		ScopedInternalBypass bypass;
		ScreenToClient(hwnd, &pt);
	}

	FakeMouseKeyboard::SetMousePos(pt.x, pt.y);
	return TRUE;
}
} // namespace

void SetCursorPosHook::InstallImpl()
{
	hookInfo = std::get<1>(InstallNamedHook(L"user32.dll", "SetCursorPos", Hook_SetCursorPos));
}

void SetCursorPosHook::UninstallImpl()
{
	UninstallHook(&hookInfo);
}

} // namespace Proto
