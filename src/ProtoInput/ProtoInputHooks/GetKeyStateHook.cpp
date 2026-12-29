#include "GetKeyStateHook.h"

#include "FakeMouseKeyboard.h"
#include "SessionState.h"

namespace Proto
{

namespace
{
SHORT WINAPI Hook_GetKeyState(int nVirtKey)
{
	if (SessionState::IsBypassOrInactive())
		return GetKeyState(nVirtKey);

	return FakeMouseKeyboard::IsKeyStatePressed(nVirtKey) ? static_cast<SHORT>(0x8000) : static_cast<SHORT>(0);
}
} // namespace

void GetKeyStateHook::InstallImpl()
{
	hookInfo = std::get<1>(InstallNamedHook(L"user32.dll", "GetKeyState", Hook_GetKeyState));
}

void GetKeyStateHook::UninstallImpl()
{
	UninstallHook(&hookInfo);
}

} // namespace Proto
