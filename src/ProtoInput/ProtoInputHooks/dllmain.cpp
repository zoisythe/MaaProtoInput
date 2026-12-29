#include <windows.h>
#include <atomic>
#include <easyhook.h>

#include "InstallHooks.h"
#include "PipeCommunication.h"
#include "SessionState.h"

namespace Proto
{
HMODULE hmodule = nullptr;
} // namespace Proto

namespace
{
std::atomic<bool> g_startThreadLaunched{ false };

DWORD WINAPI StartThread(LPVOID)
{
	Proto::AddThreadToACL(GetCurrentThreadId());
	Proto::RunPipeServerLoop();
	return 0;
}
} // namespace

extern "C" __declspec(dllexport) void __stdcall NativeInjectionEntryPoint(REMOTE_ENTRY_INFO* inRemoteInfo)
{
	(void)inRemoteInfo;
}

EASYHOOK_BOOL_EXPORT EasyHookDllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved);

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved)
{
	EasyHookDllMain(hModule, ul_reason_for_call, lpReserved);

	switch (ul_reason_for_call)
	{
	case DLL_PROCESS_ATTACH:
	{
		Proto::hmodule = hModule;
		bool expected = false;
		if (g_startThreadLaunched.compare_exchange_strong(expected, true, std::memory_order_acq_rel))
		{
			HANDLE hThread = CreateThread(nullptr, 0, StartThread, hModule, 0, nullptr);
			if (hThread != nullptr)
				CloseHandle(hThread);
		}
		break;
	}
	case DLL_THREAD_ATTACH:
	case DLL_THREAD_DETACH:
	case DLL_PROCESS_DETACH:
		break;
	}

	return TRUE;
}
