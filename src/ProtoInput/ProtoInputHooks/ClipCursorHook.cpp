#include "ClipCursorHook.h"

#include "FakeMouseKeyboard.h"
#include "MaaProtoInput.h"
#include "SessionState.h"

namespace Proto
{

namespace
{
BOOL WINAPI Hook_ClipCursor(const RECT* lpRect)
{
	if (!SessionState::IsActiveWithFlag(MaaProtoFlag_FakeClipCursor))
		return ClipCursor(lpRect);

	if (lpRect == nullptr)
	{
		FakeMouseKeyboard::RemoveClipCursor();
		return TRUE;
	}

	HWND hwnd = SessionState::GetTargetHwnd();
	if (hwnd != nullptr)
	{
		ScopedInternalBypass bypass;
		RECT clip = *lpRect;
		ScreenToClient(hwnd, reinterpret_cast<POINT*>(&clip));
		ScreenToClient(hwnd, reinterpret_cast<POINT*>(&clip) + 1);
		FakeMouseKeyboard::SetClipCursor(clip.left, clip.top, clip.right, clip.bottom);
	}
	return TRUE;
}

BOOL WINAPI Hook_GetClipCursor(LPRECT lpRect)
{
	if (!SessionState::IsActiveWithFlag(MaaProtoFlag_FakeClipCursor))
		return GetClipCursor(lpRect);

	if (lpRect == nullptr)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}

	int left = 0, top = 0, right = 0, bottom = 0;
	if (FakeMouseKeyboard::GetClipCursor(left, top, right, bottom))
	{
		HWND hwnd = SessionState::GetTargetHwnd();
		lpRect->left = left;
		lpRect->top = top;
		lpRect->right = right;
		lpRect->bottom = bottom;
		if (hwnd != nullptr)
		{
			ScopedInternalBypass bypass;
			ClientToScreen(hwnd, reinterpret_cast<POINT*>(lpRect));
			ClientToScreen(hwnd, reinterpret_cast<POINT*>(lpRect) + 1);
		}
		return TRUE;
	}

	return GetClipCursor(lpRect);
}
} // namespace

void ClipCursorHook::InstallImpl()
{
	hookInfoClipCursor = std::get<1>(InstallNamedHook(L"user32.dll", "ClipCursor", Hook_ClipCursor));
	hookInfoGetClipCursor = std::get<1>(InstallNamedHook(L"user32.dll", "GetClipCursor", Hook_GetClipCursor));
}

void ClipCursorHook::UninstallImpl()
{
	UninstallHook(&hookInfoClipCursor);
	UninstallHook(&hookInfoGetClipCursor);
}

} // namespace Proto
