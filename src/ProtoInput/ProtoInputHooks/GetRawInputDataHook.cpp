#include "GetRawInputDataHook.h"

#include <cstring>

#include "RawInput.h"
#include "SessionState.h"

namespace Proto
{

namespace
{
UINT WINAPI Hook_GetRawInputData(
	HRAWINPUT hRawInput,
	UINT uiCommand,
	LPVOID pData,
	PUINT pcbSize,
	UINT cbSizeHeader)
{
	if (SessionState::IsBypassOrInactive())
		return GetRawInputData(hRawInput, uiCommand, pData, pcbSize, cbSizeHeader);

	uint32_t slot = 0u;
	if (!RawInput::IsSyntheticRawInputHandle(hRawInput, slot))
		return GetRawInputData(hRawInput, uiCommand, pData, pcbSize, cbSizeHeader);

	if (pcbSize == nullptr || cbSizeHeader != sizeof(RAWINPUTHEADER))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return static_cast<UINT>(-1);
	}

	RAWINPUT item{};
	if (!RawInput::ReadRingSlot(slot, item))
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return static_cast<UINT>(-1);
	}

	UINT requiredSize = 0u;
	if (uiCommand == RID_HEADER)
	{
		requiredSize = static_cast<UINT>(sizeof(RAWINPUTHEADER));
	}
	else if (uiCommand == RID_INPUT)
	{
		requiredSize = static_cast<UINT>(item.header.dwSize);
		if (requiredSize == 0u || requiredSize > sizeof(RAWINPUT))
			requiredSize = static_cast<UINT>(sizeof(RAWINPUT));
	}
	else
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return static_cast<UINT>(-1);
	}

	if (pData == nullptr)
	{
		*pcbSize = requiredSize;
		return 0u;
	}

	if (*pcbSize < requiredSize)
	{
		*pcbSize = requiredSize;
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return static_cast<UINT>(-1);
	}

	if (uiCommand == RID_HEADER)
		std::memcpy(pData, &item.header, requiredSize);
	else
		std::memcpy(pData, &item, requiredSize);

	return requiredSize;
}
} // namespace

void GetRawInputDataHook::InstallImpl()
{
	hookInfo = std::get<1>(InstallNamedHook(L"user32.dll", "GetRawInputData", Hook_GetRawInputData));
}

void GetRawInputDataHook::UninstallImpl()
{
	UninstallHook(&hookInfo);
}

} // namespace Proto
