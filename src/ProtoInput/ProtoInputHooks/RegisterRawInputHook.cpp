#include "RegisterRawInputHook.h"

#include "RawInput.h"
#include "SessionState.h"

namespace Proto
{

namespace
{
BOOL WINAPI Hook_RegisterRawInputDevices(PCRAWINPUTDEVICE pRawInputDevices, UINT uiNumDevices, UINT cbSize)
{
	if (SessionState::IsBypassOrInactive())
		return RegisterRawInputDevices(pRawInputDevices, uiNumDevices, cbSize);

	if (pRawInputDevices == nullptr || uiNumDevices == 0 || cbSize != sizeof(RAWINPUTDEVICE))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}

	RawInput::RecordAppRegistration(pRawInputDevices, uiNumDevices);
	return TRUE;
}
} // namespace

void RegisterRawInputHook::InstallImpl()
{
	hookInfo = std::get<1>(InstallNamedHook(L"user32.dll", "RegisterRawInputDevices", Hook_RegisterRawInputDevices));
}

void RegisterRawInputHook::UninstallImpl()
{
	UninstallHook(&hookInfo);
}

} // namespace Proto
