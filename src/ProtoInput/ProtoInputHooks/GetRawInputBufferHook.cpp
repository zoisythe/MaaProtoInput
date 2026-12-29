#include "GetRawInputBufferHook.h"

#include <algorithm>

#include "RawInput.h"
#include "SessionState.h"

namespace Proto
{

namespace
{
DWORD WINAPI Hook_GetQueueStatus(UINT flags)
{
	if (SessionState::IsBypassOrInactive())
		return GetQueueStatus(flags);

	DWORD result = GetQueueStatus(flags);
	if ((flags & QS_RAWINPUT) != 0u)
	{
		if (RawInput::HasPendingBufferedRawInput())
			result |= MAKELONG(QS_RAWINPUT, QS_RAWINPUT);
		else
			result &= ~MAKELONG(QS_RAWINPUT, QS_RAWINPUT);
	}
	return result;
}

DWORD WINAPI Hook_MsgWaitForMultipleObjects(
	DWORD nCount,
	const HANDLE* pHandles,
	BOOL fWaitAll,
	DWORD dwMilliseconds,
	DWORD dwWakeMask)
{
	if (SessionState::IsBypassOrInactive())
		return MsgWaitForMultipleObjects(nCount, pHandles, fWaitAll, dwMilliseconds, dwWakeMask);

	if ((dwWakeMask & QS_RAWINPUT) != 0u && !fWaitAll)
	{
		if (RawInput::HasPendingBufferedRawInput())
			return WAIT_OBJECT_0 + nCount;

		if (dwMilliseconds == 0u)
			return MsgWaitForMultipleObjects(nCount, pHandles, fWaitAll, 0u, dwWakeMask);

		const ULONGLONG startTick = GetTickCount64();
		while (SessionState::IsActive() && !g_internalBypass)
		{
			DWORD slice = 15u;
			if (dwMilliseconds != INFINITE)
			{
				const ULONGLONG elapsed = GetTickCount64() - startTick;
				if (elapsed >= dwMilliseconds)
					return WAIT_TIMEOUT;
				const DWORD remaining = static_cast<DWORD>(dwMilliseconds - elapsed);
				slice = std::min<DWORD>(slice, remaining);
			}

			const DWORD waitRes = MsgWaitForMultipleObjects(nCount, pHandles, FALSE, slice, dwWakeMask);
			if (waitRes != WAIT_TIMEOUT)
				return waitRes;

			if (RawInput::HasPendingBufferedRawInput())
				return WAIT_OBJECT_0 + nCount;
		}
	}

	return MsgWaitForMultipleObjects(nCount, pHandles, fWaitAll, dwMilliseconds, dwWakeMask);
}

UINT WINAPI Hook_GetRawInputBuffer(PRAWINPUT pData, PUINT pcbSize, UINT cbSizeHeader)
{
	if (SessionState::IsBypassOrInactive())
		return GetRawInputBuffer(pData, pcbSize, cbSizeHeader);

	if (pcbSize == nullptr || cbSizeHeader != sizeof(RAWINPUTHEADER))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return static_cast<UINT>(-1);
	}

	if (pData == nullptr)
	{
		*pcbSize = RawInput::HasPendingBufferedRawInput() ? static_cast<UINT>(sizeof(RAWINPUT)) : 0u;
		return 0u;
	}

	if (*pcbSize < sizeof(RAWINPUT))
	{
		*pcbSize = static_cast<UINT>(sizeof(RAWINPUT));
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return static_cast<UINT>(-1);
	}

	const uint32_t maxItems = *pcbSize / static_cast<UINT>(sizeof(RAWINPUT));
	return static_cast<UINT>(RawInput::DrainBufferedRawInput(pData, maxItems));
}
} // namespace

void GetRawInputBufferHook::InstallImpl()
{
	hookInfoBuf = std::get<1>(InstallNamedHook(L"user32.dll", "GetRawInputBuffer", Hook_GetRawInputBuffer));
	hookInfoQueueStatus = std::get<1>(InstallNamedHook(L"user32.dll", "GetQueueStatus", Hook_GetQueueStatus));
	hookInfoMsgWait = std::get<1>(InstallNamedHook(L"user32.dll", "MsgWaitForMultipleObjects", Hook_MsgWaitForMultipleObjects));
}

void GetRawInputBufferHook::UninstallImpl()
{
	UninstallHook(&hookInfoBuf);
	UninstallHook(&hookInfoQueueStatus);
	UninstallHook(&hookInfoMsgWait);
}

} // namespace Proto
