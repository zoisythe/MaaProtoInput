#include "GetKeyboardStateHook.h"

#include <cstring>

#include "FakeMouseKeyboard.h"
#include "SessionState.h"

namespace Proto
{

namespace
{
BOOL WINAPI Hook_GetKeyboardState(PBYTE lpKeyState)
{
	if (SessionState::IsBypassOrInactive())
		return GetKeyboardState(lpKeyState);

	if (lpKeyState == nullptr)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}

	std::memset(lpKeyState, 0, 256);
	for (int vkey = 0; vkey < 256; ++vkey)
	{
		if (FakeMouseKeyboard::IsKeyStatePressed(vkey))
			lpKeyState[vkey] = 0x80u;
	}

	return TRUE;
}
} // namespace

void GetKeyboardStateHook::InstallImpl()
{
	hookInfo = std::get<1>(InstallNamedHook(L"user32.dll", "GetKeyboardState", Hook_GetKeyboardState));
}

void GetKeyboardStateHook::UninstallImpl()
{
	UninstallHook(&hookInfo);
}

} // namespace Proto
