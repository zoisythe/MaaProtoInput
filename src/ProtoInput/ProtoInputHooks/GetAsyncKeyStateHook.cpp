#include "GetAsyncKeyStateHook.h"

#include "FakeMouseKeyboard.h"
#include "SessionState.h"

namespace Proto
{

namespace
{
SHORT WINAPI Hook_GetAsyncKeyState(int vKey)
{
	if (SessionState::IsBypassOrInactive())
		return GetAsyncKeyState(vKey);

	const unsigned short ret =
		(FakeMouseKeyboard::IsKeyStatePressed(vKey) ? 0x8000u : 0u) |
		(FakeMouseKeyboard::IsAsyncKeyStatePressed(vKey) ? 0x0001u : 0u);
	FakeMouseKeyboard::ClearAsyncKeyState(vKey);
	return static_cast<SHORT>(ret);
}
} // namespace

void GetAsyncKeyStateHook::InstallImpl()
{
	hookInfo = std::get<1>(InstallNamedHook(L"user32.dll", "GetAsyncKeyState", Hook_GetAsyncKeyState));
}

void GetAsyncKeyStateHook::UninstallImpl()
{
	UninstallHook(&hookInfo);
}

} // namespace Proto
