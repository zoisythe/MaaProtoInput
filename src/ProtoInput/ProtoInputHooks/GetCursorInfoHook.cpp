#include "GetCursorInfoHook.h"

#include "CursorVisibilityHook.h"
#include "FakeMouseKeyboard.h"
#include "MaaProtoInput.h"
#include "SessionState.h"

namespace Proto
{

namespace
{
BOOL WINAPI Hook_GetCursorInfo(PCURSORINFO pci)
{
	if (SessionState::IsBypassOrInactive())
		return GetCursorInfo(pci);

	if (pci == nullptr)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}

	const BOOL ok = GetCursorInfo(pci);
	if (!ok)
		return FALSE;

	POINT pt = FakeMouseKeyboard::GetMousePos();
	HWND hwnd = SessionState::GetTargetHwnd();
	if (hwnd != nullptr)
	{
		ScopedInternalBypass bypass;
		ClientToScreen(hwnd, &pt);
	}
	pci->ptScreenPos = pt;

	if (SessionState::HasFlag(MaaProtoFlag_ProtectDesktopCursor))
	{
		pci->flags = CursorVisibilityHook::IsVirtualCursorVisible() ? CURSOR_SHOWING : 0u;
		HCURSOR virtualHandle = CursorVisibilityHook::GetVirtualCursorHandle();
		if (virtualHandle != nullptr)
			pci->hCursor = virtualHandle;
	}

	return TRUE;
}
} // namespace

void GetCursorInfoHook::InstallImpl()
{
	hookInfo = std::get<1>(InstallNamedHook(L"user32.dll", "GetCursorInfo", Hook_GetCursorInfo));
}

void GetCursorInfoHook::UninstallImpl()
{
	UninstallHook(&hookInfo);
}

} // namespace Proto
